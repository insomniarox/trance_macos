#include "engine.h"

#include <QOpenGLContext>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr float Pi = 3.14159265358979f;
constexpr float Tau = 2 * Pi;

const char *const ScreenVertex = R"(
out vec2 v_uv;
void main() {
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  v_uv = p;
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char *const PrimVertex = R"(
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec2 a_edge;
layout(location = 3) in vec2 a_tex;
uniform float u_aspect;
out vec4 v_color;
out vec2 v_edge;
out vec2 v_tex;
void main() {
  v_color = a_color;
  v_edge = a_edge;
  v_tex = a_tex;
  gl_Position = vec4(a_position.x / u_aspect, a_position.y, 0.0, 1.0);
}
)";

// a_edge runs to 1 at the rim of whatever is being drawn (across a line, out
// from a dot's middle), which is all it takes to antialias every primitive:
// 1/fwidth is the distance to the rim in pixels, and lines and dots are drawn
// a pixel fat so the fade sits just outside their true edge.
const char *const PrimFragment = R"(
uniform sampler2D u_tex;
// What makes a layer lay down the same light a second at any frame rate:
// the share of what it covers, as a power, and how much of its light adds;
// and what the picture keeps of itself over a 60th of a second and over this
// frame. See Engine::drawLayerPass.
uniform float u_cover;
uniform float u_gain;
uniform vec2 u_keep;
// 1 for text, which brings its own transparency. The picture's alpha is
// how far a change of preset has come, not how solid it is.
uniform float u_texAlpha;
in vec4 v_color;
in vec2 v_edge;
in vec2 v_tex;
out vec4 o_color;
void main() {
  float e = length(v_edge);
  float w = max(fwidth(e), 1e-5);
  vec4 c = v_color;
  // Past 65504 a half float is infinite, and the screen pass's shoulder
  // turns that into NaN, drawn black: a formula's huge color stops short.
  c.rgb = min(c.rgb, vec3(1024.0));
  // Opacity is 0 to 1 on every card. Past 1 it used to brighten where the
  // picture is kept in half floats, and to take away what was under it
  // when covering, but not in 8 bits.
  c.a = clamp(c.a, 0.0, 1.0) * clamp((1.0 - e) / w - 0.5, 0.0, 1.0);
  if (v_tex.x > -1e5) { // see Engine::NoTexture
    vec4 t = texture(u_tex, v_tex);
    c.rgb *= t.rgb;
    c.a *= mix(1.0, t.a, u_texAlpha);
  }
  float light = c.a * u_gain;
  if (u_cover != 1.0) {
    float cover = 1.0 - pow(1.0 - c.a, u_cover);
    light = c.a * (1.0 - (1.0 - cover) * u_keep.y) / (1.0 - (1.0 - c.a) * u_keep.x);
    c.a = cover;
  }
  // Premultiplied, so the brighter-of-two blend, which takes no factors,
  // weighs the color by its alpha too.
  o_color = vec4(c.rgb * light, c.a);
}
)";

const char *const BrightFragment = R"(
uniform sampler2D u_tex;
uniform vec2 u_texel;
uniform int u_taps;
uniform float u_threshold;
uniform float u_gain;
in vec2 v_uv;
out vec4 o_color;
void main() {
  // u_taps by u_taps taps, 2 u_texel apart, around the middle.
  vec3 c = vec3(0.0);
  float middle = float(u_taps - 1);
  for (int j = 0; j < u_taps; ++j)
    for (int i = 0; i < u_taps; ++i)
      c += texture(u_tex, v_uv + u_texel * (2.0 * vec2(i, j) - middle)).rgb;
  c /= float(u_taps * u_taps);
  // With no threshold this is just the average, which is how bloom goes
  // down and back up its levels.
  float level = max(c.r, max(c.g, c.b));
  o_color = vec4((u_threshold > 0.0 ? c * max(level - u_threshold, 0.0) / max(level, 1e-4) : c) * u_gain, 1.0);
}
)";

void hsvToRgb(double h, double s, double v, float out[3]) {
    h = (h - std::floor(h)) * 6.0;
    s = std::min(1.0, std::max(0.0, s));
    const int sector = int(h) % 6;
    const double f = h - int(h), p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    const double rgb[6][3] = {{v, t, p}, {q, v, p}, {p, v, t}, {p, q, v}, {t, p, v}, {v, p, q}};
    for (int i = 0; i < 3; ++i)
        out[i] = float(rgb[sector][i]);
}

template <typename T> T clampTo(T value, T low, T high) { return std::min(std::max(value, low), high); }

// A count from a setting, held before it is made whole: a formula can give
// far more than an int holds, which made into one first comes out as
// anything at all (the fewest, on x86).
int countFrom(double value, int low, int high) { return int(clampTo(value, double(low), double(high))); }

// The four forms a wireframe's sheet can take.
enum Form { Sheet, Tube, Ring, Sphere };
int formOf(const QString &name) {
    static const QStringList names = {"sheet", "tube", "ring", "sphere"};
    return int(names.indexOf(name));
}

// What each column of a wireframe's sheet keeps from one row to the next:
// how far across it is, where it reads the spectrum, and the sine and cosine
// of its turn round a tube, ring or sphere.
struct Column {
    float s, t, fraction, sinTurn, cosTurn;
    int below;
    static Column at(int col, int across, int bins, bool folded) {
        Column c;
        c.s = float(col) / float(across - 1);
        c.t = folded ? 1 - std::abs(c.s * 2 - 1) : c.s;
        const float at = c.t * float(bins - 1);
        c.below = std::min(int(at), bins - 2);
        c.fraction = at - float(c.below);
        const float turn = (c.s * 2 - 1) * Pi;
        c.sinTurn = std::sin(turn);
        c.cosTurn = std::cos(turn);
        return c;
    }
};
struct FormSize {
    float width, depth, radius;
};

// Where a form puts the point in this column `age` of the way back in time,
// standing `h` high.
void place(int form, const Column &c, const FormSize &size, float age, float h, float out[3]) {
    switch (form) {
    case Tube:
        out[0] = (size.radius + h) * c.sinTurn;
        out[1] = (size.radius + h) * c.cosTurn;
        out[2] = (age * 2 - 1) * size.depth;
        break;
    case Ring: {
        // The newest sample is the hole in the middle; it spreads outward.
        const float reach = size.radius * (0.15f + 0.85f * age);
        out[0] = reach * c.sinTurn;
        out[1] = h;
        out[2] = reach * c.cosTurn;
        break;
    }
    case Sphere: {
        // Pole to pole, leaving a small cap open at each.
        const float down = Pi * (0.08f + 0.84f * age), ring = (size.radius + h) * std::sin(down);
        out[0] = ring * c.sinTurn;
        out[1] = (size.radius + h) * std::cos(down);
        out[2] = ring * c.cosTurn;
        break;
    }
    default:
        out[0] = (c.s * 2 - 1) * size.width;
        out[1] = h;
        out[2] = (age * 2 - 1) * size.depth;
    }
}

// Shrinks `count` source values to `out.size()` points, keeping peaks when
// several fall on one point.
void resample(const float *source, int count, std::vector<float> &out, bool keepPeaks) {
    const int n = int(out.size());
    for (int i = 0; i < n; ++i) {
        const double from = double(i) * count / n, to = double(i + 1) * count / n;
        const int first = int(from), last = std::max(first + 1, std::min(count, int(std::ceil(to))));
        float value = 0.f;
        if (keepPeaks) {
            for (int k = first; k < last; ++k)
                value = std::max(value, source[k]);
        } else {
            for (int k = first; k < last; ++k)
                value += source[k];
            value /= float(last - first);
        }
        out[i] = value;
    }
}

} // namespace

Engine::Engine() = default;

Engine::~Engine() {
    if (!m_initialized || !QOpenGLContext::currentContext())
        return;
    destroyScene(m_scene);
    destroyScene(m_old);
    destroyScene(m_retired);
    for (auto &visitor : m_visitors)
        destroyScene(visitor);
    for (GLuint program : {m_prim, m_bright})
        if (program)
            glDeleteProgram(program);
    for (Target *target : {&m_buffers[0], &m_buffers[1], &m_snapshot, &m_other, &m_soft[0], &m_soft[1]})
        releaseTarget(*target);
    for (Target &level : m_bloom)
        releaseTarget(level);
    m_wake.destroy();
    glDeleteVertexArrays(1, &m_emptyVao);
    glDeleteVertexArrays(1, &m_primVao);
    glDeleteBuffers(1, &m_vbo);
    if (m_textTexture)
        glDeleteTextures(1, &m_textTexture);
}

void Engine::setPreset(const CompiledPreset &preset, double blendSeconds) {
    m_pending = preset;
    m_pendingBlend = blendSeconds;
    m_hasPending = true;
}

void Engine::setTheme(const ThemeColors &theme) {
    m_theme = theme;
    for (Scene *scene : {m_scene.get(), m_old.get()})
        if (scene)
            scene->colorsDirty = true;
    for (auto &visitor : m_visitors)
        visitor->colorsDirty = true;
}

void Engine::setPaletteOverride(const QString &name) {
    if (name == m_paletteOverride)
        return;
    m_paletteOverride = name;
    for (Scene *scene : {m_scene.get(), m_old.get()})
        if (scene)
            scene->colorsDirty = true;
}

void Engine::setVisitors(const QList<CompiledPreset> &visitors, double rate) {
    m_visitorPool = visitors;
    m_visitorRate = rate;
}

void Engine::showText(const QImage &image) {
    // White letters on nothing, so only how much each pixel covers is kept:
    // the texture reads as white with that as its alpha (see drawText).
    m_textImage = image.isNull() ? QImage() : image.convertToFormat(QImage::Format_Alpha8);
    m_textPending = !m_textImage.isNull();
    if (image.isNull())
        m_textAge = 1e9f;
}

double Engine::variable(const QString &name) const { return m_scene ? m_scene->p.vars.get(name) : 0.0; }

QString Engine::changePattern() const {
    // transitionStyles() starts with "mixed", which picks one of the rest.
    const QStringList styles = presets::transitionStyles();
    return m_old ? styles.value(m_pattern + 1) : QString();
}

std::pair<int, int> Engine::pairedLayers() const {
    if (!m_old)
        return {0, 0};
    const std::vector<int> &partner = m_morph.partner;
    return {int(std::count_if(partner.begin(), partner.end(), [](int old) { return old >= 0; })), int(partner.size())};
}

QVariantMap Engine::liveSettings() const {
    if (!m_scene)
        return {};
    const CompiledPreset &p = m_scene->p;
    const std::vector<double> &values = p.vars.values;
    // In the editor's order. Frame code runs after the feedback settings'
    // formulas and before the post settings', so it can set the first and
    // not the second.
    QVariantList driven;
    const auto add = [&](const Block &block, const QString &section, const QString &prefix, bool frameSets = false) {
        for (const Field &field : presets::fields(section)) {
            const int slot = p.vars.find(prefix + QString::fromLatin1(field.key));
            if (slot < 0)
                continue;
            const auto program = block.numbers.constFind(field.key);
            const bool formula = program != block.numbers.constEnd() && !program->isConstant();
            if (formula || (frameSets && p.frame.assigns(slot)))
                driven << QVariantMap{{"name", prefix + QString::fromLatin1(field.key)}, {"value", values[size_t(slot)]}};
        }
    };
    add(p.feedback, "feedback", "", true);
    add(p.post, "post", "post.");
    add(p.background, "background", "bg.");
    QVariantList own;
    for (const int slot : p.frameVariables)
        own << QVariantMap{{"name", p.vars.name(slot)}, {"value", values[size_t(slot)]}};
    return {{"driven", driven}, {"pixelCode", !p.pixel.isEmpty()}, {"own", own},
            {"time", m_scene->time}, {"frame", m_scene->frames}};
}

QVariantMap Engine::passes() const {
    const bool soft = (m_scene && m_scene->p.readsLight) || (m_old && m_old->p.readsLight);
    return {{"ripples", m_wide && m_wake.live()}, {"softCopy", soft}, {"change", changing()},
            {"bloomLevels", BloomLevels - m_bloomTop}};
}

qint64 Engine::bufferBytes() const {
    const auto bytes = [](const Target &target, bool wide) {
        return target.fbo ? qint64(target.width) * target.height * (wide ? 8 : 4) : 0;
    };
    qint64 sum = bytes(m_snapshot, false) + bytes(m_other, m_wide) + m_wake.bytes();
    for (const Target &target : m_buffers)
        sum += bytes(target, m_wide);
    for (const Target &target : m_soft)
        sum += bytes(target, m_wide);
    for (const Target &target : m_bloom)
        sum += bytes(target, m_wide);
    return sum;
}

QStringList Engine::visitorNames() const {
    QStringList names;
    for (const auto &visitor : m_visitors)
        names << visitor->p.name;
    return names;
}

int Engine::particleCount() const {
    size_t count = 0;
    const auto add = [&count](const Scene *scene) {
        if (scene)
            for (const LayerState &layer : scene->layers)
                count += layer.particles.size();
    };
    add(m_scene.get());
    add(m_old.get());
    for (const auto &visitor : m_visitors)
        add(visitor.get());
    return int(count);
}

// --------------------------------------------------------------- GL plumbing

void Engine::initialize() {
    initializeOpenGLFunctions();
    QOpenGLContext *context = QOpenGLContext::currentContext();
    m_es = context->isOpenGLES();
    m_wide = !m_es || context->hasExtension("GL_EXT_color_buffer_half_float") ||
             context->hasExtension("GL_EXT_color_buffer_float");
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &m_maxTexture);

    QString error;
    m_prim = build(PrimVertex, PrimFragment, &error);
    m_primCover = glGetUniformLocation(m_prim, "u_cover");
    m_primGain = glGetUniformLocation(m_prim, "u_gain");
    m_primKeep = glGetUniformLocation(m_prim, "u_keep");
    m_primTexAlpha = glGetUniformLocation(m_prim, "u_texAlpha");
    m_bright = build(ScreenVertex, BrightFragment, &error);
    m_wake.create(this, {build(ScreenVertex, Wake::followShader(), &error),
                         build(ScreenVertex, Wake::stepShader(), &error)});
    if (!error.isEmpty())
        m_error = error;

    glGenVertexArrays(1, &m_emptyVao);
    glGenVertexArrays(1, &m_primVao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_primVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    const GLsizei stride = 10 * sizeof(float);
    const int sizes[4] = {2, 4, 2, 2};
    size_t offset = 0;
    for (int i = 0; i < 4; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(offset));
        offset += sizes[i] * sizeof(float);
    }
    glBindVertexArray(0);
    m_initialized = true;
}

QString Engine::screenVertexShader() { return QString::fromLatin1(ScreenVertex); }

GLuint Engine::build(const QString &vertex, const QString &fragment, QString *error) {
    return buildProgram(this, m_es, vertex, fragment, error);
}

unsigned Engine::buildProgram(QOpenGLExtraFunctions *gl, bool es, const QString &vertex, const QString &fragment,
                              QString *error) {
    const QByteArray header = es ? "#version 300 es\nprecision highp float;\nprecision highp sampler2D;\n"
                                   : "#version 330 core\n";
    auto compile = [&](GLenum type, const QString &source) -> GLuint {
        const GLuint shader = gl->glCreateShader(type);
        const QByteArray text = header + source.toUtf8();
        const char *data = text.constData();
        gl->glShaderSource(shader, 1, &data, nullptr);
        gl->glCompileShader(shader);
        GLint ok = 0;
        gl->glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048] = {};
            gl->glGetShaderInfoLog(shader, sizeof(log) - 1, nullptr, log);
            *error = QString::fromUtf8(log).trimmed();
            gl->glDeleteShader(shader);
            return 0;
        }
        return shader;
    };
    const GLuint vs = compile(GL_VERTEX_SHADER, vertex);
    const GLuint fs = vs ? compile(GL_FRAGMENT_SHADER, fragment) : 0;
    if (!vs || !fs) {
        if (vs)
            gl->glDeleteShader(vs);
        return 0;
    }
    const GLuint program = gl->glCreateProgram();
    gl->glAttachShader(program, vs);
    gl->glAttachShader(program, fs);
    gl->glLinkProgram(program);
    gl->glDeleteShader(vs);
    gl->glDeleteShader(fs);
    GLint ok = 0;
    gl->glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        gl->glGetProgramInfoLog(program, sizeof(log) - 1, nullptr, log);
        *error = QString::fromUtf8(log).trimmed();
        gl->glDeleteProgram(program);
        return 0;
    }
    return program;
}

void Engine::ensureTarget(Target &target, int width, int height, bool wide, GLenum filter) {
    if (target.fbo && target.width == width && target.height == height)
        return;
    releaseTarget(target);
    target.width = width;
    target.height = height;
    glGenTextures(1, &target.texture);
    glBindTexture(GL_TEXTURE_2D, target.texture);
    // Half-float keeps slow fades smooth; 8 bits bands and leaves stains.
    if (wide)
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &target.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.texture, 0);
    if (wide && glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        // The driver advertised float targets it can't render to.
        m_wide = false;
        releaseTarget(target);
        ensureTarget(target, width, height, false, filter);
        return;
    }
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
}

void Engine::releaseTarget(Target &target) {
    if (target.fbo)
        glDeleteFramebuffers(1, &target.fbo);
    if (target.texture)
        glDeleteTextures(1, &target.texture);
    target = Target();
}

