#include "metalgl.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <QByteArrayList>
#include <QHash>
#include <QtDebug>
#include <QtNumeric>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>
#include <qfloat16.h>
#include <unordered_map>
#include <vector>

#include "shadertranslation.h"

namespace {

// How many frames the card may be behind before the next one waits for it.
constexpr int MostFlying = 3;
// Whoever draws without ever handing over, as a render to a file does, has
// it done after this many passes, some four frames' worth.
constexpr int MostPasses = 64;
// Of every card that runs macOS 15.
constexpr int LargestPicture = 16384;
// The buffers a shader is given: its uniforms (see shadertranslation.cpp)
// and the vertices.
enum { UniformBuffer, VertexBuffer };
// What Metal takes as it is, without a buffer to keep it in.
constexpr size_t MostInline = 4096;

struct Shader {
    bool vertex = false;
    QByteArray source, log;
    MetalShader made;
    id<MTLFunction> function = nil;
};

// Two shaders, and the values their uniforms hold from one frame to the next.
struct Program {
    struct Uniform {
        int at[2] = {-1, -1}; // in the vertex shader's and the fragment shader's values
        int bytes = 0;
        int sampler = -1;
    };
    std::shared_ptr<Shader> shaders[2];
    std::vector<Uniform> uniforms;
    QHash<QByteArray, int> names;
    std::vector<char> values[2];
    std::vector<int> units; // the texture unit each sampler reads
    std::map<uint64_t, id<MTLRenderPipelineState>> pipelines;
    QByteArray log;
    bool linked = false;
};

struct Texture {
    id<MTLTexture> pixels = nil;
    bool linear = true;
    MTLSamplerAddressMode across = MTLSamplerAddressModeRepeat, up = MTLSamplerAddressModeRepeat;
    MTLTextureSwizzleChannels swizzle = MTLTextureSwizzleChannelsDefault;
};

struct Buffer {
    id<MTLBuffer> memory = nil;
    NSUInteger at = 0;
};

struct VertexArray {
    struct Attribute {
        bool on = false;
        int size = 0;
        NSUInteger offset = 0;
    } attributes[4];
    NSUInteger stride = 0;
    GLuint buffer = 0; // the engine keeps a vertex whole, in one buffer
};

struct Blend {
    bool on = false;
    GLenum color = GL_FUNC_ADD, alpha = GL_FUNC_ADD;
    GLenum from = GL_ONE, to = GL_ZERO, fromAlpha = GL_ONE, toAlpha = GL_ZERO;
};

MTLBlendFactor factor(GLenum gl) {
    switch (gl) {
    case GL_ZERO: return MTLBlendFactorZero;
    case GL_ONE: return MTLBlendFactorOne;
    case GL_ONE_MINUS_SRC_ALPHA: return MTLBlendFactorOneMinusSourceAlpha;
    case GL_CONSTANT_COLOR: return MTLBlendFactorBlendColor;
    case GL_ONE_MINUS_CONSTANT_COLOR: return MTLBlendFactorOneMinusBlendColor;
    }
    qFatal("Metal: no blend factor %#x", gl);
}
MTLBlendOperation operation(GLenum gl) {
    if (gl != GL_FUNC_ADD && gl != GL_MAX)
        qFatal("Metal: no blend equation %#x", gl);
    return gl == GL_MAX ? MTLBlendOperationMax : MTLBlendOperationAdd;
}
MTLSamplerAddressMode edge(GLint gl) {
    return gl == GL_REPEAT            ? MTLSamplerAddressModeRepeat
           : gl == GL_MIRRORED_REPEAT ? MTLSamplerAddressModeMirrorRepeat
                                      : MTLSamplerAddressModeClampToEdge;
}
MTLTextureSwizzle channel(GLint gl) {
    return gl == GL_ONE     ? MTLTextureSwizzleOne
           : gl == GL_RED   ? MTLTextureSwizzleRed
           : gl == GL_GREEN ? MTLTextureSwizzleGreen
           : gl == GL_BLUE  ? MTLTextureSwizzleBlue
                            : MTLTextureSwizzleAlpha;
}

QByteArray said(NSError *error) { return error ? QByteArray(error.localizedDescription.UTF8String) : QByteArray(); }

// What the card is still at work on, and the memory it gives back when done.
// Metal calls back on a thread of its own, which may be after the context has
// gone, so this outlives it.
struct Flying {
    std::mutex mutex;
    std::condition_variable landed;
    int frames = 0;
    std::vector<id<MTLBuffer>> free;
    double cardSeconds = 0;
    bool failed = false;
};

// What contexts that share have in common. Shaders and programs are made on
// a thread of their own, so finding one takes the lock; one that is found is
// only used by one thread at a time, as OpenGL asks too.
struct Shared {
    id<MTLDevice> device = nil;
    id<MTLCommandQueue> queue = nil;
    std::shared_ptr<Flying> flying = std::make_shared<Flying>();
    std::atomic<int> pipelines{0};

    std::mutex mutex;
    GLuint last = 0;
    std::unordered_map<GLuint, std::shared_ptr<Shader>> shaders;
    std::unordered_map<GLuint, std::shared_ptr<Program>> programs;
    // Every preset goes with the same vertex shader, built once.
    std::map<QByteArray, std::pair<MetalShader, id<MTLFunction>>> vertexShaders;
    // For glBlitFramebuffer, by the kind of picture.
    std::map<MTLPixelFormat, id<MTLRenderPipelineState>> stretchers;

