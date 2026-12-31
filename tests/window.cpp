// The theme and the whole window.
#include "tests.h"

#include <QClipboard>
#include <QFontMetricsF>
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#endif


// What the window reads of the track playing: always the same one, as QML's
// NowPlaying. What asks the desktop's media players is a child of it, and
// goes, or whatever is playing while the tests run would show instead.
class Playing : public NowPlaying {
public:
    Playing()
    {
        qDeleteAll(findChildren<QObject *>(Qt::FindDirectChildrenOnly));
        take("A Track", "Someone");
    }
};

// The window's QML module, which is in a static library (see CMakeLists.txt).
Q_IMPORT_QML_PLUGIN(TrancePlugin)

// Windows draw as main() has them draw. Qt settles it with the first window
// of the process, so every test that opens one asks for the same.
static QSurfaceFormat drawWithOpenGL()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setAlphaBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
#ifdef Q_OS_MACOS
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Metal);
#else
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    return format;
}

// The whole window, made as main() makes it, on a folder of its own: the
// objects QML is handed, the engine and Main.qml. ok() is false where there
// is no OpenGL to draw with.
struct TestWindow {
    QTemporaryDir dir;
    std::unique_ptr<Theme> theme;
    std::unique_ptr<App> app;
    Playing playing;
    QOffscreenSurface buildSurface;
    QStringList said;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *window = nullptr;

    // Whether there is OpenGL to draw with at all; with it, a window that
    // still isn't there failed to load, which is a failure, not a skip.
    bool hasOpenGL = false;
    bool ok() const { return window; }
    void open()
    {
        QOpenGLContext probe;
        if (!probe.create())
            return;
        hasOpenGL = true;
        const QSurfaceFormat format = drawWithOpenGL();
        QQuickStyle::setStyle("Material");

        theme = std::make_unique<Theme>(dir.path(), nullptr, dir.path());
        app = std::make_unique<App>(dir.path(), false);
        app->setTheme(theme.get());
        VisualizerItem::setShow(&app->show());
        AudioInput::setShared(&app->audio());
        Settings::setShared(&app->settings());
        Catalog::setShared(&app->catalog());
        App::setShared(app.get());
        Show::setShared(&app->show());
        Editor::setShared(&app->editor());
        Theme::setShared(theme.get());
        NowPlaying::setShared(&playing);
        buildSurface.setFormat(format);
        buildSurface.create();
        VisualizerItem::setBuildSurface(&buildSurface);

        engine = std::make_unique<QQmlApplicationEngine>();
        engine->setOutputWarningsToStandardError(false);
        QObject::connect(engine.get(), &QQmlEngine::warnings, [this](const QList<QQmlError> &warnings) {
            for (const QQmlError &warning : warnings)
                said << warning.toString();
        });
        engine->loadFromModule("Trance", "Main");
        if (!engine->rootObjects().isEmpty())
            window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
    }
    // What has just been made gets its place with the next frame, and until
    // then a menu's entries lie on top of each other. This has one now.
    void layOut() { window->grabWindow(); }
    // A QML expression in the window's scope, where win and the rest of
    // Main.qml's ids are known.
    QVariant evaluate(const QString &script, QString *error = nullptr)
    {
        QQmlExpression expression(qmlContext(window), window, script);
        const QVariant value = expression.evaluate();
        if (error)
            *error = expression.hasError() ? expression.error().toString() : QString();
        return value;
    }
    ~TestWindow()
    {
        // The window goes before what it was handed.
        engine.reset();
        VisualizerItem::setShow(nullptr);
    }
};

void TranceTests::initTestCase()
{
    // The presets and the rest of resources.qrc are in a static library,
    // which the linker leaves out unless something asks for them.
    Q_INIT_RESOURCE(resources);
    // Whatever a test makes without a folder of its own writes under
    // ~/.qttest, never into the real ~/.config/trance.
    QStandardPaths::setTestModeEnabled(true);
#ifdef Q_OS_MACOS
    // Test mode doesn't reach the folder Trance uses there.
    qputenv("HOME", (QDir::homePath() + "/.qttest").toUtf8());
#endif
}

// Colors drifting on their own always go somewhere new, never to mono,
// and stay in a family of colors when given one.
void TranceTests::colorsDriftSomewhereElse()
{
    for (int i = 0; i < 200; ++i) {
        const QString next = presets::driftPalette("ocean");
        QVERIFY(next != "ocean" && next != "mono");
        QVERIFY(next.isEmpty() || presets::paletteNames().contains(next));
        const QString blue = presets::driftPalette("ocean", "blue");
        QVERIFY(blue != "ocean");
        QVERIFY(blue.isEmpty() || presets::colorFamily(presets::paletteStops(blue)) == "blue");
    }
}

void TranceTests::themeFallsBack()
{
    QTemporaryDir dir;
    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QString("#FFD60A"));
    QCOMPARE(theme.accentForeground(), QString("black"));
    QVERIFY(theme.colors().isEmpty());
}

void TranceTests::themeReadsEveryColor()
{
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("theme");
    write(dir.path() + "/theme/colors.toml", "mode = \"dark\"\naccent = \"#112233\"\nbright_red = '#FF7A93'\n");

    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QString("#112233"));
    QCOMPARE(theme.accentForeground(), QString("white"));
    QCOMPARE(theme.colors().value("bright_red").name(), QString("#ff7a93"));
    QCOMPARE(theme.colors().size(), 2);
}

void TranceTests::themeFollowsHyprlandRounding()
{
#ifdef Q_OS_LINUX
    // A stand-in Hyprland: one socket answers questions and hangs up,
    // the other announces what happens.
    QTemporaryDir dir;
    QByteArray answer = R"({"option": "decoration:rounding", "int": 0, "set": true })";
    int asked = 0, closed = 0, late = 0;
    bool answering = true;
    QLocalServer requests, events;
    QVERIFY(requests.listen(dir.filePath(".socket.sock")));
    QVERIFY(events.listen(dir.filePath(".socket2.sock")));
    connect(&requests, &QLocalServer::newConnection, &requests, [&] {
        QLocalSocket *client = requests.nextPendingConnection();
        connect(client, &QLocalSocket::disconnected, client, [&] { ++closed; });
        // Hyprland waits for the question the moment it takes the
        // connection, and the whole desktop with it. So does this, on
        // the thread Trance's own window code runs on: a question that
        // needs that thread to be sent can't arrive, and is late.
        if (!client->bytesAvailable() && !client->waitForReadyRead(1000)) {
            ++late;
            return;
        }
        QCOMPARE(client->readAll(), QByteArray("j/getoption decoration:rounding"));
        ++asked;
        if (!answering)
            return;
        client->write(answer);
        client->disconnectFromServer();
    });

    Theme theme(dir.path(), nullptr, dir.path());
    QSignalSpy changed(&theme, &Theme::changed);
    QTRY_COMPARE(asked, 1);
    QCOMPARE(theme.radius(), 0);

    // It asks again only when Hyprland says its config was reloaded.
    answer.replace("\"int\": 0", "\"int\": 6");
    QTRY_VERIFY(events.hasPendingConnections());
    QLocalSocket *listener = events.nextPendingConnection();
    listener->write("activewindow>>kitty,zsh\n");
    QTest::qWait(100);
    QCOMPARE(asked, 1);
    listener->write("configreloaded>>\n");
    QTRY_COMPARE(theme.radius(), 6);
    QCOMPARE(asked, 2);
    QCOMPARE(changed.count(), 1);

    // A change made at runtime sends no event, so it is also asked when
    // the window becomes active.
    answer.replace("\"int\": 6", "\"int\": 8");
    emit qGuiApp->applicationStateChanged(Qt::ApplicationInactive);
    QTest::qWait(100);
    QCOMPARE(asked, 2);
    emit qGuiApp->applicationStateChanged(Qt::ApplicationActive);
    QTRY_COMPARE(theme.radius(), 8);
    QCOMPARE(asked, 3);
    QTRY_COMPARE(closed, 3);

    // A dropped event connection is made again, and the rounding asked
    // for once more, since a reload may have gone unheard meanwhile.
    answer.replace("\"int\": 8", "\"int\": 12");
    delete listener;
    QTRY_COMPARE(theme.radius(), 12);
    QCOMPARE(asked, 4);
    QTRY_COMPARE(closed, 4);

    // A question Hyprland takes but never answers is given up on.
    answering = false;
    QTRY_VERIFY(events.hasPendingConnections());
    events.nextPendingConnection()->write("configreloaded>>\n");
    QTRY_COMPARE(asked, 5);
    QCOMPARE(closed, 4);
    QTRY_COMPARE(closed, 5);
    QCOMPARE(theme.radius(), 12);
    QCOMPARE(late, 0);
#else
    QSKIP("Hyprland is not on this system");
#endif
}