// ------------------------------------------------------------------- scenes

// Everything one preset needs to run. A visitor is a scene too, but only
// its layers are drawn, so it gets no shaders and no palette of its own.
std::unique_ptr<Engine::Scene> Engine::makeScene(const CompiledPreset &preset, bool shaders, QString *error,
                                                 GLuint warp, GLuint composite) {
    auto scene = std::make_unique<Scene>();
    scene->p = preset;
    if (shaders) {
        scene->warp = warp ? warp : build(ScreenVertex, scene->p.warpShader, error);
        scene->composite = composite ? composite
                                     : scene->warp ? build(ScreenVertex, scene->p.compositeShader, error) : 0;
        if (!scene->warp || !scene->composite) {
            destroyScene(scene);
            return nullptr;
        }
        glGenTextures(1, &scene->paletteTexture);
        glBindTexture(GL_TEXTURE_2D, scene->paletteTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        // The palette is a loop, so reading past its end comes round again.
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    scene->layers.assign(size_t(scene->p.layers.size()), LayerState());

    expr::Vars &vars = scene->p.vars;
    // Every name the engine writes or reads by slot. Each is declared by
    // compile(); one missing would be a write outside the table, so it stops
    // here, on the first preset drawn, rather than corrupting memory.
    const auto slot = [&vars](const QString &name) {
        const int found = vars.find(name);
        if (found < 0)
            qFatal("Engine: no variable '%s' in the table", qPrintable(name));
        return found;
    };
    scene->s = Slots{.time = slot("time"), .dt = slot("dt"), .frame = slot("frame"), .fps = slot("fps"),
                     .bass = slot("bass"), .mid = slot("mid"), .treb = slot("treb"), .vol = slot("vol"),
                     .bassAtt = slot("bass_att"), .midAtt = slot("mid_att"), .trebAtt = slot("treb_att"),
                     .volAtt = slot("vol_att"), .beat = slot("beat"), .beats = slot("beats"),
                     .aspect = slot("aspect"), .progress = slot("progress"), .t = slot("t"), .i = slot("i"),
                     .v = slot("v"), .v2 = slot("v2"), .n = slot("n"), .count = slot("count"), .x = slot("x"),
                     .y = slot("y"), .r = slot("r"), .g = slot("g"), .b = slot("b"), .a = slot("a"),
                     .radius = slot("radius"), .angle = slot("angle"), .size = slot("size"), .r2 = slot("r2"),
                     .g2 = slot("g2"), .b2 = slot("b2"), .a2 = slot("a2"), .warpSpeed = slot("warpSpeed"),
                     .rad = slot("rad"), .ang = slot("ang"), .zoom = slot("zoom"), .zoomexp = slot("zoomexp"),
                     .rot = slot("rot"), .warp = slot("warp"), .warpScale = slot("warpScale"), .cx = slot("cx"),
                     .cy = slot("cy"), .dx = slot("dx"), .dy = slot("dy"), .sx = slot("sx"), .sy = slot("sy"),
                     .darkenCenter = slot("darkenCenter"), .bgSpeed = slot("bg.speed"), .band = {}, .bandAtt = {},
                     .z = slot("z"), .travel = slot("travel")};
    for (int band = 0; band < AudioFrame::Bands; ++band) {
        scene->s.band[band] = slot(bandInfo(band).name);
        scene->s.bandAtt[band] = slot(QString(bandInfo(band).name) + "_att");
    }
    scene->flowNames = {scene->s.x, scene->s.y, scene->s.rad, scene->s.ang};
    for (int name = 0; name < vars.size(); ++name)
        if (scene->p.pixel.assigns(name) && !std::count(scene->flowNames.begin(), scene->flowNames.end(), name))
            scene->flowNames.push_back(name);
    // The lists below point into these tables, which this scene now owns
    // alone and never changes again.
    scene->p.feedback.numbers.detach();
    scene->p.post.numbers.detach();
    scene->p.background.numbers.detach();
    // The layers' too: a program keeps how its points are worked out
    // together, and another window drawing this preset on a thread of its own
    // was handed the same ones.
    for (Block &layer : scene->p.layers) {
        layer.colors.detach();
        layer.code.detach();
    }
    const auto collect = [&](const Block &block, const QString &prefix,
                             std::vector<std::pair<int, const expr::Program *>> &into) {
        for (auto it = block.numbers.constBegin(); it != block.numbers.constEnd(); ++it) {
            const int slot = vars.find(prefix + QString::fromLatin1(it.key()));
            if (slot >= 0)
                into.emplace_back(slot, &it.value());
        }
    };
    collect(scene->p.feedback, "", scene->feedbackPrograms);
    collect(scene->p.post, "post.", scene->postPrograms);
    collect(scene->p.background, "bg.", scene->backgroundPrograms);
    scene->motion.resize(scene->feedbackPrograms.size());
    return scene;
}

void Engine::destroyScene(std::unique_ptr<Scene> &scene) {
    if (!scene)
        return;
    if (scene->warp)
        glDeleteProgram(scene->warp);
    if (scene->composite)
        glDeleteProgram(scene->composite);
    if (scene->paletteTexture)
        glDeleteTextures(1, &scene->paletteTexture);
    if (m_on.scene == scene.get())
        m_on.scene = nullptr;
    if (m_on.colors == scene.get())
        m_on.colors = nullptr;
    scene.reset();
}

void Engine::retireScene(std::unique_ptr<Scene> &scene) {
    if (!scene)
        return;
    destroyScene(m_retired);
    if (m_on.scene == scene.get())
        m_on.scene = nullptr;
    if (m_on.colors == scene.get())
        m_on.colors = nullptr;
    m_retired = std::move(scene);
    // Drivers keep two or three frames in flight.
    m_retiredFrames = 4;
}

// Takes up the preset given to setPreset(). Its shaders are built here and
// now, or handed to the builder, in which case the preset comes on when
// collectBuilt() finds them ready.
void Engine::startPending() {
    m_hasPending = false;
    // The same preset with a number changed, as a slider sends many times a
    // second. Numbers live in the variable table, not in the shaders, so
    // those come out word for word the same and the ones already running
    // are handed on: nothing is built and the change shows this frame.
    if (m_scene && m_pendingBlend <= 0 && m_awaitedId == 0 && m_scene->p.sameDocument(m_pending) &&
        m_scene->p.warpShader == m_pending.warpShader && m_scene->p.compositeShader == m_pending.compositeShader) {
        QString error;
        std::unique_ptr<Scene> scene = makeScene(m_pending, true, &error, m_scene->warp, m_scene->composite);
        m_scene->warp = m_scene->composite = 0;
        adopt(std::move(scene), 0, error);
        m_pending = CompiledPreset();
        return;
    }
    if (m_builder) {
        // An edit to the preset still being built keeps the change it came
        // with: a fade asked for does not become a cut.
        const bool waiting = m_awaitedId != 0;
        const double blend = waiting && m_pending.sameDocument(m_awaited) ? std::max(m_pendingBlend, m_awaitedBlend)
                                                                          : m_pendingBlend;
        // With the same shaders, what is being built serves this one too. A
        // fresh request each slider tick would overtake every build before
        // it landed, and nothing would show until the dragging stopped.
        const bool sameShaders = waiting && m_awaited.warpShader == m_pending.warpShader &&
                                 m_awaited.compositeShader == m_pending.compositeShader;
        m_awaited = std::move(m_pending);
        m_awaitedBlend = blend;
        if (!sameShaders) {
            m_awaitedId = ++m_lastRequest;
            m_builder->request(m_awaitedId, m_awaited.warpShader, m_awaited.compositeShader);
        }
    } else {
        QString error;
        std::unique_ptr<Scene> scene = makeScene(m_pending, true, &error);
        adopt(std::move(scene), m_pendingBlend, error);
    }
    m_pending = CompiledPreset();
}

void Engine::collectBuilt() {
    ProgramBuilder::Result built;
    while (m_builder && m_builder->take(&built)) {
        if (built.id != m_awaitedId) {
            // Overtaken by a later preset before it was ready.
            if (built.warp)
                glDeleteProgram(built.warp);
            if (built.composite)
                glDeleteProgram(built.composite);
            continue;
        }
        m_awaitedId = 0;
        QString error = built.error;
        std::unique_ptr<Scene> scene =
            built.warp ? makeScene(m_awaited, true, &error, built.warp, built.composite) : nullptr;
        adopt(std::move(scene), m_awaitedBlend, error);
        m_awaited = CompiledPreset();
    }
}

// Brings a preset in: as the start of a change from the one showing, or,
// with no blend time, in its place.
void Engine::adopt(std::unique_ptr<Scene> scene, double blendSeconds, const QString &error) {
    if (!scene) {
        m_error = error;
        return;
    }
    m_error.clear();

    if (m_scene && blendSeconds > 0) {
        // A change that is cut short loses its older half: the preset that
        // was arriving becomes the one that is leaving. It has all the sparks
        // by then, or those yet to go over would be lost.
        if (m_old)
            handOverSparks(1);
        retireScene(m_old);
        m_old = std::move(m_scene);
        m_blend = 0;
        m_blendRate = float(1.0 / blendSeconds);
        const int patterns = int(presets::transitionStyles().size()) - 1;
        if (m_transitionStyle >= 1 && m_transitionStyle <= patterns) {
            m_pattern = m_transitionStyle - 1;
        } else {
            m_pattern = int(m_dice.roll() * float(patterns)) % patterns;
            if (m_pattern == m_lastPattern)
                m_pattern = (m_pattern + 1) % patterns;
        }
        m_lastPattern = m_pattern;
        m_rippling = changePattern() == "ripples";
        m_patternSeed = m_dice.roll();
        m_freshChange = true;
        m_mix = 0;
    } else if (m_scene && m_scene->p.sameDocument(scene->p)) {
        // The same preset with a setting changed, as the editor sends on
        // every keystroke. It carries on: its particles, its terrain, the
        // values its own code has built up, and its colors (so a new
        // palette fades in).
        Scene &was = *m_scene;
        for (size_t i = 0; i < scene->layers.size() && i < was.layers.size(); ++i)
            if (scene->p.layers.at(qsizetype(i)).type == was.p.layers.at(qsizetype(i)).type)
                scene->layers[i] = std::move(was.layers[i]);
        for (int slot = 0; slot < scene->p.vars.size(); ++slot) {
            const int before = was.p.vars.find(scene->p.vars.name(slot));
            if (before >= 0)
                scene->p.vars.values[size_t(slot)] = was.p.vars.values[size_t(before)];
        }
        scene->ranInit = was.ranInit && scene->p.initText == was.p.initText;
        scene->time = was.time;
        scene->frames = was.frames;
        scene->warpTime = was.warpTime;
        scene->backgroundTime = was.backgroundTime;
        if (was.hasColors) {
            std::copy(&was.lut[0][0], &was.lut[0][0] + 256 * 3, &scene->lut[0][0]);
            std::copy(&was.lutFrom[0][0], &was.lutFrom[0][0] + 256 * 3, &scene->lutFrom[0][0]);
            std::copy(&was.lutTo[0][0], &was.lutTo[0][0] + 256 * 3, &scene->lutTo[0][0]);
            scene->lutFade = was.lutFade;
            scene->hasColors = true;
        }
        destroyScene(m_scene);
    } else {
        destroyScene(m_scene);
    }
    if (!m_scene)
        m_scene = std::move(scene);
    if (m_old && m_freshChange)
        beginMorph();
}

// Resolves everything that depends on the desktop theme: the palette lookup
// table and every color written as a theme name. A palette that replaces
// one already showing fades in rather than snapping, and one that is what
// the fade under way is heading for lets it go on: a slider dragged in the
// editor sends an edit every frame, and each would start the fade again.
void Engine::rebuildColors(Scene &scene) {
    scene.colorsDirty = false;
    if (scene.paletteTexture) {
        float to[256][3];
        QStringList stops = m_paletteOverride.isEmpty() ? scene.p.palette : presets::paletteStops(m_paletteOverride);
        if (stops.isEmpty())
            stops = presets::paletteStops("theme");
        const int count = int(stops.size());
        std::vector<QColor> colors;
        for (const auto &stop : stops)
            colors.push_back(presets::resolveColor(stop, m_theme));
        // The table is a loop (the last stop blends back into the first), so
        // palette(t) can spin forever without a seam. Mapping brightness to
        // color uses all but that closing stretch.
        for (int i = 0; i < 256; ++i) {
            const double position = double(i) / 256 * count;
            const int index = int(position) % count;
            const double t = position - int(position);
            const QColor &a = colors[size_t(index)], &b = colors[size_t((index + 1) % count)];
            to[i][0] = float(a.redF() + (b.redF() - a.redF()) * t);
            to[i][1] = float(a.greenF() + (b.greenF() - a.greenF()) * t);
            to[i][2] = float(a.blueF() + (b.blueF() - a.blueF()) * t);
        }
        scene.paletteSpan = float(count - 1) / float(count);
        const bool same = std::equal(&to[0][0], &to[0][0] + 256 * 3, &scene.lutTo[0][0]);
        std::copy(&to[0][0], &to[0][0] + 256 * 3, &scene.lutTo[0][0]);
        if (!scene.hasColors) {
            std::copy(&scene.lutTo[0][0], &scene.lutTo[0][0] + 256 * 3, &scene.lut[0][0]);
            scene.lutFade = 1;
            scene.hasColors = true;
        } else if (!same) {
            std::copy(&scene.lut[0][0], &scene.lut[0][0] + 256 * 3, &scene.lutFrom[0][0]);
            scene.lutFade = 0;
        }
        // An edit's scene has a texture of its own, which needs the colors
        // even when the fade is over.
        uploadPalette(scene);
    }

    for (auto &layer : scene.p.layers) {
        for (auto it = layer.colors.begin(); it != layer.colors.end(); ++it) {
            if (it->kind != ColorSpec::Theme)
                continue;
            const QColor color = presets::resolveColor(it->theme, m_theme);
            it->rgb[0] = color.redF();
            it->rgb[1] = color.greenF();
            it->rgb[2] = color.blueF();
        }
    }
}

void Engine::uploadPalette(Scene &scene) {
    unsigned char pixels[256 * 4];
    for (int i = 0; i < 256; ++i) {
        for (int c = 0; c < 3; ++c)
            pixels[i * 4 + c] = static_cast<unsigned char>(clampTo(scene.lut[i][c], 0.f, 1.f) * 255.f + 0.5f);
        pixels[i * 4 + 3] = 255;
    }
    glBindTexture(GL_TEXTURE_2D, scene.paletteTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
}

const Engine::Scene *Engine::colorsOf(const Scene *scene) const {
    return scene && (scene->paletteTexture || !m_scene) ? scene : m_scene.get();
}

void Engine::drawFor(Scene *scene, float alpha) {
    m_on.scene = scene;
    m_on.colors = colorsOf(scene);
    expr::usePalette(m_on.colors ? m_on.colors->lut : nullptr);
    m_brush.alpha = alpha;
}

Engine::Scene &Engine::flowing() { return m_on.scene->warp || !m_scene ? *m_on.scene : *m_scene; }

void Engine::sampleAt(double t, float out[3]) const {
    expr::colorAt(m_on.colors ? m_on.colors->lut : nullptr, t, out);
}

// How many numbers a color is worked out from.
static int partsOf(const ColorSpec &spec) {
    return spec.kind == ColorSpec::Palette ? 1 : spec.kind == ColorSpec::Hsv || spec.kind == ColorSpec::Rgb ? 3 : 0;
}

void Engine::toColor(const ColorSpec &spec, const double part[3], float out[3]) const {
    if (spec.kind == ColorSpec::Palette)
        sampleAt(part[0], out);
    else if (spec.kind == ColorSpec::Hsv)
        hsvToRgb(part[0], part[1], part[2], out);
    else
        for (int c = 0; c < 3; ++c)
            out[c] = spec.kind == ColorSpec::Rgb ? float(part[c]) : spec.rgb[c];
}

void Engine::evalColor(const ColorSpec *spec, float out[3]) {
    auto &values = m_on.scene->p.vars.values;
    const expr::Program *const programs[3] = {&spec->a, &spec->b, &spec->c};
    double part[3] = {0, 0, 0};
    for (int k = 0; k < partsOf(*spec); ++k)
        part[k] = programs[k]->run(values);
    toColor(*spec, part, out);
}

// Gets a layer's points ready to be worked out: which lanes it fills before
// the color is asked for, and which others its code can change.
void Engine::beginPoints(PointRun &run, const std::vector<PointRun::Lane> &given,
                         const std::vector<PointRun::Lane> &changed, const ColorSpec *color,
                         const expr::Program *code) const {
    const Slots &m_s = m_on.scene->s;
    const int slotOf[PointRun::Lanes] = {m_s.t, m_s.i, m_s.v, m_s.v2, m_s.x, m_s.y, m_s.z, m_s.r, m_s.g, m_s.b, m_s.a, m_s.size};
    run.color = color;
    run.code = code;
    run.names.clear();
    run.at.clear();
    const auto add = [&](PointRun::Lane lane) {
        run.names.push_back(slotOf[lane]);
        run.at.push_back(run.lanes[lane]);
    };
    for (const auto lane : given)
        add(lane);
    run.given = run.names;
    for (const auto lane : changed)
        add(lane);

    run.codePlan = code ? code->together(run.names) : nullptr;
    run.together = !code || run.codePlan;
    const expr::Program *const programs[3] = {&color->a, &color->b, &color->c};
    for (int k = 0; k < partsOf(*color) && run.together; ++k) {
        // A color that sets a name, or reads what the code left at the point
        // before, has to come between one point's code and the next's. What
        // is given to each point afresh is not left by the one before.
        bool late = programs[k]->firstAssigned() >= 0 || (code && code->feeds(*programs[k], run.given));
        for (size_t n = run.given.size(); n < run.names.size(); ++n)
            late = late || programs[k]->reads(run.names[n]);
        run.colorPlans[k] = late ? nullptr : programs[k]->together(run.given);
        run.together = run.colorPlans[k];
    }
}

// The color, then the code, of the first `count` points in the lanes.
void Engine::workOut(PointRun &run, int count) {
    auto &V = m_on.scene->p.vars.values;
    const auto paint = [&](int k, const float rgb[3]) {
        for (int c = 0; c < 3; ++c)
            run.lanes[PointRun::R + c][k] = double(rgb[c]);
    };
    if (run.together) {
        // Before the color is written: it may be read from r, g and b.
        for (size_t n = 0; n < run.given.size(); ++n)
            V[size_t(run.given[n])] = run.at[n][count - 1];
        double parts[3][PointRun::Most];
        for (int k = 0; k < partsOf(*run.color); ++k)
            run.colorPlans[k]->run(V, run.at.data(), count, parts[k]);
        for (int k = 0; k < count; ++k) {
            const double part[3] = {parts[0][k], parts[1][k], parts[2][k]};
            float rgb[3];
            toColor(*run.color, part, rgb);
            paint(k, rgb);
        }
        if (run.codePlan)
            run.codePlan->run(V, run.at.data(), count, nullptr);
        return;
    }
    // One after the other: a point needs what the one before it left.
    for (int k = 0; k < count; ++k) {
        for (size_t n = 0; n < run.given.size(); ++n)
            V[size_t(run.names[n])] = run.at[n][k];
        float rgb[3];
        evalColor(run.color, rgb);
        paint(k, rgb);
        if (!run.code)
            continue;
        for (size_t n = run.given.size(); n < run.names.size(); ++n)
            V[size_t(run.names[n])] = run.at[n][k];
        run.code->run(V);
        for (size_t n = 0; n < run.names.size(); ++n)
            run.at[n][k] = V[size_t(run.names[n])];
    }
}

void Engine::uploadVariables(GLuint program, const Scene &scene) {
    const auto &values = scene.p.vars.values;
    m_uniforms.resize(values.size());
    // Every value is finite, but one past the largest float would reach the
    // card as infinity. 1e30 leaves room to multiply: the largest float
    // doubled is infinity again.
    for (size_t i = 0; i < values.size(); ++i)
        m_uniforms[i] = float(clampTo(values[i], -1e30, 1e30));
    glUniform1fv(glGetUniformLocation(program, "V"), GLsizei(m_uniforms.size()), m_uniforms.data());
}

// The frame's variables for one scene: music first, then its own formulas.
void Engine::updateScene(Scene &scene, double progress) {
    if (scene.colorsDirty)
        rebuildColors(scene);
    if (scene.lutFade < 1 && scene.paletteTexture) {
        scene.lutFade = std::min(1.f, scene.lutFade + float(m_dt) / 2.5f);
        const float f = scene.lutFade * scene.lutFade * (3 - 2 * scene.lutFade);
        for (int i = 0; i < 256; ++i)
            for (int c = 0; c < 3; ++c)
                scene.lut[i][c] = scene.lutFrom[i][c] + (scene.lutTo[i][c] - scene.lutFrom[i][c]) * f;
        uploadPalette(scene);
    }
    expr::usePalette(colorsOf(&scene)->lut);

    // Shaders get the clocks in single precision, whose steps grow with the
    // value: 3.9 ms below 2^16 seconds, 7.8 ms above, where motion driven by
    // them starts to stutter at 60 frames a second. A preset left running
    // that long, as a locked one can be, starts them again (about once in
    // 18 hours), which shows as one jump. The warp and background clocks
    // run at their speed, which a formula may hold at 3 or more, so any of
    // the three reaching the limit starts all of them.
    if (scene.time >= ClockLimit || std::abs(scene.warpTime) >= ClockLimit ||
        std::abs(scene.backgroundTime) >= ClockLimit) {
        scene.time = scene.warpTime = scene.backgroundTime = 0;
        scene.frames = 0;
    }
    scene.time += m_dt;
    ++scene.frames;
    auto &V = scene.p.vars.values;
    const Slots &s = scene.s;
    V[s.time] = scene.time;
    V[s.dt] = m_dt;
    V[s.frame] = double(scene.frames);
    V[s.fps] = m_fps;
    V[s.bass] = m_audio.bass;
    V[s.mid] = m_audio.mid;
    V[s.treb] = m_audio.treb;
    V[s.vol] = m_audio.vol;
    V[s.bassAtt] = m_audio.bassAtt;
    V[s.midAtt] = m_audio.midAtt;
    V[s.trebAtt] = m_audio.trebAtt;
    V[s.volAtt] = m_audio.volAtt;
    for (int band = 0; band < AudioFrame::Bands; ++band) {
        V[s.band[band]] = m_audio.band[band];
        V[s.bandAtt[band]] = m_audio.bandAtt[band];
    }
    V[s.beat] = m_audio.beat;
    V[s.beats] = m_audio.beats;
    V[s.aspect] = m_aspect;
    V[s.progress] = progress;
    if (!scene.ranInit) {
        scene.p.init.run(V);
        scene.ranInit = true;
    }
    // Every motion box reads the table as the last frame left it, so a box
    // that reads another's setting gets the same value whatever order they
    // run in, and the editor may order its rows by use (ADR 18, ADR 20).
    // frame runs after them and may start from their values.
    for (size_t i = 0; i < scene.feedbackPrograms.size(); ++i)
        scene.motion[i] = scene.feedbackPrograms[i].second->run(V);
    for (size_t i = 0; i < scene.feedbackPrograms.size(); ++i)
        V[size_t(scene.feedbackPrograms[i].first)] = scene.motion[i];
    scene.p.frame.run(V);
    for (const auto &[slot, program] : scene.postPrograms)
        V[slot] = program->run(V);
    for (const auto &[slot, program] : scene.backgroundPrograms)
        V[slot] = program->run(V);
    scene.warpTime += m_dt * V[s.warpSpeed];
    scene.backgroundTime += m_dt * V[s.bgSpeed];
    scene.warpValues = V;
    scene.waveSpots.clear();
    scene.barSpots.clear();
    scene.shapeSpots.clear();
    scene.cover.clear();
    scene.covers = std::any_of(scene.p.layers.begin(), scene.p.layers.end(), [&V](const Block &layer) {
        return layer.type == "particles" && layer.num("depth", V) > 0;
    });
}

// Visitors come and go by chance: once a second the dice are rolled, with
// worse odds the more of them are already here, and whoever turns up stays
// for a while and fades out again.
void Engine::manageVisitors() {
    for (size_t i = 0; i < m_visitors.size();) {
        m_visitors[i]->age += m_dt;
        if (m_visitors[i]->age >= m_visitors[i]->life || m_visitorRate <= 0) {
            destroyScene(m_visitors[i]);
            m_visitors.erase(m_visitors.begin() + long(i));
        } else {
            ++i;
        }
    }
    m_visitorCheck += m_dt;
    if (m_visitorCheck >= 1) {
        m_visitorCheck = std::fmod(m_visitorCheck, 1.0);
        const double here = double(m_visitors.size());
        const double chance = 0.07 * m_visitorRate / std::pow(here + 1, 1.66);
        if (!m_visitorPool.isEmpty() && m_visitors.size() < 3 && double(m_dice.roll()) < chance) {
            int index = int(m_dice.roll() * float(m_visitorPool.size())) % int(m_visitorPool.size());
            if (index == m_lastVisitor && m_visitorPool.size() > 1)
                index = (index + 1) % int(m_visitorPool.size());
            m_lastVisitor = index;
            if (auto visitor = makeScene(m_visitorPool.at(index), false, nullptr)) {
                visitor->life = 9 + 14 * double(m_dice.roll());
                m_visitors.push_back(std::move(visitor));
            }
        }
    }
    for (auto &visitor : m_visitors)
        updateScene(*visitor, visitor->age / visitor->life);
}

// ------------------------------------------------------------------ a frame

void Engine::render(const AudioFrame &audio, double dt, unsigned targetFbo, int width, int height) {
    if (!m_initialized)
        initialize();
    if (width < 1 || height < 1)
        return;
    dt = clampTo(dt, 1e-4, 0.1);
    m_lastVertices = m_frameVertices;
    m_frameVertices = 0;
    m_audio = audio;
    // A late frame is not a slower screen. Taken at its length the trails fade
    // in one go and what is drawn is laid down as heavily to make up for it, a
    // flash. So what they go by follows the frames' length a quarter at a time.
    m_pace = clampTo(dt, m_pace * 0.8, m_pace * 1.25);
    m_trailDt = std::min(dt, m_pace);
    m_dt = dt;
    m_time += dt;
    m_fps += (1.0 / dt - m_fps) * 0.05;

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    prepareTargets(width, height);

    if (m_hasPending)
        startPending();
    collectBuilt();
    if (!m_scene) {
        glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
        glViewport(0, 0, width, height);
        glClearColor(0, 0, 0, m_glass ? 0 : 1);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }

    const float mix = advanceChange(dt);

    if (m_old)
        updateScene(*m_old, m_progress);
    updateScene(*m_scene, m_progress);
    manageVisitors();

    const Target &previous = m_buffers[m_current];
    const Target &current = m_buffers[1 - m_current];

    // 1. Warp last frame into this one.
    warpPicture(previous, current, mix);

    // 2. Draw the layers onto it.
    drawLayerPass(previous, current, mix);

    // 3. Bloom.
    drawBloom(current, mix);

    // 4. To the screen.
    present(targetFbo, width, height, mix);

    expr::usePalette(nullptr); // the scene it belongs to may go before the next frame
    glBindVertexArray(0);
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE0);
}

// The targets the picture is worked out in, at the size it is worked out
// at, which follows the window's.
void Engine::prepareTargets(int width, int height) {
    // The picture is computed at the window's size, but never taller than
    // the line limit, 1440 unless a 4K screen asks for 2160: past 1440 the
    // cost climbs much faster than anything the eye can see in a feedback
    // image. The quality setting scales what is left, so that it lightens
    // the load on a large screen too. A window wider than the card's largest
    // texture, as one stretched over several screens can be, is worked out
    // smaller, since a buffer that size could not be made and would be black.
    const double scale = std::min({1.0, double(m_maxLines) / height, double(m_maxTexture) / width,
                                   double(m_maxTexture) / height}) *
                         clampTo(m_quality, 0.25, 1.0);
    const int innerWidth = std::max(16, int(std::lround(width * scale)));
    const int innerHeight = std::max(16, int(std::lround(height * scale)));
    const bool resized = innerWidth != m_width || innerHeight != m_height;
    m_width = innerWidth;
    m_height = m_brush.height = innerHeight;
    m_aspect = float(innerWidth) / float(innerHeight);
    for (Target &buffer : m_buffers) {
        if (!buffer.fbo || !resized) {
            ensureTarget(buffer, m_width, m_height, m_wide, GL_LINEAR);
            continue;
        }
        // Resizing the window (or opening a panel beside the picture)
        // stretches what was there instead of starting over from black.
        Target old = buffer;
        buffer = Target();
        ensureTarget(buffer, m_width, m_height, m_wide, GL_LINEAR);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, old.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, buffer.fbo);
        glBlitFramebuffer(0, 0, old.width, old.height, 0, 0, m_width, m_height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        releaseTarget(old);
    }
    // Bloom's levels are a 720-line picture's, halving from 360 lines, at
    // any size, so the glow reaches the same share of the screen. Those
    // finer than half the picture's height are left out.
    m_bloomTop = 0;
    for (int level = 0; level < BloomLevels; ++level) {
        const int lines = std::max(2, int(std::lround(360.0 / (1 << level))));
        if (lines * 2 > m_height && level < BloomLevels - 1) {
            m_bloomTop = level + 1;
            releaseTarget(m_bloom[level]);
            continue;
        }
        ensureTarget(m_bloom[level], std::max(2, int(std::lround(lines * double(m_width) / m_height))), lines, m_wide,
                     GL_LINEAR);
    }
    // The two buffers a change of preset needs are kept ready all along,
    // about 44 MB of graphics memory at 1440 lines (63 MB on a 4K screen).
    // Making them when a change begins is a pause exactly there. The old
    // preset's screen pass is drawn at the window's size, as the new one's
    // is: smaller, its scanlines and grain would coarsen for the change.
    ensureTarget(m_other, m_width, m_height, m_wide, GL_LINEAR);
    ensureTarget(m_snapshot, width, height, false, GL_LINEAR);
    const int softLines = std::min(SoftLines, std::max(2, m_height / 2));
    for (Target &soft : m_soft)
        ensureTarget(soft, std::max(2, int(std::lround(softLines * double(m_width) / m_height))), softLines, m_wide,
                     GL_LINEAR);
    // No wider than the card can hold, however flat the window.
    if (m_wide)
        m_wake.fit(std::min(double(m_aspect), double(m_maxTexture) / Wake::Lines));
}

// The soft copy of last frame that sharpen and light flow read, made with
// bloom's averaging pass and no threshold: down to its size with enough taps
// to take in every pixel, then twice softened by taps a texel out.
void Engine::makeSoft(const Target &from) {
    glDisable(GL_BLEND);
    glUseProgram(m_bright);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(glGetUniformLocation(m_bright, "u_tex"), 0);
    const GLint texel = glGetUniformLocation(m_bright, "u_texel"), taps = glGetUniformLocation(m_bright, "u_taps");
    glUniform1f(glGetUniformLocation(m_bright, "u_threshold"), 0.f);
    glUniform1f(glGetUniformLocation(m_bright, "u_gain"), 1.f);
    glBindVertexArray(m_emptyVao);
    const int width = m_soft[0].width, height = m_soft[0].height;
    const int grid = std::max(2, int(std::ceil(std::max(double(from.width) / width, double(from.height) / height) / 2 -
                                               0.05)));
    glViewport(0, 0, width, height);
    const Target *source = &from;
    for (int pass = 0; pass < 3; ++pass) {
        const Target &to = m_soft[pass % 2 == 0 ? 0 : 1];
        glBindFramebuffer(GL_FRAMEBUFFER, to.fbo);
        glBindTexture(GL_TEXTURE_2D, source->texture);
        if (pass == 0)
            glUniform2f(texel, 0.5f / grid / width, 0.5f / grid / height);
        else
            glUniform2f(texel, 1.f / width, 1.f / height);
        glUniform1i(taps, pass == 0 ? grid : 2);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        source = &to;
    }
}

// Retires what a change of preset has finished with, and says how far the
// change has come: 1 when none is under way.
float Engine::advanceChange(double dt) {
    if (m_retired && --m_retiredFrames <= 0)
        destroyScene(m_retired);

    // How far a change of preset has come, 1 when none is under way.
    float mix = 1;
    if (m_old) {
        m_blend += m_blendRate * float(dt);
        if (m_blend >= 1) {
            m_blend = 1;
            retireScene(m_old);
        } else {
            // It sets off gently, moves steadily through the middle and
            // glides into place, so neither end of a slow change is a jolt.
            mix = m_blend * m_blend * (3 - 2 * m_blend);
        }
    }
    return mix;
}

// Warps last frame into this one. During a change the old preset bends it
// its way into a side buffer, and the new preset's pass takes from that
// wherever the old one still holds.
void Engine::warpPicture(const Target &previous, const Target &current, float mix) {
    const auto reads = [&](bool CompiledPreset::*what) { return m_scene->p.*what || (m_old && m_old->p.*what); };
    // Heights run below 0 too, which 8 bits can't hold: no wake there.
    const bool wake = m_wide && reads(&CompiledPreset::readsWake);
    if (m_wide) {
        glBindVertexArray(m_emptyVao);
        m_wake.advance(m_dt, previous.texture, m_rippling && m_old);
    }
    if (reads(&CompiledPreset::readsLight))
        makeSoft(previous);
    if (m_old) {
        warpScene(*m_old, previous, m_other, 1, 0);
        warpScene(*m_scene, previous, current, mix, m_other.texture);
    } else {
        warpScene(*m_scene, previous, current, 1, 0);
    }
    // The same again, small, for the wake: taking it from the picture just
    // bent would cost several times as much (see Wake::advance). It takes no
    // chances of its own, or the particles would fly otherwise.
    if (wake) {
        const Dice chance = m_dice;
        const Target before = {m_wake.before(), 0, m_wake.width(), Wake::Lines};
        warpScene(*m_scene, previous, before, m_old ? mix : 1, m_old ? m_other.texture : 0);
        m_dice = chance;
    }
    if (m_old)
        m_freshChange = false;
}

// The layers, the old preset's and the visitors' too, onto the warped
// picture. Textured shapes sample last frame.
void Engine::drawLayerPass(const Target &previous, const Target &current, float mix) {
    glBindFramebuffer(GL_FRAMEBUFFER, current.fbo);
    glViewport(0, 0, m_width, m_height);
    glUseProgram(m_prim);
    glUniform1f(glGetUniformLocation(m_prim, "u_aspect"), m_aspect);
    glUniform1i(glGetUniformLocation(m_prim, "u_tex"), 0);
    glUniform1f(m_primTexAlpha, 0.f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, previous.texture);
    glBindVertexArray(m_primVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glEnable(GL_BLEND);
    // The picture fades by the second, but the layers are drawn every
    // frame, so at 120 frames a second they would lay down twice the light
    // of 60 and settle twice as bright. Light added every frame onto a
    // picture that keeps decay^k of itself, where k is the frame's length in
    // 60ths of a second, settles where it does at 60 when each frame adds
    // g = (1 - decay^k)/(1 - decay) of it. A layer that covers a of the
    // picture covers 1 - (1 - a)^g: a itself where nothing is kept from frame
    // to frame, and twice over two frames half as long where all of it is.
    // The light it lays down is set apart from what it covers, to what
    // settles where it does at 60. The brighter of two settles at the layer's
    // own color at any rate. At 60 frames a second g is 1.
    {
        const double k = m_trailDt * 60.0;
        const auto decayOf = [](const Scene &scene) {
            const int slot = scene.p.vars.find("decay");
            return slot >= 0 ? clampTo(scene.p.vars.values[size_t(slot)], 0.0, 0.9999) : 0.96;
        };
        // What the picture keeps in a 60th of a second, and in this frame.
        // Through a change each preset fades it its own way first and the two
        // are mixed after, so what they keep is mixed as well.
        double kept = decayOf(*m_scene), now = std::pow(kept, k);
        if (m_old) {
            const double was = decayOf(*m_old);
            kept = was + (kept - was) * mix;
            now = std::pow(was, k) + (now - std::pow(was, k)) * mix;
        }
        m_rateGain = float((1 - now) / (1 - kept));
        glUniform2f(m_primKeep, float(kept), float(now));
    }
    m_step = m_mix < 1 ? (mix - m_mix) / (1 - m_mix) : 1;
    m_mix = mix;
    m_morph.from.clear();
    m_morph.into.clear();
    std::fill(m_morph.used.begin(), m_morph.used.end(), 0);
    for (auto &lines : m_morph.lent)
        lines.clear();
    if (m_old) {
        handOverSparks(m_step);
        if (m_morph.covered.empty())
            findCovered();
        drawLayers(*m_old, 1 - mix, Side::Leaving);
    }
    drawFor(m_scene.get(), m_old ? mix : 1);
    // From the table, as frame code may have set it, like every other
    // motion setting.
    if (m_scene->p.vars.values[size_t(m_scene->s.darkenCenter)] != 0)
        darkenCenter();
    drawLayers(*m_scene, m_old ? mix : 1, m_old ? Side::Arriving : Side::Alone);
    if (m_old && m_morph.gathering)
        drawGathering();
    for (auto &visitor : m_visitors) {
        const double age = visitor->age, left = visitor->life - age;
        const float in = clampTo(float(age / 1.5), 0.f, 1.f), out = clampTo(float(left / 2.0), 0.f, 1.f);
        drawLayers(*visitor, in * in * (3 - 2 * in) * out * out * (3 - 2 * out), Side::Alone);
    }
    drawFor(m_scene.get(), 1);
    drawText();
    glBlendEquation(GL_FUNC_ADD);
    glDisable(GL_BLEND);
    glBindVertexArray(m_emptyVao);
}

void Engine::drawBloom(const Target &current, float mix) {
    // 3. Bloom: keep what is brighter than the threshold at the finest
    // level, take it down through the others, then add each level back into
    // the one above it, by scatter. Close in the glow is tight; the wide levels
    // spread a faint haze far out. Its tuning is in engine.h.
    float threshold = float(m_scene->p.post.num("bloomThreshold", m_scene->p.vars.values));
    if (m_old)
        threshold += (float(m_old->p.post.num("bloomThreshold", m_old->p.vars.values)) - threshold) * (1 - mix);
    glUseProgram(m_bright);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(glGetUniformLocation(m_bright, "u_tex"), 0);
    const GLint texel = glGetUniformLocation(m_bright, "u_texel"), cut = glGetUniformLocation(m_bright, "u_threshold");
    const GLint gain = glGetUniformLocation(m_bright, "u_gain"), taps = glGetUniformLocation(m_bright, "u_taps");
    // A grid of taps at the middles of equal parts of a pixel of the finest
    // level, each blending the 2 by 2 pixels of the picture under it: two
    // by two as long as that level is at least a quarter of the picture's
    // size, which takes in every pixel at a quarter, as at 1440 lines. A
    // larger picture needs three by three, or a small spark would only glow
    // where it fell on a tap. The slack keeps a level a rounded pixel short
    // of a quarter at two by two.
    const Target &top = m_bloom[m_bloomTop];
    const int grid = std::max(2, int(std::ceil(std::max(double(current.width) / top.width,
                                                        double(current.height) / top.height) / 2 - 0.05)));
    glViewport(0, 0, top.width, top.height);
    glBindFramebuffer(GL_FRAMEBUFFER, top.fbo);
    glBindTexture(GL_TEXTURE_2D, current.texture);
    glUniform2f(texel, 0.5f / grid / top.width, 0.5f / grid / top.height);
    glUniform1i(taps, grid);
    glUniform1f(cut, threshold);
    glUniform1f(gain, BloomGlow);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glUniform1i(taps, 2);
    glUniform1f(cut, 0.f);
    glUniform1f(gain, 1.f);
    // Going down, taps a whole texel out blend four each, sixteen in all.
    for (int level = m_bloomTop + 1; level < BloomLevels; ++level) {
        const Target &from = m_bloom[level - 1];
        glViewport(0, 0, m_bloom[level].width, m_bloom[level].height);
        glBindFramebuffer(GL_FRAMEBUFFER, m_bloom[level].fbo);
        glBindTexture(GL_TEXTURE_2D, from.texture);
        glUniform2f(texel, 1.f / from.width, 1.f / from.height);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    // Going up, each level takes scatter of the one below and keeps the rest
    // of its own, so the light is spread, never added to. The finest level
    // there is also stands in for those left out, which would each have
    // kept their share of it: what reaches far weighs the same at any size.
    // The share is given in all four channels and blended by colour: Direct3D
    // has no constant alpha factor, and Mesa drawing through it on Windows
    // took the colour channels, so nothing came back up.
    glEnable(GL_BLEND);
    glBlendFunc(GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR);
    for (int level = BloomLevels - 2; level >= m_bloomTop; --level) {
        const float share = level == m_bloomTop ? std::pow(BloomScatter, float(1 + m_bloomTop)) : BloomScatter;
        glBlendColor(share, share, share, share);
        const Target &from = m_bloom[level + 1];
        glViewport(0, 0, m_bloom[level].width, m_bloom[level].height);
        glBindFramebuffer(GL_FRAMEBUFFER, m_bloom[level].fbo);
        glBindTexture(GL_TEXTURE_2D, from.texture);
        glUniform2f(texel, 0.5f / from.width, 0.5f / from.height);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDisable(GL_BLEND);
}

void Engine::present(unsigned targetFbo, int width, int height, float mix) {
    // 4. To the screen. During a change the old preset's look is rendered
    // aside first, and the new one's pass shows it wherever it still holds.
    // It is rendered in glass too, or its background would cover the desktop
    // until the change was over.
    m_current = 1 - m_current;
    if (m_old) {
        compositeScene(*m_old, m_snapshot.fbo, m_snapshot.width, m_snapshot.height, 1, 0, m_glass);
        compositeScene(*m_scene, targetFbo, width, height, mix, m_snapshot.texture, m_glass);
    } else {
        compositeScene(*m_scene, targetFbo, width, height, 1, 0, m_glass);
    }
    overlayText(targetFbo, width, height);
}

void Engine::warpScene(Scene &scene, const Target &from, const Target &to, float blend, GLuint other) {
    glBindFramebuffer(GL_FRAMEBUFFER, to.fbo);
    glViewport(0, 0, to.width, to.height);
    glDisable(GL_BLEND);
    glUseProgram(scene.warp);
    if (scene.p.readsLight) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, m_soft[0].texture);
        glUniform1i(glGetUniformLocation(scene.warp, "u_soft"), 2);
        glUniform2f(glGetUniformLocation(scene.warp, "u_softTexel"), 1.f / m_soft[0].width, 1.f / m_soft[0].height);
    }
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, scene.paletteTexture);
    glUniform1i(glGetUniformLocation(scene.warp, "u_palette"), 3);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, other ? other : from.texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, from.texture);
    // What lies beyond the screen's edge is this preset's choice.
    const QString edge = scene.p.feedback.choice("edge");
    const GLint mode = edge == "wrap" ? GL_REPEAT : edge == "mirror" ? GL_MIRRORED_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, mode);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, mode);
    glUniform1i(glGetUniformLocation(scene.warp, "u_prev"), 0);
    glUniform1i(glGetUniformLocation(scene.warp, "u_other"), 1);
    glUniform1f(glGetUniformLocation(scene.warp, "u_aspect"), m_aspect);
    glUniform1f(glGetUniformLocation(scene.warp, "u_k"), float(m_trailDt * 60.0));
    glUniform1f(glGetUniformLocation(scene.warp, "u_warpTime"), float(scene.warpTime));
    glUniform1f(glGetUniformLocation(scene.warp, "u_seed"), m_dice.roll());
    glUniform2f(glGetUniformLocation(scene.warp, "u_texel"), 1.f / m_width, 1.f / m_height);
    glUniform1f(glGetUniformLocation(scene.warp, "u_wide"), m_wide ? 1.f : 0.f);
    glUniform1f(glGetUniformLocation(scene.warp, "u_blend"), blend);
    glUniform1f(glGetUniformLocation(scene.warp, "u_pattern"), float(m_pattern));
    glUniform1f(glGetUniformLocation(scene.warp, "u_patternSeed"), m_patternSeed);
    glUniform1f(glGetUniformLocation(scene.warp, "u_fresh"), m_freshChange ? 1.f : 0.f);
    glUniform1f(glGetUniformLocation(scene.warp, "u_blendStep"), m_blendRate * float(m_dt));
    m_wake.bind(scene.warp, 4);
    uploadVariables(scene.warp, scene);
    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Engine::compositeScene(Scene &scene, GLuint fbo, int width, int height, float blend, GLuint snapshot,
                            bool glass) {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
    glDisable(GL_BLEND);
    glUseProgram(scene.composite);
    // The old preset's frame is only bound while it is needed; a sampler
    // must not be left pointing at the buffer being drawn to.
    const GLuint textures[4] = {m_buffers[m_current].texture, m_bloom[m_bloomTop].texture, scene.paletteTexture,
                                snapshot ? snapshot : scene.paletteTexture};
    const char *const names[4] = {"u_tex", "u_bloom", "u_palette", "u_snapshot"};
    for (int i = 0; i < 4; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glUniform1i(glGetUniformLocation(scene.composite, names[i]), i);
    }
    glActiveTexture(GL_TEXTURE0);
    glUniform1f(glGetUniformLocation(scene.composite, "u_aspect"), m_aspect);
    glUniform1f(glGetUniformLocation(scene.composite, "u_seed"), m_dice.roll());
    glUniform1f(glGetUniformLocation(scene.composite, "u_blend"), blend);
    glUniform1f(glGetUniformLocation(scene.composite, "u_pattern"), float(m_pattern));
    glUniform1f(glGetUniformLocation(scene.composite, "u_patternSeed"), m_patternSeed);
    glUniform1f(glGetUniformLocation(scene.composite, "u_glass"), glass ? 1.f : 0.f);
    glUniform1f(glGetUniformLocation(scene.composite, "u_glassFloor"), clampTo(float(m_glassOpacity), 0.f, 1.f));
    glUniform1f(glGetUniformLocation(scene.composite, "u_paletteSpan"), scene.paletteSpan);
    glUniform1f(glGetUniformLocation(scene.composite, "u_bgTime"), float(scene.backgroundTime));
    m_wake.bind(scene.composite, 4);
    uploadVariables(scene.composite, scene);
    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

// Whether a change of preset can take a layer's lines, by the name pairs are
// made with; empty if not. Particles are no lines, and are handed over whole.
QString Engine::lends(Scene &scene, const Block &layer) {
    if (layer.type == "particles")
        return {};
    // With an opacity of 0 a wave is only a place for sparks to be born at: a
    // change has nothing of it to reshape. Only an opacity that stays 0
    // counts, so that the pairs hold through a change.
    const auto opacity = layer.numbers.constFind("alpha");
    const expr::Program *code = layer.program("point");
    if (layer.type == "wave" && opacity != layer.numbers.constEnd() && opacity->isConstant() &&
        layer.num("alpha", scene.p.vars.values) <= 0 && !(code && code->assigns(scene.s.a)))
        return {};
    return layer.type;
}

// Settles which of the new preset's layers is made from which of the old one's.
void Engine::beginMorph() {
    const auto names = [](Scene &scene) {
        QStringList names;
        for (const Block &layer : scene.p.layers)
            names << lends(scene, layer);
        return names;
    };
    m_morph = Morphing();
    m_morph.gathering = changePattern() == "gather";
    const QStringList from = names(*m_old), into = names(*m_scene);
    m_morph.partner = m_morph.gathering ? std::vector<int>(size_t(into.size()), -1) : morph::pairUp(from, into);
    // Sparks go over to sparks, in order.
    const auto sparks = [](const Scene &scene, qsizetype i) {
        while (i < scene.p.layers.size() && scene.p.layers.at(i).type != "particles")
            ++i;
        return i;
    };
    for (qsizetype i = sparks(*m_scene, 0), j = sparks(*m_old, 0); j < from.size();
         i = sparks(*m_scene, i + 1), j = sparks(*m_old, j + 1)) {
        LayerState &state = m_old->layers[size_t(j)];
        for (Spark &p : state.particles)
            p.turning = true;
        state.passing = i < into.size();
        if (state.passing)
            m_morph.partner[size_t(i)] = int(j);
    }
    m_morph.partnerOf.assign(size_t(from.size()), -1);
    for (size_t i = 0; i < m_morph.partner.size(); ++i)
        if (m_morph.partner[i] >= 0)
            m_morph.partnerOf[size_t(m_morph.partner[i])] = int(i);
    m_morph.lent.resize(size_t(from.size()));
    m_morph.used.resize(size_t(from.size()));
    m_morph.plans.resize(size_t(into.size()));
}

// Which of the old preset's layers have something filled over them. Lines go on
// over all of the old preset, so theirs would jump in front of that if they took
// the layer's place at once. Settled in the change's first frame, once the
// preset's code has run, or a formula that switches a fill would make them jump.
void Engine::findCovered() {
    auto &V = m_old->p.vars.values;
    const QList<Block> &layers = m_old->p.layers;
    const Slots &s = m_old->s;
    V[size_t(s.t)] = V[size_t(s.i)] = V[size_t(s.v)] = V[size_t(s.v2)] = 0; // as drawLayers() has them
    bool filled = false;
    m_morph.covered.assign(size_t(layers.size()), 0);
    for (qsizetype i = layers.size() - 1; i >= 0; --i) {
        const Block &layer = layers.at(i);
        m_morph.covered[size_t(i)] = filled;
        const bool sheet = layer.type == "wireframe" || layer.type == "mesh";
        filled = filled || ((layer.type == "shape" || layer.type == "bars" || (sheet && layer.flag("solid", V))) &&
                            layer.choice("blend") == "over" && layer.flag("enabled", V));
    }
}

// Where a layer is to put its lines this frame: nowhere, unless a change is
// under way that has a use for them.
morph::Lines *Engine::lendsTo(Side side, int layer) {
    m_lendOne = false;
    m_lendWhole = !m_morph.gathering && !(side == Side::Leaving && m_morph.covered[size_t(layer)]);
    if (side == Side::Alone || (side == Side::Leaving ? m_old : m_scene)->p.layers.at(layer).type == "particles")
        return nullptr;
    if (m_morph.gathering)
        return side == Side::Leaving ? &m_morph.from : &m_morph.into;
    const std::vector<int> &partners = side == Side::Leaving ? m_morph.partnerOf : m_morph.partner;
    const int partner = size_t(layer) < partners.size() ? partners[size_t(layer)] : -1;
    if (partner < 0)
        return nullptr;
    // Bars become a skyline beside what is a line itself, and stay so many
    // bars beside what comes in pieces.
    const QList<Block> &others = side == Side::Leaving ? m_scene->p.layers : m_old->p.layers;
    if (partner < others.size()) {
        const QString &type = others.at(partner).type;
        m_lendOne = type == "wave" || type == "wireframe" || type == "terrain";
    }
    if (side == Side::Leaving)
        return &m_morph.lent[size_t(layer)];
    m_morph.into.clear();
    // Its partner may be switched off just now, and then it comes as any other.
    return m_morph.lent[size_t(partner)].count() ? &m_morph.into : nullptr;
}

// How much of a layer shows as itself. One whose lines a change is using steps
// aside for them.
float Engine::shareOf(Side side, int layer, float alpha) const {
    if (!m_lend)
        return alpha;
    const QList<Block> &layers = (side == Side::Leaving ? m_old : m_scene)->p.layers;
    if (!m_morph.gathering && layers.at(layer).type == "wave")
        return 0;
    using morph::Light;
    const Blend blend = Blend(m_lend->blend);
    const Light light = blend == Blend::Add ? Light::Adds : blend == Blend::Max ? Light::Brightest : Light::Covers;
    return side == Side::Leaving ? morph::leaving(m_mix, light) : morph::arriving(m_mix, light);
}

void Engine::drawLayers(Scene &scene, float alpha, Side side) {
    drawFor(&scene, alpha);
    auto &V = scene.p.vars.values;
    const QList<Block> &layers = scene.p.layers;
    const Slots &s = scene.s;
    for (qsizetype i = 0; i < layers.size(); ++i) {
        const Block &layer = layers.at(i);
        // A layer's own settings are worked out once, before its points, so
        // these hold 0 there rather than what the last layer's points left.
        V[size_t(s.t)] = V[size_t(s.i)] = V[size_t(s.v)] = V[size_t(s.v2)] = 0;
        if (!layer.flag("enabled", V))
            continue;
        const QString choice = layer.choice("blend");
        const Blend blend = choice == "add" ? Blend::Add : choice == "max" ? Blend::Max : Blend::Over;
        m_lend = lendsTo(side, int(i));
        if (m_lend)
            m_lend->blend = int(blend);
        m_brush.alpha = shareOf(side, int(i), alpha);
        drawLayer(layer, scene.layers[size_t(i)]);
        // What doesn't show is worked out all the same, for the lines and the
        // sparks that come of it, but the card is spared it.
        if (m_lend && m_brush.alpha <= 0)
            m_brush.clear();
        flush(blend);
        m_brush.alpha = alpha;
        const bool lent = m_lend;
        m_lend = nullptr;
        if (lent && side == Side::Arriving && !m_morph.gathering)
            drawMorph(int(i));
    }
    // Old lines that nothing took up this frame, as the layer they pair with
    // is switched off, leave as they were.
    for (size_t j = 0; side == Side::Arriving && j < m_morph.lent.size(); ++j) {
        const morph::Lines &lines = m_morph.lent[j];
        if (m_morph.used[j] || !lines.whole)
            continue;
        drawFor(m_old.get(), 1 - m_mix);
        for (const auto &line : lines.lines) {
            WaveShape &was = m_wave;
            was.points.assign(lines.points.begin() + line.first, lines.points.begin() + line.first + line.count);
            was.widths.assign(lines.halves.begin() + line.first, lines.halves.begin() + line.first + line.count);
            was.closed = line.closed;
            was.dots = line.dots;
            was.mirror.clear();
            emitWave(was);
        }
        flush(Blend(lines.blend));
    }
}

void Engine::drawLayer(const Block &layer, LayerState &state) {
    if (layer.type == "wave") {
        buildWave(layer, m_wave);
        if (m_lend)
            lendWave(m_wave);
        if (m_brush.alpha > 0)
            emitWave(m_wave);
    } else if (layer.type == "bars") {
        drawBars(layer, state);
    } else if (layer.type == "shape") {
        drawShape(layer);
    } else if (layer.type == "terrain") {
        drawTerrain(layer, state);
    } else if (layer.type == "wireframe") {
        drawWireframe(layer, state);
    } else if (layer.type == "mesh") {
        drawMesh(layer, state);
    } else if (layer.type == "particles") {
        drawParticles(layer, state);
    } else if (layer.type == "vectors") {
        drawVectors(layer);
    }
}

// The lines between an old layer and the new one it turns into. They belong
// to both and carry their own light, so they show everywhere alike.
void Engine::drawMorph(int layer) {
    const size_t partner = size_t(m_morph.partner[size_t(layer)]);
    const morph::Lines &from = m_morph.lent[partner], &into = m_morph.into;
    morph::Plan &plan = m_morph.plans[size_t(layer)];
    plan.fit(from, into);
    m_morph.used[partner] = plan.count() > 0;
    const float keep = m_brush.alpha;
    m_brush.alpha = 1;
    morph::Stroke &stroke = m_morph.stroke;
    // Twice over where the two lay down their light in different ways.
    for (const bool now : {false, true}) {
        if (now && into.blend == from.blend)
            break;
        for (int k = 0; k < plan.count(); ++k) {
            plan.stroke(k, m_mix, from, into, stroke);
            const float share = into.blend == from.blend ? 1.f : now ? stroke.over : 1 - stroke.over;
            m_brush.alpha = share * stroke.line;
            if (m_brush.alpha > 0)
                m_brush.polyline(stroke.points, stroke.closed, 0, &stroke.halves);
            for (size_t p = 0; p < stroke.points.size(); ++p) {
                m_brush.alpha = share * stroke.dots[p];
                if (m_brush.alpha > 0)
                    m_brush.dot(stroke.points[p], stroke.halves[p]);
            }
        }
        flush(Blend(now ? into.blend : from.blend));
    }
    m_brush.alpha = keep;
}

// The gather transition: what the old preset draws breaks up into sparks,
// which settle where the new one draws. The brighter of two is kept, so that
// however many meet in a place they never burn.
void Engine::drawGathering() {
    constexpr int Sparks = 2200;
    drawFor(m_scene.get(), 1);
    for (int k = 0; k < Sparks; ++k) {
        const morph::Spark spark =
            morph::gather(k, Sparks, m_mix, m_patternSeed, m_aspect, m_morph.from, m_morph.into);
        if (spark.head.a <= 0)
            continue;
        m_points = {spark.tail, spark.head};
        m_brush.polyline(m_points, false, spark.half);
        m_brush.dot(spark.head, spark.half);
    }
    flush(Blend::Max);
}

// The track's name, written into the picture itself for a few seconds. The
// feedback takes hold of it like anything else drawn there, so the letters
// stream away the way the rest of the picture is moving.
void Engine::drawText() {
    if (m_textPending) {
        m_textPending = false;
        if (!m_textTexture)
            glGenTextures(1, &m_textTexture);
        glBindTexture(GL_TEXTURE_2D, m_textTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        // White everywhere, the letters' edges included: with the color of
        // nothing as black, filtering darkened the edges into a fringe.
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_ONE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_ONE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_ONE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_RED);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, int(m_textImage.bytesPerLine()));
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, m_textImage.width(), m_textImage.height(), 0, GL_RED,
                     GL_UNSIGNED_BYTE, m_textImage.constBits());
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        m_textAspect = float(m_textImage.width()) / float(std::max(1, m_textImage.height()));
        m_textImage = QImage();
        m_textAge = 0;
        glBindTexture(GL_TEXTURE_2D, m_buffers[m_current].texture);
    }
    const float duration = 3.6f;
    m_textColor[3] = 0;
    if (m_textAge >= duration || !m_textTexture)
        return;
    const float in = clampTo(m_textAge / 0.35f, 0.f, 1.f), out = clampTo((duration - m_textAge) / 1.2f, 0.f, 1.f);
    m_textAge += float(m_dt);

    m_textHeight = 0.3f;
    m_textWidth = m_textHeight * m_textAspect;
    const float room = 1.8f * m_aspect;
    if (m_textWidth > room) {
        m_textHeight *= room / m_textWidth;
        m_textWidth = room;
    }
    float tint[3];
    sampleAt(m_time * 0.05, tint);
    for (int i = 0; i < 3; ++i)
        m_textColor[i] = 0.55f + 0.45f * tint[i];
    m_textColor[3] = 0.9f * in * out;
    emitText();
    glBindTexture(GL_TEXTURE_2D, m_textTexture);
    glUniform1f(m_primTexAlpha, 1.f);
    flush(Blend::Over);
    glUniform1f(m_primTexAlpha, 0.f);
    glBindTexture(GL_TEXTURE_2D, m_buffers[m_current].texture);
}