    GLuint name() {
        std::lock_guard lock(mutex);
        return ++last;
    }
    template <class T> std::shared_ptr<T> find(std::unordered_map<GLuint, std::shared_ptr<T>> &in, GLuint name) {
        std::lock_guard lock(mutex);
        const auto found = in.find(name);
        return found == in.end() ? nullptr : found->second;
    }

    void compile(Shader &shader);
    void link(Program &program);
    id<MTLRenderPipelineState> pipeline(Program &program, MTLPixelFormat format, const Blend &blend,
                                        const VertexArray *vertices);
    id<MTLRenderPipelineState> stretcher(MTLPixelFormat format);
};

void Shared::compile(Shader &shader) {
    if (shader.vertex) {
        std::lock_guard lock(mutex);
        const auto built = vertexShaders.find(shader.source);
        if (built != vertexShaders.end()) {
            shader.made = built->second.first;
            shader.function = built->second.second;
            return;
        }
    }
    shader.made = MetalShader::fromGlsl(shader.source, shader.vertex);
    shader.log = shader.made.error;
    if (!shader.log.isEmpty())
        return;
    MTLCompileOptions *options = [MTLCompileOptions new];
    // Fast, but for what is not a number or is infinite, which the shaders
    // look for (the feedback pass keeps both out of the picture). Exact sin,
    // pow and the like changed next to nothing and took up to twice as long.
    options.mathMode = MTLMathModeRelaxed;
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:@(shader.made.text.constData()) options:options error:&error];
    shader.function = [library newFunctionWithName:@"shader"];
    if (!shader.function) {
        shader.log = said(error);
    } else if (shader.vertex) {
        std::lock_guard lock(mutex);
        vertexShaders[shader.source] = {shader.made, shader.function};
    }
}

void Shared::link(Program &program) {
    if (!program.shaders[0] || !program.shaders[1]) {
        program.log = "A program needs both its shaders";
        return;
    }
    const auto uniform = [&program](const QByteArray &name) -> Program::Uniform & {
        const auto known = program.names.constFind(name);
        if (known != program.names.constEnd())
            return program.uniforms[size_t(*known)];
        program.names.insert(name, int(program.uniforms.size()));
        return program.uniforms.emplace_back();
    };
    for (int stage = 0; stage < 2; ++stage) {
        const MetalShader &made = program.shaders[stage]->made;
        program.values[stage].assign(size_t(made.uniformBytes), 0);
        for (const MetalShader::Uniform &one : made.uniforms) {
            Program::Uniform &known = uniform(one.name);
            known.at[stage] = one.at;
            known.bytes = one.bytes;
        }
    }
    const std::vector<QByteArray> &samplers = program.shaders[1]->made.samplers;
    program.units.assign(samplers.size(), 0);
    for (size_t i = 0; i < samplers.size(); ++i)
        uniform(samplers[i]).sampler = int(i);
    program.linked = true;
    // Metal finishes a program for the kind of picture it draws to and how it
    // blends there, which takes longest of all. Made here, it is off the
    // thread that draws. A program that reads vertices is one of the engine's
    // own, which are there before anything is shown. Of the others, those
    // that take last frame on draw into the feedback picture, and a preset's
    // screen pass to the screen. A wrong guess costs a pause, not a picture:
    // drawing makes what is missing.
    if (!program.shaders[0]->made.vertices)
        program.linked = pipeline(program, program.names.contains("u_glass") ? MTLPixelFormatRGBA8Unorm
                                                                             : MTLPixelFormatRGBA16Float,
                                  Blend(), nullptr) != nil;
}

id<MTLRenderPipelineState> Shared::pipeline(Program &program, MTLPixelFormat format, const Blend &blend,
                                            const VertexArray *vertices) {
    uint64_t key = uint64_t(format);
    if (blend.on) {
        key = key << 1 | 1;
        for (const GLenum part : {blend.color, blend.alpha})
            key = key << 1 | (operation(part) == MTLBlendOperationMax);
        for (const GLenum part : {blend.from, blend.to, blend.fromAlpha, blend.toAlpha})
            key = key << 5 | uint64_t(factor(part));
    }
    __strong id<MTLRenderPipelineState> &made = program.pipelines[key];
    if (made)
        return made;
    MTLRenderPipelineDescriptor *wanted = [MTLRenderPipelineDescriptor new];
    wanted.vertexFunction = program.shaders[0]->function;
    wanted.fragmentFunction = program.shaders[1]->function;
    MTLRenderPipelineColorAttachmentDescriptor *picture = wanted.colorAttachments[0];
    picture.pixelFormat = format;
    if (blend.on) {
        picture.blendingEnabled = YES;
        picture.rgbBlendOperation = operation(blend.color);
        picture.alphaBlendOperation = operation(blend.alpha);
        picture.sourceRGBBlendFactor = factor(blend.from);
        picture.destinationRGBBlendFactor = factor(blend.to);
        picture.sourceAlphaBlendFactor = factor(blend.fromAlpha);
        picture.destinationAlphaBlendFactor = factor(blend.toAlpha);
    }
    if (vertices) {
        MTLVertexDescriptor *layout = [MTLVertexDescriptor vertexDescriptor];
        const MTLVertexFormat formats[] = {MTLVertexFormatFloat, MTLVertexFormatFloat2, MTLVertexFormatFloat3,
                                           MTLVertexFormatFloat4};
        for (NSUInteger i = 0; i < 4; ++i) {
            const VertexArray::Attribute &attribute = vertices->attributes[i];
            if (!attribute.on)
                continue;
            layout.attributes[i].format = formats[attribute.size - 1];
            layout.attributes[i].offset = attribute.offset;
            layout.attributes[i].bufferIndex = VertexBuffer;
        }
        layout.layouts[VertexBuffer].stride = vertices->stride;
        wanted.vertexDescriptor = layout;
    }
    NSError *error = nil;
    made = [device newRenderPipelineStateWithDescriptor:wanted error:&error];
    if (!made) {
        program.log = said(error);
        qWarning("Metal: %s", program.log.constData());
    }
    ++pipelines;
    return made;
}

