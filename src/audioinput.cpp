#include "audioinput.h"

#include <QJSEngine>
#include <algorithm>

#include "audiocapture.h"

namespace {
AudioInput *sharedInput = nullptr;
}

AudioInput::AudioInput(bool listen, QObject *parent) : QObject(parent) {
    if (listen) {
        m_capture = new AudioCapture(&m_analyzer, this);
        connect(m_capture, &AudioCapture::errorChanged, this, &AudioInput::errorChanged);
        connect(m_capture, &AudioCapture::sourcesChanged, this, &AudioInput::sourcesChanged);
    }
    m_tick.setInterval(50);
    connect(&m_tick, &QTimer::timeout, this, &AudioInput::tick);
    m_tick.start();
}

AudioInput::~AudioInput() {
    // The capture goes first, by hand: its thread feeds the analyzer, which
    // as a member would otherwise go before this child does.
    delete m_capture;
    m_capture = nullptr;
}

void AudioInput::setShared(AudioInput *input) { sharedInput = input; }

AudioInput *AudioInput::create(QQmlEngine *, QJSEngine *) {
    // Made and kept by main(), not by the engine.
    if (sharedInput)
        QJSEngine::setObjectOwnership(sharedInput, QJSEngine::CppOwnership);
    return sharedInput;
}

void AudioInput::listenTo(const QString &source) {
    m_source = AudioCapture::isSource(source) ? source : QString("system");
    if (m_capture) {
        m_capture->start(m_source);
        // The list marks the one chosen, so it is asked for again after a
        // change. At the start only for an application or a device, which
        // are called by their names: everything and the microphone need
        // none, so PipeWire isn't asked.
        if (m_listened || (m_source != "system" && m_source != "microphone"))
            m_capture->refreshSources();
    }
    m_listened = true;
    emit sourcesChanged();
}

void AudioInput::refreshSources() {
    if (m_capture)
        m_capture->refreshSources();
}

QString AudioInput::error() const { return m_capture ? m_capture->error() : QString(); }

QVariantList AudioInput::levels() const {
    const AudioFrame frame = latest();
    return {qBound(0.0, frame.bassAtt / 2.0, 1.0), qBound(0.0, frame.midAtt / 2.0, 1.0),
            qBound(0.0, frame.trebAtt / 2.0, 1.0), double(frame.beat)};
}

QVariantList AudioInput::bands() const {
    const AudioFrame frame = latest();
    QVariantList bands;
    for (const float value : frame.bandAtt)
        bands << double(value);
    return bands;
}

void AudioInput::setMetering(bool metering) {
    if (metering == m_metering)
        return;
    m_metering = metering;
    emit meteringChanged();
}

QVariantList AudioInput::sources() const {
    QVariantList list = m_capture ? m_capture->sources() : QVariantList();
    if (list.isEmpty())
        list = AudioCapture::describe({}, m_source);
    return list;
}

QString AudioInput::sourceLabel() const {
    // Until PipeWire has been asked there is no knowing whether a device is
    // plugged in or an application playing, so nothing is said about it.
    const QVariantList known = m_capture ? m_capture->sources() : QVariantList();
    for (const auto &entry : known.isEmpty() ? AudioCapture::describe({}, {}) : known)
        if (entry.toMap().value("id").toString() == m_source)
            return entry.toMap().value("label").toString();
    return m_source.section(':', 1);
}

AudioFrame AudioInput::analyze() {
    std::lock_guard lock(m_analyzing);
    if (!m_sinceAnalysis.isValid()) {
        m_sinceAnalysis.start();
        return m_analyzer.analyze(1.0 / 60);
    }
    const double elapsed = m_sinceAnalysis.nsecsElapsed() / 1e9;
    if (elapsed >= 0.003) {
        m_sinceAnalysis.restart();
        m_analyzer.analyze(elapsed);
    }
    return m_analyzer.frame();
}

double AudioInput::tempo() const {
    if (m_beatTimes.isEmpty() || m_clock.elapsed() - m_beatTimes.last() >= 3000)
        return 0;
    return tempoOf(m_beatTimes);
}

double AudioInput::tempoOf(const QList<qint64> &beats) {
    if (beats.size() < 5)
        return 0;
    QList<qint64> gaps;
    for (int i = 1; i < beats.size(); ++i)
        gaps << beats[i] - beats[i - 1];
    std::sort(gaps.begin(), gaps.end());
    // The middle gap, so a missed or doubled beat doesn't throw it. One gap
    // is out by up to a frame, as beats are noted once a frame, so those
    // near it level that out.
    const qint64 middle = gaps[gaps.size() / 2];
    qint64 sum = 0, count = 0;
    for (const qint64 gap : gaps)
        if (std::abs(gap - middle) <= 60) {
            sum += gap;
            ++count;
        }
    return sum > 0 ? 60000.0 * double(count) / double(sum) : 0;
}

void AudioInput::tick() {
    const AudioFrame frame = latest();
    if (frame.beats != m_lastBeats) {
        m_lastBeats = frame.beats;
        if (!m_clock.isValid())
            m_clock.start();
        m_beatTimes << m_clock.elapsed();
        while (m_beatTimes.size() > 9)
            m_beatTimes.removeFirst();
    }
    if (frame.silent != m_silent) {
        m_silent = frame.silent;
        emit silentChanged();
    }
    if (m_metering)
        emit levelsChanged();
}