void Engine::emitText() {
    const float left = -m_textWidth / 2, right = m_textWidth / 2, bottom = -m_textHeight / 2, top = m_textHeight / 2;
    // The image's first row is its top; a texture's is its bottom.
    m_brush.vertex(left, bottom, m_textColor, 0, 0, 0, 1);
    m_brush.vertex(right, bottom, m_textColor, 0, 0, 1, 1);
    m_brush.vertex(right, top, m_textColor, 0, 0, 1, 0);
    m_brush.vertex(left, bottom, m_textColor, 0, 0, 0, 1);
    m_brush.vertex(right, top, m_textColor, 0, 0, 1, 0);
    m_brush.vertex(left, top, m_textColor, 0, 0, 0, 0);
}

// The same title again, over the finished frame. What the preset does on
// the way to the screen (its shade, mirror, kaleidoscope, colorize) works on
// the copy in the picture as well, and can paint it over or fold it; this
// one stays readable, while the copy under it streams away. It covers the
// picture's alpha too, so in glass mode the letters are solid.
void Engine::overlayText(GLuint fbo, int width, int height) {
    if (m_textColor[3] <= 0)
        return;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
    glUseProgram(m_prim);
    glUniform1f(glGetUniformLocation(m_prim, "u_aspect"), m_aspect);
    glUniform1i(glGetUniformLocation(m_prim, "u_tex"), 0);
    glUniform1f(m_primCover, 1.f);
    glUniform1f(m_primGain, 1.f);
    glUniform1f(m_primTexAlpha, 1.f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_textTexture);
    glBindVertexArray(m_primVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    emitText();
    drawTriangles();
    glDisable(GL_BLEND);
}

// The feedback pass asks, for every pixel, where its color comes from. This
// asks the same of some places on the CPU and turns the answer round: if the
// color here came from over there, then what is here is headed the same
// distance the other way. Particles that follow it ride the picture.
void Engine::flowAt(Scene &scene, float *x, float *y, int count) {
    // Every place starts from the frame's values, as every pixel does: what
    // the code leaves in a name at one doesn't reach the next.
    const std::vector<int> &names = scene.flowNames;
    static thread_local std::vector<double> lanes;
    static thread_local std::vector<double *> at;
    lanes.resize(names.size() * expr::Plan::Most);
    at.resize(names.size());
    for (size_t n = 0; n < names.size(); ++n) {
        at[n] = &lanes[n * expr::Plan::Most];
        std::fill_n(at[n], count, scene.warpValues[size_t(names[n])]);
    }
    const expr::Program &code = scene.p.pixel;
    const bool readsAngle = code.reads(scene.s.ang);
    for (int k = 0; k < count; ++k) {
        const double px = at[0][k] = x[k], py = at[1][k] = y[k];
        at[2][k] = std::hypot(px, py);
        if (readsAngle)
            at[3][k] = px == 0 && py == 0 ? 0.0 : std::atan2(py, px);
    }
    scene.scratch = scene.warpValues;
    if (!code.isEmpty())
        code.together(names)->run(scene.scratch, at.data(), count, nullptr);
    for (int k = 0; k < count; ++k) {
        for (size_t n = 0; n < names.size(); ++n)
            scene.scratch[size_t(names[n])] = at[n][k];
        carry(scene, &x[k], &y[k]);
    }
}

// One place, moved by the settings the pixel code left for it.
void Engine::carry(Scene &scene, float *x, float *y) const {
    const Slots &s = scene.s;
    const auto value = [&](int slot) { return scene.scratch[size_t(slot)]; };
    const double px = value(s.x), py = value(s.y), rad = value(s.rad);
    const double k = m_trailDt * 60.0;
    // What follows from the settings alone, worked out again only when one
    // of them differs from the last point's.
    auto &memo = scene.flow;
    const double zoom = std::max(value(s.zoom), 0.01), zoomexp = std::max(value(s.zoomexp), 0.01);
    const double sx = std::max(value(s.sx), 0.01), sy = std::max(value(s.sy), 0.01), rot = value(s.rot);
    if (zoom != memo.zoom || sx != memo.sx || sy != memo.sy || rot != memo.rot || k != memo.k) {
        memo.zoom = zoom;
        memo.sx = sx;
        memo.sy = sy;
        memo.rot = rot;
        memo.k = k;
        memo.zoomK = std::pow(zoom, k);
        memo.sxK = std::pow(sx, k);
        memo.syK = std::pow(sy, k);
        const double a = -rot * k;
        memo.ca = std::cos(a);
        memo.sa = std::sin(a);
    }
    // Any power of 1 is exactly 1, so without zoomexp the zoom is the same
    // everywhere.
    // Far off screen a zoomexp over 1 drives the power under what a double
    // holds, and the zoom to 0; kept above it, the point is only flung away.
    const double z =
        std::max(zoomexp == 1 ? memo.zoomK : std::pow(zoom, std::pow(zoomexp, rad * 2 - 1) * k), 1e-9);
    const double cx = value(s.cx), cy = value(s.cy);
    double qx = (px - cx) / z / memo.sxK;
    double qy = (py - cy) / z / memo.syK;
    const double ca = memo.ca, sa = memo.sa;
    const double rx = qx * ca - qy * sa, ry = qx * sa + qy * ca;
    qx = rx + cx - value(s.dx) * k;
    qy = ry + cy - value(s.dy) * k;
    const double warp = value(s.warp);
    if (warp != 0) {
        const double w = warp * k * 0.007, t = scene.warpTime;
        if (t != memo.warpTime) {
            memo.warpTime = t;
            memo.f0 = 11.68 + 4.0 * std::cos(t * 1.413 + 10.0);
            memo.f1 = 8.77 + 3.0 * std::cos(t * 1.113 + 7.0);
            memo.f2 = 10.54 + 3.0 * std::cos(t * 1.233 + 3.0);
            memo.f3 = 11.49 + 4.0 * std::cos(t * 0.933 + 5.0);
        }
        const double f0 = memo.f0, f1 = memo.f1, f2 = memo.f2, f3 = memo.f3;
        const double scale = 0.5 / std::max(value(s.warpScale), 0.01), mx = px * scale, my = py * scale;
        qx += w * std::sin(t * 0.333 + (mx * f0 - my * f3));
        qy += w * std::cos(t * 0.375 - (mx * f2 + my * f1));
        qx += w * std::cos(t * 0.753 - (mx * f1 - my * f2));
        qy += w * std::sin(t * 0.825 + (mx * f0 + my * f3));
    }
    *x = float(2 * double(*x) - qx);
    *y = float(2 * double(*y) - qy);
}

// ----------------------------------------------------------------- geometry

// Hands the card what the brush has made, and leaves the brush empty.
void Engine::drawTriangles() {
    const int corners = m_brush.corners();
    m_frameVertices += corners;
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(sizeof(float)) * corners * Brush::Floats, m_brush.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, corners);
    m_brush.clear();
}

