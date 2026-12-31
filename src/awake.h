#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class QDBusServiceWatcher;

// Asks the system to leave the screen on while there is something to watch
// and nobody at the keyboard: no blanking, no screensaver and no lock by
// themselves. The window says when (Main.qml); this only asks, and takes it
// back. Closing Trance, or its crashing, takes it back too, on either system.
//
// Who is asked differs by system, and so does the file the asking is in:
// awake_freedesktop.cpp on Linux and awake_windows.cpp on Windows.
class Awake : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool wanted READ wanted WRITE setWanted NOTIFY wantedChanged)

public:
    explicit Awake(QObject *parent = nullptr) : QObject(parent) {}
    // For the tests, another name on the bus than the desktop's own.
    Awake(const QString &service, QObject *parent) : QObject(parent), m_service(service) {}
    ~Awake() override { setWanted(false); }

    bool wanted() const { return m_wanted; }
    void setWanted(bool wanted) {
        if (wanted == m_wanted)
            return;
        m_wanted = wanted;
        ask();
        emit wantedChanged();
    }

signals:
    void wantedChanged();

private:
    // Tells the system what is wanted now.
    void ask();

    QString m_service = QStringLiteral("org.freedesktop.ScreenSaver");
    bool m_wanted = false;
    // Linux only: one asking at a time, and the number the answer gave, which
    // taking it back needs; 0 while nothing is held.
    bool m_asking = false;
    quint32 m_cookie = 0;
    QDBusServiceWatcher *m_restarts = nullptr;
};