// Metal's own copy can't change a picture's size, so this draws it.
id<MTLRenderPipelineState> Shared::stretcher(MTLPixelFormat format) {
    __strong id<MTLRenderPipelineState> &made = stretchers[format];
    if (made)
        return made;
    static NSString *const text = @R"(#include <metal_stdlib>
using namespace metal;
vertex float4 over(uint i [[vertex_id]]) {
  return float4(float((i << 1) & 2) * 2.0 - 1.0, float(i & 2) * 2.0 - 1.0, 0.0, 1.0);
}
fragment float4 stretch(float4 at [[position]], texture2d<float> from [[texture(0)]], constant float2 &size [[buffer(0)]]) {
  constexpr sampler smooth(filter::linear);
  return from.sample(smooth, at.xy / size);
}
)";
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:text options:nil error:&error];
    MTLRenderPipelineDescriptor *wanted = [MTLRenderPipelineDescriptor new];
    wanted.vertexFunction = [library newFunctionWithName:@"over"];
    wanted.fragmentFunction = [library newFunctionWithName:@"stretch"];
    wanted.colorAttachments[0].pixelFormat = format;
    made = [device newRenderPipelineStateWithDescriptor:wanted error:&error];
    if (!made)
        qFatal("Metal: %s", said(error).constData());
    return made;
}

} // namespace

// A context: what OpenGL calls its state, and the frame being put together.
struct Drawing {
    std::shared_ptr<Shared> shared;
    std::unordered_map<GLuint, Texture> textures;
    std::unordered_map<GLuint, GLuint> framebuffers; // the texture each draws to
    std::unordered_map<GLuint, Buffer> buffers;
    std::unordered_map<GLuint, VertexArray> vertexArrays;
    std::map<int, id<MTLSamplerState>> samplers;
    id<MTLTexture> blank = nil; // what a sampler with nothing to read reads

    std::shared_ptr<Program> program;
    GLuint bound[8] = {}; // to each texture unit
    int unit = 0;
    GLuint drawTo = 0, readFrom = 0, buffer = 0, vertexArray = 0;
    int rowLength = 0;
    Blend blend;
    float blendColor[4] = {}, clearColor[4] = {};
    MTLViewport viewport = {0, 0, 0, 0, 0, 1};

    id<MTLCommandBuffer> commands = nil, last = nil;
    id<MTLRenderCommandEncoder> pass = nil;
    id<MTLTexture> passOn = nil;
    int passes = 0; // since the last were handed over
    std::vector<id<MTLBuffer>> memory; // what this frame's vertices are in, the last being filled
    NSUInteger used = 0;
    MetalContext::Work work;
    QByteArray renderer;

    static Drawing &now() { return *MetalContext::currentContext()->m_drawing; }

    id<MTLTexture> picture(GLuint framebuffer) {
        const auto found = framebuffers.find(framebuffer);
        return found == framebuffers.end() ? nil : textures[found->second].pixels;
    }
    id<MTLCommandBuffer> open();
    void begin(id<MTLTexture> on, MTLLoadAction with);
    void end();
    void commit();
    void finish();
    Buffer put(const void *data, size_t bytes);
    id<MTLSamplerState> sampler(const Texture &texture);
    void draw(GLint first, GLsizei count);
};

id<MTLCommandBuffer> Drawing::open() {
    if (!commands) {
        Flying &flying = *shared->flying;
        std::unique_lock lock(flying.mutex);
        flying.landed.wait(lock, [&] { return flying.frames < (qEnvironmentVariableIsSet("DIAG_FLYING") ? qEnvironmentVariableIntValue("DIAG_FLYING") : MostFlying); });
        ++flying.frames;
        MTLCommandBufferDescriptor *watched = [MTLCommandBufferDescriptor new]; // DIAG
        watched.errorOptions = MTLCommandBufferErrorOptionEncoderExecutionStatus;
        commands = [shared->queue commandBufferWithDescriptor:watched];
    }
    return commands;
}

void Drawing::end() {
    [pass endEncoding];
    pass = nil;
    passOn = nil;
}