void Engine::flush(Blend blend) {
    if (m_brush.isEmpty())
        return;
    // The colors come premultiplied by alpha. The picture's own alpha is
    // left as it is: ink and light keep in it how far a change of preset
    // has come. Anything else that draws onto the picture must leave it too;
    // changesThatRememberKeepTheirPlace fails if something doesn't.
    glBlendEquationSeparate(blend == Blend::Max ? GL_MAX : GL_FUNC_ADD, GL_FUNC_ADD);
    glUniform1f(m_primCover, blend == Blend::Over ? m_rateGain : 1.f);
    glUniform1f(m_primGain, blend == Blend::Add ? m_rateGain : 1.f);
    glBlendFuncSeparate(GL_ONE, blend == Blend::Over ? GL_ONE_MINUS_SRC_ALPHA : GL_ONE, GL_ZERO, GL_ONE);
    drawTriangles();
}

// ------------------------------------------------------------------- layers

// Works a wave layer out into points, without drawing it yet: during a
// change of preset the points are blended with another wave's first.
void Engine::buildWave(const Block &layer, WaveShape &out) {
    auto &V = m_on.scene->p.vars.values;
    const Slots &m_s = m_on.scene->s;
    const int count = countFrom(layer.num("samples", V), 8, AudioFrame::WaveSize);
    const QString source = layer.choice("source"), shape = layer.choice("shape");
    const float scale = float(layer.num("scale", V)), smooth = clampTo(float(layer.num("smooth", V)), 0.f, 0.98f);
    const float x0 = float(layer.num("x", V)), y0 = float(layer.num("y", V));
    const float width = float(layer.num("width", V)), radius = float(layer.num("radius", V));
    const float angle = float(layer.num("angle", V)), alpha = float(layer.num("alpha", V));
    const ColorSpec *color = layer.color("color");
    const expr::Program *code = layer.program("point");
    const float thickness = clampTo(float(layer.num("thickness", V)), 0.f, 80.f);
    out.halfWidth = thickness / 1080.f;
    // A point code that sets size gives every point a thickness of its own,
    // in pixels like Thickness, which it starts from.
    const bool sized = code && code->assigns(m_s.size);
    out.widths.clear();
    out.dots = layer.flag("dots", V);
    out.mirror = layer.choice("mirror");

    static thread_local std::vector<float> first, second;
    first.resize(size_t(count));
    second.resize(size_t(count));
    if (source == "spectrum") {
        resample(m_audio.spectrum, AudioFrame::SpectrumSize, first, true);
        second = first;
    } else {
        const int channel = source == "left" ? 1 : source == "right" ? 2 : 0;
        resample(m_audio.wave[shape == "xy" ? 1 : channel], AudioFrame::WaveSize, first, false);
        resample(m_audio.wave[shape == "xy" ? 2 : (channel == 1 ? 2 : 1)], AudioFrame::WaveSize, second, false);
    }
    if (smooth > 0) {
        // Forward then backward, so smoothing doesn't shift the wave sideways.
        for (auto *values : {&first, &second}) {
            for (int i = 1; i < count; ++i)
                (*values)[size_t(i)] = (*values)[size_t(i)] * (1 - smooth) + (*values)[size_t(i - 1)] * smooth;
            for (int i = count - 2; i >= 0; --i)
                (*values)[size_t(i)] = (*values)[size_t(i)] * (1 - smooth) + (*values)[size_t(i + 1)] * smooth;
        }
    }
    out.closed = shape == "circle";
    if (out.closed) {
        // Ease the end of the wave into its start so the ring has no step.
        const int blend = std::max(2, count / 10);
        for (int i = 0; i < blend; ++i) {
            const float f = float(i + 1) / float(blend + 1);
            first[size_t(count - blend + i)] += (first[0] - first[size_t(count - blend + i)]) * f;
        }
    }

    const float ca = std::cos(angle), sa = std::sin(angle);
    // Told apart once, not at every point.
    enum { Line, Circle, Xy, Still } const form =
        shape == "line" ? Line : shape == "circle" ? Circle : shape == "xy" ? Xy : Still;
    const bool mirrorX = out.mirror == "x" || out.mirror == "quad", mirrorY = out.mirror == "y" || out.mirror == "quad";
    const bool mirrorBoth = out.mirror == "quad";
    out.points.clear();
    out.levels.clear();
    static thread_local PointRun run;
    using L = PointRun;
    beginPoints(run, {L::T, L::I, L::V, L::V2}, {L::X, L::Y, L::R, L::G, L::B, L::A, L::Size}, color, code);
    auto &spots = m_on.scene->waveSpots;
    for (int from = 0; from < count; from += L::Most) {
        const int points = std::min(count - from, int(L::Most));
        for (int k = 0; k < points; ++k) {
            const int i = from + k;
            const float t = out.closed ? float(i) / float(count) : float(i) / float(count - 1);
            const float value = first[size_t(i)];
            float x = x0, y = y0;
            if (form == Circle) {
                const float r = radius + value * scale, a = angle + t * Tau;
                x = x0 + r * std::cos(a);
                y = y0 + r * std::sin(a);
            } else if (form != Still) {
                const float lx = form == Line ? (t * 2 - 1) * m_aspect * width : value * scale;
                const float ly = form == Line ? value * scale : second[size_t(i)] * scale;
                x = x0 + lx * ca - ly * sa;
                y = y0 + lx * sa + ly * ca;
            }
            const double lanes[] = {t, double(i), value, second[size_t(i)], x, y};
            for (int n = 0; n < 6; ++n)
                run.lanes[n][k] = lanes[n];
            run.lanes[L::A][k] = alpha;
            run.lanes[L::Size][k] = thickness;
        }
        workOut(run, points);
        for (int k = 0; k < points; ++k) {
            const auto lane = [&](L::Lane n) { return float(run.lanes[n][k]); };
            const Point point{lane(L::X), lane(L::Y), lane(L::R), lane(L::G), lane(L::B), lane(L::A)};
            const float level = std::abs(first[size_t(from + k)]);
            if (sized)
                out.widths.push_back(clampTo(lane(L::Size), 0.f, 80.f) / 1080.f);
            out.points.push_back(point);
            out.levels.push_back(level);
            // Particles born "at the wave" come from wherever it is right now.
            spots.push_back(Spot{point.x, point.y, level, point.r, point.g, point.b});
            if (mirrorX)
                spots.push_back(Spot{-point.x, point.y, level, point.r, point.g, point.b});
            if (mirrorY)
                spots.push_back(Spot{point.x, -point.y, level, point.r, point.g, point.b});
            if (mirrorBoth)
                spots.push_back(Spot{-point.x, -point.y, level, point.r, point.g, point.b});
        }
    }
}