// Every frame has to ask for the next, however the picture came into its
// window: placed there once it is made, as QML does it, or made there, as the
// desktop modes do it, which stood still after two frames in 0.5.1. Nothing is
// drawn here without a display, but the window's frames still come and go, and
// the picture is all there is to ask for them.
void TranceTests::pictureNeverStopsAsking_data()
{
    QTest::addColumn<bool>("madeThere");
    QTest::newRow("placed in the window") << false;
    QTest::newRow("made in the window") << true;
}

void TranceTests::pictureNeverStopsAsking()
{
    QFETCH(bool, madeThere);
    drawWithOpenGL();
    QQuickWindow window;
    window.resize(64, 64);
    auto *picture = new VisualizerItem(madeThere ? window.contentItem() : nullptr);
    if (!madeThere)
        picture->setParentItem(window.contentItem());
    picture->setSize(window.size());
    QSignalSpy frames(&window, &QQuickWindow::afterAnimating);
    window.show();
    // CI's Macs stop for about a third of a second at the first use of every
    // shader, which made these 20 frames take 13 seconds.
    QTRY_VERIFY2_WITH_TIMEOUT(frames.count() > 20, qPrintable(QString("%1 frames").arg(frames.count())), 30000);
    delete picture;
}

// Every QML file builds, and the window opens every panel and overlay
// without a word from QML. Panels load only when opened, so starting
// the window alone says nothing about them; and a property newer than
// the Qt Trance asks for fails here, on the oldest Qt CI builds with.
void TranceTests::windowLoadsEveryPanel()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    QQuickWindow *window = test.window;
    App &app = *test.app;
    Catalog &catalog = app.catalog();
    QStringList &said = test.said;
    QQmlApplicationEngine &engine = *test.engine;

    const QStringList files = QDir(":/qt/qml/Trance").entryList({"*.qml"}, QDir::Files);
    QVERIFY(files.contains("Main.qml") && files.contains("PresetBrowser.qml"));
    for (const QString &file : files) {
        QQmlComponent component(&engine, QUrl("qrc:/qt/qml/Trance/" + file));
        QVERIFY2(!component.isError(), qPrintable(component.errorString()));
    }

    QCOMPARE(engine.rootObjects().size(), 1);
    // QML's singletons are the objects made here, not new ones of its own,
    // which would read the real settings and listen to the music.
    for (const auto &[name, object] : std::initializer_list<std::pair<const char *, QObject *>>{
             {"App", &app}, {"Show", &app.show()}, {"Settings", &app.settings()}, {"Catalog", &catalog}, {"Editor", &app.editor()},
             {"Theme", test.theme.get()},
             {"NowPlaying", &test.playing}, {"Audio", &app.audio()}}) {
        QQmlExpression expression(qmlContext(window), window, name);
        QCOMPARE(qvariant_cast<QObject *>(expression.evaluate()), object);
    }
    const auto run = [&](const QString &script) {
        QQmlExpression expression(qmlContext(window), window, script);
        expression.evaluate();
        QVERIFY2(!expression.hasError(), qPrintable(script + ": " + expression.error().toString()));
        QTest::qWait(150);
    };
    QTest::qWait(300);
    catalog.newList("Late night", "Aurora");
    // A preset of the user's and a copy of a built-in, for Custom and
    // the mark on their rows.
    QVERIFY(app.editor().newPreset("Glow") && app.editor().save());
    QVERIFY(app.show().select("Aurora") && app.editor().save());
    // The mark on a row of the user's opens that preset in the editor;
    // on the one showing, with what was changed in it kept.
    const auto read = [&](const QString &script) {
        QQmlExpression expression(qmlContext(window), window, script);
        return expression.evaluate();
    };
    run("browser.edit('Glow', false)");
    QCOMPARE(app.editor().name(), QString("Glow"));
    QCOMPARE(read("win.sidePanel").toString(), QString("editor"));
    run("win.sidePanel = ''");
    app.editor().setParam("feedback.decay", 0.5);
    run("browser.edit('Glow', true)");
    QCOMPARE(read("win.sidePanel").toString(), QString("editor"));
    QCOMPARE(read("discardDialog.visible").toBool(), false);
    QVERIFY(app.editor().dirty());
    app.editor().undo();
    run("win.sidePanel = ''");
    for (const char *script : {"win.toggleBrowser()", "Catalog.toggleFeature('custom')", "Catalog.filterList = 'Late night'",
                               "win.toggleBrowser()",
                               "win.toggleSide('editor')", "win.editorTab = 1", "win.editorTab = 2",
                               "win.editorTab = 3", "win.toggleSide('settings')", "win.toggleSide('settings')",
                               "win.toggleHelp()", "win.toggleHelp()", "win.toggleAbout()", "win.toggleAbout()",
                               "Settings.debug = true",
                               "win.confirm('Delete list', 'Sure?', 'Delete', function () {})",
                               "win.askName('New list', '', function (name) {})"})
        run(script);

    // Esc closes only what is on top, and no shortcut reaches past a
    // question that is up.
    const auto value = [&](const QString &script) {
        QQmlExpression expression(qmlContext(window), window, script);
        return expression.evaluate();
    };
    run("nameDialog.close(); confirmDialog.close(); win.sidePanel = 'settings'");
    // A question that has closed gives the keyboard back to the picture, which
    // would take it from one opened before that.
    QTRY_VERIFY(!value("nameDialog.visible || confirmDialog.visible").toBool());
    if (QTest::qWaitForWindowActive(window)) {
        run("win.confirm('Delete list', 'Sure?', 'Delete', function () {})");
        QTest::keyClick(window, Qt::Key_E);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(value("confirmDialog.visible").toBool(), false);
        QCOMPARE(value("win.sidePanel").toString(), QString("settings"));
        run("win.askName('New list', '', function (name) {})");
        QTest::keyClick(window, '?');
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(value("nameDialog.visible").toBool(), false);
        QCOMPARE(value("win.helpVisible").toBool(), false);
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(150);
        QCOMPARE(value("win.sidePanel").toString(), QString());

        // The Konami code on the picture shows the secret preset, and a
        // wrong key on the way starts it over.
        for (const Qt::Key key : {Qt::Key_Up, Qt::Key_Up, Qt::Key_Down, Qt::Key_Left})
            QTest::keyClick(window, key);
        for (const Qt::Key key : {Qt::Key_Up, Qt::Key_Up, Qt::Key_Up, Qt::Key_Down, Qt::Key_Down, Qt::Key_Left,
                                  Qt::Key_Right, Qt::Key_Left, Qt::Key_Right, Qt::Key_B, Qt::Key_A})
            QTest::keyClick(window, key);
        QTest::qWait(150);
        QCOMPARE(value("Editor.name").toString(), QString("Night Drive"));
        QCOMPARE(value("win.aboutVisible").toBool(), false);
    } else {
        qWarning("The window never had the keyboard here, so its keys were not tried");
    }

    // The editor's rows follow the preset: each holds the Editor's field,
    // which is what makes it look again after an edit or an undo.
    run("win.sidePanel = 'editor'; win.editorTab = 0");
    QQuickItem *decay = nullptr;
    QStringList paths;
    const std::function<void(QQuickItem *)> look = [&](QQuickItem *item) {
        const QString path = item->property("path").toString();
        if (!path.isEmpty())
            paths << path;
        if (path == "feedback.decay" && item->property("field").isValid()) // the row, not the box in it
            decay = item;
        for (QQuickItem *child : item->childItems())
            look(child);
    };
    QTRY_VERIFY2((paths.clear(), look(window->contentItem()), decay != nullptr), qPrintable(paths.join(", ")));
    const double before = decay->property("current").toDouble();
    const double edited = before > 0.5 ? 0.5 : 0.9;
    QVERIFY(!decay->property("edited").toBool());
    app.editor().setParam("feedback.decay", edited);
    QTRY_COMPARE(decay->property("current").toDouble(), edited);
    QTRY_VERIFY(decay->property("edited").toBool());
    app.editor().undo();
    QTRY_COMPARE(decay->property("current").toDouble(), before);
    QTRY_VERIFY(!decay->property("edited").toBool());

    // A time to change preset that isn't one of the steps shows as
    // Custom, its seconds in a box beside it; a step hides the box.
    run("win.sidePanel = 'settings'; Settings.cycleSeconds = 45");
    QPointer<QQuickItem> seconds;
    const std::function<void(QQuickItem *)> findSeconds = [&](QQuickItem *item) {
        if (item->property("placeholder").toString() == "seconds")
            seconds = item;
        for (QQuickItem *child : item->childItems())
            findSeconds(child);
    };
    QTRY_VERIFY((findSeconds(window->contentItem()), seconds));
    QTRY_VERIFY(seconds->isVisible());
    QCOMPARE(seconds->property("text").toString(), QString("45"));
    // In a narrow window the controls give way: the box stays clear of the
    // words beside it and the picker ends inside the panel.
    {
        QPointer<QQuickItem> label, picker, panel;
        const std::function<void(QQuickItem *)> look = [&](QQuickItem *item) {
            if (item->property("text").toString() == "Change preset" && item->property("wrapMode").isValid())
                label = item;
            if (item->property("model").toStringList().contains("Custom"))
                picker = item;
            if (item->property("title").toString() == "Settings" && item->property("scope").isValid())
                panel = item;
            for (QQuickItem *child : item->childItems())
                look(child);
        };
        QTRY_VERIFY((look(window->contentItem()), label && picker && panel));
        const int width = window->width();
        window->setWidth(640);
        QTRY_VERIFY(panel->width() <= 320);
        QTest::qWait(50);
        // A word too long for its room runs past the label's own width.
        const auto right = [](QQuickItem *item) {
            const double drawn = std::max(item->width(), item->property("contentWidth").toDouble());
            return item->mapToScene(QPointF(drawn, 0)).x();
        };
        const auto left = [](QQuickItem *item) { return item->mapToScene(QPointF(0, 0)).x(); };
        QTRY_VERIFY2(right(label) <= left(seconds) && right(picker) <= right(panel),
                     qPrintable(QString("words end at %1, box starts at %2; picker ends at %3, panel at %4")
                                    .arg(right(label)).arg(left(seconds)).arg(right(picker)).arg(right(panel))));
        window->setWidth(width);
    }
    // Typed in and Enter pressed, the time is the one typed.
    if (QTest::qWaitForWindowActive(window)) {
        QPointer<QQuickItem> input;
        for (QQuickItem *child : seconds->childItems())
            if (QByteArray(child->metaObject()->className()) == "QQuickTextInput")
                input = child;
        QVERIFY(input);
        input->forceActiveFocus();
        QTRY_VERIFY(input->hasActiveFocus());
        input->setProperty("text", "");
        QTest::keyClick(window, Qt::Key_7);
        QTRY_COMPARE(input->property("text").toString(), QString("7"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(app.settings().cycleSeconds(), 7);
        QTRY_VERIFY(!input->hasActiveFocus());
        // Tab leaves the box too, with what was typed applied.
        input->forceActiveFocus();
        QTRY_VERIFY(input->hasActiveFocus());
        input->setProperty("text", "");
        for (const Qt::Key key : {Qt::Key_1, Qt::Key_2})
            QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_COMPARE(app.settings().cycleSeconds(), 12);
        QTRY_VERIFY(!input->hasActiveFocus());
    }
    run("Settings.cycleSeconds = 30");
    QTRY_VERIFY(!seconds->isVisible());
    run("win.sidePanel = ''");

    // Opened, the list scrolls to the preset on screen, here far down it.
    run("Catalog.clearFilter(); win.browserVisible = false");
    QVERIFY(app.show().select("Wisteria"));
    run("win.toggleBrowser()");
    auto *presetList = window->findChild<QQuickItem *>("presetList");
    QVERIFY(presetList);
    int wisteria = 0;
    while (catalog.presets()->nameAt(wisteria) != "Wisteria") {
        QVERIFY(wisteria < 1000);
        ++wisteria;
    }
    const double rowTop = wisteria * presetList->property("rowHeight").toDouble();
    QTRY_VERIFY(presetList->property("contentY").toDouble() <= rowTop &&
                rowTop + presetList->property("rowHeight").toDouble() <=
                    presetList->property("contentY").toDouble() + presetList->height());
    // Up, it follows the preset on screen to a row out of sight...
    const auto shows = [&](const QString &name) {
        int row = 0;
        while (catalog.presets()->nameAt(row) != name && row < 1000)
            ++row;
        const double top = row * presetList->property("rowHeight").toDouble();
        const double y = presetList->property("contentY").toDouble();
        return y <= top && top + presetList->property("rowHeight").toDouble() <= y + presetList->height();
    };
    QVERIFY(app.show().select("Aurora"));
    QTRY_VERIFY(shows("Aurora"));
    // ...but not once it has been scrolled away from that row.
    presetList->setProperty("contentY", rowTop);
    QVERIFY(!shows("Aurora"));
    QVERIFY(app.show().select("Borehole"));
    QTest::qWait(50);
    QCOMPARE(presetList->property("contentY").toDouble(), rowTop);
    // A filter starts the list at the top. Cleared, the list is back at
    // the preset on screen, far down it, as when opened, and follows the
    // next change from there.
    QVERIFY(app.show().select("Wisteria"));
    run("Catalog.filterColor = Catalog.colorFamilies[0].name");
    QTRY_COMPARE(presetList->property("contentY").toDouble(), 0.0);
    run("Catalog.clearFilter()");
    QTRY_VERIFY(shows("Wisteria"));
    QVERIFY(app.show().select("Aurora"));
    QTRY_VERIFY(shows("Aurora"));
    // A mash-up is lit on the row of its first part, naming the second,
    // and followed there like any other preset: Aurora's row is in sight.
    QVERIFY(app.show().select("Aurora"));
    QVERIFY(app.show().mashup());
    const QStringList parts = app.show().mashupParts();
    QCOMPARE(parts.size(), 4);
    QCOMPARE(app.editor().name(), parts[0] + " × " + parts[1]);
    QTRY_COMPARE(read("browser.shownName").toString(), parts[0]);
    QTRY_VERIFY(shows(parts[0]));
    // Any other preset is lit on its own row. (A preset of yours with a
    // × in its name is no mash-up: mashupsHoldTogether saves one.)
    QVERIFY(app.show().select("Borehole"));
    QVERIFY(app.show().mashupParts().isEmpty());
    QTRY_COMPARE(read("browser.shownName").toString(), QString("Borehole"));
    // Deleting one of your own, from its row's menu, asks about that one,
    // whichever is showing.
    run("win.askDelete('Glow', false)");
    QCOMPARE(read("deleteDialog.name").toString(), QString("Glow"));
    run("deleteDialog.close(); win.toggleBrowser()");
    // A popup gives focus back when its closing ends, so wait for that.
    QTRY_VERIFY(!read("deleteDialog.visible").toBool());

    // The browser's search picks out its rows, and Enter shows the one
    // at the top: the one place a row is read by its number.
    if (QTest::qWaitForWindowActive(window)) {
        run("Catalog.clearFilter(); win.sidePanel = ''; win.searchPresets()");
        for (const char letter : {'t', 'i', 'd', 'e'})
            QTest::keyClick(window, letter);
        QTRY_COMPARE(catalog.search(), QString("tide"));
        const QString top = catalog.presets()->nameAt(0);
        QVERIFY2(top.contains("tide", Qt::CaseInsensitive), qPrintable(top));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(app.editor().name(), top);

        // The editor's code box for frame code, and the text box in it.
        run("win.sidePanel = 'editor'; win.editorTab = 0");
        QPointer<QQuickItem> box;
        const std::function<void(QQuickItem *, bool)> find = [&](QQuickItem *item, bool inFrame) {
            inFrame = inFrame || item->property("path").toString() == "frame";
            if (inFrame && item->inherits("QQuickTextEdit"))
                box = item;
            for (QQuickItem *child : item->childItems())
                find(child, inFrame);
        };
        QTRY_VERIFY((find(window->contentItem(), false), box));
        const QString was = box->property("text").toString();
        const QString shown = app.editor().name();
        // Esc in it puts back what was there, and applies nothing (Q3).
        box->forceActiveFocus();
        QTRY_VERIFY(box && box->hasActiveFocus());
        box->setProperty("text", "x = 1");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(box->property("text").toString(), was);
        QTest::qWait(600);
        QVERIFY(!app.editor().dirty());
        // Typed and not yet applied, it counts before another preset
        // comes, rather than landing in that one (Q1): it is applied,
        // and the window asks what to do with the change.
        box->forceActiveFocus();
        QTRY_VERIFY(box && box->hasActiveFocus());
        box->setProperty("text", "x = 2");
        run("win.guarded(function () { Show.next() })");
        QCOMPARE(app.editor().name(), shown);
        QVERIFY(app.editor().dirty());
        QVERIFY(value("discardDialog.visible").toBool());
        run("discardDialog.close(); Editor.revert()");
        QVERIFY(!app.editor().dirty());
    }
    QVERIFY2(said.isEmpty(), qPrintable(said.join('\n')));
}

// A click on an entry of a row's list menu puts the preset in the list, and
// is not also one on the row under the menu, which would show that preset.
void TranceTests::listMenuKeepsThePreset()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    Catalog &catalog = test.app->catalog();
    QVERIFY(catalog.newList("Late night", ""));
    QVERIFY(test.app->show().select("Aurora"));
    test.evaluate("win.toggleBrowser()");

    // What says this, the topmost first: the menu before the browser, which
    // has the list's name on a chip.
    const std::function<QQuickItem *(QQuickItem *, const QString &)> saying = [&](QQuickItem *from, const QString &text) -> QQuickItem * {
        if (!from->isVisible())
            return nullptr;
        if (from->property("text").toString() == text)
            return from;
        const QList<QQuickItem *> children = from->childItems();
        for (auto child = children.rbegin(); child != children.rend(); ++child)
            if (QQuickItem *found = saying(*child, text))
                return found;
        return nullptr;
    };
    QQuickItem *root = test.window->contentItem();
    const auto click = [&](const QString &text, Qt::MouseButton button) {
        QQuickItem *item = saying(root, text);
        QVERIFY2(item, qPrintable(text));
        QTest::mouseClick(test.window, button, {}, item->mapToScene(item->boundingRect().center()).toPoint());
    };
    // The row after Aurora's, which is in sight where Aurora is: the list
    // opens at the top and then scrolls there.
    const QString name = catalog.library().presets()[catalog.library().indexOf("Aurora") + 1].name;
    QTRY_VERIFY(saying(root, name));
    // Said for a pick of the one showing too, which may be the row there.
    QSignalSpy picked(&test.app->editor(), &Editor::nameChanged);
    click(name, Qt::RightButton);
    QTRY_VERIFY(saying(root, "New list…"));
    test.layOut();
    click("Late night", Qt::LeftButton);
    QTRY_VERIFY(catalog.rotation().contains("Late night", name));
    QVERIFY2(picked.isEmpty(), qPrintable("It showed " + test.app->editor().name()));
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// Saved, a preset stays where it was in the list, and the list with it; one
// that has a row for the first time is shown, unless the list was scrolled
// away.
void TranceTests::savingLeavesTheListInPlace()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    Editor &editor = test.app->editor();
    auto *list = test.window->findChild<QQuickItem *>("presetList");
    QVERIFY(list && QTest::qWaitForWindowExposed(test.window));
    QVERIFY(test.app->show().select("Koi"));
    QTest::qWait(300);
    test.evaluate("win.toggleBrowser()");
    const auto inSight = [&](const QString &name) {
        const double height = list->property("rowHeight").toDouble(), y = list->property("contentY").toDouble();
        int row = 0;
        while (row < 1000 && test.app->catalog().presets()->nameAt(row) != name)
            ++row;
        return row * height >= y && (row + 1) * height <= y + list->height();
    };
    QTRY_VERIFY(inSight("Koi"));
    const double place = list->property("contentY").toDouble();
    // A copy of the built-in, and then that copy again.
    for (const double decay : {0.5, 0.6}) {
        editor.setParam("feedback.decay", decay);
        QVERIFY(editor.save());
        QTest::qWait(100);
        QCOMPARE(list->property("contentY").toDouble(), place);
    }
    // A new preset has no row until it is saved.
    QVERIFY(editor.newPreset("Zebra"));
    QTest::qWait(50);
    QVERIFY(editor.save());
    QTRY_VERIFY(inSight("Zebra"));
    // Scrolled away to look for another, the list stays there.
    list->setProperty("contentY", 320);
    editor.setParam("feedback.decay", 0.5);
    QVERIFY(editor.save());
    QTest::qWait(100);
    QCOMPARE(list->property("contentY").toDouble(), 320.0);
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// An open pick list takes the arrows and Enter, and a question Enter for the
// thing it asks for first, but not for a delete, nor for an Enter still held
// from what brought it up.
void TranceTests::keysAnswerListsAndQuestions()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    if (!QTest::qWaitForWindowActive(test.window))
        QSKIP("The window never had the keyboard here");
    const auto value = [&](const char *script) { return test.evaluate(script); };
    test.evaluate("win.toggleSide('settings')");
    const std::function<QQuickItem *(QQuickItem *)> transitions = [&](QQuickItem *from) -> QQuickItem * {
        if (from->inherits("QQuickComboBox") && from->isVisible() && from->property("displayText").toString() == "Mixed")
            return from;
        for (QQuickItem *child : from->childItems())
            if (QQuickItem *found = transitions(child))
                return found;
        return nullptr;
    };
    QQuickItem *picker = nullptr;
    QTRY_VERIFY((picker = transitions(test.window->contentItem())));
    QObject *popup = picker->property("popup").value<QObject *>();
    QVERIFY(popup && QMetaObject::invokeMethod(popup, "open"));
    QTRY_VERIFY(popup->property("opened").toBool());
    const QStringList styles = presets::transitionStyles();
    const int at = int(styles.indexOf(test.app->settings().transition()));
    for (const Qt::Key key : {Qt::Key_Down, Qt::Key_Down, Qt::Key_Down, Qt::Key_Up})
        QTest::keyClick(test.window, key);
    QCOMPARE(test.app->settings().transition(), styles[at]); // nothing until Enter
    QTest::keyClick(test.window, Qt::Key_Return);
    QTRY_VERIFY(!popup->property("visible").toBool());
    QCOMPARE(test.app->settings().transition(), styles[at + 2]);
    // The setting still leads the list, rather than what was picked in it.
    test.app->settings().setTransition(styles[at + 1]);
    QCOMPARE(picker->property("currentIndex").toInt(), at + 1);

    QVERIFY(test.app->editor().newPreset("Mine"));
    test.evaluate("win.guarded(function () { win.editorTab = 2 })");
    QTRY_VERIFY(value("discardDialog.opened").toBool());
    QKeyEvent held(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, "\r", true);
    QCoreApplication::sendEvent(test.window, &held);
    QVERIFY(value("discardDialog.opened").toBool());
    QTest::keyClick(test.window, Qt::Key_Return);
    QTRY_VERIFY(!value("discardDialog.visible").toBool());
    QTRY_COMPARE(value("win.editorTab").toInt(), 2);
    QVERIFY(!test.app->editor().dirty());
    // A name is typed at once, and Enter is its own box's.
    test.evaluate("win.askName('Name', 'one', function (name) { win.title = name })");
    QTRY_VERIFY(value("nameDialog.opened").toBool());
    QTest::keyClick(test.window, Qt::Key_B);
    QTest::keyClick(test.window, Qt::Key_Return);
    QTRY_VERIFY(!value("nameDialog.visible").toBool());
    QCOMPARE(test.window->title(), QString("b"));

    test.evaluate("win.confirm('Delete list', 'Sure?', 'Delete', function () { win.editorTab = 1 })");
    QTRY_VERIFY(value("confirmDialog.opened").toBool());
    QTest::keyClick(test.window, Qt::Key_Return);
    QTest::qWait(150);
    QVERIFY(value("confirmDialog.opened").toBool());
    QCOMPARE(value("win.editorTab").toInt(), 2);
    QTest::keyClick(test.window, Qt::Key_Escape);
    QTRY_VERIFY(!value("confirmDialog.visible").toBool());

    test.evaluate("win.askDelete('Mine', false)");
    QTRY_VERIFY(value("deleteDialog.opened").toBool());
    QTest::keyClick(test.window, Qt::Key_Return);
    QTest::qWait(150);
    QVERIFY(value("deleteDialog.opened").toBool());
    QVERIFY(test.app->library().indexOf("Mine") >= 0);
    QTest::keyClick(test.window, Qt::Key_Escape);
    QTRY_VERIFY(!value("deleteDialog.visible").toBool());
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// In the search box with nothing typed, the arrows go on from the preset on
// screen, and the list keeps up with one held down.
void TranceTests::arrowsGoOnFromThePreset()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    if (!QTest::qWaitForWindowActive(test.window))
        QSKIP("The window never had the keyboard here");
    auto *list = test.window->findChild<QQuickItem *>("presetList");
    QVERIFY(list);
    QVERIFY(test.app->show().select("Koi"));
    const Library &library = test.app->library();
    const int koi = library.indexOf("Koi");
    test.evaluate("win.searchPresets()");
    QTRY_COMPARE(list->property("currentIndex").toInt(), koi);
    QTest::keyClick(test.window, Qt::Key_Down);
    QTest::keyClick(test.window, Qt::Key_Return);
    QTRY_COMPARE(test.app->editor().name(), library.presets()[koi + 1].name);
    // Held, thirty a second: the row is in sight at every step.
    const double height = list->property("rowHeight").toDouble();
    test.evaluate("win.searchPresets()");
    for (int step = 0; step < 40; ++step) {
        QTest::keyClick(test.window, Qt::Key_Down);
        QTest::qWait(33);
        const auto y = [&] { return list->property("contentY").toDouble(); };
        const double row = list->property("currentIndex").toInt() * height;
        // The list scrolls with the window's next frame, which on CI's Macs
        // came up to 0.3 s late at the first scroll.
        QTRY_VERIFY2_WITH_TIMEOUT(row >= y() && row + height <= y() + list->height(),
                                  qPrintable(QString("step %1: row at %2, view from %3").arg(step).arg(row).arg(y())), 2000);
    }
    // A search starts from its first match.
    for (const Qt::Key key : {Qt::Key_A, Qt::Key_U, Qt::Key_R, Qt::Key_O})
        QTest::keyClick(test.window, key);
    QTRY_VERIFY(test.app->catalog().search() == "auro");
    QTest::keyClick(test.window, Qt::Key_Return);
    QTRY_COMPARE(test.app->editor().name(), QString("Aurora"));
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// The menu of lists, with more of them than the window is high, stays inside
// it and scrolls to its last entry.
void TranceTests::longMenuFitsTheWindow()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    for (int i = 1; i <= 40; ++i)
        QVERIFY(test.app->catalog().newList(QString("List %1").arg(i), ""));
    auto *list = test.window->findChild<QQuickItem *>("presetList");
    test.evaluate("win.toggleBrowser()");
    QVERIFY(list);
    test.window->resize(1280, 800);
    QTest::qWait(200);
    QObject *menu = nullptr;
    for (QObject *popup : test.window->findChildren<QObject *>())
        if (popup->inherits("QQuickPopup") && popup->property("entries").isValid())
            menu = popup;
    QVERIFY(menu);
    // As a right click in the list opens it, below the middle.
    QQmlExpression open(qmlContext(menu), menu,
                        "show(parent, 100, 500, Catalog.presetLists.map(function (l) { return { text: l.name } }))");
    open.evaluate();
    QVERIFY2(!open.hasError(), qPrintable(open.error().toString()));
    QTRY_VERIFY(menu->property("opened").toBool());
    test.layOut();
    const double top = menu->property("y").toDouble(), high = menu->property("height").toDouble();
    QVERIFY2(top >= 0 && top + high <= test.window->height() && high > 100,
             qPrintable(QString("from %1, %2 high").arg(top).arg(high)));
    auto *flick = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick && flick->property("interactive").toBool());
    QCOMPARE(flick->property("contentHeight").toDouble(), 42 * 30.0);
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// What is typed in a box is applied when the box is left, however that is
// done, and only what was typed: a box clicked into never writes back what it
// showed before the setting was changed some other way.
void TranceTests::typedTextIsKept_data()
{
    QTest::addColumn<QString>("then"); // what is done with the text still in the box
    QTest::addColumn<bool>("typed");
    QTest::newRow("another tab") << "win.editorTab = 2" << true;
    QTest::newRow("the panel closed") << "win.closeSide()" << true;
    QTest::newRow("saved") << "win.save()" << true;
    QTest::newRow("the window closed") << "win.close()" << true;
    QTest::newRow("the slider moved") << "Editor.setParam('feedback.decay', 0.7); stage.forceActiveFocus()" << false;
    QTest::newRow("undone") << "Editor.undo(); stage.forceActiveFocus()" << false;
}

