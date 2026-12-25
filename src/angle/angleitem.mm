#include "angleitem.h"

#import <Metal/Metal.h>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <array>
#include <memory>

namespace {

// From ANGLE's headers.
constexpr unsigned EglMetalTexture = 0x34A7, EglSyncMetalSharedEvent = 0x34D8;
constexpr intptr_t EglSyncEvent = 0x34D9, EglSyncValueLow = 0x34DA, EglSyncValueHigh = 0x34DB, EglNone = 0x3038;

template <class F> F eglFunction(const char *name) { return reinterpret_cast<F>(angle::function(name)); }

// One of the pictures drawn in turn: a Metal texture that the framebuffer
// draws to and Qt's texture shows.
struct Picture {
    id<MTLTexture> metal = nil;
    void *image = nullptr;
    std::unique_ptr<AngleFramebuffer> target;
    std::unique_ptr<QSGTexture> shown;

    // Gives the framebuffer's texture this Metal one for its pixels.
    bool share(id<MTLDevice> device, QQuickWindow *window) {
        const QSize size = target->size();
        MTLTextureDescriptor *wanted = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                          width:NSUInteger(size.width())
                                                                                         height:NSUInteger(size.height())
                                                                                      mipmapped:NO];
        wanted.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        wanted.storageMode = MTLStorageModePrivate;
        metal = [device newTextureWithDescriptor:wanted];
        if (!metal)
            return false;
        const int none[] = {int(EglNone)};
        image = eglFunction<void *(*)(void *, void *, unsigned, void *, const int *)>("eglCreateImageKHR")(
            angle::display(), nullptr, EglMetalTexture, (__bridge void *)metal, none);
        if (!image)
            return false;
        using GL = AngleFunctions;
        GL::glBindTexture(GL_TEXTURE_2D, target->texture());
        eglFunction<void (*)(unsigned, void *)>("glEGLImageTargetTexture2DOES")(GL_TEXTURE_2D, image);
        GL::glBindTexture(GL_TEXTURE_2D, 0);
        GL::glBindFramebuffer(GL_FRAMEBUFFER, target->handle());
        GL::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->texture(), 0);
        if (GL::glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return false;
        shown.reset(QNativeInterface::QSGMetalTexture::fromNative(metal, window, size,
                                                                  QQuickWindow::TextureHasAlphaChannel));
        return bool(shown);
    }
    ~Picture() {
        shown.reset();
        target.reset();
        if (image)
            eglFunction<unsigned (*)(void *, void *)>("eglDestroyImageKHR")(angle::display(), image);
    }
};

} // namespace

// Three pictures in turn, as the graphics card may still be reading the last
// two for frames Qt has handed it. ANGLE and Qt have a queue of work each,
// which Metal runs side by side, so ANGLE sets an event when a picture is
// drawn and Qt's frame waits for it, both on the graphics card.
class AngleNode : public QSGSimpleTextureNode {
public:
    AngleNode(QQuickWindow *window, const AngleItem *item) : m_window(window) {
        if (!m_context.create() || !m_context.makeCurrent(nullptr))
            return;
        m_device = (__bridge id<MTLDevice>)window->rendererInterface()->getResource(window, QSGRendererInterface::DeviceResource);
        m_event = [m_device newSharedEvent];
        m_renderer.reset(item->createRenderer());
        QObject::connect(window, &QQuickWindow::beforeRendering, &m_here, [this] { render(); }, Qt::DirectConnection);
        QObject::connect(window, &QQuickWindow::afterRendering, &m_here, [this] { keep(); }, Qt::DirectConnection);
    }
    ~AngleNode() override {
        m_context.makeCurrent(nullptr);
        m_renderer.reset();
        for (auto &picture : m_pictures)
            picture.reset();
    }
    bool ok() const { return bool(m_renderer); }

    // With the window's thread paused.
    bool synchronize(AngleItem *item, const QSize &size, bool mirrored) {
        m_context.makeCurrent(nullptr);
        std::array<std::unique_ptr<Picture>, 3> old;
        if (size != m_size) {
            old = std::move(m_pictures);
            for (auto &picture : m_pictures) {
                picture = std::make_unique<Picture>();
                picture->target.reset(m_renderer->createFramebufferObject(size));
                if (!picture->share(m_device, m_window)) {
                    qWarning("Metal and ANGLE can't share a picture of %d x %d", size.width(), size.height());
                    return false;
                }
            }
            m_size = size;
        }
        m_at = (m_at + 1) % m_pictures.size();
        // The old ones go after this, which has let go of the last of them.
        setTexture(m_pictures[m_at]->shown.get());
        setTextureCoordinatesTransform(mirrored ? MirrorVertically : NoTransform);
        setRect(item->boundingRect());
        markDirty(DirtyMaterial);
        m_renderer->synchronize(item);
        m_due = true;
        return true;
    }

private:
    id<MTLCommandBuffer> frame() const {
        return (__bridge id<MTLCommandBuffer>)m_window->rendererInterface()->getResource(m_window, QSGRendererInterface::CommandListResource);
    }

    void render() {
        if (!m_due)
            return;
        m_due = false;
        m_context.makeCurrent(nullptr);
        m_renderer->m_target = m_pictures[m_at]->target.get();
        m_renderer->render();
        const intptr_t drawn[] = {EglSyncEvent, reinterpret_cast<intptr_t>((__bridge void *)m_event), EglSyncValueLow,
                                  intptr_t(++m_value & 0xFFFFFFFF), EglSyncValueHigh, intptr_t(m_value >> 32), EglNone};
        void *sync = eglFunction<void *(*)(void *, unsigned, const intptr_t *)>("eglCreateSync")(
            angle::display(), EglSyncMetalSharedEvent, drawn);
        if (!sync) {
            // Never set, the event would hold Qt's frame for good.
            AngleFunctions::glFinish();
            return;
        }
        AngleFunctions::glFlush();
        eglFunction<unsigned (*)(void *, void *)>("eglDestroySync")(angle::display(), sync);
        m_window->beginExternalCommands();
        [frame() encodeWaitForEvent:m_event value:m_value];
        m_window->endExternalCommands();
    }

    // Qt's frames don't hold on to what they use, so each keeps the picture
    // it reads until the graphics card is done with it.
    void keep() {
        if (!m_pictures[m_at])
            return;
        id<MTLTexture> read = m_pictures[m_at]->metal;
        id<MTLSharedEvent> event = m_event;
        [frame() addCompletedHandler:^(id<MTLCommandBuffer>) {
            (void)read;
            (void)event;
        }];
    }

    QQuickWindow *m_window;
    AngleContext m_context;
    id<MTLDevice> m_device = nil;
    id<MTLSharedEvent> m_event = nil;
    uint64_t m_value = 0;
    std::unique_ptr<AngleItem::Renderer> m_renderer;
    std::array<std::unique_ptr<Picture>, 3> m_pictures;
    size_t m_at = 0;
    QSize m_size;
    bool m_due = false;
    QObject m_here; // Goes first, and with it the connections.
};

QSGNode *AngleItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = static_cast<AngleNode *>(old);
    const QSize pixels = (size() * window()->effectiveDevicePixelRatio()).toSize();
    // Qt's own drawing without a graphics card has no pictures to share.
    if (pixels.isEmpty() || window()->rendererInterface()->graphicsApi() != QSGRendererInterface::Metal) {
        delete node;
        return nullptr;
    }
    if (!node)
        node = new AngleNode(window(), this);
    if (!node->ok() || !node->synchronize(this, pixels, m_mirrored)) {
        delete node;
        return nullptr;
    }
    return node;
}