void Engine::emitWave(const WaveShape &shape) {
    auto draw = [&](float flipX, float flipY) {
        static thread_local std::vector<Point> flipped;
        const std::vector<Point> *points = &shape.points;
        if (flipX < 0 || flipY < 0) {
            flipped = shape.points;
            for (Point &p : flipped) {
                p.x *= flipX;
                p.y *= flipY;
            }
            points = &flipped;
        }
        const bool sized = !shape.widths.empty();
        if (shape.dots) {
            for (size_t k = 0; k < points->size(); ++k)
                m_brush.dot((*points)[k], sized ? shape.widths[k] : shape.halfWidth);
        } else {
            m_brush.polyline(*points, shape.closed, shape.halfWidth, sized ? &shape.widths : nullptr);
        }
    };
    draw(1, 1);
    if (shape.mirror == "x" || shape.mirror == "quad")
        draw(-1, 1);
    if (shape.mirror == "y" || shape.mirror == "quad")
        draw(1, -1);
    if (shape.mirror == "quad")
        draw(-1, -1);
}

// A wave is lines and nothing else. Its mirror images are lines of their own.
// It gives way at once even with something filled over it, unlike the layers
// findCovered() holds back: it comes in front for a moment, but moves from the
// change's first frame. Held back, the waves of 40 presets would stand still first.
void Engine::lendWave(const WaveShape &shape) {
    m_lend->whole = !m_morph.gathering;
    const bool x = shape.mirror == "x" || shape.mirror == "quad", y = shape.mirror == "y" || shape.mirror == "quad";
    const auto lend = [&](float flipX, float flipY) {
        m_lend->begin(shape.closed, shape.dots);
        for (size_t k = 0; k < shape.points.size(); ++k) {
            Point p = shape.points[k];
            p.x *= flipX;
            p.y *= flipY;
            m_lend->add(p, shape.widths.empty() ? shape.halfWidth : shape.widths[k]);
        }
    };
    lend(1, 1);
    if (x)
        lend(-1, 1);
    if (y)
        lend(1, -1);
    if (shape.mirror == "quad")
        lend(-1, -1);
}

