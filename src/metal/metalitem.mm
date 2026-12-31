#include "metalitem.h"

#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>

// One picture, drawn anew each frame. The engine draws on Qt's own queue,
// just before Qt hands its frame over, and Metal keeps the order on a queue:
// Qt's frame reads the picture after the engine has drawn it, and the engine
// draws the next one after Qt's frame has read this.
class MetalNode : public QSGSimpleTextureNode {
public:
    MetalNode(QQuickWindow *window, const MetalItem *item) : m_window(window) {
        if (!m_context.create(resource(QSGRendererInterface::DeviceResource),
                              resource(QSGRendererInterface::CommandQueueResource)))
            return;
        m_context.makeCurrent(nullptr);
        m_renderer.reset(item->createRenderer());
        QObject::connect(window, &QQuickWindow::beforeRendering, &m_here, [this] { render(); }, Qt::DirectConnection);
    }
    ~MetalNode() override {
        m_context.makeCurrent(nullptr);
        m_shown.reset();
        m_renderer.reset();
    }
    bool ok() const { return bool(m_renderer); }

    // With the window's thread paused.
    void synchronize(MetalItem *item, const QSize &size, bool mirrored) {
        m_context.makeCurrent(nullptr);
        MetalFramebuffer *target = m_renderer->framebufferObject();
        if (!target || target->size() != size) {
            m_renderer->m_target.reset(m_renderer->createFramebufferObject(size));
            m_picture = (__bridge id<MTLTexture>)m_context.texture(m_renderer->framebufferObject()->texture());
            std::unique_ptr<QSGTexture> shown(QNativeInterface::QSGMetalTexture::fromNative(
                m_picture, m_window, size, QQuickWindow::TextureHasAlphaChannel));
            setTexture(shown.get());
            m_shown = std::move(shown);
        }
        setTextureCoordinatesTransform(mirrored ? MirrorVertically : NoTransform);
        setRect(item->boundingRect());
        markDirty(DirtyMaterial);
        m_renderer->synchronize(item);
        m_due = true;
    }

private:
    void *resource(QSGRendererInterface::Resource which) const {
        return m_window->rendererInterface()->getResource(m_window, which);
    }

    void render() {
        // Qt's frames don't hold on to what they use, so each keeps the
        // picture it reads until the graphics card is done with it.
        id<MTLTexture> read = m_picture;
        [(__bridge id<MTLCommandBuffer>)resource(QSGRendererInterface::CommandListResource)
            addCompletedHandler:^(id<MTLCommandBuffer>) { (void)read; }];
        if (!m_due)
            return;
        m_due = false;
        m_context.makeCurrent(nullptr);
        m_renderer->render();
        MetalFunctions::glFlush();
    }

    QQuickWindow *m_window;
    MetalContext m_context;
    std::unique_ptr<MetalItem::Renderer> m_renderer;
    id<MTLTexture> m_picture = nil;
    std::unique_ptr<QSGTexture> m_shown;
    bool m_due = false;
    QObject m_here; // Goes first, and with it the connection.
};

// Behind a window with a title bar macOS paints its own gray, however clear
// the window's color, and glass showed that instead of the desktop.
static void matchBackground(QQuickWindow *window) {
    if (QGuiApplication::platformName() != "cocoa" || !window->handle())
        return;
    NSView *view = (__bridge NSView *)reinterpret_cast<void *>(window->winId());
    const bool clear = window->color().alpha() == 0;
    view.window.backgroundColor = clear ? NSColor.clearColor : NSColor.windowBackgroundColor;
    // The bar was painted by that too, and stays as it is without glass.
    NSView *bar = [view.window standardWindowButton:NSWindowCloseButton].superview;
    bar.wantsLayer = YES;
    [view.window.effectiveAppearance performAsCurrentDrawingAppearance:^{
        bar.layer.backgroundColor = clear ? NSColor.windowBackgroundColor.CGColor : nil;
    }];
}

void MetalItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change != ItemSceneChange || !data.window)
        return;
    // Later, as macOS has no window yet while this one is being made.
    const auto match = [window = data.window] { matchBackground(window); };
    connect(data.window, &QQuickWindow::colorChanged, data.window, match, Qt::QueuedConnection);
    QMetaObject::invokeMethod(data.window, match, Qt::QueuedConnection);
}

QSGNode *MetalItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = static_cast<MetalNode *>(old);
    const QSize pixels = (size() * window()->effectiveDevicePixelRatio()).toSize();
    // Qt's own drawing without a graphics card has no picture to share.
    if (pixels.isEmpty() || window()->rendererInterface()->graphicsApi() != QSGRendererInterface::Metal) {
        delete node;
        return nullptr;
    }
    if (!node)
        node = new MetalNode(window(), this);
    if (!node->ok()) {
        delete node;
        return nullptr;
    }
    node->synchronize(this, pixels, m_mirrored);
    return node;
}