void TranceTests::typedTextIsKept()
{
    QFETCH(QString, then);
    QFETCH(bool, typed);
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    if (!QTest::qWaitForWindowActive(test.window))
        QSKIP("The window never had the keyboard here");
    Editor &editor = test.app->editor();
    const std::function<QQuickItem *(QQuickItem *, const char *)> inside = [&](QQuickItem *from, const char *type) -> QQuickItem * {
        if (from->inherits(type))
            return from;
        for (QQuickItem *child : from->childItems())
            if (QQuickItem *found = inside(child, type))
                return found;
        return nullptr;
    };
    // The text box of a setting, with the cursor in it.
    const auto enter = [&](const QString &path, const char *type) -> QQuickItem * {
        auto *row = qvariant_cast<QQuickItem *>(test.evaluate("editor.item.findPath(editor.item, '" + path + "')"));
        QQuickItem *box = row ? inside(row, type) : nullptr;
        if (box)
            box->forceActiveFocus();
        return box && box->hasActiveFocus() ? box : nullptr;
    };
    const auto type = [&](const QString &text) {
        QTest::keyClick(test.window, Qt::Key_A, Qt::ControlModifier);
        for (const QChar letter : text)
            QTest::keyClick(test.window, letter.toLatin1());
    };
    const auto open = [&] {
        editor.revert();
        QVERIFY(test.app->show().select("Aurora"));
        test.evaluate("win.sidePanel = 'editor'; win.editorTab = 0");
        QTest::qWait(150);
    };

    // A number: typed and left there, or typed, applied, and changed since.
    open();
    const double was = editor.param("feedback.decay").toDouble();
    QQuickItem *box = enter("feedback.decay", "QQuickTextInput");
    QVERIFY(box);
    type("0.5");
    if (typed)
        QVERIFY(editor.dirty()); // for a key binding or a timer that asks
    else
        QTest::keyClick(test.window, Qt::Key_Return);
    test.evaluate(then);
    QTest::qWait(100);
    if (typed)
        QCOMPARE(editor.param("feedback.decay").toDouble(), 0.5);
    else
        QCOMPARE(editor.param("feedback.decay").toDouble(), then.contains("undo") ? was : 0.7);
    QVERIFY(test.window->isVisible());
    QVERIFY(!test.evaluate("win.typing").toBool());
    test.evaluate("discardDialog.close()");
    QTRY_VERIFY(!test.evaluate("discardDialog.visible").toBool());

    // Code, left before it has applied itself.
    if (typed) {
        open();
        QVERIFY(enter("pixel", "QQuickTextEdit"));
        type("zoom=1.2");
        QVERIFY(editor.dirty());
        test.evaluate(then);
        QTest::qWait(100);
        QCOMPARE(editor.param("pixel").toString(), QString("zoom=1.2"));
        test.evaluate("discardDialog.close()");
        QTRY_VERIFY(!test.evaluate("discardDialog.visible").toBool());

        // The whole file, with a mistake in it: the text is still there when
        // its tab is opened again.
        open();
        test.evaluate("win.editorTab = 3");
        QTest::qWait(100);
        QQuickItem *text = qvariant_cast<QQuickItem *>(test.evaluate("editor.item.jsonBox"));
        QVERIFY(text);
        text->forceActiveFocus();
        type("half of a preset");
        test.evaluate(then);
        QTest::qWait(100);
        test.evaluate("discardDialog.close(); win.sidePanel = 'editor'; win.editorTab = 3");
        QTRY_VERIFY(!test.evaluate("discardDialog.visible").toBool());
        QTRY_COMPARE(test.evaluate("editor.item.jsonBox.text").toString(), QString("half of a preset"));
        QVERIFY(editor.dirty());
    } else {
        // Folded, moved, copied or removed, a layer keeps what was typed in it.
        for (const QString &button : QStringList{"toggled()", "Move down", "Duplicate"}) {
            open();
            editor.addLayer("shape");
            test.evaluate("win.editorTab = 1; editor.item.reveal('layers.0.blend')");
            QTest::qWait(150);
            const QString alpha = "layers.0.alpha";
            QVERIFY2(enter(alpha, "QQuickTextInput"), qPrintable(button));
            type("0.31");
            auto *card = qvariant_cast<QQuickItem *>(test.evaluate("editor.item.findPath(editor.item, 'layers.0')"));
            const std::function<QQuickItem *(QQuickItem *)> tipped = [&](QQuickItem *from) -> QQuickItem * {
                if (from->property("tip").toString() == button)
                    return from;
                for (QQuickItem *child : from->childItems())
                    if (QQuickItem *found = tipped(child))
                        return found;
                return nullptr;
            };
            if (button == "toggled()")
                QMetaObject::invokeMethod(card, "toggled");
            else
                QMetaObject::invokeMethod(tipped(card), "clicked");
            QTest::qWait(150);
            QCOMPARE(editor.param(button == "Move down" ? "layers.1.alpha" : alpha).toDouble(), 0.31);
        }
    }
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// The debug overlay keeps its size while a preset runs, however its numbers
// change, and whatever the window's width and the panels beside the picture.
// From one preset to the next only its last rows move, not the ones above.
void TranceTests::overlayKeepsItsSize()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    test.app->settings().setVisitors(0);
    test.evaluate("Settings.debug = true");
    const QString grabs = qEnvironmentVariable("TRANCE_GRABS"); // a folder to leave pictures of it in
    // The window's own picture isn't drawn offscreen, so an engine beside it
    // works the figures out, from sound that never stands still.
    QOpenGLContext context;
    QOffscreenSurface surface;
    QVERIFY(context.create());
    surface.setFormat(context.format());
    surface.create();
    const auto report = [&](const QString &name, int frames, double loud) {
        QVERIFY(context.makeCurrent(&surface));
        {
            QOpenGLFramebufferObject target(320, 180);
            Engine engine;
            engine.setPreset(presets::compile(test.app->library().load(test.app->library().indexOf(name))), 0);
            AudioFrame audio;
            for (int i = 0; i < frames; ++i) {
                audio.bass = audio.bassAtt = audio.vol = audio.volAtt = float(loud * (1 + std::sin(i * 0.7)));
                audio.beat = i % 20 == 0;
                engine.render(audio, 1.0 / 60, target.handle(), 320, 180);
            }
            auto *overlay = qvariant_cast<QQuickItem *>(test.evaluate("debug"));
            QVERIFY(overlay);
            overlay->setProperty("view", QVariantMap{
                {"fps", 60}, {"frameMs", 16.7}, {"worstMs", 10 * loud}, {"pictureWidth", 320}, {"pictureHeight", 180},
                {"pixelWidth", 320}, {"pixelHeight", 180}, {"graphics", "A graphics card"},
                {"details", QVariantMap{{"engineMs", loud}, {"vertices", engine.vertexCount()},
                                        {"particles", engine.particleCount()}, {"live", engine.liveSettings()},
                                        {"passes", engine.passes()}, {"bufferBytes", engine.bufferBytes()},
                                        {"wide", engine.wideBuffers()}, {"glVersion", "4.6"}}}});
        }
        context.doneCurrent();
        QTest::qWait(20);
        // The rows find their places with the next frame, which may be late.
        test.layOut();
    };
    // The columns are counted in letters, so a letter must be what is drawn.
    auto *shown = qvariant_cast<QQuickItem *>(test.evaluate("debug"));
    QVERIFY(shown);
    QFont mono(test.evaluate("Ui.mono").toString());
    mono.setPixelSize(shown->property("valueSize").toInt());
    const double letter = QFontMetricsF(mono).horizontalAdvance("0");
    QVERIFY2(std::abs(shown->property("letter").toDouble() - letter) < 0.5,
             qPrintable(QString("%1, not %2").arg(shown->property("letter").toDouble()).arg(letter)));
    const auto size = [&] { return QSizeF(test.evaluate("debug.width").toDouble(), test.evaluate("debug.height").toDouble()); };
    // Where the rows that stay in place are, down to the first that needn't.
    const auto places = [&] {
        const QStringList steady{"Frame", "Load", "Passes", "Memory", "Size", "Graphics", "Tempo",
                                 "Levels", "Bands", "Clock", "Colors", "Visitors", "Next", "Preset"};
        QList<double> tops(steady.size(), -1);
        for (const QQuickItem *column : shown->childItems())
            for (const QQuickItem *row : column->childItems())
                if (const qsizetype at = steady.indexOf(row->property("text").toString()); at >= 0)
                    tops[at] = row->y();
        return tops;
    };
    report("Governor", 3, 0.1);
    const QList<double> placed = places();
    QVERIFY(!placed.contains(-1) && std::is_sorted(placed.begin(), placed.end()));
    for (const QString &name : QStringList{"Governor", "Torrent", "Koi", "Loom"}) {
        QVERIFY(test.app->show().select(name));
        // The overlay asks the Show for its side a few times a second, so for
        // a moment it still has the last preset's layers.
        QTRY_COMPARE(test.evaluate("debug.stats.layerSummary").toString(),
                     test.app->show().stats().value("layerSummary").toString());
        report(name, 3, 0.1);
        const QSizeF before = size();
        for (const double loud : {0.0, 0.5, 1.0, 2.5}) {
            report(name, 40, loud);
            QCOMPARE(size(), before);
        }
        QCOMPARE(places(), placed);
        // Every one driven is there, by name, in columns of one width.
        const QVariantList driven = test.evaluate("debug.driven").toList();
        const QString table = test.evaluate("debug.table(debug.driven)").toString();
        for (const QVariant &setting : driven)
            QVERIFY2(table.contains(setting.toMap().value("name").toString() + " "), qPrintable(table));
        QCOMPARE(table.count('.') - table.count("post.") - table.count("bg."), driven.size());
        if (!grabs.isEmpty())
            test.window->grabWindow().save(grabs + "/" + name + ".png");
    }
    // Nor do they move with as much to say as they ever have.
    test.evaluate("Settings.blendSeconds = 20");
    test.evaluate("Settings.transition = 'dissolve'");
    test.evaluate("Settings.colorDrift = true");
    shown->setProperty("view", QVariantMap{
        {"fps", 1000}, {"frameMs", 100.5}, {"worstMs", 1000.5}, {"pictureWidth", 3840}, {"pictureHeight", 2160},
        {"pixelWidth", 7680}, {"pixelHeight", 4320}, {"graphics", "A graphics card"}, {"blending", true},
        {"details", QVariantMap{{"engineMs", 100.25}, {"vertices", 12345678}, {"particles", 123456},
                                {"passes", QVariantMap{{"ripples", true}, {"softCopy", true}, {"change", true}, {"bloomLevels", 6}}},
                                {"bufferBytes", 4e9}, {"wide", true}, {"glVersion", "4.6"}, {"building", true},
                                {"changePattern", "dissolve"}, {"changeProgress", 0.5},
                                {"layersPaired", 12}, {"layersArriving", 14},
                                {"visitorNames", QStringList{"Second Voice", "Hummingbird", "Paper Planes"}},
                                {"live", QVariantMap{{"time", 65535.5}, {"frame", 12345678}}}}}});
    QTest::qWait(20);
    QCOMPARE(places(), placed);
    QVERIFY(test.evaluate("debug.changeLine").toString().contains(QString("12 of 14 layers paired").replace(' ', QChar(0xa0))));
    if (!grabs.isEmpty())
        test.window->grabWindow().save(grabs + "/fullest.png");
    // The window and its panels don't change its size either: it is cut off at
    // the picture's edge, and goes along with it.
    QVERIFY(test.app->show().select("Governor"));
    QTRY_COMPARE(test.evaluate("debug.stats.layerSummary").toString(),
                 test.app->show().stats().value("layerSummary").toString());
    report("Governor", 40, 1);
    const QSizeF open = size();
    test.evaluate("win.sidePanel = 'editor'");
    test.evaluate("win.browserVisible = true");
    // No wider than the screen of CI's Windows, 1024, takes.
    for (const int wide : {1000, 800, 640}) {
        test.window->setWidth(wide);
        QTRY_COMPARE(test.evaluate("stage.width").toInt(), wide);
        report("Governor", 40, 1);
        QCOMPARE(size(), open);
        auto *picture = qvariant_cast<QQuickItem *>(test.evaluate("picture"));
        QVERIFY(picture && shown->parentItem()->clip());
        QCOMPARE(shown->parentItem()->mapRectToItem(picture, shown->parentItem()->boundingRect()), picture->boundingRect());
        if (!grabs.isEmpty())
            test.window->grabWindow().save(QString("%1/panels-%2.png").arg(grabs).arg(wide));
    }
    // Glass is named only where it works, which full screen on Windows isn't.
    test.evaluate("Settings.glass = true");
    QVERIFY(test.evaluate("debug.sizeLine").toString().contains("glass"));
    test.evaluate("win.visibility = Window.FullScreen");
    QTRY_VERIFY(test.evaluate("win.fullScreen").toBool());
    QCOMPARE(test.evaluate("debug.sizeLine").toString().contains("glass"), !test.evaluate("win.glassHeld").toBool());
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// The screen is kept on in full screen only, only while the picture is
// drawn, and for a while after the last sound; never in a window. It is asked
// for once, not again at every report of the drawing or every pause.
void TranceTests::screenStaysOnWhileThereIsSomethingToWatch()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    const auto wanted = [&] { return test.evaluate("awake.wanted").toBool(); };
    // What the picture and the sound say, through the window's own handlers.
    const auto draw = [&] { test.evaluate("picture.statsChanged()"); };
    const auto pause = [&] { test.evaluate("Audio.silentChanged()"); };
    // Nothing has been playing.
    test.evaluate("win.visibility = Window.FullScreen");
    QTRY_VERIFY(test.evaluate("win.fullScreen").toBool());
    draw();
    QVERIFY(!wanted());
    // Music, then a pause: still wanted, and not let go in between.
    test.evaluate("awake.heard = true");
    QVERIFY(wanted());
    QSignalSpy changes(qvariant_cast<QObject *>(test.evaluate("awake")), SIGNAL(wantedChanged()));
    QVERIFY(changes.isValid());
    for (int i = 0; i < 20; ++i)
        draw();
    pause();
    pause();
    QVERIFY(wanted());
    QCOMPARE(changes.size(), 0);
    // On a workspace out of sight, where nothing is drawn any more.
    test.evaluate("drawn.interval = 50; drawn.restart()");
    QTRY_VERIFY(!wanted());
    test.evaluate("drawn.interval = 5000");
    draw();
    QVERIFY(wanted());
    // The pause went on.
    test.evaluate("lately.interval = 50");
    pause();
    QTRY_VERIFY(!wanted());
    test.evaluate("awake.heard = true");
    draw();
    QVERIFY(wanted());
    test.evaluate("win.visibility = Window.Windowed");
    QTRY_VERIFY(!wanted());
    QVERIFY(!test.evaluate("win.fullScreen").toBool());
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

#ifdef Q_OS_LINUX
// A stand-in for the desktop's service, which answers when told to and
// keeps what it was asked.
class FakeScreenSaver : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.ScreenSaver")

public:
    QDBusConnection bus;
    explicit FakeScreenSaver(const QDBusConnection &connection) : bus(connection) {}
    int asked = 0;
    QList<uint> held;
    QList<QDBusMessage> waiting;
    void answer()
    {
        const QDBusMessage message = waiting.takeFirst();
        held << ++m_cookie;
        bus.send(message.createReply(m_cookie));
    }

public slots:
    uint Inhibit(const QString &, const QString &)
    {
        ++asked;
        setDelayedReply(true);
        waiting << message();
        return 0;
    }
    void UnInhibit(uint cookie) { held.removeOne(cookie); }

private:
    uint m_cookie = 40;
};
#endif