void Engine::shed(std::vector<Spot> &spots, float opacity, const Spot &spot) {
    if (opacity > 0)
        spots.push_back(spot);
}

// Half the width of a line lent by what isn't made of lines.
static constexpr float LentHalf = 1.25f / 1080;

// A bar's outline, given from its foot round to its tip; or, where one line is
// wanted of them all, its tip as the next piece of the skyline, which a ring of
// bars closes.
void Engine::lendBar(const float tip[4], bool first, bool ring, const float (&at)[4][2]) {
    if (!m_lend)
        return;
    if (!m_lendOne || first)
        m_lend->begin(!m_lendOne || ring, false);
    for (int c = m_lendOne ? 2 : 0; c < 4; ++c)
        m_lend->add(Point{at[c][0], at[c][1], tip[0], tip[1], tip[2], tip[3]}, LentHalf);
}

void Engine::drawBars(const Block &layer, LayerState &state) {
    auto &V = m_on.scene->p.vars.values;
    const int count = countFrom(layer.num("count", V), 4, 128);
    const QString layout = layer.choice("layout");
    const float x0 = float(layer.num("x", V)), y0 = float(layer.num("y", V));
    const float width = float(layer.num("width", V)), height = float(layer.num("height", V));
    const float gap = clampTo(float(layer.num("gap", V)), 0.f, 0.95f), radius = float(layer.num("radius", V));
    const float angle = float(layer.num("angle", V)), alpha = float(layer.num("alpha", V));
    const float fade = clampTo(float(layer.num("fade", V)), 0.f, 1.f);
    const bool peaks = layer.flag("peaks", V), symmetric = layer.flag("symmetric", V);

    // Symmetric: bass in the middle, treble out to both sides.
    static thread_local std::vector<float> bands;
    bands.resize(size_t(symmetric ? (count + 1) / 2 : count));
    resample(m_audio.spectrum, AudioFrame::SpectrumSize, bands, true);
    if (int(state.peaks.size()) != count)
        state.peaks.assign(size_t(count), 0.f);

    const float span = 2 * m_aspect * width, slot = span / float(count);
    const float pixel = 2.f / float(m_height);
    static thread_local PointRun run;
    using L = PointRun;
    beginPoints(run, {L::T, L::I, L::V, L::V2}, {L::R, L::G, L::B, L::A}, layer.color("color"), layer.program("point"));
    for (int i = 0; i < count; ++i) {
        const int k = i % L::Most;
        if (k == 0) {
            const int some = std::min(count - i, int(L::Most));
            for (int j = 0; j < some; ++j) {
                const int bar = i + j, band = symmetric ? std::abs(bar * 2 + 1 - count) / 2 : bar;
                run.lanes[L::T][j] = float(bar) / float(count - 1);
                run.lanes[L::I][j] = bar;
                run.lanes[L::V][j] = run.lanes[L::V2][j] = bands[size_t(std::min(band, int(bands.size()) - 1))];
                run.lanes[L::A][j] = alpha;
            }
            workOut(run, some);
        }
        const auto lane = [&](L::Lane n) { return float(run.lanes[n][k]); };
        const float value = std::max(0.f, lane(L::V));
        const float tip[4] = {lane(L::R), lane(L::G), lane(L::B), lane(L::A)};
        const float base[4] = {tip[0] * (1 - fade), tip[1] * (1 - fade), tip[2] * (1 - fade), tip[3]};
        float &held = state.peaks[size_t(i)];
        held = std::max(value, held - float(m_dt) * 0.45f);

        // Each bar is a quad from (ax, ay)-(bx, by) at its foot to
        // (cx, cy)-(dx, dy) at its tip; e runs -1..1 across it for soft sides.
        auto quad = [&](float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy,
                        const float *foot, const float *head) {
            m_brush.vertex(ax, ay, foot, -1, 0);
            m_brush.vertex(bx, by, foot, 1, 0);
            m_brush.vertex(dx, dy, head, 1, 0);
            m_brush.vertex(ax, ay, foot, -1, 0);
            m_brush.vertex(dx, dy, head, 1, 0);
            m_brush.vertex(cx, cy, head, -1, 0);
        };
        if (layout == "radial") {
            const float a = angle + (float(i) + 0.5f) / float(count) * Tau;
            const float half = Pi / float(count) * (1 - gap);
            const float inner = radius, outer = radius + value * height;
            auto ring = [&](float from, float to, const float *foot, const float *head) {
                quad(x0 + from * std::cos(a - half), y0 + from * std::sin(a - half),
                     x0 + from * std::cos(a + half), y0 + from * std::sin(a + half),
                     x0 + to * std::cos(a - half), y0 + to * std::sin(a - half),
                     x0 + to * std::cos(a + half), y0 + to * std::sin(a + half), foot, head);
            };
            ring(inner, outer, base, tip);
            const float c0 = std::cos(a - half), s0 = std::sin(a - half), c1 = std::cos(a + half), s1 = std::sin(a + half);
            lendBar(tip, i == 0, true, {{x0 + inner * c1, y0 + inner * s1}, {x0 + inner * c0, y0 + inner * s0},
                                        {x0 + outer * c0, y0 + outer * s0}, {x0 + outer * c1, y0 + outer * s1}});
            shed(m_on.scene->barSpots, tip[3],
                 Spot{x0 + outer * std::cos(a), y0 + outer * std::sin(a), value, tip[0], tip[1], tip[2]});
            if (peaks)
                ring(radius + held * height + pixel * 2, radius + held * height + pixel * 5, tip, tip);
        } else {
            const float left = x0 - span / 2 + float(i) * slot + slot * gap / 2, right = left + slot * (1 - gap);
            const float direction = layout == "top" ? -1.f : 1.f;
            const float ground = layout == "center" ? y0 : (layout == "top" ? 1.f + y0 : -1.f + y0);
            const float reach = layout == "center" ? height : height * 2;
            auto column = [&](float from, float to, const float *foot, const float *head) {
                quad(left, ground + from * direction, right, ground + from * direction, left,
                     ground + to * direction, right, ground + to * direction, foot, head);
                if (layout == "center")
                    quad(left, ground - from, right, ground - from, left, ground - to, right, ground - to, foot, head);
            };
            column(0, value * reach, base, tip);
            const float top = ground + value * reach * direction, foot = layout == "center" ? 2 * ground - top : ground;
            lendBar(tip, i == 0, false, {{right, foot}, {left, foot}, {left, top}, {right, top}});
            shed(m_on.scene->barSpots, tip[3],
                 Spot{(left + right) / 2, ground + value * reach * direction, value, tip[0], tip[1], tip[2]});
            if (peaks)
                column(held * reach + pixel * 2, held * reach + pixel * 5, tip, tip);
        }
    }
}

// The outline of the shape whose corners are in m_points, in whichever of its
// colors shows the most: many are bright in the middle and dark at the rim.
void Engine::lendShape(const float center[4], const float rim[4], float half, const Point &border) {
    const auto light = [](const float *c) { return std::max({c[0], c[1], c[2]}) * std::min(1.f, c[3]); };
    const float *lit = &border.r;
    for (const float *other : {center, rim})
        if (light(other) > light(lit))
            lit = other;
    m_lend->begin(true, false);
    for (const Point &p : m_points)
        m_lend->add(Point{p.x, p.y, lit[0], lit[1], lit[2], std::min(1.f, lit[3])}, std::max(half, LentHalf));
}

void Engine::drawShape(const Block &layer) {
    auto &V = m_on.scene->p.vars.values;
    const Slots &m_s = m_on.scene->s;
    const int instances = countFrom(layer.num("instances", V), 1, 512);
    const int sides = countFrom(layer.num("sides", V), 3, 64);
    const bool textured = layer.flag("textured", V);
    const ColorSpec *color = layer.color("color"), *color2 = layer.color("color2"), *border = layer.color("border");
    const expr::Program *code = layer.program("code");
    // Even-sided shapes sit flat (a square is a square, not a diamond); odd
    // ones point up.
    const float rest = Pi / 2 - (sides % 2 == 0 ? Pi / float(sides) : 0.f);

    for (int n = 0; n < instances; ++n) {
        V[m_s.n] = n;
        V[m_s.i] = n;
        V[m_s.count] = instances;
        V[m_s.t] = instances > 1 ? double(n) / (instances - 1) : 0.0;
        // Each copy also hears its own slice of the music: v is the spectrum
        // and v2 the waveform at the copy's place along the row.
        V[m_s.v] = m_audio.spectrum[int(V[m_s.t] * (AudioFrame::SpectrumSize - 1))];
        V[m_s.v2] = m_audio.wave[0][int(V[m_s.t] * (AudioFrame::WaveSize - 1))];
        V[m_s.x] = layer.num("x", V);
        V[m_s.y] = layer.num("y", V);
        V[m_s.radius] = layer.num("radius", V);
        V[m_s.angle] = layer.num("angle", V);
        float inner[3], outer[3], edge[3];
        evalColor(color, inner);
        evalColor(color2, outer);
        evalColor(border, edge);
        V[m_s.r] = inner[0];
        V[m_s.g] = inner[1];
        V[m_s.b] = inner[2];
        V[m_s.a] = layer.num("alpha", V);
        V[m_s.r2] = outer[0];
        V[m_s.g2] = outer[1];
        V[m_s.b2] = outer[2];
        V[m_s.a2] = layer.num("alpha2", V);
        if (code)
            code->run(V);
        const float x = float(V[m_s.x]), y = float(V[m_s.y]), radius = float(V[m_s.radius]);
        const float angle = float(V[m_s.angle]);
        const float center[4] = {float(V[m_s.r]), float(V[m_s.g]), float(V[m_s.b]), float(V[m_s.a])};
        const float rim[4] = {float(V[m_s.r2]), float(V[m_s.g2]), float(V[m_s.b2]), float(V[m_s.a2])};
        const float texZoom = std::max(0.05f, float(layer.num("texZoom", V)));
        const float texAngle = float(layer.num("texAngle", V));
        // Stretched sideways toward the screen's own shape, after turning: at
        // 1 a square of radius 1.414 lies on the screen's edges.
        const float wide = 1 + (m_aspect - 1) * clampTo(float(layer.num("stretch", V)), 0.f, 1.f);

        m_points.clear();
        for (int k = 0; k < sides; ++k) {
            const float a = angle + rest + float(k) / float(sides) * Tau;
            m_points.push_back(Point{x + radius * std::cos(a) * wide, y + radius * std::sin(a), 0, 0, 0, 0});
        }
        if (center[3] > 0 || rim[3] > 0) {
            for (int k = 0; k < sides; ++k) {
                const Point &p = m_points[size_t(k)], &q = m_points[size_t((k + 1) % sides)];
                if (textured) {
                    // The shape shows last frame's picture, zoomed and turned.
                    auto tex = [&](int corner, float *u, float *v) {
                        const float a = rest + float(corner) / float(sides) * Tau + texAngle;
                        *u = 0.5f + 0.5f * std::cos(a) * wide / texZoom / m_aspect;
                        *v = 0.5f + 0.5f * std::sin(a) / texZoom;
                    };
                    float u1, v1, u2, v2;
                    tex(k, &u1, &v1);
                    tex(k + 1, &u2, &v2);
                    m_brush.vertex(x, y, center, 0, 0, 0.5f, 0.5f);
                    m_brush.vertex(p.x, p.y, rim, 1, 0, u1, v1);
                    m_brush.vertex(q.x, q.y, rim, 1, 0, u2, v2);
                } else {
                    m_brush.vertex(x, y, center, 0, 0);
                    m_brush.vertex(p.x, p.y, rim, 1, 0);
                    m_brush.vertex(q.x, q.y, rim, 1, 0);
                }
            }
        }
        const float borderAlpha = float(layer.num("borderAlpha", V));
        if (borderAlpha > 0) {
            for (Point &p : m_points) {
                p.r = edge[0];
                p.g = edge[1];
                p.b = edge[2];
                p.a = borderAlpha;
            }
            m_brush.polyline(m_points, true, clampTo(float(layer.num("borderWidth", V)), 0.f, 40.f) / 1080.f);
        }
        // Particles can be born at a copy's corners, in the color drawn there.
        // Its code can set v, how readily it sheds them.
        const float *const drawn = borderAlpha > 0 ? edge : rim[3] > 0 ? rim : center;
        const float opacity = std::max({borderAlpha, rim[3], center[3]});
        if (m_lend)
            lendShape(center, rim, borderAlpha > 0 ? clampTo(float(layer.num("borderWidth", V)), 0.f, 40.f) / 1080.f : 0.f,
                      Point{0, 0, edge[0], edge[1], edge[2], borderAlpha});
        for (const Point &p : m_points)
            shed(m_on.scene->shapeSpots, opacity, Spot{p.x, p.y, float(V[m_s.v]), drawn[0], drawn[1], drawn[2]});
    }
}

