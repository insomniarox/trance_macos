// TEMPORARY. Draws next to nothing, over and over, until the file named is
// there, and says when Metal reports an error: does the card hang by itself?
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <algorithm>
#include <atomic>
#include <unistd.h>

int main(int, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    id<MTLCommandQueue> queue = [device newCommandQueue];
    NSString *text = @R"(#include <metal_stdlib>
using namespace metal;
vertex float4 over(uint i [[vertex_id]]) { return float4(float((i << 1) & 2) * 2.0 - 1.0, float(i & 2) * 2.0 - 1.0, 0.0, 1.0); }
fragment float4 fade(float4 at [[position]], texture2d<float> from [[texture(0)]]) { return from.read(uint2(at.xy)) * 0.99 + 0.001; }
)";
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:text options:nil error:&error];
    MTLRenderPipelineDescriptor *wanted = [MTLRenderPipelineDescriptor new];
    wanted.vertexFunction = [library newFunctionWithName:@"over"];
    wanted.fragmentFunction = [library newFunctionWithName:@"fade"];
    wanted.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
    id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:wanted error:&error];
    MTLTextureDescriptor *size = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:64 height:64 mipmapped:NO];
    size.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    size.storageMode = MTLStorageModePrivate;
    id<MTLTexture> pictures[2] = {[device newTextureWithDescriptor:size], [device newTextureWithDescriptor:size]};
    if (!pipeline || !pictures[1])
        return 2;
    dispatch_semaphore_t flying = dispatch_semaphore_create(3);
    static std::atomic<int> hangs{0}, others{0};
    static std::atomic<double> longest{0};
    const double start = CFAbsoluteTimeGetCurrent();
    int sent = 0;
    for (; access(argv[1], F_OK) != 0; ++sent) @autoreleasepool {
        dispatch_semaphore_wait(flying, DISPATCH_TIME_FOREVER);
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        for (int i = 0; i < 64; ++i) {
            MTLRenderPassDescriptor *into = [MTLRenderPassDescriptor renderPassDescriptor];
            into.colorAttachments[0].texture = pictures[i & 1];
            into.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            into.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> pass = [commands renderCommandEncoderWithDescriptor:into];
            [pass setRenderPipelineState:pipeline];
            [pass setFragmentTexture:pictures[~i & 1] atIndex:0];
            [pass drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [pass endEncoding];
        }
        [commands addCompletedHandler:^(id<MTLCommandBuffer> done) {
            longest = std::max(longest.load(), done.GPUEndTime - done.GPUStartTime);
            if (done.error) {
                ++(done.error.code == MTLCommandBufferErrorTimeout ? hangs : others);
                printf("  after %.1f s: %s\n", CFAbsoluteTimeGetCurrent() - start, done.error.localizedDescription.UTF8String);
            }
            dispatch_semaphore_signal(flying);
        }];
        [commands commit];
        usleep(2000);
    }
    printf("control: %d sent in %.0f s, hangs %d, other errors %d, longest %.0f ms\n", sent, CFAbsoluteTimeGetCurrent() - start, hangs.load(), others.load(), longest.load() * 1000);
}
