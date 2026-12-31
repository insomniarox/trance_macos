// The desktop modes, the remote, the command line and render.
#include "tests.h"

// What moves the place the window listens, along with USERNAME on Windows.
#ifdef Q_OS_MACOS
static const char *const ListensUnder = "HOME";
// A socket's path may take 104 bytes on macOS, and the temporary folder there
// with Application Support in it takes more.
static const QString ShortFolder = "/tmp/trance-XXXXXX";
#else
static const char *const ListensUnder = "XDG_RUNTIME_DIR";
static const QString ShortFolder = QDir::tempPath() + "/trance-XXXXXX";
#endif

// `trance wallpaper` and `trance screensaver` show what the window is set
// to, and change nothing of it: they run on a copy of its folder.
void TranceTests::desktopRunsOnACopy()
{
    QTemporaryDir folder;
    const QString from = folder.filePath("trance"), to = folder.filePath("run/trance-wallpaper");
    const auto write = [](const QString &path, const QByteArray &text) {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    };
    write(from + "/settings.ini", "[General]\nlastPreset=Aurora\nglass=true\nsource=demo\ncycleSeconds=45\ndebug=true\n");
    write(from + "/lists.json", "{}");
    write(from + "/presets/mine.json", "{\"name\": \"Mine\"}");
    const auto contents = [&] {
        QMap<QString, QByteArray> all;
        QDirIterator files(from, QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            QFile file(files.next());
            if (file.open(QIODevice::ReadOnly))
                all.insert(file.fileName(), file.readAll());
        }
        return all;
    };
    const auto before = contents();
    QCOMPARE(before.size(), 3);

    // What an earlier run left is gone.
    write(to + "/presets/old.json", "{}");
    QVERIFY(desktop::copyConfig(from, to, false));
    QVERIFY(!QFile::exists(to + "/presets/old.json"));
    QVERIFY(QFile::exists(to + "/presets/mine.json"));
    {
        App trance(to, false);
        QCOMPARE(trance.settings().cycleSeconds(), 45);
        // The window's glass is not the wallpaper's, and the demo track
        // would play out loud.
        QVERIFY(!trance.settings().glass());
        QCOMPARE(trance.settings().source(), QString("system"));
        // Nothing would show the debug overlay's sources, asked for every 5 s.
        QVERIFY(!trance.settings().debug());
        QCOMPARE(trance.editor().name(), QString("Aurora"));
        // A show that goes on, and everything it keeps.
        trance.show().random();
        QVERIFY(trance.editor().name() != "Aurora");
        trance.show().toggleFavorite();
        trance.settings().setLocked(true);
        trance.settings().setCycleSeconds(10);
    }
    QCOMPARE(contents(), before);
    QVERIFY(desktop::copyConfig(from, to, true));
    QVERIFY(QSettings(to + "/settings.ini", QSettings::IniFormat).value("glass").toBool());
    // Before the window was ever opened there is nothing to copy.
    QVERIFY(desktop::copyConfig(folder.filePath("none"), to, false));
}

// A hidden wallpaper comes back on the preset it went away on, and the
// time to the next change starts over then.
void TranceTests::hiddenWallpaperHoldsItsPreset()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    app.settings().setCycleSeconds(1);
    const QString shown = app.editor().name();
    app.show().setHeld(true);
    QCOMPARE(app.show().stats().value("waiting").toString(), QString("hidden"));
    QTest::qWait(1600);
    QCOMPARE(app.editor().name(), shown);
    app.show().setHeld(false);
    QCOMPARE(app.show().stats().value("waiting").toString(), QString());
    QVERIFY(app.show().stats().value("nextIn").toDouble() > 0.8);
    // Let go, it moves on as before.
    QTRY_VERIFY_WITH_TIMEOUT(app.editor().name() != shown, 6000);
}