// The spectrum as a landscape scrolling away to a horizon, newest row in
// front.
void Engine::drawTerrain(const Block &layer, LayerState &state) {
    auto &V = m_on.scene->p.vars.values;
    const int rows = countFrom(layer.num("rows", V), 8, 64), cols = countFrom(layer.num("cols", V), 16, 128);
    const QString style = layer.choice("style");
    const float height = float(layer.num("height", V)), width = float(layer.num("width", V));
    const float front = float(layer.num("y", V)), horizon = float(layer.num("horizon", V));
    const float depth = std::max(0.05f, float(layer.num("depth", V)));
    const float halfWidth = clampTo(float(layer.num("thickness", V)), 0.f, 20.f) / 1080.f,
                alpha = float(layer.num("alpha", V));
    const ColorSpec *color = layer.color("color");

    if (state.rows != rows || state.cols != cols) {
        state.rows = rows;
        state.cols = cols;
        state.history.assign(size_t(rows) * size_t(cols), 0.f);
        state.phase = 0;
    }
    static thread_local std::vector<float> live;
    live.resize(size_t(cols));
    resample(m_audio.spectrum, AudioFrame::SpectrumSize, live, true);
    // Held to 0: going back would bring rows from behind the camera.
    state.phase += m_dt * std::max(0.0, layer.num("speed", V));
    int pushes = 0;
    while (state.phase >= 1 && pushes++ < rows) {
        std::copy_backward(state.history.begin(), state.history.end() - cols, state.history.end());
        std::copy(live.begin(), live.end(), state.history.begin());
        state.phase -= 1;
    }
    state.phase = std::fmod(state.phase, 1.0);

    // Row 0 is the live spectrum at the front; history rows slide back from
    // it by the phase, so the scroll is smooth between pushes.
    static thread_local std::vector<Point> grid;
    grid.resize(size_t(rows + 1) * size_t(cols));
    static thread_local PointRun run;
    using L = PointRun;
    beginPoints(run, {L::T, L::I, L::V}, {}, color, nullptr);
    for (int row = 0; row <= rows; ++row) {
        const float d = row == 0 ? 0.f : (float(row - 1) + float(state.phase)) / float(rows);
        const float s = 1.f / (1.f + d * depth);
        const float fadeOut = alpha * std::pow(std::max(0.f, 1.f - d), 1.4f);
        const float *values = row == 0 ? live.data() : &state.history[size_t(row - 1) * size_t(cols)];
        for (int from = 0; from < cols; from += L::Most) {
            const int count = std::min(cols - from, int(L::Most));
            for (int k = 0; k < count; ++k) {
                run.lanes[L::T][k] = float(from + k) / float(cols - 1);
                run.lanes[L::I][k] = d;
                run.lanes[L::V][k] = values[from + k];
            }
            workOut(run, count);
            for (int k = 0; k < count; ++k) {
                const auto lane = [&](L::Lane n) { return float(run.lanes[n][k]); };
                grid[size_t(row) * size_t(cols) + size_t(from + k)] =
                    Point{(lane(L::T) * 2 - 1) * width * s,
                          horizon + (front - horizon) * s + lane(L::V) * height * s, lane(L::R), lane(L::G),
                          lane(L::B), fadeOut};
            }
        }
    }
    drawGround(grid, rows, cols, style, halfWidth);
}

// A terrain's rows, drawn, lent or both, and its strands where it has them.
void Engine::drawGround(const std::vector<Point> &grid, int rows, int cols, const QString &style, float halfWidth) {
    if (m_lend)
        m_lend->whole = m_lendWhole && halfWidth > 0;
    const bool lent = m_lend && m_lend->whole;
    for (int row = 0; row <= rows; ++row) {
        m_points.assign(grid.begin() + row * cols, grid.begin() + (row + 1) * cols);
        if (m_lend) {
            m_lend->begin(false, style == "dots");
            for (const Point &p : m_points)
                m_lend->add(p, style == "dots" ? halfWidth * 1.5f : halfWidth);
        }
        if (lent)
            continue;
        if (style == "dots") {
            for (const Point &p : m_points)
                m_brush.dot(p, halfWidth * 1.5f);
        } else {
            m_brush.polyline(m_points, false, halfWidth);
        }
    }
    if (style == "mesh") {
        for (int col = 0; col < cols; col += 2) {
            m_points.clear();
            for (int row = 0; row <= rows; ++row)
                m_points.push_back(grid[size_t(row) * size_t(cols) + size_t(col)]);
            m_brush.polyline(m_points, false, halfWidth * 0.7f);
        }
    }
}

// How a solid layer's faces are painted, and where the light on them stands.
static Brush::Fill fillOf(const Block &layer, std::vector<double> &V) {
    return {clampTo(float(layer.num("fill", V)), 0.f, 1.f), float(layer.num("lightX", V)),
            float(layer.num("lightY", V)), float(layer.num("lightZ", V))};
}

// The last few seconds of the spectrum as a sheet of lines hung in space.
// Across the sheet runs pitch, along it runs time, and a form says where in space each point of it goes: laid flat, rolled
// into a tube, spread into a ring or wrapped round a ball. The sheet can be
// partway between two forms, the layer's own code can move any point, and a
// camera turns the whole of it. The heights come from Bins, not from the
// spectrum the other layers read.
void Engine::drawWireframe(const Block &layer, LayerState &state) {
    auto &V = m_on.scene->p.vars.values;
    const Slots &m_s = m_on.scene->s;
    const int across = countFrom(layer.num("bins", V), 8, 128), rows = countFrom(layer.num("rows", V), 4, 64);
    // The rest of its settings and its code can read how many samples it
    // keeps, so a speed of count*drive moves ground drawn on a sheet of a
    // set length at the same pace however many samples it keeps.
    V[m_s.count] = rows;
    // A form that closes on itself would show a step where the top of the
    // range meets the bottom, so for those the sheet is bass at both edges
    // and treble down the middle, and the two edges meet as equals.
    const bool folded = formOf(layer.choice("form")) != Sheet || formOf(layer.choice("form2")) != Sheet;
    const int bins = folded ? across / 2 + 1 : across;
    const std::vector<float> &live = takeSamples(layer, state, rows, bins);

    // Read before the point code runs, which may change what they read.
    const QString style = layer.choice("style");
    const float halfWidth = clampTo(float(layer.num("thickness", V)), 0.f, 20.f) / 1080.f;
    const bool solid = layer.flag("solid", V), hides = hidesSparks(layer);
    const Brush::Fill fill = fillOf(layer, V);

    static thread_local std::vector<SheetPoint> grid;
    const SheetView view = buildSheet(layer, state, live, rows, across, folded, grid);
    if (m_lend) {
        m_lend->whole = m_lendWhole && !solid && halfWidth > 0;
        lendSheet(grid, rows, across, view, style, halfWidth);
    }
    if (solid)
        m_brush.drawSolidSheet(grid, rows, across, view, style, halfWidth, fill);
    else if (!m_lend || !m_lend->whole)
        m_brush.drawSheetLines(grid, rows, across, view, style, halfWidth);
    else if (style == "mesh") // its rows are lent, its strands are left
        m_brush.drawSheetLines(grid, rows, across, view, "strands", halfWidth * 0.7f);
    for (int k = 0; hides && k < rows * across; ++k)
        if (k % across + 1 < across) {
            coverSparks(grid[size_t(k)], grid[size_t(k + 1)], grid[size_t(k + across)], view);
            coverSparks(grid[size_t(k + 1)], grid[size_t(k + across)], grid[size_t(k + across + 1)], view);
        }

    // Particles born "at the wave" can be born along the newest sample too.
    for (int col = 0; col < across; ++col) {
        const SheetPoint &p = grid[size_t(col)];
        if (!view.shows(p))
            continue;
        const Point on = view.project(p);
        const float s = float(col) / float(across - 1);
        const float at = (folded ? 1 - std::abs(s * 2 - 1) : s) * float(bins - 1);
        shed(m_on.scene->waveSpots, on.a,
             Spot{on.x, on.y, live[size_t(std::min(int(at + 0.5f), bins - 1))], on.r, on.g, on.b,
                  p.z * view.size});
    }
}

// A sheet's rows, or its strands where that is all it shows. A line that passes
// behind the lens keeps its place among the others, without light, so that
// their number holds.
void Engine::lendSheet(const std::vector<SheetPoint> &grid, int rows, int across, const SheetView &view,
                       const QString &style, float halfWidth) {
    const bool strands = style == "strands";
    const int lines = strands ? across : rows + 1, count = strands ? rows + 1 : across;
    for (int line = 0; line < lines; ++line) {
        m_lend->begin(false, style == "dots");
        for (int k = 0; k < count; ++k) {
            const SheetPoint &p = grid[size_t(strands ? k * across + line : line * across + k)];
            Point on = view.shows(p) ? view.project(p) : Point{view.x, view.y, 0, 0, 0, 0};
            // One just in front of the lens lands far off the screen.
            on.x = clampTo(on.x, -4.f, 4.f);
            on.y = clampTo(on.y, -4.f, 4.f);
            m_lend->add(on, style == "dots" ? view.dotHalf(halfWidth, p.z) : halfWidth);
        }
    }
}

// The wireframe's own reading of the spectrum, and the samples it keeps of
// it: a new one is taken `speed` times a second, the newest first. Returns
// the live reading.
const std::vector<float> &Engine::takeSamples(const Block &layer, LayerState &state, int rows, int bins) {
    auto &V = m_on.scene->p.vars.values;
    if (state.rows != rows || state.cols != bins) {
        // The front of the sheet stays where it was on the ground, so hills
        // drawn from travel stay put when the number of samples changes.
        if (state.rows > 0)
            state.taken = (state.taken + state.phase) * rows / state.rows;
        state.rows = rows;
        state.cols = bins;
        state.history.assign(size_t(rows) * size_t(bins), 0.f);
        state.phase = 0;
    }
    Bins::Settings reading;
    reading.count = bins;
    reading.low = layer.num("low", V);
    reading.high = layer.num("high", V);
    reading.tilt = layer.num("tilt", V);
    reading.smooth = layer.num("smooth", V);
    reading.fade = layer.num("fade", V);
    const std::vector<float> &live = state.bins.front().update(m_audio, reading, m_dt);
    // Held to 0: going back would bring rows from behind the camera.
    state.phase += m_dt * std::max(0.0, layer.num("speed", V));
    int pushes = 0;
    while (state.phase >= 1 && pushes++ < rows) {
        std::copy_backward(state.history.begin(), state.history.end() - bins, state.history.end());
        std::copy(live.begin(), live.end(), state.history.begin());
        state.phase -= 1;
        state.taken += 1;
    }
    state.phase = std::fmod(state.phase, 1.0);
    return live;
}

// A point of a sheet or a mesh as it was worked out, once the camera has turned
// it.
static Brush::SheetPoint pointOf(const PointRun &run, int k, const Brush::Turn &turn) {
    using L = PointRun;
    const auto lane = [&](int n) { return float(run.lanes[n][k]); };
    const float place[3] = {lane(L::X), lane(L::Y), lane(L::Z)};
    float turned[3];
    turn.apply(place, turned);
    return Brush::SheetPoint{turned[0], turned[1], turned[2], lane(L::R), lane(L::G), lane(L::B), lane(L::A)};
}

// Every point of the sheet as the camera sees it, before perspective: x
// right, y up, z away, a row of `across` points for the live reading and
// one for each sample kept. Row 0 is the live reading; the kept rows slide
// back from it by the phase, so the sheet moves smoothly between one sample
// and the next. Returns the camera that puts it on the screen.
Brush::SheetView Engine::buildSheet(const Block &layer, const LayerState &state, const std::vector<float> &live,
                                     int rows, int across, bool folded, std::vector<SheetPoint> &grid) {
    auto &V = m_on.scene->p.vars.values;
    const Slots &m_s = m_on.scene->s;
    const int form = formOf(layer.choice("form")), form2 = formOf(layer.choice("form2"));
    const float morph = form == form2 ? 0.f : clampTo(float(layer.num("morph", V)), 0.f, 1.f);
    const float height = float(layer.num("height", V));
    const FormSize sized{float(layer.num("width", V)), float(layer.num("depth", V)), float(layer.num("radius", V))};
    const float yaw = float(layer.num("yaw", V)), pitch = float(layer.num("pitch", V));
    const float roll = float(layer.num("roll", V)), alpha = float(layer.num("alpha", V));
    const ColorSpec *color = layer.color("color");
    const expr::Program *code = layer.program("point");
    const int bins = state.cols;
    // The camera's settings, read before the point code runs, which may
    // change what they read; how near and far the sheet reaches comes after.
    SheetView view{std::max(0.2f, float(layer.num("distance", V))), float(layer.num("size", V)),
                   float(layer.num("x", V)), float(layer.num("y", V)), clampTo(float(layer.num("fog", V)), 0.f, 1.f),
                   0, 0};

    static thread_local std::vector<Column> columns;
    columns.resize(size_t(across));
    for (int col = 0; col < across; ++col)
        columns[size_t(col)] = Column::at(col, across, bins, folded);

    grid.resize(size_t(rows + 1) * size_t(across));
    const Turn turn(yaw, pitch, roll);
    float nearest = 1e9f, farthest = -1e9f;
    static thread_local PointRun run;
    using L = PointRun;
    // The age is a whole row's, unless the code changes it at a point.
    const bool ownAge = code && code->assigns(m_s.i);
    beginPoints(run, ownAge ? std::vector{L::T, L::V, L::I} : std::vector{L::T, L::V},
                {L::X, L::Y, L::Z, L::R, L::G, L::B, L::A}, color, code);
    for (int row = 0; row <= rows; ++row) {
        const float age = row == 0 ? 0.f : (float(row - 1) + float(state.phase)) / float(rows);
        const float *values = row == 0 ? live.data() : &state.history[size_t(row - 1) * size_t(bins)];
        // The oldest row thins out as it leaves instead of vanishing.
        const float rowAlpha = row == rows ? alpha * (1 - float(state.phase)) : alpha;
        // Where the row lies on the ground, in lengths of the sheet: the
        // samples taken so far less its age, so it keeps one value from the
        // moment it is taken until it leaves, however the speed changes.
        V[m_s.travel] = (state.taken + state.phase) / rows - age;
        V[m_s.i] = age;
        for (int from = 0; from < across; from += L::Most) {
            const int points = std::min(across - from, int(L::Most));
            for (int k = 0; k < points; ++k) {
                const Column &column = columns[size_t(from + k)];
                const int below = column.below;
                const float value = values[below] + (values[below + 1] - values[below]) * column.fraction;
                float p[3];
                place(form, column, sized, age, value * height, p);
                if (morph > 0) {
                    float q[3];
                    place(form2, column, sized, age, value * height, q);
                    for (int c = 0; c < 3; ++c)
                        p[c] += (q[c] - p[c]) * morph;
                }
                run.lanes[L::T][k] = column.t;
                run.lanes[L::I][k] = age;
                run.lanes[L::V][k] = value;
                for (int c = 0; c < 3; ++c)
                    run.lanes[L::X + c][k] = p[c];
                run.lanes[L::A][k] = rowAlpha;
            }
            workOut(run, points);
            for (int k = 0; k < points; ++k) {
                const SheetPoint point = pointOf(run, k, turn);
                grid[size_t(row) * size_t(across) + size_t(from + k)] = point;
                nearest = std::min(nearest, point.z);
                farthest = std::max(farthest, point.z);
            }
        }
    }
    view.nearest = nearest;
    view.span = std::max(farthest - nearest, 1e-4f);
    return view;
}

