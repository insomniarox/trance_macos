#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <mutex>

#include "audio.h"

class AudioCapture;
class QJSEngine;
class QQmlEngine;

// What Trance hears: the source it listens to, the analysis of it, and how
// that shows in the window (the meters, silence, the tempo). QML reaches it
// as the singleton Audio.
//
// Three kinds of thread meet here. The capture's thread pushes the sound
// into the analyzer; each thread that draws (one per window) asks analyze()
// for each frame; and this object's own thread, the window's, reads copies
// of the newest frame. The analyzer is the only thing they share: it locks
// what arrives and what is read, and analyze() locks the rest.
class AudioInput : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Audio)
    QML_SINGLETON
    // What is keeping the music from arriving; empty while it does.
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool silent READ silent NOTIFY silentChanged)
    // Bass, mid and treble, smoothed and scaled to 0..1, and the beat, for
    // the meters while something on screen shows them (metering).
    Q_PROPERTY(QVariantList levels READ levels NOTIFY levelsChanged)
    Q_PROPERTY(QVariantList bands READ bands NOTIFY levelsChanged)
    Q_PROPERTY(bool metering READ metering WRITE setMetering NOTIFY meteringChanged)
    // What there is to listen to, and what the one listened to is called.
    Q_PROPERTY(QVariantList sources READ sources NOTIFY sourcesChanged)
    Q_PROPERTY(QString sourceLabel READ sourceLabel NOTIFY sourcesChanged)

public:
    // Tests pass listen = false, so nothing touches the sound system.
    explicit AudioInput(bool listen, QObject *parent = nullptr);
    ~AudioInput() override;

    // The one QML is given, made by whoever made the window, and outliving
    // its engine.
    static void setShared(AudioInput *input);
    static AudioInput *create(QQmlEngine *, QJSEngine *);

    // Listens to the source given ("system", "microphone", "demo",
    // "app:<name>", "output:<name>", "input:<name>"), or to everything if
    // it is none of those.
    void listenTo(const QString &source);
    QString source() const { return m_source; }
    void setSensitivity(double sensitivity) { m_analyzer.setSensitivity(sensitivity); }
    Q_INVOKABLE void refreshSources();

    QString error() const;
    bool silent() const { return m_silent; }
    QVariantList levels() const;
    QVariantList bands() const;
    bool metering() const { return m_metering; }
    void setMetering(bool metering);
    QVariantList sources() const;
    QString sourceLabel() const;

    // On a thread that draws, once a frame; any number of them may ask at
    // once. Frames asked for within 3 ms of each other share one analysis,
    // so pictures on several screens move as one, and the analysis keeps
    // its own time: smoothing and the beat run at the same speed however
    // many ask, and however far apart their frames fall.
    AudioFrame analyze();
    // The newest frame, for this object's thread.
    AudioFrame latest() const { return m_analyzer.latest(); }
    // Beats a minute, from the gaps between the last few beats; 0 until
    // there are enough of them, or once they have stopped for a while.
    double tempo() const;
    // The same for beats at these times, in milliseconds.
    static double tempoOf(const QList<qint64> &beats);
    int sampleRate() const { return m_analyzer.sampleRate(); }

signals:
    void errorChanged();
    void silentChanged();
    void levelsChanged();
    void meteringChanged();
    void sourcesChanged();

private:
    void tick();

    Analyzer m_analyzer;
    AudioCapture *m_capture = nullptr;
    QString m_source = "system";
    bool m_listened = false;
    QTimer m_tick;
    bool m_silent = true, m_metering = false;
    // When the beats came, by the clock that started with the first.
    QElapsedTimer m_clock;
    QList<qint64> m_beatTimes;
    int m_lastBeats = 0;
    // The threads that draw take turns at the analyzer's own state and at
    // this, holding the lock.
    std::mutex m_analyzing;
    QElapsedTimer m_sinceAnalysis;
};
