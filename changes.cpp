// Shows the app's own picture in a window, changes the preset every two and a
// half seconds, and says how long the window went without a new frame.
//   changes <width>x<height>|full <preset>...
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QQuickWindow>
#include <QScreen>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <vector>

#include "app.h"
#include "settings.h"
#include "show.h"
#include "theme.h"
#include "visualizeritem.h"

static void say(const char *what, std::vector<double> v, double refresh)
{
    if (v.empty())
        return;
    std::sort(v.begin(), v.end());
    const auto at = [&](double p) { return v[std::min(v.size() - 1, size_t(p * double(v.size())))]; };
    const auto missed = std::count_if(v.begin(), v.end(), [&](double ms) { return ms > 1.5 * refresh; });
    printf("  %-22s middle %6.2f  99th %6.2f  worst %6.2f ms, %d of %d frames late\n", what, at(.5), at(.99), v.back(),
           int(missed), int(v.size()));
}

int main(int argc, char **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication qt(argc, argv);
    Q_INIT_RESOURCE(resources);
    QStringList names = qt.arguments().mid(2);
    if (names.isEmpty())
        return 2;
    QSurfaceFormat format;
    format.setAlphaBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Metal);
    QTemporaryDir dir;
    Theme theme(dir.path(), nullptr, dir.path());
    App app(dir.path(), false);
    app.setTheme(&theme);
    app.settings().setVisitors(0);
    VisualizerItem::setShow(&app.show());
    QOffscreenSurface surface;
    surface.setFormat(format);
    surface.create();
    VisualizerItem::setBuildSurface(&surface);
    if (!app.show().select(names[0]))
        qFatal("no preset %s", qPrintable(names[0]));

    int failed = 0;
    {
        QQuickWindow window;
        window.setColor(Qt::black);
        auto *picture = new VisualizerItem(window.contentItem());
        const auto fit = [&] { picture->setSize(window.size()); };
        QObject::connect(&window, &QQuickWindow::widthChanged, picture, fit);
        QObject::connect(&window, &QQuickWindow::heightChanged, picture, fit);
        const QStringList size = qt.arguments()[1].split('x');
        window.resize(size.size() == 2 ? QSize(size[0].toInt(), size[1].toInt()) : QSize(1280, 720));
        fit();
        size.size() == 2 ? window.show() : window.showFullScreen();
        window.raise();
        window.requestActivate();

        QElapsedTimer clock;
        clock.start();
        std::mutex lock;
        std::vector<double> frames, changes; // when, in ms
        std::vector<QString> to;
        QObject::connect(&window, &QQuickWindow::frameSwapped, &window, [&] {
            const double now = double(clock.nsecsElapsed()) / 1e6;
            std::lock_guard<std::mutex> held(lock);
            frames.push_back(now);
        }, Qt::DirectConnection);
        QTimer next;
        size_t at = 1;
        QObject::connect(&next, &QTimer::timeout, &window, [&] {
            if (at > size_t(names.size())) {
                qt.quit();
                return;
            }
            const QString name = names[int(at++ % size_t(names.size()))];
            changes.push_back(double(clock.nsecsElapsed()) / 1e6);
            to.push_back(name);
            if (!app.show().select(name))
                printf("  no preset %s\n", qPrintable(name)), ++failed;
        });
        // Full screen slides in for a second or so.
        QTimer::singleShot(4000, &window, [&] { next.start(2500); });
        qt.exec();

        const double refresh = 1000 / std::max(1.0, window.screen()->refreshRate());
        printf("  %s\n", qPrintable(picture->graphics()));
        printf("  window %d x %d pixels, picture %d x %d, screen %.0f Hz\n", picture->pixelWidth(), picture->pixelHeight(),
               picture->pictureWidth(), picture->pictureHeight(), window.screen()->refreshRate());
        std::vector<double> steady, changing, worst(changes.size(), 0);
        for (size_t i = 1; i < frames.size(); ++i) {
            if (changes.empty() || frames[i] < changes[0])
                continue;
            const size_t c = size_t(std::upper_bound(changes.begin(), changes.end(), frames[i]) - changes.begin()) - 1;
            const double ms = frames[i] - frames[i - 1];
            (frames[i] - changes[c] < 1300 ? changing : steady).push_back(ms);
            worst[c] = std::max(worst[c], ms);
        }
        say("between changes", steady, refresh);
        say("1.3 s after a change", changing, refresh);
        printf("  longest stop at each change, ms:");
        for (size_t c = 0; c < worst.size(); ++c)
            printf(" %s %.0f", qPrintable(to[c]), worst[c]);
        printf("\n");
        failed += steady.empty();
    }
    return failed;
}