// A mesh: one of a few solids, or a torus, pushed out where it reads the
// sound, turned, and drawn as edges or corners, see-through or solid.
void Engine::drawMesh(const Block &layer, LayerState &state) {
    auto &V = m_on.scene->p.vars.values;
    const QString shape = layer.choice("shape");
    const int detail = countFrom(layer.num("detail", V), 1, 3);
    if (state.mesh.count() == 0 || state.meshShape != shape || state.meshDetail != detail) {
        state.mesh = mesh::build(shape, detail);
        state.meshShape = shape;
        state.meshDetail = detail;
    }
    const int copies = countFrom(layer.num("instances", V), 1, 64);
    if (int(state.bins.size()) < copies)
        state.bins.resize(size_t(copies));
    for (int n = 0; n < copies; ++n) {
        // Its other settings and its code can read which copy it is, and how
        // many corners it has.
        V[size_t(m_on.scene->s.n)] = n;
        V[size_t(m_on.scene->s.count)] = state.mesh.count();
        drawMeshCopy(layer, state.mesh, state.bins[size_t(n)]);
    }
}

// One copy of a mesh, its settings worked out for the n it finds set.
void Engine::drawMeshCopy(const Block &layer, const mesh::Geometry &shape, Bins &hearing) {
    auto &V = m_on.scene->p.vars.values;
    // Read before the point code runs, which may change what they read.
    const bool dots = layer.choice("style") == "dots";
    const float halfWidth = clampTo(float(layer.num("thickness", V)), 0.f, 20.f) / 1080.f;
    const bool solid = layer.flag("solid", V), hides = hidesSparks(layer);
    const Brush::Fill fill = fillOf(layer, V);

    static thread_local std::vector<SheetPoint> points;
    static thread_local std::vector<float> levels;
    const SheetView view = placeMesh(layer, shape, hearing, points, levels);
    if (m_lend) {
        m_lend->whole = m_lendWhole && !solid && halfWidth > 0;
        lendMesh(shape, points, view, dots, m_lend->whole ? halfWidth : std::max(halfWidth, LentHalf));
    }
    if (solid)
        m_brush.drawSolidMesh(shape, points, view, dots, halfWidth, fill);
    else if (!m_lend || !m_lend->whole)
        m_brush.drawMeshLines(shape, points, view, dots, halfWidth);
    if (hides)
        for (int f = 0; f < shape.faces(); ++f) {
            const auto corner = [&](int k) { return points[size_t(shape.corners[size_t(k)])]; };
            for (int k = shape.first[size_t(f)] + 1; k + 1 < shape.first[size_t(f) + 1]; ++k)
                coverSparks(corner(shape.first[size_t(f)]), corner(k), corner(k + 1), view);
        }

    // Particles born "at the wave" can be born at its corners too.
    for (size_t k = 0; k < points.size(); ++k)
        if (view.shows(points[k])) {
            const Point on = view.project(points[k]);
            shed(m_on.scene->waveSpots, on.a, Spot{on.x, on.y, levels[k], on.r, on.g, on.b, points[k].z * view.size});
        }
}

// A mesh's edges, each a line of its own. As dots it is its corners instead, two
// to a line: by its edges each would be drawn once for every edge it has.
void Engine::lendMesh(const mesh::Geometry &shape, const std::vector<SheetPoint> &points, const SheetView &view,
                      bool dots, float halfWidth) {
    const size_t ends = dots ? points.size() : shape.edges.size();
    for (size_t end = 0; end < ends; ++end) {
        const SheetPoint &p = points[dots ? end : size_t(shape.edges[end])];
        if (end % 2 == 0)
            m_lend->begin(false, dots);
        // An edge that passes behind the lens ends there, as it is drawn.
        const SheetPoint &far = points[dots ? end : size_t(shape.edges[end ^ 1])];
        m_lend->add(view.shows(p) ? view.project(p)
                    : !dots && view.shows(far) ? view.project(view.cut(far, p))
                                               : Point{view.x, view.y, 0, 0, 0, 0},
                    dots ? view.dotHalf(halfWidth, p.z) : halfWidth);
    }
}

// Every corner as the camera sees it, before perspective, and the level of
// the sound it read. Returns the camera.
Brush::SheetView Engine::placeMesh(const Block &layer, const mesh::Geometry &g, Bins &hearing,
                                    std::vector<SheetPoint> &points, std::vector<float> &levels) {
    auto &V = m_on.scene->p.vars.values;
    Bins::Settings reading;
    reading.count = countFrom(layer.num("bins", V), 8, 128);
    reading.low = layer.num("low", V);
    reading.high = layer.num("high", V);
    reading.tilt = layer.num("tilt", V);
    reading.smooth = layer.num("smooth", V);
    reading.fade = layer.num("fade", V);
    const std::vector<float> &live = hearing.update(m_audio, reading, m_dt);
    const bool around = layer.choice("map") == "around";
    const float radius = float(layer.num("radius", V)), height = float(layer.num("height", V));
    const float alpha = float(layer.num("alpha", V));
    const Turn turn(float(layer.num("yaw", V)), float(layer.num("pitch", V)), float(layer.num("roll", V)));
    const ColorSpec *color = layer.color("color");
    const expr::Program *code = layer.program("point");
    SheetView view{std::max(0.2f, float(layer.num("distance", V))), float(layer.num("size", V)),
                   float(layer.num("x", V)), float(layer.num("y", V)), clampTo(float(layer.num("fog", V)), 0.f, 1.f),
                   0, 0};

    const int n = g.count(), bins = int(live.size());
    points.resize(size_t(n));
    levels.resize(size_t(n));
    float nearest = 1e9f, farthest = -1e9f;
    static thread_local PointRun run;
    using L = PointRun;
    beginPoints(run, {L::T, L::I, L::V}, {L::X, L::Y, L::Z, L::R, L::G, L::B, L::A}, color, code);
    for (int from = 0; from < n; from += L::Most) {
        const int count = std::min(n - from, int(L::Most));
        for (int j = 0; j < count; ++j) {
            const int k = from + j;
            const float t = around ? g.around[size_t(k)] : g.height[size_t(k)];
            const float at = t * float(bins - 1);
            const int below = std::min(int(at), bins - 2);
            const float value = live[size_t(below)] + (live[size_t(below + 1)] - live[size_t(below)]) * (at - float(below));
            levels[size_t(k)] = value;
            run.lanes[L::T][j] = t;
            run.lanes[L::I][j] = n > 1 ? double(k) / (n - 1) : 0.0;
            run.lanes[L::V][j] = value;
            for (int c = 0; c < 3; ++c)
                run.lanes[L::X + c][j] = g.place[size_t(k * 3 + c)] * radius + g.normal[size_t(k * 3 + c)] * height * value;
            run.lanes[L::A][j] = alpha;
        }
        workOut(run, count);
        for (int j = 0; j < count; ++j) {
            const SheetPoint point = pointOf(run, j, turn);
            points[size_t(from + j)] = point;
            nearest = std::min(nearest, point.z);
            farthest = std::max(farthest, point.z);
        }
    }
    view.nearest = nearest;
    view.span = std::max(farthest - nearest, 1e-4f);
    return view;
}

// Whether sparks with depth pass behind this layer: it paints its faces over
// what is there, and there are such sparks.
bool Engine::hidesSparks(const Block &layer) const {
    return m_on.scene->covers && layer.flag("solid", m_on.scene->p.vars.values) && layer.choice("blend") == "over";
}

// Notes where a face of a solid layer is, so that sparks with depth can pass
// behind it. The smaller it is drawn, the shallower it is.
void Engine::coverSparks(const SheetPoint &a, const SheetPoint &b, const SheetPoint &c, const SheetView &view) {
    for (const SheetPoint *p : {&a, &b, &c})
        if (view.size <= 0 || !view.shows(*p) || p->a <= 0)
            return;
    const auto corner = [&](const SheetPoint &p) {
        const Point on = view.project(p);
        return Cover::Corner{on.x / m_aspect, on.y, p.z * view.size};
    };
    m_on.scene->cover.add(corner(a), corner(b), corner(c), view.distance * view.size);
}

// Through a change the new preset takes over the old one's sparks: first layer
// to first layer, and so on.
void Engine::handOverSparks(float share) {
    for (size_t i = 0; i < m_morph.partner.size() && i < m_scene->layers.size(); ++i) {
        const int from = m_morph.partner[i];
        if (from < 0 || m_scene->p.layers.at(qsizetype(i)).type != "particles" || !m_old->layers[size_t(from)].passing ||
            !m_old->p.layers.at(from).flag("enabled", m_old->p.vars.values))
            continue;
        Sparks::handOver(m_old->layers[size_t(from)].particles, m_scene->layers[i].particles, share, m_dice);
    }
}

// Sparks. Besides flying on their own they can be born where the sound is
// loud, ride the flow of the feedback so they move with the picture, follow a
// slowly changing field of currents, or be pulled to and swung around a point.
void Engine::drawParticles(const Block &layer, LayerState &state) {
    auto &V = m_on.scene->p.vars.values;
    const auto num = [&](const char *key) { return float(layer.num(key, V)); };
    const size_t limit = size_t(countFrom(layer.num("count", V), 16, Sparks::Most));
    // Braces work these out in order, so formulas roll the dice in order.
    Sparks s{num("x"), num("y"), num("area"), num("speed"), num("angle"), num("spread"), num("gravity"),
             num("drag"), std::max(0.05f, num("life")), num("flow"), num("field"), num("fieldScale"),
             num("fieldSpeed"), num("pull"), num("swirl"), num("streak"),
             clampTo(num("size"), 0.f, 60.f) / 1080.f, num("alpha"), std::max(0.f, num("depth")),
             clampTo(num("fog"), 0.f, 1.f), layer.choice("emit"), layer.choice("edge"),
             Turn(num("yaw"), num("pitch"), num("roll")),
             SheetView{std::max(0.2f, num("distance")), 1, 0, 0, 0, 0, 1}, m_aspect};
    s.view.x = s.x;
    s.view.y = s.y;
    s.land(state.particles, m_old ? (1 - m_blend) / m_blendRate : 0, m_dice);
    // A layer whose sparks go over to another fades by having fewer.
    double rate = std::max(0.0, layer.num("rate", V));
    if (state.passing)
        rate *= std::exchange(m_brush.alpha, 1.f);
    // The new preset's own fade in one by one, as those it takes over are there
    // already.
    const float shown = m_on.scene == m_scene.get() ? std::exchange(m_brush.alpha, 1.f) : 1;

    // A visitor may have no wave, bars or shape of its own to be born at: it
    // borrows the preset's.
    const bool fromBars = s.origin == "bars", fromShape = s.origin == "shape";
    const auto spotsIn = [&](const Scene &scene) -> const std::vector<Spot> & {
        return fromBars ? scene.barSpots : fromShape ? scene.shapeSpots : scene.waveSpots;
    };
    const std::vector<Spot> &spots = !spotsIn(*m_on.scene).empty() ? spotsIn(*m_on.scene) : spotsIn(flowing());
    const bool nowhere = (s.origin == "wave" || fromBars || fromShape) && spots.empty();

    // Those taken over leave the layer as much room for its own.
    size_t own = size_t(std::count_if(state.particles.begin(), state.particles.end(),
                                      [](const Spark &p) { return !p.guest; }));
    state.owed += rate * m_dt;
    int born = 0;
    while (state.owed >= 1 && born++ < 400) {
        state.owed -= 1;
        if (own < limit && !nowhere) {
            state.particles.push_back(s.born(spots, m_dice));
            ++own;
        }
    }
    state.owed = std::min(state.owed, 400.0);

    s.move(state.particles, float(m_dt), m_on.scene->time);
    drawSparks(s, layer, state.particles, shown);
}

void Engine::drawSparks(const Sparks &s, const Block &layer, std::vector<Spark> &sparks, float shown) {
    static thread_local std::vector<Sparks::Seen> seen;
    seen.clear();
    static thread_local PointRun run;
    using L = PointRun;
    static_assert(L::Most == Sparks::Run);
    beginPoints(run, {L::T, L::I, L::V, L::R, L::G, L::B}, {}, layer.color("color"), nullptr);
    const Sparks::Flow flow = [this](float *x, float *y, int count) { flowAt(flowing(), x, y, count); };
    for (size_t from = 0; from < sparks.size(); from += L::Most) {
        const int count = int(std::min(sparks.size() - from, size_t(L::Most)));
        Spark *const some = &sparks[from];
        s.carry(some, count, flow);
        for (int k = 0; k < count; ++k) {
            const Spark &p = some[k];
            run.lanes[L::T][k] = p.age / p.life;
            run.lanes[L::I][k] = p.seed;
            run.lanes[L::V][k] = std::sqrt(p.vx * p.vx + p.vy * p.vy + p.vz * p.vz);
            run.lanes[L::R][k] = p.r;
            run.lanes[L::G][k] = p.g;
            run.lanes[L::B][k] = p.b;
        }
        workOut(run, count);
        for (int k = 0; k < count; ++k) {
            const float rgb[3] = {float(run.lanes[L::R][k]), float(run.lanes[L::G][k]), float(run.lanes[L::B][k])};
            s.draw(some[k], rgb, shown, m_old && some[k].turning ? m_step : 1, m_brush, seen);
        }
    }
    s.paint(seen, layer.choice("blend") == "over", m_brush, m_on.scene->cover);
}

// A grid of strokes, each pointing where the picture at its foot is being
// carried: the flow itself, made visible, as motion vectors.
void Engine::drawVectors(const Block &layer) {
    auto &V = m_on.scene->p.vars.values;
    const int cols = countFrom(layer.num("cols", V), 2, 64), rows = countFrom(layer.num("rows", V), 2, 48);
    const float length = float(layer.num("length", V)), alpha = float(layer.num("alpha", V));
    const float halfWidth = clampTo(float(layer.num("thickness", V)), 0.f, 24.f) / 1080.f;
    const bool dots = layer.flag("dots", V);
    const ColorSpec *color = layer.color("color");
    Scene &host = flowing();
    const float cellX = 2 * m_aspect / float(cols), cellY = 2.f / float(rows);
    const float longest = 1.6f * std::max(cellX, cellY);
    static thread_local PointRun run;
    using L = PointRun;
    static_assert(L::Most >= 64, "a row is worked out in one go");
    beginPoints(run, {L::T, L::I, L::V, L::X, L::Y}, {}, color, nullptr);
    float dx[L::Most], dy[L::Most], reach[L::Most];
    if (m_lend)
        m_lend->whole = m_lendWhole && halfWidth > 0;
    for (int row = 0; row < rows; ++row) {
        const float y = -1 + (float(row) + 0.5f) * cellY;
        for (int col = 0; col < cols; ++col) {
            dx[col] = -m_aspect + (float(col) + 0.5f) * cellX;
            dy[col] = y;
        }
        flowAt(host, dx, dy, cols);
        for (int col = 0; col < cols; ++col) {
            const float x = -m_aspect + (float(col) + 0.5f) * cellX;
            // One frame's movement is tiny; twelve sixtieths of a second of it
            // make a stroke. The flow comes scaled to the frame's length, so
            // a stroke is as long at 240 frames a second as at 60.
            const float frames = 12 * length / std::max(float(m_trailDt * 60.0), 0.05f);
            dx[col] = (dx[col] - x) * frames;
            dy[col] = (dy[col] - y) * frames;
            reach[col] = std::sqrt(dx[col] * dx[col] + dy[col] * dy[col]);
            if (reach[col] > longest) {
                dx[col] *= longest / reach[col];
                dy[col] *= longest / reach[col];
            }
            run.lanes[L::T][col] = double(col) / (cols - 1);
            run.lanes[L::I][col] = double(row) / (rows - 1);
            run.lanes[L::V][col] = double(reach[col]) / std::max(0.01, double(length)) * 5;
            run.lanes[L::X][col] = x;
            run.lanes[L::Y][col] = y;
        }
        workOut(run, cols);
        for (int col = 0; col < cols; ++col) {
            const auto lane = [&](L::Lane n) { return float(run.lanes[n][col]); };
            // A stroke comes up from nothing at its foot; a dot is all foot.
            const bool dot = dots || reach[col] < 2.f / float(m_height);
            const float half = dot ? halfWidth * 1.4f : halfWidth;
            const Point foot{lane(L::X), y, lane(L::R), lane(L::G), lane(L::B), dot ? alpha : 0};
            Point tip = foot;
            tip.x += dx[col];
            tip.y += dy[col];
            tip.a = dot ? 0 : alpha;
            if (m_lend) {
                m_lend->begin(false, dot);
                m_lend->add(foot, half);
                m_lend->add(tip, half);
            }
            if (m_lend && m_lend->whole)
                continue;
            if (dot) {
                m_brush.dot(foot, half);
            } else {
                m_points = {foot, tip};
                m_brush.polyline(m_points, false, half);
            }
        }
    }
}

// A soft dark spot in the middle, every frame. A zoom keeps feeding the
// centre of the picture into itself, and this keeps it from burning white.
void Engine::darkenCenter() {
    const float centre[4] = {0, 0, 0, 3.f / 32.f}, rim[4] = {0, 0, 0, 0};
    const int sides = 16;
    const float radius = 0.06f;
    for (int k = 0; k < sides; ++k) {
        const float a = float(k) / sides * Tau, b = float(k + 1) / sides * Tau;
        m_brush.vertex(0, 0, centre, 0, 0);
        m_brush.vertex(radius * std::cos(a), radius * std::sin(a), rim, 0, 0);
        m_brush.vertex(radius * std::cos(b), radius * std::sin(b), rim, 0, 0);
    }
    flush(Blend::Over);
}
