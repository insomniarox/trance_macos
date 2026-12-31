// trance — a music visualizer for Linux and Windows 11: feedback and
// flow, in the colors of your theme.

#include <QGuiApplication>
#include <QElapsedTimer>
#include <QIcon>
#include <QLockFile>
#include <QOffscreenSurface>
#include <QQmlApplicationEngine>
#include <QQmlEngineExtensionPlugin>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QThread>
#include <cstdio>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include "app.h"
#include "cli.h"
#include "desktop.h"
#include "nowplaying.h"
#include "remote.h"
#include "theme.h"
#include "visualizeritem.h"

// The window's QML module, which is in a static library (see CMakeLists.txt).
Q_IMPORT_QML_PLUGIN(TrancePlugin)

// Asking what a command that opens a window does opens none.
static bool asksForHelp(int argc, char *argv[]) {
    const QString option = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QString();
    return option == "--help" || option == "-h";
}

int main(int argc, char *argv[]) {
    // The presets and the rest of resources.qrc are in a static library,
    // which the linker leaves out unless something asks for them.
    Q_INIT_RESOURCE(resources);
    const QString command = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();

#ifdef Q_OS_WIN
    // What is printed is UTF-8, whatever the console was set to.
    SetConsoleOutputCP(CP_UTF8);
#endif

    // Commands that need no window run without a display. On Windows there
    // always is one, and Qt's stand-in for a display has no OpenGL there to
    // render and check with, so the real one is used and nothing is shown.
    if (isCliCommand(command) || asksForHelp(argc, argv)) {
#ifdef Q_OS_MACOS
        // As on Windows; and a command isn't an app with a place in the Dock.
        qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");
#elif !defined(Q_OS_WIN)
        qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
        QGuiApplication app(argc, argv);
        app.setApplicationName("trance");
        app.setApplicationVersion(TRANCE_VERSION);
        return runCli(app.arguments());
    }

    // The engine is plain OpenGL 3.3, so Qt Quick has to draw with OpenGL
    // too, and the window carries an alpha channel for glass mode.
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setAlphaBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
#ifdef Q_OS_MACOS
    // But for macOS, where both draw with Metal (see metal/metalgl.h).
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Metal);
#else
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    QQuickWindow::setDefaultAlphaBuffer(true);

    QGuiApplication app(argc, argv);
    app.setApplicationName("trance");
    app.setApplicationVersion(TRANCE_VERSION);

    // Matches the window to trance.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. On Windows the icon is in
    // the program itself, and its windows get it unasked.
    app.setDesktopFileName(desktop::AppId);
#ifndef Q_OS_WIN
    app.setWindowIcon(QIcon::fromTheme("trance"));
#endif

    QQuickStyle::setStyle("Material");

    QStringList arguments = app.arguments().mid(1);
    // The picture on the desktop, rather than the window.
    desktop::Session desktop;
    const bool onDesktop = desktop::Session::isCommand(arguments.value(0));
    if (onDesktop) {
        QString error;
        if (!desktop.begin(arguments, &error)) {
            fprintf(stderr, "%s\n", qPrintable(error));
            return 1;
        }
        arguments.clear();
    }
    if (!arguments.isEmpty() && arguments.first() == "open")
        arguments.removeFirst();
    if (!arguments.isEmpty() && arguments.first().startsWith('-')) {
        fprintf(stderr, "Unknown option %s\n\nUsage: trance <command> [options]\n\n%s\n", qPrintable(arguments.first()),
                qPrintable(cliSummary()));
        return 1;
    }

    // One window at a time: a second start hands what it was asked to open
    // to the window that is open, and goes. The lock is held until this one
    // closes; one left by a Trance that was killed is taken over. A window
    // that is closing still holds it a moment after it stops listening.
    QLockFile only(remote::lockPath());
    only.setStaleLockTime(0);
    QElapsedTimer waited;
    waited.start();
    while (!onDesktop && !only.tryLock(0)) {
        if (const std::optional<int> handed = handOver(arguments))
            return *handed;
        if (waited.elapsed() > 5000) {
            fprintf(stderr, "Trance is already running, but doesn't answer.\n");
            return 1;
        }
        QThread::msleep(100);
    }

    Theme theme;
    App trance(desktop.folder());
    trance.setTheme(&theme);
    NowPlaying nowPlaying;
    QObject::connect(&nowPlaying, &NowPlaying::changed, &trance.show(),
                     [&] { trance.show().setTrack(nowPlaying.title(), nowPlaying.artist()); });
    VisualizerItem::setShow(&trance.show());
    App::setShared(&trance);
    AudioInput::setShared(&trance.audio());
    Settings::setShared(&trance.settings());
    Catalog::setShared(&trance.catalog());
    Editor::setShared(&trance.editor());
    Show::setShared(&trance.show());
    // The next preset's shaders are built on a thread of their own, which
    // needs a surface made here to work on. It is declared before the
    // window so that it outlasts it.
    QOffscreenSurface buildSurface;
    buildSurface.setFormat(format);
    buildSurface.create();
    VisualizerItem::setBuildSurface(&buildSurface);

    if (!arguments.isEmpty()) {
        QString error;
        if (!trance.show().open(arguments.first(), &error)) {
            fprintf(stderr, "%s\n", qPrintable(error));
            return 1;
        }
    }

    if (onDesktop) {
        desktop.show(trance.show());
        const int result = app.exec();
        desktop.hide();
        return result;
    }

    // What `trance next` and friends reach, so a key binding can steer the
    // window. It belongs to the show, and goes before the show and what it
    // steers through do.
    new remote::Server(trance.show(), trance.settings(), trance.editor(), &trance.show());

    QQmlApplicationEngine engine;
    // QML's singletons Theme and NowPlaying; the app's parts were handed
    // over above.
    Theme::setShared(&theme);
    NowPlaying::setShared(&nowPlaying);

    engine.loadFromModule("Trance", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    return app.exec();
}
