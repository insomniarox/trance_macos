#include "remote.h"

#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QTimer>

#include "audiocapture.h"
#include "editor.h"
#include "folders.h"
#include "settings.h"
#include "show.h"

namespace remote {

QString defaultName() {
#ifdef Q_OS_WIN
    // Pipes are named for the whole machine, so the user's name goes in.
    return "trance-" + qEnvironmentVariable("USERNAME", "user");
#elif defined(Q_OS_MACOS)
    // Beside the settings: there is no folder that goes at logout. The
    // window's lock goes here too, before anything else has made the folder.
    QDir().mkpath(configFolder());
    return configFolder() + "/trance.sock";
#else
    // The directory only its user can get into, and which goes at logout.
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/trance.sock";
#endif
}

QString lockPath() {
#ifdef Q_OS_WIN
    // The pipe has no file to go beside; the user's own temporary folder.
    return QDir::tempPath() + '/' + defaultName() + ".lock";
#else
    return defaultName() + ".lock";
#endif
}

Server::Server(Show &show, Settings &settings, const Editor &editor, QObject *parent, const QString &name)
    : QObject(parent), m_show(show), m_settings(settings), m_editor(editor), m_name(name) {
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &Server::welcome);
    QLocalServer::removeServer(m_name);
    m_server.listen(m_name);
}

void Server::welcome() {
    while (QLocalSocket *client = m_server.nextPendingConnection()) {
        connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        // A request is one short line, sent at once. A client that sends
        // more, or nothing, is let go, so it can't hold memory or a file
        // handle of the window's for as long as it likes.
        const auto drop = [client] {
            client->abort();
            client->deleteLater();
        };
        QTimer::singleShot(5000, client, drop);
        connect(client, &QLocalSocket::readyRead, client, [this, client, drop] {
            if (!client->canReadLine()) {
                if (client->bytesAvailable() > MaxRequest)
                    drop();
                return;
            }
            const QByteArray line = client->readLine(MaxRequest);
            if (!line.endsWith('\n')) {
                drop();
                return;
            }
            const QString request = QString::fromUtf8(line).trimmed();
            const QString word = request.section(' ', 0, 0);
            const QString reply = answer(word, request.section(' ', 1));
            client->write(reply.toUtf8() + '\n');
            client->flush();
            // The answer is on its way before the window goes.
            if (word == "Quit" && reply == "ok") {
                client->waitForBytesWritten(1000);
                QMetaObject::invokeMethod(this, m_quit, Qt::QueuedConnection);
            }
            client->disconnectFromServer();
        });
    }
}

QString Server::answer(const QString &word, const QString &argument) {
    const auto yes = [](bool done) { return QString(done ? "ok" : "no"); };
    // Changing preset or quitting from a key binding would throw away what
    // is being edited without asking, as the window itself never does:
    // refused, and said why, so the command can pass it on.
    static const QStringList changes{"Next", "Previous", "Random", "Select", "Open", "Mashup", "Quit"};
    if (changes.contains(word) && m_editor.dirty())
        return "unsaved";
    if (word == "Next")
        m_show.next();
    else if (word == "Previous")
        m_show.previous();
    else if (word == "Random")
        m_show.random();
    else if (word == "ToggleLock")
        m_settings.setLocked(!m_settings.locked());
    else if (word == "Select" || word == "Open")
        return showPreset(word, argument);
    else if (word == "Mashup")
        return yes(m_show.mashup());
    else if (word == "Current")
        return "ok " + m_editor.name();
    else if (word == "State") {
        // Compact, so a name with spaces or quotes in it stays one line.
        const QJsonObject state{{"preset", m_editor.name()}, {"source", m_settings.source()},
                                {"locked", m_settings.locked()}};
        return "ok " + QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact));
    }
    else if (word == "Source") {
        // Listens to something else: an id as `trance sources` prints them,
        // or an application's name.
        if (argument.trimmed().isEmpty())
            return "no";
        m_settings.setSource(AudioCapture::isSource(argument) ? argument : "app:" + argument);
    } else if (word == "Version")
        return "ok " + QCoreApplication::applicationVersion();
    else if (word != "Quit")
        return "unknown";
    return "ok";
}

QString Server::showPreset(const QString &word, const QString &argument) {
    // A file with a mistake in it is opened for the editor to fix, but
    // isn't drawn, which is said as for Select.
    if (word == "Open") {
        if (!m_show.open(argument))
            return "no";
        return m_editor.drawn() ? "ok" : "broken";
    }
    // Listed, but it couldn't be shown (it doesn't parse or compile, or its
    // file went), which the window says in a notice: not "no such preset".
    bool found = false;
    const bool shown = m_show.select(argument, &found) && m_editor.drawn();
    return shown ? QString("ok") : found ? QString("broken") : QString("no");
}

Sent send(const QString &request, QString *reply, const QString &name, int timeoutMs) {
    QLocalSocket socket;
    socket.connectToServer(name);
    if (!socket.waitForConnected(timeoutMs))
        return Sent::NoWindow;
    socket.write(request.toUtf8() + '\n');
    QElapsedTimer waited;
    waited.start();
    while (!socket.canReadLine()) {
        const qint64 left = timeoutMs - waited.elapsed();
        if (left <= 0 || !socket.waitForReadyRead(int(left)))
            break;
    }
    // Let go of without a word, the window was closing: it is gone, or will
    // be in a moment.
    if (!socket.canReadLine())
        return socket.state() == QLocalSocket::ConnectedState ? Sent::NoAnswer : Sent::NoWindow;
    *reply = QString::fromUtf8(socket.readLine()).trimmed();
    return Sent::Answered;
}

} // namespace remote