// Each asking is taken back once, by the number its own answer gave, though
// the answer may come after it is no longer wanted.
void TranceTests::askingToStayOnIsTakenBack()
{
#ifdef Q_OS_LINUX
    if (!QDBusConnection::sessionBus().isConnected())
        QSKIP("No session bus here");
    // On a connection and by a name of its own, so that the desktop's own
    // service is neither asked nor stood in for.
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "fake-screensaver");
    const QString service = "io.github.insomniarox.trance.FakeScreenSaver";
    FakeScreenSaver desktop(bus);
    QVERIFY(bus.registerService(service));
    QVERIFY(bus.registerObject("/org/freedesktop/ScreenSaver", &desktop, QDBusConnection::ExportAllSlots));
    {
        Awake awake(service, nullptr);
        awake.setWanted(true);
        QTRY_COMPARE(desktop.waiting.size(), 1);
        desktop.answer();
        QTest::qWait(50);
        QCOMPARE(desktop.held.size(), 1);
        awake.setWanted(false);
        QTRY_VERIFY(desktop.held.isEmpty());

        // Off again, and on and off, before the answer is in: asked once,
        // and what the answer gave is taken back.
        awake.setWanted(true);
        QTRY_COMPARE(desktop.waiting.size(), 1);
        awake.setWanted(false);
        awake.setWanted(true);
        awake.setWanted(false);
        desktop.answer();
        QTRY_VERIFY(desktop.held.isEmpty());
        QCOMPARE(desktop.asked, 2);

        // Refused, it is asked again the next time.
        awake.setWanted(true);
        QTRY_COMPARE(desktop.waiting.size(), 1);
        bus.send(desktop.waiting.takeFirst().createErrorReply(QDBusError::Failed, "no"));
        QTest::qWait(50);
        awake.setWanted(false);
        awake.setWanted(true);
        QTRY_COMPARE(desktop.waiting.size(), 1);
        desktop.answer();
        QTest::qWait(50);
        QCOMPARE(desktop.held.size(), 1);

        // A desktop that starts again knows nothing of it, and is asked anew.
        QVERIFY(bus.unregisterService(service));
        desktop.held.clear();
        QVERIFY(bus.registerService(service));
        QTRY_COMPARE(desktop.waiting.size(), 1);
        desktop.answer();
        QTest::qWait(50);
        QCOMPARE(desktop.held.size(), 1);
    }
    // Gone with the window, it holds nothing.
    QTRY_VERIFY(desktop.held.isEmpty());
    QDBusConnection::disconnectFromBus("fake-screensaver");
