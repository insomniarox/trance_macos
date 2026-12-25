// SPIKE: does this machine's graphics card stand still for one thread while
// another only builds a shader? Metal alone: no Qt, no ANGLE. One thread
// has a tiny job done over and over and times each; another builds shaders.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

static double now() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct Span {
    int kind;
    double from, to;
};

// New every time, or macOS has it ready from the last.
static NSString *shader() {
    NSMutableString *s = [NSMutableString stringWithString:@"#include <metal_stdlib>\nusing namespace metal;\n"
        "struct V { float4 p [[position]]; float2 uv; };\n"
        "vertex V v(uint i [[vertex_id]]) { V o; float2 q = float2((i << 1) & 2, i & 2); o.uv = q; o.p = float4(q * 2 - 1, 0, 1); return o; }\n"
        "fragment float4 f(V in [[stage_in]]) { float3 c = float3(in.uv, 0.5);\n"];
    for (int i = 0; i < 150; ++i)
        [s appendFormat:@"c = sin(c * %f + c.yzx * %f) + (c.x > %f ? cos(c.zxy * %f) : exp(-abs(c)));\n", 1 + drand48(), drand48(), drand48(), 1 + drand48()];
    [s appendString:@"return float4(c, 1); }\n"];
    return s;
}

int main() {
    @autoreleasepool {
        srand48(long(now()));
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        printf("%s\n", device.name.UTF8String);
        std::atomic<bool> quit{false};
        std::vector<Span> jobs, builds;
        std::thread steady([&] {
            id<MTLCommandQueue> queue = [device newCommandQueue];
            id<MTLBuffer> buffer = [device newBufferWithLength:1024 options:MTLResourceStorageModePrivate];
            while (!quit) {
                @autoreleasepool {
                    const double from = now();
                    id<MTLCommandBuffer> commands = [queue commandBuffer];
                    id<MTLBlitCommandEncoder> fill = [commands blitCommandEncoder];
                    [fill fillBuffer:buffer range:NSMakeRange(0, 1024) value:1];
                    [fill endEncoding];
                    [commands commit];
                    [commands waitUntilCompleted];
                    jobs.push_back({0, from, now()});
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
            }
        });
        const auto during = [&](int kind, auto what) {
            const double from = now();
            what();
            builds.push_back({kind, from, now()});
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
        };
        id<MTLCommandQueue> queue = [device newCommandQueue];
        MTLTextureDescriptor *flat = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:4 mipmapped:NO];
        flat.usage = MTLTextureUsageRenderTarget;
        flat.storageMode = MTLStorageModePrivate;
        id<MTLTexture> target = [device newTextureWithDescriptor:flat];
        for (int i = 0; i < 8; ++i) {
            @autoreleasepool {
                during(0, [] { std::this_thread::sleep_for(std::chrono::milliseconds(200)); });
                NSString *text = shader();
                id<MTLLibrary> library = nil;
                id<MTLRenderPipelineState> pipeline = nil;
                during(1, [&] {
                    NSError *error = nil;
                    library = [device newLibraryWithSource:text options:nil error:&error];
                    if (!library) {
                        printf("%s\n", error.description.UTF8String);
                        exit(1);
                    }
                });
                MTLRenderPipelineDescriptor *what = [MTLRenderPipelineDescriptor new];
                what.vertexFunction = [library newFunctionWithName:@"v"];
                what.fragmentFunction = [library newFunctionWithName:@"f"];
                what.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
                during(2, [&] { pipeline = [device newRenderPipelineStateWithDescriptor:what error:nil]; });
                during(3, [&] {
                    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
                    pass.colorAttachments[0].texture = target;
                    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
                    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
                    id<MTLCommandBuffer> commands = [queue commandBuffer];
                    id<MTLRenderCommandEncoder> draw = [commands renderCommandEncoderWithDescriptor:pass];
                    [draw setRenderPipelineState:pipeline];
                    [draw drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                    [draw endEncoding];
                    [commands commit];
                    [commands waitUntilCompleted];
                });
            }
        }
        quit = true;
        steady.join();
        const char *names[] = {"nothing", "reading the source", "building the pipeline", "the first draw"};
        for (int kind = 0; kind < 4; ++kind) {
            printf("while the other thread is at %s:\n   ", names[kind]);
            for (const Span &build : builds) {
                if (build.kind != kind)
                    continue;
                double worst = 0;
                for (const Span &job : jobs)
                    if (job.from < build.to && job.to > build.from)
                        worst = std::max(worst, job.to - job.from);
                printf(" %.0f ms, tiny job at worst %.1f;", build.to - build.from, worst);
            }
            printf("\n");
        }
    }
}
