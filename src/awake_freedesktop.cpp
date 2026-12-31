// The screen kept on, on Linux: asked of the desktop over D-Bus, as browsers
// and video players do. Omarchy, KDE, GNOME and others answer to this name;
// where nothing does, nothing changes.
#include "awake.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace {

QDBusMessage call(const QString &service, const char *method, const QVariantList &arguments) {
    QDBusMessage message = QDBusMessage::createMethodCall(service, "/org/freedesktop/ScreenSaver",
                                                          "org.freedesktop.ScreenSaver", method);
    // A desktop without the service isn't made to start one.
    message.setAutoStartService(false);
    message.setArguments(arguments);
    return message;
}

} // namespace

void Awake::ask() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    // Until an answer to the last asking is in there is no number to take it
    // back with; what is wanted by then is looked at when it comes.
    if (m_asking || !bus.isConnected())
        return;
    if (!m_wanted) {
        if (m_cookie != 0)
            bus.send(call(m_service, "UnInhibit", {m_cookie}));
        m_cookie = 0;
        return;
    }
    if (m_cookie != 0)
        return;
    // A desktop that starts again has forgotten what it was asked, and the
    // number it gave with it: the new one is asked afresh.
    if (!m_restarts) {
        m_restarts = new QDBusServiceWatcher(m_service, bus, QDBusServiceWatcher::WatchForRegistration, this);
        connect(m_restarts, &QDBusServiceWatcher::serviceRegistered, this, [this] {
            m_cookie = 0;
            ask();
        });
    }
    m_asking = true;
    auto *watcher =
        new QDBusPendingCallWatcher(bus.asyncCall(call(m_service, "Inhibit", {"Trance", "Showing music"})), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_asking = false;
        const QDBusPendingReply<quint32> reply = *watcher;
        m_cookie = reply.isError() ? 0 : reply.value();
        if (!m_wanted)
            ask();
    });
}