#elif defined(Q_OS_MACOS)
    // How many of Trance's own macOS says this process holds; AppKit may
    // hold others.
    const auto held = [] {
        CFDictionaryRef all = nullptr;
        if (IOPMCopyAssertionsByProcess(&all) != kIOReturnSuccess || !all)
            return -1;
        const int pid = int(QCoreApplication::applicationPid());
        CFNumberRef key = CFNumberCreate(nullptr, kCFNumberIntType, &pid);
        const auto mine = static_cast<CFArrayRef>(CFDictionaryGetValue(all, key));
        int count = 0;
        for (CFIndex i = 0; mine && i < CFArrayGetCount(mine); ++i) {
            const auto one = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(mine, i));
            const auto name = static_cast<CFStringRef>(CFDictionaryGetValue(one, kIOPMAssertionNameKey));
            if (name && CFEqual(name, CFSTR("Trance is showing music")))
                ++count;
        }
        CFRelease(key);
        CFRelease(all);
        return count;
    };
    {
        Awake awake;
        QCOMPARE(held(), 0);
        awake.setWanted(true);
        QTRY_COMPARE(held(), 1);
        awake.setWanted(false);
        QTRY_COMPARE(held(), 0);
        awake.setWanted(true);
        QTRY_COMPARE(held(), 1);
    }
    // Gone with the window, it holds nothing.
    QTRY_COMPARE(held(), 0);