void TranceTests::screensaverSeesSomebodyComeBack()
{
    desktop::Dismissal dismissal;
    QSignalSpy dismissed(&dismissal, &desktop::Dismissal::dismissed);
    QObject window, other;
    const auto moved = [&](QObject *to, double x, double y) {
        QMouseEvent event(QEvent::MouseMove, QPointF(x, y), QPointF(x, y), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        dismissal.eventFilter(to, &event);
        const int count = int(dismissed.count());
        dismissed.clear();
        return count;
    };
    // Coming up under the pointer is no movement, nor is a nudge, on
    // each screen; what adds up to more is.
    QCOMPARE(moved(&window, 500, 400), 0);
    QCOMPARE(moved(&window, 504, 403), 0);
    QCOMPARE(moved(&other, 10, 10), 0);
    QCOMPARE(moved(&window, 508, 406), 1);

    const auto sent = [&](QEvent &&event) {
        dismissal.eventFilter(&window, &event);
        const int count = int(dismissed.count());
        dismissed.clear();
        return count;
    };
    QCOMPARE(sent(QKeyEvent(QEvent::KeyPress, Qt::Key_Shift, Qt::ShiftModifier)), 1);
    QCOMPARE(sent(QKeyEvent(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a")), 1);
    // The key it was started with, still held or let go.
    QCOMPARE(sent(QKeyEvent(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a", true)), 0);
    QCOMPARE(sent(QKeyEvent(QEvent::KeyRelease, Qt::Key_A, Qt::NoModifier)), 0);
    QCOMPARE(sent(QMouseEvent(QEvent::MouseButtonPress, QPointF(), QPointF(), Qt::LeftButton, Qt::LeftButton,
                              Qt::NoModifier)), 1);
    QCOMPARE(sent(QWheelEvent(QPointF(), QPointF(), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                              Qt::NoScrollPhase, false)), 1);
    QCOMPARE(sent(QTouchEvent(QEvent::TouchBegin)), 1);
    QCOMPARE(sent(QEvent(QEvent::Expose)), 0);
}

// Neither is an ordinary window in a compositor without a layer shell,
// nor here, where there is no compositor.
void TranceTests::desktopCommandsSayWhyTheyCant()
{
    QString error;
    QVERIFY(desktop::Session::isCommand("wallpaper") && desktop::Session::isCommand("screensaver"));
    QVERIFY(!desktop::Session::isCommand("Neon Tunnel"));
    desktop::Session session;
    QVERIFY(!session.begin({"wallpaper"}, &error));
    QVERIFY2(error.startsWith("trance wallpaper needs") || error.startsWith("This Trance was built without"),
             qPrintable(error));
    QVERIFY(!session.begin({"screensaver", "--glass"}, &error));
    QVERIFY2(error.startsWith("Unknown option --glass"), qPrintable(error));
}

// What starts the wallpaper hides and shows it with a word a line on its
// input, which can come in pieces or run on, and which ends one day.
void TranceTests::wallpaperHearsHideAndShow()
{
#ifdef Q_OS_WIN
    QSKIP("There is no wallpaper on Windows");
#else
    int ends[2];
    QVERIFY(::pipe(ends) == 0);
    const auto say = [&](const QByteArray &text) { return ::write(ends[1], text.constData(), size_t(text.size())) == text.size(); };
    auto orders = std::make_unique<desktop::Orders>(ends[0]);
    QSignalSpy hidden(orders.get(), &desktop::Orders::hidden);
    // What it has said since last asked, once that many words are in.
    const auto heard = [&](int count) {
        if (!QTest::qWaitFor([&] { return hidden.count() >= count; }, 2000))
            return QList<bool>{};
        QTest::qWait(20);
        QList<bool> words;
        for (const QList<QVariant> &call : std::as_const(hidden))
            words.append(call.at(0).toBool());
        hidden.clear();
        return words;
    };
    QVERIFY(say("hide\n"));
    QCOMPARE(heard(1), QList<bool>{true});
    // Half a word is waited out, and the rest heard with what follows.
    QVERIFY(say("sh"));
    QTest::qWait(50);
    QCOMPARE(hidden.count(), 0);
    QVERIFY(say("ow\nwave\n  hide \r\nshow\n"));
    QCOMPARE(heard(3), (QList<bool>{false, true, false}));
    // A line that runs on is no word, nor is its end.
    QVERIFY(say(QByteArray(300, 'x') + "hide\nshow\n"));
    QCOMPARE(heard(1), QList<bool>{false});
    QVERIFY(orders->listening());
    // The end: nothing more, and nothing read again and again.
    ::close(ends[1]);
    QTRY_VERIFY(!orders->listening());
    QCOMPARE(hidden.count(), 0);
    orders.reset();
    ::close(ends[0]);
#endif
}

// `trance next` and friends, as the window hears them. The command waits
// for its answer, so it is given a thread of its own to wait on.
void TranceTests::remoteSteersTheWindow()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    const QString name = dir.filePath("remote.sock");
    const auto ask = [&](const QString &request) {
        QString answer;
        std::atomic<bool> done{false};
        std::thread asking([&] {
            if (remote::send(request, &answer, name, 1000) != remote::Sent::Answered)
                answer = "nobody";
            done = true;
        });
        while (!done)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        asking.join();
        return answer;
    };
    // State, as one line of JSON after "ok ".
    const auto state = [&] {
        const QString answer = ask("State");
        if (!answer.startsWith("ok "))
            return QJsonObject{{"answer", answer}};
        return QJsonDocument::fromJson(answer.mid(3).toUtf8()).object();
    };
    QCOMPARE(ask("Current"), QString("nobody"));

    // What a window that crashed left in the way doesn't keep this one out.
    write(name, "left behind");
    auto server = std::make_unique<remote::Server>(app.show(), app.settings(), app.editor(), nullptr, name);
    QVERIFY(server->isListening());
    QCOMPARE(ask("Current"), "ok " + app.editor().name());
    QCOMPARE(ask("Select Whitecaps"), QString("ok"));
    QCOMPARE(app.editor().name(), QString("Whitecaps"));
    QCOMPARE(ask("Select Nothing By This Name"), QString("no"));
    QCOMPARE(app.editor().name(), QString("Whitecaps"));
    // One that is listed but can't be shown says so (B16, audit 2), and
    // isn't the one the next start opens on.
    QJsonObject cracked = Library::readFile(":/presets/aurora.json", nullptr);
    cracked["name"] = "Cracked";
    QJsonObject feedback = cracked.value("feedback").toObject();
    feedback["zoom"] = "1 + basss";
    cracked["feedback"] = feedback;
    QDir().mkpath(dir.filePath("presets"));
    write(dir.filePath("presets/cracked.json"), QJsonDocument(cracked).toJson());
    QCOMPARE(ask("Select Cracked"), QString("broken"));
    QCOMPARE(app.settings().file().value("lastPreset").toString(), QString("Whitecaps"));
    // Nor one that isn't JSON, which opens as its text to be fixed.
    write(dir.filePath("presets/torn.json"), "{ not json");
    app.catalog().reload();
    QCOMPARE(ask("Select torn"), QString("broken"));
    QVERIFY(app.show().select("Whitecaps"));
    const bool locked = app.settings().locked();
    QCOMPARE(state(), (QJsonObject{{"preset", "Whitecaps"}, {"source", app.settings().source()},
                                   {"locked", locked}}));
    QCOMPARE(ask("ToggleLock"), QString("ok"));
    QCOMPARE(app.settings().locked(), !locked);
    QCOMPARE(state().value("locked").toBool(), !locked);
    QCOMPARE(ask("ToggleLock"), QString("ok"));
    QCOMPARE(state().value("locked").toBool(), locked);
    QCOMPARE(ask("Next"), QString("ok"));
    // Unsaved changes are not thrown away from a key binding: the preset
    // stays, edits and all, and the command is told why.
    const QString editing = app.editor().name();
    app.editor().setParam("feedback.zoom", "1.05");
    QVERIFY(app.editor().dirty());
    for (const QString &change : QStringList{"Next", "Previous", "Random", "Select Whitecaps", "Mashup"})
        QCOMPARE(ask(change), QString("unsaved"));
    QCOMPARE(app.editor().name(), editing);
    QVERIFY(app.editor().dirty());
    QCOMPARE(ask("Current"), "ok " + editing);
    app.editor().revert();
    QCOMPARE(ask("Next"), QString("ok"));
    // An application goes by its name alone; anything else by its id.
    QCOMPARE(ask("Source Spotify"), QString("ok"));
    QCOMPARE(app.settings().source(), QString("app:Spotify"));
    QCOMPARE(state().value("source").toString(), QString("app:Spotify"));
    QCOMPARE(ask("Source microphone"), QString("ok"));
    QCOMPARE(app.settings().source(), QString("microphone"));
    QCOMPARE(state().value("source").toString(), QString("microphone"));
    QCOMPARE(state().value("preset").toString(), app.editor().name());
    // A name with a space and quotes in it stays one line, and comes back whole.
    QJsonObject quoted = Library::readFile(":/presets/aurora.json", nullptr);
    quoted["name"] = "Say \"Hi\" Now";
    write(dir.filePath("presets/quoted.json"), QJsonDocument(quoted).toJson());
    QCOMPARE(ask("Select Say \"Hi\" Now"), QString("ok"));
    QVERIFY(!ask("State").contains('\n'));
    QCOMPARE(state().value("preset").toString(), QString("Say \"Hi\" Now"));
    QCOMPARE(ask("Source"), QString("no"));
    // A word it doesn't know is told apart from one that failed, so a
    // newer command can say the window is older than it.
    QCOMPARE(ask("Dance"), QString("unknown"));
    QCoreApplication::setApplicationVersion("9.9.9");
    QCOMPARE(ask("Version"), QString("ok 9.9.9"));
    QCoreApplication::setApplicationVersion(QString());
    // Quit answers first and then goes; not with unsaved changes.
    int quits = 0;
    server->setQuit([&] { ++quits; });
    app.editor().setParam("feedback.zoom", "1.05");
    QCOMPARE(ask("Quit"), QString("unsaved"));
    QCoreApplication::processEvents();
    QCOMPARE(quits, 0);
    app.editor().revert();
    QCOMPARE(ask("Quit"), QString("ok"));
    QTRY_COMPARE(quits, 1);

    // A request longer than any word and its argument, with no end to
    // its line, is let go rather than kept in memory.
    QLocalSocket flood;
    flood.connectToServer(name);
    QVERIFY(flood.waitForConnected(1000));
    flood.write(QByteArray(64 * 1024, 'x'));
    QTRY_COMPARE(flood.state(), QLocalSocket::UnconnectedState);
}

// trance quit and trance version as a script sees them: against no
// window, this version's window, and one from before 0.4.3, which
// answers "no" to every word it doesn't know. The place the window
// listens is the test's own, so a Trance that is open here is left alone.
void TranceTests::cliTalksToTheWindow()
{
    QTemporaryDir dir(ShortFolder);
    const QByteArray runtime = qgetenv(ListensUnder), user = qgetenv("USERNAME");
    qputenv(ListensUnder, dir.path().toUtf8());
    qputenv("USERNAME", QFileInfo(dir.path()).fileName().toUtf8());
    QVERIFY(remote::defaultName().contains(QFileInfo(dir.path()).fileName()));
    // The command waits for its answer, so it runs on a thread of its
    // own while this one answers.
    const auto run = [](const QStringList &arguments, int *code) {
        QByteArray out;
        std::atomic<bool> done{false};
        std::thread running([&] {
            out = printed(arguments, code);
            done = true;
        });
        while (!done)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        running.join();
        return QString::fromUtf8(out).trimmed();
    };
    int code = -1;
    QCoreApplication::setApplicationVersion("9.9.9");

    // No window: quitting has nothing to do, and that's not a failure.
    QCOMPARE(run({"trance", "quit"}, &code), QString("Trance isn't running."));
    QCOMPARE(code, 0);
    QCOMPARE(run({"trance", "version"}, &code), QString("trance 9.9.9, window not running"));
    // What it can do comes as words, the same with a window or without;
    // what this one was built with decides the wallpaper's.
    const auto versionJson = [&] {
        QJsonObject object = QJsonDocument::fromJson(run({"trance", "version", "--json"}, &code).toUtf8()).object();
        const QJsonArray can = object.take("capabilities").toArray();
        QStringList words;
        for (const QJsonValue &word : can)
            words.append(word.toString());
        for (const QString &word : words)
            if (!QStringList{"lists", "wallpaper", "wallpaper-hide", "screensaver"}.contains(word))
                object.insert("unknown capability", word);
        if (words.contains("wallpaper") != words.contains("wallpaper-hide") || !words.contains("lists"))
            object.insert("capabilities", can);
        return object;
    };
    QCOMPARE(versionJson(), (QJsonObject{{"version", "9.9.9"}, {"running", false}, {"window", ""}}));
    QCOMPARE(code, 0);
    QCOMPARE(run({"trance", "current", "--json"}, &code), QString());
    QCOMPARE(code, 1);

    {
        App app(dir.filePath("config"), false);
        remote::Server server(app.show(), app.settings(), app.editor());
        QVERIFY(server.isListening());
        int quits = 0;
        server.setQuit([&] { ++quits; });
        QCOMPARE(run({"trance", "version"}, &code), QString("trance 9.9.9, window 9.9.9"));
        QCOMPARE(versionJson(), (QJsonObject{{"version", "9.9.9"}, {"running", true}, {"window", "9.9.9"}}));
        // current as it always was, and with --json the three things a bar shows.
        QCOMPARE(run({"trance", "current"}, &code), app.editor().name());
        QCOMPARE(code, 0);
        const QString printedState = run({"trance", "current", "--json"}, &code);
        QCOMPARE(code, 0);
        QCOMPARE(QJsonDocument::fromJson(printedState.toUtf8()).object(),
                 (QJsonObject{{"preset", app.editor().name()}, {"source", app.settings().source()},
                              {"locked", app.settings().locked()}}));
        QVERIFY(printedState.contains('\n'));
        app.editor().setParam("feedback.zoom", "1.05");
        run({"trance", "quit"}, &code);
        QCOMPARE(code, 1);
        app.editor().revert();
        run({"trance", "quit"}, &code);
        QCOMPARE(code, 0);
        QTRY_COMPARE(quits, 1);
    }

    {
        // A 0.4.2 window, as far as the command can tell.
        QLocalServer old;
        QVERIFY(old.listen(remote::defaultName()));
        connect(&old, &QLocalServer::newConnection, &old, [&old] {
            QLocalSocket *client = old.nextPendingConnection();
            connect(client, &QLocalSocket::readyRead, client, [client] {
                client->readAll();
                client->write("no\n");
                client->flush();
                client->disconnectFromServer();
            });
        });
        QCOMPARE(run({"trance", "version"}, &code), QString("trance 9.9.9, window older than 0.4.3; restart it to update"));
        QCOMPARE(code, 0);
        run({"trance", "quit"}, &code);
        QCOMPARE(code, 1);
        QCOMPARE(run({"trance", "current", "--json"}, &code), QString());
        QCOMPARE(code, 1);
    }

    {
        // A window that takes the request and is too busy to answer:
        // not "isn't running", and quitting it hasn't been done.
        QLocalServer frozen;
        QVERIFY(frozen.listen(remote::defaultName()));
        QCOMPARE(run({"trance", "quit"}, &code), QString());
        QCOMPARE(code, 1);
    }

    QCoreApplication::setApplicationVersion(QString());
    qputenv(ListensUnder, runtime);
    qputenv("USERNAME", user);
}

// A window that is closing still takes a request for a moment, and then
// goes without a word. That is no window, so a new start waits its turn
// rather than give up; one that stays and says nothing is still there.
void TranceTests::closingWindowIsNoWindow()
{
    QTemporaryDir dir;
#ifdef Q_OS_WIN
    const QString name = "trance-test-" + QFileInfo(dir.path()).fileName();
#else
    const QString name = dir.filePath("closing.sock");
#endif
    const auto ask = [&](int timeout, const std::function<void()> &meanwhile) {
        std::atomic<bool> done{false};
        remote::Sent sent = remote::Sent::Answered;
        std::thread asking([&] {
            QString reply;
            sent = remote::send("Current", &reply, name, timeout);
            done = true;
        });
        meanwhile();
        while (!done)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        asking.join();
        return sent;
    };
    auto closing = std::make_unique<QLocalServer>();
    QVERIFY(closing->listen(name));
    QCOMPARE(ask(300, [] {}), remote::Sent::NoAnswer);
    QCOMPARE(ask(5000, [&] {
        QTest::qWait(200);
        closing.reset();
    }), remote::Sent::NoWindow);
}

// A second `trance open` while a window is open: what it asks for goes to
// that window, which stays the only one (main.cpp holds remote::lockPath()
// while a window is open). The place is the test's own, so a Trance that is
// open here is left alone.
void TranceTests::secondStartHandsOver()
{
    QTemporaryDir dir(ShortFolder);
    const QByteArray runtime = qgetenv(ListensUnder), user = qgetenv("USERNAME");
    qputenv(ListensUnder, dir.path().toUtf8());
    qputenv("USERNAME", QFileInfo(dir.path()).fileName().toUtf8());
    // The start waits for its answer, so it runs on a thread of its own
    // while this one answers; -1 is no window answering.
    int code = 0;
    const auto start = [&](const QStringList &arguments) {
        QByteArray out;
        std::atomic<bool> done{false};
        std::thread starting([&] {
            out = printedBy([&] { return handOver(arguments).value_or(-1); }, &code);
            done = true;
        });
        while (!done)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        starting.join();
        return QString::fromUtf8(out).trimmed();
    };

    // Two starts: the lock lets one through.
    QLockFile first(remote::lockPath()), second(remote::lockPath());
    QVERIFY(first.tryLock(0));
    QVERIFY(!second.tryLock(0));
    QCOMPARE(start({}), QString());
    QCOMPARE(code, -1);

    App app(dir.filePath("config"), false);
    remote::Server server(app.show(), app.settings(), app.editor());
    QVERIFY(server.isListening());
    QCOMPARE(start({}), QString("Trance is already running."));
    QCOMPARE(code, 0);
    QCOMPARE(start({"Whitecaps"}), QString("Trance is already running; it shows Whitecaps now."));
    QCOMPARE(code, 0);
    QCOMPARE(app.editor().name(), QString("Whitecaps"));
    start({"Nothing By This Name"});
    QCOMPARE(code, 1);
    QCOMPARE(app.editor().name(), QString("Whitecaps"));
    // A file, named from the folder the start was made in, which the
    // window's isn't.
    QJsonObject own = Library::readFile(":/presets/aurora.json", nullptr);
    own["name"] = "Handed Over";
    write(dir.filePath("handed.json"), QJsonDocument(own).toJson());
    const QString folder = QDir::currentPath();
    QDir::setCurrent(dir.path());
    start({"handed.json"});
    QDir::setCurrent(folder);
    QCOMPARE(code, 0);
    QCOMPARE(app.editor().name(), QString("Handed Over"));
    write(dir.filePath("unreadable.json"), "{");
    start({dir.filePath("unreadable.json")});
    QCOMPARE(code, 1);
    // One with a mistake goes to the editor to be fixed, and isn't drawn.
    QJsonObject feedback = own.value("feedback").toObject();
    feedback["zoom"] = "1 + basss";
    own["feedback"] = feedback;
    own["name"] = "Mistaken";
    write(dir.filePath("mistaken.json"), QJsonDocument(own).toJson());
    QVERIFY(start({dir.filePath("mistaken.json")}).isEmpty());
    QCOMPARE(code, 1);
    QCOMPARE(app.editor().name(), QString("Mistaken"));
    QVERIFY(!app.editor().drawn());
    QVERIFY(app.show().select("Whitecaps"));
    // Unsaved changes stay, as from a key binding.
    app.editor().setParam("feedback.zoom", "1.05");
    QCOMPARE(start({"Skyline"}), QString());
    QCOMPARE(code, 1);
    QCOMPARE(app.editor().name(), QString("Whitecaps"));
    app.editor().revert();

    qputenv(ListensUnder, runtime);
    qputenv("USERNAME", user);
}

// What render --json prints, name by name: the site's captures and the
// census read these, so one renamed or dropped is a change to say.
void TranceTests::renderJsonKeepsItsFields()
{
    QOpenGLContext context; // only to know whether there is OpenGL here
    if (!context.create())
        QSKIP("No OpenGL context here");
    QTemporaryDir dir;
    const auto fields = [&](const QStringList &more) {
        int code = -1;
        const QByteArray out = printed(QStringList{"trance", "render", "Whitecaps", "--size", "64x36", "--fps", "10",
                                                   "--seconds", "1", "--json"} + more, &code);
        QJsonObject object = QJsonDocument::fromJson(out).object();
        object.insert("exit", code);
        return object;
    };
    const QJsonObject picture = fields({"-o", dir.filePath("one.png")});
    QCOMPARE(picture.keys(), (QStringList{"clipped", "exit", "height", "mean", "ms", "output", "preset", "problems",
                                          "vertices", "width"}));
    QCOMPARE(picture["exit"].toInt(), 0);
    QCOMPARE(picture["preset"].toString(), QString("Whitecaps"));
    QCOMPARE(QFileInfo(picture["output"].toString()), QFileInfo(dir.filePath("one.png")));
    QCOMPARE(picture["width"].toInt(), 64);
    QCOMPARE(picture["height"].toInt(), 36);
    for (const char *number : {"clipped", "mean", "ms", "vertices"})
        QVERIFY2(picture[number].isDouble() && picture[number].toDouble() >= 0, number);
    QVERIFY(picture["mean"].toDouble() > 0 && picture["vertices"].toInt() > 0);
    QVERIFY(picture["problems"].isArray());

    const QJsonObject frames = fields({"--frames", dir.filePath("frames")});
    QCOMPARE(frames.keys(), (QStringList{"count", "exit", "fps", "frames", "height", "preset", "problems", "width"}));
    QCOMPARE(frames["count"].toInt(), 10);
    QCOMPARE(frames["fps"].toInt(), 10);
}

// render --frames: every frame from --start on, numbered from one, for
// ffmpeg to make a video of.
void TranceTests::renderWritesFrames()
{
    QOpenGLContext context; // only to know whether there is OpenGL here
    if (!context.create())
        QSKIP("No OpenGL context here");
    QTemporaryDir dir;
    const QString frames = dir.filePath("frames");
    const QStringList render{"trance", "render", "Whitecaps", "--size", "64x36", "--fps", "10", "--seconds", "2"};
    QCOMPARE(runCli(render + QStringList{"--frames", frames, "--start", "1.5", "--then", "Starwake", "--drift"}),
             0);
    QCOMPARE(QDir(frames).entryList(QDir::Files),
             (QStringList{"00001.png", "00002.png", "00003.png", "00004.png", "00005.png"}));
    QCOMPARE(QImage(frames + "/00005.png").size(), QSize(64, 36));
    // One picture or every frame, not both; and a start within the run.
    QCOMPARE(runCli(render + QStringList{"--frames", frames, "--sheet", "4"}), 1);
    QCOMPARE(runCli(render + QStringList{"--frames", frames, "-o", dir.filePath("one.png")}), 1);
    QCOMPARE(runCli(render + QStringList{"--start", "1", "-o", dir.filePath("one.png")}), 1);
    QCOMPARE(runCli(render + QStringList{"--frames", frames, "--start", "2"}), 1);
    QVERIFY(!QFile::exists(dir.filePath("one.png")));
    // A sheet takes a frame for each picture, and has a size it can be
    // written at, rather than coming out black, or not at all (B12).
    const QString sheet = dir.filePath("sheet.png");
    QCOMPARE(runCli(render + QStringList{"--sheet", "30", "-o", sheet}), 1);
    // Out of range, or not a number, is said rather than changed.
    for (const QStringList &wrong : {QStringList{"--sheet", "100"}, QStringList{"--sheet", "0"},
                                     QStringList{"--sheet", "abc"}, QStringList{"--blend", "abc"},
                                     QStringList{"--blend", "-1"}, QStringList{"--seconds", "nan"},
                                     QStringList{"--seconds", "4000"}, QStringList{"--fps", "59.94"},
                                     QStringList{"--fps", "500"}, QStringList{"--size", "100x100x5"}})
        QCOMPARE(runCli(render + wrong + QStringList{"-o", sheet}), 1);
    for (const char *wrong : {"nan", "abc", "-1"})
        QCOMPARE(runCli(render + QStringList{"--frames", frames, "--start", wrong}), 1);
    QCOMPARE(runCli(QStringList{"trance", "render", "Whitecaps", "--size", "8192x8192", "--sheet", "9", "-o", sheet}), 1);
    QVERIFY(!QFile::exists(sheet));
    QCOMPARE(runCli(render + QStringList{"--sheet", "4", "-o", sheet}), 0);
    QCOMPARE(QImage(sheet).size(), QSize(128, 72));
    // Against a file, which may be shorter than the render.
    write(dir.filePath("song.f32"), QByteArray(48000 * 2 * sizeof(float), 0));
    QCOMPARE(runCli(render + QStringList{"--audio", dir.filePath("song.f32"), "-o", sheet}), 0);
    write(dir.filePath("empty.f32"), {});
    QCOMPARE(runCli(render + QStringList{"--audio", dir.filePath("empty.f32"), "-o", sheet}), 0);
    QCOMPARE(runCli(render + QStringList{"--audio", dir.filePath("none.f32"), "-o", sheet}), 1);
}

// render --audio decodes only the frames it plays, not the whole file,
// which for an hour of music was 2.8 GB and could run past the time
// limit (B8).
void TranceTests::renderDecodesOnlyWhatItPlays()
{
    QTemporaryDir dir;
    std::vector<float> counting(3 * 48000 * 2);
    std::iota(counting.begin(), counting.end(), 0.f);
    write(dir.filePath("song.f32"), QByteArray(reinterpret_cast<const char *>(counting.data()),
                                               qsizetype(counting.size() * sizeof(float))));
    std::vector<float> samples;
    QString error;
    QVERIFY(decodeAudio(dir.filePath("song.f32"), 48000, &samples, &error));
    QCOMPARE(samples.size(), size_t(96000));
    QCOMPARE(samples.back(), 95999.f);
    // A file shorter than the render gives what it has.
    QVERIFY(decodeAudio(dir.filePath("song.f32"), 10 * 48000, &samples, &error));
    QCOMPARE(samples.size(), counting.size());
    QVERIFY(!decodeAudio(dir.filePath("none.f32"), 48000, &samples, &error));
    QVERIFY2(error.contains("none.f32"), qPrintable(error));

#ifdef Q_OS_UNIX
    // An ffmpeg of the test's own, first on the path: it notes what it
    // was asked, and answers with 100 frames, or with an error. CI has
    // no real ffmpeg, and this checks what Trance asks of it.
    QDir(dir.path()).mkpath("bin");
    const QString script = dir.filePath("bin/ffmpeg");
    write(script, QString("#!/bin/sh\n"
                          "echo \"$@\" > '%1'\n"
                          "case \"$*\" in *broken*) echo 'Invalid data found' >&2; exit 1;; esac\n"
                          "head -c 800 /dev/zero\n")
                      .arg(dir.filePath("asked"))
                      .toUtf8());
    QFile(script).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const QByteArray path = qgetenv("PATH");
    qputenv("PATH", dir.filePath("bin").toUtf8() + ":" + path);
    const bool decoded = decodeAudio(dir.filePath("song.mp3"), 48000, &samples, &error);
    const size_t answered = samples.size();
    QFile file(dir.filePath("asked"));
    const QString asked = file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
    const bool broken = decodeAudio(dir.filePath("broken.mp3"), 48000, &samples, &error);
    qputenv("PATH", path);
    QVERIFY2(decoded, qPrintable(error));
    QVERIFY2(asked.contains(" -t 1.100 "), qPrintable(asked));
    QCOMPARE(answered, size_t(200));
    QVERIFY(!broken);
    QVERIFY2(error.contains("could not read") && error.contains("Invalid data found"), qPrintable(error));
#endif
}

// Small things the second audit found, each told apart here: an empty
// preset says so (B15); a save ends the undo step it was in, so undo
// comes back to what was saved (B14); and skill install keeps what was
// there, and links by the folder's whole path (X4).
void TranceTests::smallThingsHoldUp()
{
    QTemporaryDir dir;
    write(dir.filePath("empty.json"), "{}");
    QString error;
    QVERIFY(Library::readFile(dir.filePath("empty.json"), &error).isEmpty());
    QVERIFY2(error.contains("empty"), qPrintable(error));

    App app(dir.path(), false);
    Editor &editor = app.editor();
    QVERIFY(editor.newPreset("Mine"));
    editor.setParam("feedback.decay", 0.5);
    QVERIFY(editor.save());
    editor.setParam("feedback.decay", 0.6);
    editor.undo();
    QCOMPARE(editor.param("feedback.decay").toDouble(), 0.5);
    QVERIFY(!editor.dirty());

#ifndef Q_OS_WIN
    const QByteArray home = qgetenv("HOME");
    qputenv("HOME", dir.filePath("home").toUtf8());
    QDir().mkpath(dir.filePath("home/.claude"));
    QCOMPARE(runCli({"trance", "skill", "install"}), 0);
    const QString skill = dir.filePath("home/.agents/skills/trance/SKILL.md");
    const QFileInfo link(dir.filePath("home/.claude/skills/trance"));
    QVERIFY(link.isSymLink());
    QVERIFY(QFileInfo(link.symLinkTarget()).isAbsolute());
    write(skill, "mine");
    QCOMPARE(runCli({"trance", "skill", "install"}), 0);
    QFile kept(skill + ".bak");
    QVERIFY(kept.open(QIODevice::ReadOnly));
    QCOMPARE(kept.readAll(), QByteArray("mine"));
    QVERIFY(QFile::remove(link.filePath()));
    QVERIFY(QFile::link(dir.path(), link.filePath()));
    QCOMPARE(runCli({"trance", "skill", "install"}), 1);
    QCOMPARE(QFileInfo(link.filePath()).symLinkTarget(), dir.path());
    qputenv("HOME", home);
#endif
}

// The commands that need no display: what each exits with, failing
// included, and what it prints where a script reads that (T9).
void TranceTests::commandsDoWhatTheySay()
{
    // The plugin finds Trance's windows by these names (desktop.h).
    QCOMPARE(QString(desktop::AppId), QString("trance"));
    QCOMPARE(QString(desktop::ScreensaverScope), QString("trance-screensaver"));
    QCOMPARE(QString(desktop::WallpaperScope), QString("trance-wallpaper"));

    QTemporaryDir dir;
    const QString broken = dir.filePath("broken.json");
    write(broken, "{ not json");
    int code = -1;

    // help about help, --help or -h is the summary: it used to hand
    // --help back to itself until the stack ran out.
    for (const char *topic : {"help", "--help", "-h"}) {
        QVERIFY2(printed({"trance", "help", topic}, &code).startsWith("Usage: trance"), topic);
        QCOMPARE(code, 0);
    }

    // The summary is written by hand, so it is held to the words there are.
    for (const QString &word : steeringWords()) {
        QVERIFY2(isCliCommand(word), qPrintable(word));
        QVERIFY2(cliSummary().contains(QRegularExpression("\\b" + word + "\\b")), qPrintable(word));
    }

    // check: 1 when any preset given has an error, or can't be found.
    QVERIFY(printed({"trance", "check", "Aurora"}, &code).contains("Aurora: ok"));
    QCOMPARE(code, 0);
    QCOMPARE(runCli({"trance", "check", "Aurora", broken}), 1);
    QCOMPARE(runCli({"trance", "check", "No Such Preset"}), 1);
    QCOMPARE(runCli({"trance", "check"}), 1);
    const QJsonObject checked = QJsonDocument::fromJson(printed({"trance", "check", "--json", broken}, &code)).object();
    QCOMPARE(code, 1);
    QCOMPARE(checked["ok"].toBool(true), false);

    // show: the preset's JSON, to start another from.
    const QJsonObject shown = QJsonDocument::fromJson(printed({"trance", "show", "Aurora"}, &code)).object();
    QCOMPARE(code, 0);
    QCOMPARE(shown["name"].toString(), QString("Aurora"));
    QCOMPARE(runCli({"trance", "show", "No Such Preset"}), 1);
    QCOMPARE(runCli({"trance", "show", broken}), 1);

    // info --json is what the website reads, so it is info() whole.
    QVERIFY(printed({"trance", "info"}, &code).startsWith("Trance "));
    QCOMPARE(code, 0);
    QCOMPARE(QJsonDocument::fromJson(printed({"trance", "info", "--json"}, &code)).object(), info());
    QCOMPARE(code, 0);
    // It sorts every built-in as the preset list does, under the same names.
    QMap<QString, QJsonObject> sorted;
    for (const QJsonValue &preset : info()["presets"].toArray())
        sorted.insert(preset["name"].toString(), preset.toObject());
    const Library builtins(dir.filePath("none"));
    QCOMPARE(sorted.size(), builtins.presets().size());
    for (const PresetInfo &preset : builtins.presets()) {
        QCOMPARE(sorted[preset.name]["family"].toString(), preset.family);
        QCOMPARE(sorted[preset.name]["features"].toArray(), QJsonArray::fromStringList(preset.features));
    }

#ifndef Q_OS_WIN
    // new writes into the user's presets, which in test mode are under
    // ~/.qttest; a home of the test's own keeps them from piling up
    // there between runs. (Windows' test folder can't be moved.)
    const QByteArray home = qgetenv("HOME");
    qputenv("HOME", dir.filePath("home").toUtf8());
    const QString mine = QString::fromUtf8(printed({"trance", "new", "Mine"}, &code)).trimmed();
    QCOMPARE(code, 0);
    QVERIFY2(mine.startsWith(dir.filePath("home/")) && QFile::exists(mine), qPrintable(mine));
    QCOMPARE(runCli({"trance", "new", "Mine"}), 1);
    QCOMPARE(runCli({"trance", "new", "Aurora"}), 1);
    QCOMPARE(runCli({"trance", "new", " "}), 1);
    QCOMPARE(runCli({"trance", "new", "Copy", "--from", "No Such Preset"}), 1);
    const QJsonObject copied =
        QJsonDocument::fromJson(printed({"trance", "new", "Copy", "--from", "Aurora", "--json"}, &code)).object();
    QCOMPARE(code, 0);
    QCOMPARE(Library::readFile(copied["path"].toString(), nullptr)["name"].toString(), QString("Copy"));
#endif

#ifndef Q_OS_WIN
    // Lists beside the presets folder, as the window keeps them: one of
    // the user's own first, a preset that is gone, and a name in another case.
    write(QFileInfo(QFileInfo(mine).path()).path() + "/lists.json",
          R"({"lists": [{"name": "Mood", "presets": ["Aurora", "Gone", "mine"]},
                        {"name": "Favorites", "presets": ["Mine"]}]})");
#endif

    // list --json: every preset, saying which are built in, and where
    // the user's own are; and the user's lists, Favorites and Skipped
    // first, of the presets there are by the names they have.
    const QJsonObject listed = QJsonDocument::fromJson(printed({"trance", "list", "--json"}, &code)).object();
    QCOMPARE(code, 0);
    QHash<QString, bool> builtin;
    for (const QJsonValue &preset : listed["presets"].toArray()) {
        builtin.insert(preset["name"].toString(), preset["builtin"].toBool());
        // The plugin's lists describe each preset by these two.
        QVERIFY(preset["family"].isString());
        QVERIFY(preset["features"].isArray());
    }
    QVERIFY(builtin.value("Aurora"));
    const QJsonArray lists = listed["lists"].toArray();
    QVERIFY(lists.size() >= 2);
    QCOMPARE(lists[0]["name"].toString(), QString("Favorites"));
    QCOMPARE(lists[1]["name"].toString(), QString("Skipped"));
#ifndef Q_OS_WIN
    QCOMPARE(listed["directory"].toString(), QFileInfo(mine).path());
    QVERIFY(builtin.contains("Mine") && !builtin.value("Mine"));
    QCOMPARE(lists.size(), 3);
    QCOMPARE(lists[0]["presets"].toArray(), QJsonArray{"Mine"});
    QCOMPARE(lists[1]["presets"].toArray(), QJsonArray{});
    QCOMPARE(lists[2]["name"].toString(), QString("Mood"));
    QCOMPARE(lists[2]["presets"].toArray(), (QJsonArray{"Aurora", "Mine"}));
    qputenv("HOME", home);
#endif
}
