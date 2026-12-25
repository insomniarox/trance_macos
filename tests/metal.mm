// The picture's way into Qt's window on macOS, which other systems don't have.
#include "tests.h"

#import <Metal/Metal.h>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <thread>

#include "angle/angleitem.h"

namespace {

// Its picture is one color all over, another every frame. ANGLE is held up
// at the gate before it draws, on the graphics card.
struct Colors : AngleItem {
    struct Drawing : Renderer {
        AngleFramebuffer *createFramebufferObject(const QSize &size) override { return new AngleFramebuffer(size); }
        void synchronize(AngleItem *item) override { from = static_cast<Colors *>(item); }
        void render() override
        {
            // From ANGLE's headers.
            constexpr unsigned MetalSharedEvent = 0x34D8;
            constexpr intptr_t Event = 0x34D9, ValueLow = 0x34DA, Condition = 0x30F8, Signaled = 0x34DC, None = 0x3038;
            const intptr_t open[] = {Event, reinterpret_cast<intptr_t>((__bridge void *)from->gate), ValueLow, from->number,
                                     Condition, Signaled, None};
            const auto create = reinterpret_cast<void *(*)(void *, unsigned, const intptr_t *)>(angle::function("eglCreateSync"));
            const auto wait = reinterpret_cast<unsigned (*)(void *, void *, int)>(angle::function("eglWaitSync"));
            const auto destroy = reinterpret_cast<unsigned (*)(void *, void *)>(angle::function("eglDestroySync"));
            void *sync = create(angle::display(), MetalSharedEvent, open);
            from->held += sync && wait(angle::display(), sync, 0);
            if (sync)
                destroy(angle::display(), sync);
            const QColor color = from->color();
            AngleFunctions::glBindFramebuffer(GL_FRAMEBUFFER, framebufferObject()->handle());
            AngleFunctions::glClearColor(color.redF(), color.greenF(), color.blueF(), 1);
            AngleFunctions::glClear(GL_COLOR_BUFFER_BIT);
        }
        Colors *from = nullptr;
    };
    Renderer *createRenderer() const override { return new Drawing; }
    QColor color() const { return QColor(number * 10, 255 - number * 10, number * 90 % 256); }

    id<MTLSharedEvent> gate = nil;
    int number = 0, held = 0;
};

} // namespace

// What the window shows is the frame just drawn, whole, though ANGLE and Qt
// each hand the graphics card their own work and nothing on the processor
// waits. ANGLE is made to draw only once Qt's frame has long been handed over,
// so a frame that doesn't wait for it shows an older picture every time.
void TranceTests::windowShowsTheFrameJustDrawn()
{
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Metal);
    QQuickRenderControl control;
    QQuickWindow window(&control);
    window.setColor(Qt::black);
    window.resize(64, 64);
    QVERIFY(control.initialize());
    id<MTLDevice> device =
        (__bridge id<MTLDevice>)window.rendererInterface()->getResource(&window, QSGRendererInterface::DeviceResource);
    QVERIFY(device);
    MTLTextureDescriptor *wanted = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                      width:64
                                                                                     height:64
                                                                                  mipmapped:NO];
    wanted.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    wanted.storageMode = MTLStorageModeShared;
    id<MTLTexture> screen = [device newTextureWithDescriptor:wanted];
    QVERIFY(screen);
    window.setRenderTarget(QQuickRenderTarget::fromMetalTexture((MTLTexture *)screen, QSize(64, 64)));

    auto *item = new Colors;
    item->setParent(window.contentItem());
    item->setParentItem(window.contentItem());
    item->gate = [device newSharedEvent];
    QStringList wrong;
    for (int number = 1; number <= 20; ++number) {
        // A new size makes new pictures, halfway through.
        item->setSize(number <= 10 ? QSizeF(64, 64) : QSizeF(80, 72));
        item->number = number;
        item->update();
        std::thread open([gate = item->gate, number] {
            QThread::msleep(50);
            gate.signaledValue = uint64_t(number);
        });
        control.polishItems();
        control.beginFrame();
        control.sync();
        control.render();
        control.endFrame(); // Returns once the graphics card is done.
        open.join();
        const QColor color = item->color();
        for (const int at : {2, 32, 61}) {
            uint8_t seen[4] = {};
            [screen getBytes:seen bytesPerRow:4 fromRegion:MTLRegionMake2D(NSUInteger(at), NSUInteger(at), 1, 1) mipmapLevel:0];
            if (std::abs(seen[0] - color.red()) > 1 || std::abs(seen[1] - color.green()) > 1 || std::abs(seen[2] - color.blue()) > 1)
                wrong << QString("frame %1 at %2: %3 %4 %5").arg(number).arg(at).arg(seen[0]).arg(seen[1]).arg(seen[2]);
        }
    }
    QCOMPARE(item->held, 20);
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("; ")));
}