// Drawing on goes into the pass that is open. A picture's pass is only left
// for another picture's, as each start and end of one moves the whole
// picture between the card's own memory and the machine's.
void Drawing::begin(id<MTLTexture> on, MTLLoadAction with) {
    if (pass && passOn == on && with != MTLLoadActionClear)
        return;
    end();
    @autoreleasepool {
        MTLRenderPassDescriptor *wanted = [MTLRenderPassDescriptor renderPassDescriptor];
        wanted.colorAttachments[0].texture = on;
        wanted.colorAttachments[0].loadAction = with;
        wanted.colorAttachments[0].storeAction = MTLStoreActionStore;
        wanted.colorAttachments[0].clearColor = MTLClearColorMake(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
        pass = [open() renderCommandEncoderWithDescriptor:wanted];
    }
    passOn = on;
    ++passes;
    ++work.passes;
}

void Drawing::commit() {
    end();
    if (!commands)
        return;
    const std::shared_ptr<Flying> flying = shared->flying;
    const std::vector<id<MTLBuffer>> done = std::move(memory);
    memory.clear();
    used = 0;
    passes = 0;
    [commands addCompletedHandler:^(id<MTLCommandBuffer> finished) {
        if (finished.error)
            qWarning("Metal: %s; card %.1f ms, waited %.1f ms %s", said(finished.error).constData(), (finished.GPUEndTime - finished.GPUStartTime) * 1000,
                     (finished.kernelEndTime - finished.kernelStartTime) * 1000,
                     finished.error.userInfo[MTLCommandBufferEncoderInfoErrorKey] ? [[finished.error.userInfo[MTLCommandBufferEncoderInfoErrorKey] description] UTF8String] : "no passes told"); // DIAG
        std::lock_guard lock(flying->mutex);
        flying->failed = flying->failed || finished.error;
        flying->cardSeconds += finished.GPUEndTime - finished.GPUStartTime;
        flying->free.insert(flying->free.end(), done.begin(), done.end());
        --flying->frames;
        flying->landed.notify_all();
    }];
    [commands commit];
    last = commands;
    commands = nil;
}

void Drawing::finish() {
    commit();
    [last waitUntilCompleted];
}

// A copy of this where the card can read it, until it has done this frame.
Buffer Drawing::put(const void *data, size_t bytes) {
    if (memory.empty() || used + bytes > memory.back().length) {
        id<MTLBuffer> more = nil;
        {
            std::lock_guard lock(shared->flying->mutex);
            auto &free = shared->flying->free;
            const auto fits = std::find_if(free.begin(), free.end(), [&](id<MTLBuffer> one) { return one.length >= bytes; });
            if (fits != free.end()) {
                more = *fits;
                free.erase(fits);
            }
        }
        if (!more)
            more = [shared->device newBufferWithLength:std::max<size_t>(bytes, 1 << 20)
                                               options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined];
        memory.push_back(more);
        used = 0;
    }
    const Buffer place = {memory.back(), used};
    std::memcpy(static_cast<char *>(place.memory.contents) + place.at, data, bytes);
    used += (bytes + 255) & ~size_t(255); // where a shader's buffer may start on any of Apple's cards
    return place;
}

id<MTLSamplerState> Drawing::sampler(const Texture &texture) {
    __strong id<MTLSamplerState> &made = samplers[int(texture.linear) | int(texture.across) << 1 | int(texture.up) << 5];
    if (!made) {
        MTLSamplerDescriptor *wanted = [MTLSamplerDescriptor new];
        wanted.minFilter = wanted.magFilter = texture.linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        wanted.sAddressMode = texture.across;
        wanted.tAddressMode = texture.up;
        made = [shared->device newSamplerStateWithDescriptor:wanted];
    }
    return made;
}

void Drawing::draw(GLint first, GLsizei count) {
    id<MTLTexture> on = picture(drawTo);
    if (!program || !program->linked || !on)
        return;
    const bool vertices = program->shaders[0]->made.vertices;
    // Without vertices the engine draws one triangle over the whole of the
    // viewport. Where that is the picture, what was in it needn't be fetched.
    const bool covers = !vertices && !blend.on && viewport.originX == 0 && viewport.originY == 0 &&
                        viewport.width >= on.width && viewport.height >= on.height;
    const VertexArray &layout = vertexArrays[vertexArray];
    id<MTLRenderPipelineState> pipeline = shared->pipeline(*program, on.pixelFormat, blend, vertices ? &layout : nullptr);
    if (!pipeline)
        return;
    begin(on, covers ? MTLLoadActionDontCare : MTLLoadActionLoad);
    [pass setRenderPipelineState:pipeline];
    [pass setViewport:viewport];
    if (blend.on)
        [pass setBlendColorRed:blendColor[0] green:blendColor[1] blue:blendColor[2] alpha:blendColor[3]];
    if (vertices) {
        const Buffer &from = buffers[layout.buffer];
        [pass setVertexBuffer:from.memory offset:from.at atIndex:VertexBuffer];
    }
    for (int stage = 0; stage < 2; ++stage) {
        const std::vector<char> &values = program->values[stage];
        if (values.empty())
            continue;
        if (values.size() > MostInline) {
            const Buffer kept = put(values.data(), values.size());
            if (stage == 0)
                [pass setVertexBuffer:kept.memory offset:kept.at atIndex:UniformBuffer];
            else
                [pass setFragmentBuffer:kept.memory offset:kept.at atIndex:UniformBuffer];
        } else if (stage == 0) {
            [pass setVertexBytes:values.data() length:values.size() atIndex:UniformBuffer];
        } else {
            [pass setFragmentBytes:values.data() length:values.size() atIndex:UniformBuffer];
        }
    }
    for (size_t i = 0; i < program->units.size(); ++i) {
        const auto found = textures.find(bound[program->units[i]]);
        const Texture texture = found == textures.end() ? Texture() : found->second;
        [pass setFragmentTexture:texture.pixels ? texture.pixels : blank atIndex:i];
        [pass setFragmentSamplerState:sampler(texture) atIndex:i];
    }
    [pass drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:NSUInteger(first) vertexCount:NSUInteger(count)];
    ++work.draws;
    pass.label = [NSString stringWithFormat:@"%@ | %dx%d draw %d count %d %s", pass.label ? pass.label : @"", int(on.width), int(on.height), work.draws, count,
                  QByteArrayList(program->names.keys().mid(0, 4)).join(' ').constData()]; // DIAG
}

// ----------------------------------------------------- shaders and programs

GLuint MetalFunctions::glCreateShader(GLenum type) {
    Shared &shared = *Drawing::now().shared;
    const GLuint name = shared.name();
    auto shader = std::make_shared<Shader>();
    shader->vertex = type == GL_VERTEX_SHADER;
    std::lock_guard lock(shared.mutex);
    shared.shaders[name] = std::move(shader);
    return name;
}

void MetalFunctions::glShaderSource(GLuint name, GLsizei count, const char *const *text, const GLint *lengths) {
    Shared &shared = *Drawing::now().shared;
    if (const auto shader = shared.find(shared.shaders, name)) {
        shader->source.clear();
        for (int i = 0; i < count; ++i)
            shader->source.append(text[i], lengths ? lengths[i] : qsizetype(std::strlen(text[i])));
    }
}

void MetalFunctions::glCompileShader(GLuint name) {
    @autoreleasepool {
        Shared &shared = *Drawing::now().shared;
        if (const auto shader = shared.find(shared.shaders, name))
            shared.compile(*shader);
    }
}

void MetalFunctions::glGetShaderiv(GLuint name, GLenum, GLint *value) {
    Shared &shared = *Drawing::now().shared;
    const auto shader = shared.find(shared.shaders, name);
    *value = shader && shader->function; // only ever asked whether it was built
}

static void copyLog(const QByteArray &from, GLsizei room, char *to) {
    if (room > 0)
        qstrncpy(to, from.constData(), size_t(room));
}

void MetalFunctions::glGetShaderInfoLog(GLuint name, GLsizei room, GLsizei *, char *log) {
    Shared &shared = *Drawing::now().shared;
    if (const auto shader = shared.find(shared.shaders, name))
        copyLog(shader->log, room, log);
}

void MetalFunctions::glDeleteShader(GLuint name) {
    Shared &shared = *Drawing::now().shared;
    std::lock_guard lock(shared.mutex);
    shared.shaders.erase(name);
}

GLuint MetalFunctions::glCreateProgram() {
    Shared &shared = *Drawing::now().shared;
    const GLuint name = shared.name();
    std::lock_guard lock(shared.mutex);
    shared.programs[name] = std::make_shared<Program>();
    return name;
}

void MetalFunctions::glAttachShader(GLuint name, GLuint shaderName) {
    Shared &shared = *Drawing::now().shared;
    const auto program = shared.find(shared.programs, name);
    const auto shader = shared.find(shared.shaders, shaderName);
    if (program && shader)
        program->shaders[shader->vertex ? 0 : 1] = shader;
}

void MetalFunctions::glLinkProgram(GLuint name) {
    @autoreleasepool {
        Shared &shared = *Drawing::now().shared;
        if (const auto program = shared.find(shared.programs, name))
            shared.link(*program);
    }
}

void MetalFunctions::glGetProgramiv(GLuint name, GLenum, GLint *value) {
    Shared &shared = *Drawing::now().shared;
    const auto program = shared.find(shared.programs, name);
    *value = program && program->linked;
}

void MetalFunctions::glGetProgramInfoLog(GLuint name, GLsizei room, GLsizei *, char *log) {
    Shared &shared = *Drawing::now().shared;
    if (const auto program = shared.find(shared.programs, name))
        copyLog(program->log, room, log);
}

void MetalFunctions::glDeleteProgram(GLuint name) {
    Shared &shared = *Drawing::now().shared;
    std::lock_guard lock(shared.mutex);
    shared.programs.erase(name);
}

void MetalFunctions::glUseProgram(GLuint name) {
    Drawing &now = Drawing::now();
    now.program = now.shared->find(now.shared->programs, name);
}

GLint MetalFunctions::glGetUniformLocation(GLuint name, const char *uniform) {
    Shared &shared = *Drawing::now().shared;
    const auto program = shared.find(shared.programs, name);
    return program ? program->names.value(QByteArray::fromRawData(uniform, qsizetype(std::strlen(uniform))), -1) : -1;
}

static void setUniform(GLint at, const void *value, int bytes) {
    Program *program = Drawing::now().program.get();
    if (!program || at < 0 || size_t(at) >= program->uniforms.size())
        return;
    const Program::Uniform &uniform = program->uniforms[size_t(at)];
    for (int stage = 0; stage < 2; ++stage)
        if (uniform.at[stage] >= 0)
            std::memcpy(&program->values[stage][size_t(uniform.at[stage])], value, size_t(std::min(bytes, uniform.bytes)));
}

void MetalFunctions::glUniform1i(GLint at, GLint x) {
    Program *program = Drawing::now().program.get();
    if (program && at >= 0 && size_t(at) < program->uniforms.size() && program->uniforms[size_t(at)].sampler >= 0)
        program->units[size_t(program->uniforms[size_t(at)].sampler)] = x;
    else
        setUniform(at, &x, sizeof(x));
}
void MetalFunctions::glUniform1f(GLint at, GLfloat x) { setUniform(at, &x, sizeof(x)); }
void MetalFunctions::glUniform2f(GLint at, GLfloat x, GLfloat y) {
    const float both[2] = {x, y};
    setUniform(at, both, sizeof(both));
}
void MetalFunctions::glUniform1fv(GLint at, GLsizei count, const GLfloat *values) {
    setUniform(at, values, count * int(sizeof(float)));
}

// ----------------------------------------------------------------- textures

template <class T> static void make(std::unordered_map<GLuint, T> &in, GLsizei count, GLuint *names) {
    for (GLsizei i = 0; i < count; ++i) {
        names[i] = Drawing::now().shared->name();
        in[names[i]] = T();
    }
}
template <class T> static void drop(std::unordered_map<GLuint, T> &from, GLsizei count, const GLuint *names) {
    for (GLsizei i = 0; i < count; ++i)
        from.erase(names[i]);
}

// What the card is still using is kept by the frames that use it.
void MetalFunctions::glGenTextures(GLsizei count, GLuint *names) { make(Drawing::now().textures, count, names); }
void MetalFunctions::glDeleteTextures(GLsizei count, const GLuint *names) { drop(Drawing::now().textures, count, names); }

void MetalFunctions::glActiveTexture(GLenum unit) { Drawing::now().unit = std::min(int(unit - GL_TEXTURE0), 7); }

void MetalFunctions::glBindTexture(GLenum, GLuint name) {
    Drawing &now = Drawing::now();
    now.bound[now.unit] = name;
}

void MetalFunctions::glTexParameteri(GLenum, GLenum what, GLint value) {
    Drawing &now = Drawing::now();
    Texture &texture = now.textures[now.bound[now.unit]];
    switch (what) {
    case GL_TEXTURE_MIN_FILTER:
    case GL_TEXTURE_MAG_FILTER: texture.linear = value == GL_LINEAR; break; // the engine sets both alike
    case GL_TEXTURE_WRAP_S: texture.across = edge(value); break;
    case GL_TEXTURE_WRAP_T: texture.up = edge(value); break;
    // Taken up by the next picture given to the texture.
    case GL_TEXTURE_SWIZZLE_R: texture.swizzle.red = channel(value); break;
    case GL_TEXTURE_SWIZZLE_G: texture.swizzle.green = channel(value); break;
    case GL_TEXTURE_SWIZZLE_B: texture.swizzle.blue = channel(value); break;
    case GL_TEXTURE_SWIZZLE_A: texture.swizzle.alpha = channel(value); break;
    }
}

void MetalFunctions::glPixelStorei(GLenum what, GLint value) {
    if (what == GL_UNPACK_ROW_LENGTH)
        Drawing::now().rowLength = value;
}

// Always a new texture: the card may be reading the old one for a frame or
// two yet.
void MetalFunctions::glTexImage2D(GLenum, GLint, GLint kept, GLsizei width, GLsizei height, GLint, GLenum, GLenum type,
                                  const void *pixels) {
    @autoreleasepool {
        Drawing &now = Drawing::now();
        Texture &texture = now.textures[now.bound[now.unit]];
        // One too large OpenGL doesn't make, and goes on. Metal ends the program.
        texture.pixels = nil;
        if (std::max(width, height) > LargestPicture)
            return;
        const MTLPixelFormat format = kept == GL_RGBA16F ? MTLPixelFormatRGBA16Float
                                      : kept == GL_R8    ? MTLPixelFormatR8Unorm
                                                         : MTLPixelFormatRGBA8Unorm;
        MTLTextureDescriptor *wanted = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                          width:NSUInteger(width)
                                                                                         height:NSUInteger(height)
                                                                                      mipmapped:NO];
        const bool drawnTo = kept != GL_R8;
        wanted.usage = drawnTo ? MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget : MTLTextureUsageShaderRead;
        wanted.storageMode = pixels ? MTLStorageModeShared : MTLStorageModePrivate;
        if (!drawnTo) // a picture drawn to can't have its channels moved about
            wanted.swizzle = texture.swizzle;
        texture.pixels = [now.shared->device newTextureWithDescriptor:wanted];
        if (!pixels)
            return;
        std::vector<qfloat16> halves;
        const int length = now.rowLength ? now.rowLength : width;
        int bytes = kept == GL_R8 ? 1 : 4;
        if (kept == GL_RGBA16F) {
            bytes = 8;
            if (type == GL_FLOAT) {
                halves.resize(size_t(length) * size_t(height) * 4);
                qFloatToFloat16(halves.data(), static_cast<const float *>(pixels), qsizetype(halves.size()));
                pixels = halves.data();
            }
        }
        [texture.pixels replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(width), NSUInteger(height))
                          mipmapLevel:0
                            withBytes:pixels
                          bytesPerRow:NSUInteger(length * bytes)];
    }
}

