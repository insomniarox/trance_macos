#import <Metal/Metal.h>
int main() { id<MTLDevice> d = MTLCreateSystemDefaultDevice(); printf("Metal: %s\n", d ? d.name.UTF8String : "none"); }