#elif defined(Q_OS_WIN)
    // Windows answers with the state that was set before.
    {
        Awake awake;
        awake.setWanted(true);
        QCOMPARE(SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED),
                 EXECUTION_STATE(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED));
    }
    QCOMPARE(SetThreadExecutionState(ES_CONTINUOUS), EXECUTION_STATE(ES_CONTINUOUS));
#endif
}

// Not a check but a tool, run when asked: TRANCE_BENCH=N stars a preset
// N times with the browser open, and says how much longer a frame takes
// for it, everything the window does for the change included (the
// bindings, the browser's rows, drawing it).
void TranceTests::browserStarCost()
{
    const int count = qEnvironmentVariableIntValue("TRANCE_BENCH");
    if (count <= 0)
        QSKIP("A tool: set TRANCE_BENCH to how many stars to time");
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    test.evaluate("win.toggleBrowser()");
    QTest::qWait(1000);
    test.window->grabWindow();
    QList<double> plain, starred;
    QElapsedTimer timer;
    for (int i = 0; i < count; ++i) {
        timer.start();
        test.window->grabWindow();
        plain << timer.nsecsElapsed() / 1e6;
        timer.start();
        test.app->catalog().toggleFavorite("Aurora");
        test.window->grabWindow();
        starred << timer.nsecsElapsed() / 1e6;
        QTest::qWait(20);
    }
    std::sort(plain.begin(), plain.end());
    std::sort(starred.begin(), starred.end());
    qInfo("A frame: median %.2f ms, worst %.2f. With a star: median %.2f ms, worst %.2f", plain[count / 2],
          plain.last(), starred[count / 2], starred.last());
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// The problems under the editor name where they are as the editor does,
// and a click on one shows it: its tab, its layer open, its row in view.
void TranceTests::problemsSayWhereTheyAre()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    QVERIFY(test.app->editor().newPreset("Placed"));
    test.app->editor().setPresetText(R"({ "name": "Placed", "frame": "zoom = 1.05",
        "feedback": { "zoom": 1.1 }, "post": { "bloom": "k = 1; k" },
        "layers": [ { "type": "wave" }, { "type": "shape", "instances": 3, "code": "alpha = 0.5" } ] })");
    test.evaluate("win.sidePanel = 'editor'; win.editorTab = 0");
    QTest::qWait(300);
    const auto place = [&](const QString &path) {
        QString error;
        const QVariantMap result = test.evaluate("editor.item.placeOf('" + path + "')", &error).toMap();
        return QString("%1 %2 %3").arg(result.value("tab").toInt()).arg(result.value("layer").toInt())
            .arg(result.value("text").toString()) + error;
    };
    QCOMPARE(place("feedback.zoom"), QString("0 -1 Motion · Zoom"));
    QCOMPARE(place("post.bloom"), QString("2 -1 Look · Bloom"));
    QCOMPARE(place("layers.1.code"), QString("1 1 Layers · Layer 2, Shape · Copy code"));
    QCOMPARE(place("frame"), QString("1 -1 Layers · frame"));
    QCOMPARE(place("json"), QString("3 -1 JSON"));
    QCOMPARE(place(""), QString("-1 -1 The preset"));
    QStringList paths;
    for (const QVariant &problem : test.app->editor().problems())
        paths << problem.toMap().value("path").toString();
    QVERIFY2(paths.contains("layers.1.code") && paths.contains("feedback.zoom"), qPrintable(paths.join(", ")));
    // A warning shows yellow and an error red, on the row as in the list.
    QCOMPARE(test.evaluate("Editor.field('feedback.zoom').error").toBool(), false);
    QCOMPARE(test.evaluate("Editor.field('post.bloom').error").toBool(), true);
    // A folded card shows the worst problem in its layer: the copy code's warning.
    test.evaluate("win.editorTab = 1");
    QTest::qWait(200);
    QCOMPARE(test.evaluate("editor.item.findPath(editor.item, 'layers.1').problemLevel").toInt(), 1);
    QCOMPARE(test.evaluate("editor.item.findPath(editor.item, 'layers.0').problemLevel").toInt(), 0);

    test.evaluate("editor.item.reveal('layers.1.code')");
    QCOMPARE(test.evaluate("win.editorTab").toInt(), 1);
    QCOMPARE(test.evaluate("editor.item.open[1] === true").toBool(), true);
    // The copy code sits at the foot of a card opened below the fold; it
    // is scrolled to where it shows.
    const auto top = [&] {
        return test.evaluate("editor.item.findPath(editor.item, 'layers.1.code').mapToItem(editor.item, 0, 0).y").toDouble();
    };
    QTRY_VERIFY2(top() > 0 && top() < test.evaluate("editor.item.height").toDouble() - 60, qPrintable(QString::number(top())));
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// Not a check but a tool, run when asked: TRANCE_BENCH=N moves a slider
// N times with the editor open, and says how much longer a frame takes
// for each tick, all the window does for it included: the rows asking
// again, the recompile, drawing the frame.
void TranceTests::editorTickCost()
{
    const int count = qEnvironmentVariableIntValue("TRANCE_BENCH");
    if (count <= 0)
        QSKIP("A tool: set TRANCE_BENCH to how many slider ticks to time");
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    // Aurora, unless another is named: TRANCE_BENCH_PRESET=Prism has nine layers.
    const QString preset = qEnvironmentVariable("TRANCE_BENCH_PRESET", "Aurora");
    QVERIFY(test.app->show().select(preset));
    test.evaluate("win.sidePanel = 'editor'; win.editorTab = 0");
    QTest::qWait(1000);
    test.window->grabWindow();
    QList<double> plain, ticked;
    QElapsedTimer timer;
    for (int i = 0; i < count; ++i) {
        timer.start();
        test.window->grabWindow();
        plain << timer.nsecsElapsed() / 1e6;
        timer.start();
        test.app->editor().setParam("feedback.zoom", 1.0 + 0.001 * (i % 50));
        test.window->grabWindow();
        ticked << timer.nsecsElapsed() / 1e6;
        QTest::qWait(20);
    }
    std::sort(plain.begin(), plain.end());
    std::sort(ticked.begin(), ticked.end());
    qInfo("%s: a frame: median %.2f ms, worst %.2f. With a tick: median %.2f ms, worst %.2f", qPrintable(preset),
          plain[count / 2], plain.last(), ticked[count / 2], ticked.last());
    QVERIFY2(test.said.isEmpty(), qPrintable(test.said.join('\n')));
}