// ------------------------------------------------------------- framebuffers

void MetalFunctions::glGenFramebuffers(GLsizei count, GLuint *names) { make(Drawing::now().framebuffers, count, names); }
void MetalFunctions::glDeleteFramebuffers(GLsizei count, const GLuint *names) {
    drop(Drawing::now().framebuffers, count, names);
}

void MetalFunctions::glBindFramebuffer(GLenum target, GLuint name) {
    Drawing &now = Drawing::now();
    if (target != GL_READ_FRAMEBUFFER)
        now.drawTo = name;
    if (target != GL_DRAW_FRAMEBUFFER)
        now.readFrom = name;
    // Here, and not as a pass begins: by then its vertices are in this
    // frame's memory already.
    if (now.passes >= (qEnvironmentVariableIsSet("DIAG_PASSES") ? qEnvironmentVariableIntValue("DIAG_PASSES") : MostPasses))
        now.commit();
}

void MetalFunctions::glFramebufferTexture2D(GLenum, GLenum, GLenum, GLuint texture, GLint) {
    Drawing &now = Drawing::now();
    now.framebuffers[now.drawTo] = texture;
}

GLenum MetalFunctions::glCheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }

// The whole of one picture onto the whole of another, which is all the engine
// asks.
void MetalFunctions::glBlitFramebuffer(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum) {
    @autoreleasepool {
        Drawing &now = Drawing::now();
        id<MTLTexture> from = now.picture(now.readFrom), to = now.picture(now.drawTo);
        if (!from || !to)
            return;
        id<MTLRenderPipelineState> pipeline = now.shared->stretcher(to.pixelFormat);
        const float size[2] = {float(to.width), float(to.height)};
        now.begin(to, MTLLoadActionDontCare);
        [now.pass setRenderPipelineState:pipeline];
        [now.pass setViewport:MTLViewport{0, 0, size[0], size[1], 0, 1}];
        [now.pass setFragmentTexture:from atIndex:0];
        [now.pass setFragmentBytes:size length:sizeof(size) atIndex:0];
        [now.pass drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
}

void MetalFunctions::glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum, GLenum type, void *pixels) {
    @autoreleasepool {
        Drawing &now = Drawing::now();
        id<MTLTexture> from = now.picture(now.readFrom);
        if (!from)
            return;
        const bool wide = from.pixelFormat == MTLPixelFormatRGBA16Float;
        const NSUInteger row = (NSUInteger(width) * (wide ? 8 : 4) + 255) & ~NSUInteger(255);
        id<MTLBuffer> read = [now.shared->device newBufferWithLength:row * NSUInteger(height) options:MTLResourceStorageModeShared];
        now.end();
        id<MTLBlitCommandEncoder> copy = [now.open() blitCommandEncoder];
        [copy copyFromTexture:from
                         sourceSlice:0
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(NSUInteger(x), NSUInteger(y), 0)
                          sourceSize:MTLSizeMake(NSUInteger(width), NSUInteger(height), 1)
                            toBuffer:read
                   destinationOffset:0
              destinationBytesPerRow:row
            destinationBytesPerImage:row * NSUInteger(height)];
        [copy endEncoding];
        now.finish();
        const qsizetype each = qsizetype(width) * 4;
        for (NSUInteger line = 0; line < NSUInteger(height); ++line) {
            const char *in = static_cast<const char *>(read.contents) + line * row;
            if (type == GL_FLOAT && wide)
                qFloatFromFloat16(static_cast<float *>(pixels) + qsizetype(line) * each, reinterpret_cast<const qfloat16 *>(in), each);
            else if (type == GL_UNSIGNED_BYTE && !wide)
                std::memcpy(static_cast<char *>(pixels) + qsizetype(line) * each, in, size_t(each));
            else
                qFatal("Metal: a picture is read as what it is kept in");
        }
    }
}

// ----------------------------------------------------------------- vertices

void MetalFunctions::glGenBuffers(GLsizei count, GLuint *names) { make(Drawing::now().buffers, count, names); }
void MetalFunctions::glDeleteBuffers(GLsizei count, const GLuint *names) { drop(Drawing::now().buffers, count, names); }
void MetalFunctions::glBindBuffer(GLenum, GLuint name) { Drawing::now().buffer = name; }

// Good for this frame only: the engine writes its vertices anew before every
// draw.
void MetalFunctions::glBufferData(GLenum, GLsizeiptr bytes, const void *data, GLenum) {
    Drawing &now = Drawing::now();
    now.buffers[now.buffer] = now.put(data, size_t(bytes));
}

void MetalFunctions::glGenVertexArrays(GLsizei count, GLuint *names) { make(Drawing::now().vertexArrays, count, names); }
void MetalFunctions::glDeleteVertexArrays(GLsizei count, const GLuint *names) {
    drop(Drawing::now().vertexArrays, count, names);
}
void MetalFunctions::glBindVertexArray(GLuint name) { Drawing::now().vertexArray = name; }

void MetalFunctions::glEnableVertexAttribArray(GLuint index) {
    Drawing &now = Drawing::now();
    now.vertexArrays[now.vertexArray].attributes[index].on = true;
}

void MetalFunctions::glVertexAttribPointer(GLuint index, GLint size, GLenum, GLboolean, GLsizei stride, const void *offset) {
    Drawing &now = Drawing::now();
    VertexArray &array = now.vertexArrays[now.vertexArray];
    array.attributes[index].size = size;
    array.attributes[index].offset = reinterpret_cast<NSUInteger>(offset);
    array.stride = NSUInteger(stride);
    array.buffer = now.buffer;
}

// ------------------------------------------------------------------ drawing

void MetalFunctions::glEnable(GLenum what) {
    if (what == GL_BLEND)
        Drawing::now().blend.on = true;
}
void MetalFunctions::glDisable(GLenum what) {
    if (what == GL_BLEND) // the rest is never on
        Drawing::now().blend.on = false;
}
void MetalFunctions::glBlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    float *color = Drawing::now().blendColor;
    color[0] = r, color[1] = g, color[2] = b, color[3] = a;
}
void MetalFunctions::glBlendEquationSeparate(GLenum color, GLenum alpha) {
    Blend &blend = Drawing::now().blend;
    blend.color = color;
    blend.alpha = alpha;
}
void MetalFunctions::glBlendFuncSeparate(GLenum from, GLenum to, GLenum fromAlpha, GLenum toAlpha) {
    Blend &blend = Drawing::now().blend;
    blend.from = from;
    blend.to = to;
    blend.fromAlpha = fromAlpha;
    blend.toAlpha = toAlpha;
}

