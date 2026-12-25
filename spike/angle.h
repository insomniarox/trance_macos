#pragma once
// What the window needs of ANGLE beyond OpenGL: pictures that Metal and
// OpenGL ES both know, and a way to say when one has been drawn.
#import <Metal/Metal.h>
#include <QByteArray>
#include <cstdint>

namespace angle {
// ANGLE's own Metal device: a texture must come from it to be shared.
id<MTLDevice> device();
QByteArray extensions();

// A Metal texture as something OpenGL ES can draw to. The context must be
// current, for release() too.
struct Picture {
    id<MTLTexture> metal = nil;
    void *image = nullptr;
    unsigned texture = 0, fbo = 0;
    bool create(int width, int height);
    void release();
};

// Sets the event to the value once the graphics card has done everything
// asked of the current context so far, and hands that work over now.
bool signalWhenDrawn(id<MTLSharedEvent> event, uint64_t value);
}