// Lasting silence is said once, then the picture has the window to itself
// until the pointer moves.
void TranceTests::waitingForMusicIsSaidOnce()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL here");
    QVERIFY2(test.ok(), qPrintable(test.said.join('\n')));
    test.evaluate("hintTimer.stop(); quietTimer.stop(); quietTimer.interval = 50; quietNote.interval = 400");
    QCOMPARE(test.evaluate("Audio.silent").toBool(), true);
    QCOMPARE(test.evaluate("Audio.error").toString(), QString());
    const auto said = [&] { return test.evaluate("statusLabel.text").toString(); };
    test.evaluate("pointer.shown = false; quietTimer.start()");
    QTRY_VERIFY(said().startsWith("Waiting for music."));
    QTRY_COMPARE(said(), QString());
    test.evaluate("pointer.shown = true");
    QVERIFY(said().startsWith("Waiting for music."));
    test.evaluate("pointer.shown = false");
    QCOMPARE(said(), QString());
}

// A new preset opens as text, selected, with the keyboard: a paste puts the
// preset copied from the list, or anywhere, in its place. Saved, it is one
// file, under the name the text gave it.
void TranceTests::newPresetTakesAPaste()
{
    TestWindow test;
    test.open();
    if (!test.hasOpenGL)
        QSKIP("No OpenGL context here");
    QVERIFY2(test.ok(), qPrintable("The window didn't load: " + test.said.join('\n')));
    if (!QTest::qWaitForWindowActive(test.window))
        QSKIP("The window never had the keyboard here");
    Editor &editor = test.app->editor();
    test.app->copyPreset("Aurora");
    QString copied = QGuiApplication::clipboard()->text();
    QCOMPARE(QJsonDocument::fromJson(copied.toUtf8()).object().value("name").toString(), QString("Aurora"));
    test.app->copyText(copied.replace("\"name\": \"Aurora\"", "\"name\": \"Pasted\""));

    test.evaluate("win.newPreset()");
    QTRY_VERIFY(test.evaluate("nameDialog.opened").toBool());
    for (const char key : {'M', 'i', 'n', 'e'})
        QTest::keyClick(test.window, key);
    QTest::keyClick(test.window, Qt::Key_Return);
    QTRY_COMPARE(test.evaluate("win.editorTab").toInt(), 3);
    QCOMPARE(editor.name(), QString("Mine"));
    QTRY_VERIFY(test.evaluate("win.typing").toBool());
    QTest::keyClick(test.window, Qt::Key_V, Qt::ControlModifier);
    test.evaluate("win.save()");
    QCOMPARE(editor.name(), QString("Pasted"));
    QCOMPARE(QDir(test.app->library().userDirectory()).entryList({"*.json"}), QStringList{"pasted.json"});

    // The one showing is copied as it stands, changes and all.
    editor.setParam("author", "Someone");
    test.app->copyPreset("Pasted");
    QVERIFY(QGuiApplication::clipboard()->text().contains("Someone"));
}

QTEST_MAIN(TranceTests)
#include "window.moc"