// Rows count from the bottom in OpenGL, and here too, as everything is drawn
// upside down (see shadertranslation.cpp).
void MetalFunctions::glViewport(GLint x, GLint y, GLsizei width, GLsizei height) {
    Drawing::now().viewport = MTLViewport{double(x), double(y), double(width), double(height), 0, 1};
}

void MetalFunctions::glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    float *color = Drawing::now().clearColor;
    color[0] = r, color[1] = g, color[2] = b, color[3] = a;
}
void MetalFunctions::glClear(GLbitfield) {
    Drawing &now = Drawing::now();
    if (id<MTLTexture> on = now.picture(now.drawTo))
        now.begin(on, MTLLoadActionClear);
}

void MetalFunctions::glDrawArrays(GLenum, GLint first, GLsizei count) { Drawing::now().draw(first, count); }

void MetalFunctions::glFlush() { Drawing::now().commit(); }
void MetalFunctions::glFinish() { Drawing::now().finish(); }

GLenum MetalFunctions::glGetError() {
    Flying &flying = *Drawing::now().shared->flying;
    std::lock_guard lock(flying.mutex);
    return std::exchange(flying.failed, false) ? GL_INVALID_OPERATION : GL_NO_ERROR;
}

const GLubyte *MetalFunctions::glGetString(GLenum what) {
    Drawing &now = Drawing::now();
    if (what == GL_VERSION)
        return reinterpret_cast<const GLubyte *>("Metal");
    now.renderer = now.shared->device.name.UTF8String;
    return reinterpret_cast<const GLubyte *>(now.renderer.constData());
}

void MetalFunctions::glGetIntegerv(GLenum what, GLint *value) {
    if (what == GL_FRAMEBUFFER_BINDING)
        *value = GLint(Drawing::now().drawTo);
    else if (what == GL_MAX_TEXTURE_SIZE)
        *value = LargestPicture;
}

// ----------------------------------------------------------------- contexts

static thread_local MetalContext *current = nullptr;

MetalContext::MetalContext() = default;

MetalContext::~MetalContext() {
    if (m_drawing)
        m_drawing->commit();
    if (current == this)
        current = nullptr;
}

MetalContext *MetalContext::currentContext() { return current; }

bool MetalContext::create() {
    @autoreleasepool {
        if (m_share && m_share->m_drawing) {
            m_drawing = std::make_unique<Drawing>();
            m_drawing->shared = m_share->m_drawing->shared;
            m_drawing->blank = m_share->m_drawing->blank;
            return true;
        }
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        id<MTLCommandQueue> queue = [device newCommandQueue];
        return create((__bridge void *)device, (__bridge void *)queue);
    }
}

bool MetalContext::create(void *device, void *queue) {
    if (!device || !queue)
        return false;
    m_drawing = std::make_unique<Drawing>();
    m_drawing->shared = std::make_shared<Shared>();
    m_drawing->shared->device = (__bridge id<MTLDevice>)device;
    m_drawing->shared->queue = (__bridge id<MTLCommandQueue>)queue;
    MTLTextureDescriptor *wanted = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                      width:1
                                                                                     height:1
                                                                                  mipmapped:NO];
    m_drawing->blank = [m_drawing->shared->device newTextureWithDescriptor:wanted];
    const unsigned char black[4] = {0, 0, 0, 255};
    [m_drawing->blank replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:black bytesPerRow:4];
    return true;
}

bool MetalContext::makeCurrent(const void *) {
    if (!m_drawing)
        return false;
    current = this;
    return true;
}

void MetalContext::doneCurrent() {
    if (current == this)
        current = nullptr;
}

void *MetalContext::texture(unsigned name) const {
    const auto found = m_drawing->textures.find(name);
    return found == m_drawing->textures.end() ? nullptr : (__bridge void *)found->second.pixels;
}

MetalContext::Work MetalContext::work() const {
    Work work = m_drawing->work;
    work.pipelines = m_drawing->shared->pipelines;
    std::lock_guard lock(m_drawing->shared->flying->mutex);
    work.cardMs = m_drawing->shared->flying->cardSeconds * 1000;
    return work;
}

// ----------------------------------------------------------- a framebuffer

MetalFramebuffer::MetalFramebuffer(const QSize &size, Attachment) : m_size(size) {
    using GL = MetalFunctions;
    int before = 0;
    GL::glGetIntegerv(GL_FRAMEBUFFER_BINDING, &before);
    GL::glGenTextures(1, &m_texture);
    GL::glBindTexture(GL_TEXTURE_2D, m_texture);
    GL::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.width(), size.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    GL::glBindTexture(GL_TEXTURE_2D, 0);
    GL::glGenFramebuffers(1, &m_framebuffer);
    GL::glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    GL::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texture, 0);
    GL::glBindFramebuffer(GL_FRAMEBUFFER, unsigned(before));
}

MetalFramebuffer::~MetalFramebuffer() {
    if (!current)
        return;
    MetalFunctions::glDeleteFramebuffers(1, &m_framebuffer);
    MetalFunctions::glDeleteTextures(1, &m_texture);
}

QImage MetalFramebuffer::toImage() const {
    using GL = MetalFunctions;
    int before = 0;
    GL::glGetIntegerv(GL_FRAMEBUFFER_BINDING, &before);
    GL::glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    QImage image(m_size, QImage::Format_RGBA8888_Premultiplied);
    GL::glReadPixels(0, 0, m_size.width(), m_size.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
    GL::glBindFramebuffer(GL_FRAMEBUFFER, unsigned(before));
    // OpenGL's first row is the lowest. The format is the one Qt's has.
    return image.flipped(Qt::Vertical).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}
