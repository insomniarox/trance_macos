// The analyzer, capture and what is playing.
#include "tests.h"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <unknwn.h> // before C++/WinRT, which then takes COM's own interfaces too

#include <propsys.h>
#include <shellapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Media.h>

#include "nowplaying.h"

namespace {

// A media player as Windows sees one, for trying which titles Trance takes:
// a window that is never shown, saying what it plays to the system's media
// controls the way a browser does. Each has an application id of its own, as
// each real player has, which is what Windows tells them apart by.
class FakePlayer {
public:
    explicit FakePlayer(const wchar_t *id) {
        m_window = CreateWindowExW(0, L"STATIC", id, WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
        // PKEY_AppUserModel_ID, as in propkey.h, which only declares it.
        static const PROPERTYKEY ApplicationId = {{0x9f4c2855, 0x9f79, 0x4b39, {0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3}}, 5};
        winrt::com_ptr<IPropertyStore> store;
        winrt::check_hresult(SHGetPropertyStoreForWindow(m_window, IID_PPV_ARGS(store.put())));
        PROPVARIANT value;
        PropVariantInit(&value);
        value.vt = VT_LPWSTR;
        value.pwszVal = const_cast<wchar_t *>(id);
        winrt::check_hresult(store->SetValue(ApplicationId, value));
        const auto controlsOf = winrt::get_activation_factory<winrt::Windows::Media::SystemMediaTransportControls,
                                                              ISystemMediaTransportControlsInterop>();
        winrt::check_hresult(controlsOf->GetForWindow(
            m_window, winrt::guid_of<winrt::Windows::Media::SystemMediaTransportControls>(), winrt::put_abi(m_controls)));
        m_controls.IsEnabled(true);
        m_controls.IsPlayEnabled(true);
        m_controls.IsPauseEnabled(true);
    }
    ~FakePlayer() {
        if (m_controls)
            m_controls.IsEnabled(false);
        m_controls = nullptr;
        DestroyWindow(m_window);
    }

    void announce(const wchar_t *title, const wchar_t *artist) {
        const auto display = m_controls.DisplayUpdater();
        display.Type(winrt::Windows::Media::MediaPlaybackType::Music);
        display.MusicProperties().Title(title);
        display.MusicProperties().Artist(artist);
        display.Update();
    }
    void play(bool on) {
        m_controls.PlaybackStatus(on ? winrt::Windows::Media::MediaPlaybackStatus::Playing
                                     : winrt::Windows::Media::MediaPlaybackStatus::Paused);
    }

private:
    HWND m_window = nullptr;
    winrt::Windows::Media::SystemMediaTransportControls m_controls{nullptr};
};

QString fromWindows(const winrt::hstring &string) {
    return QString::fromWCharArray(string.c_str(), int(string.size()));
}

// The players Windows lists, each with whether it plays (4) or is paused (5)
// and its track: what a failed test has to go on. Asked on a thread of its
// own, since the answers are waited for and the main thread may not wait.
QStringList playersWindowsLists() {
    QStringList players;
    std::thread([&players] {
        winrt::init_apartment();
        try {
            using winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager;
            const auto manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
            const auto current = manager.GetCurrentSession();
            players << "current: " + (current ? fromWindows(current.SourceAppUserModelId()) : QString("none"));
            for (const auto &session : manager.GetSessions()) {
                const auto track = session.TryGetMediaPropertiesAsync().get();
                players << QString("%1: status %2, \"%3\" by \"%4\"")
                               .arg(fromWindows(session.SourceAppUserModelId()))
                               .arg(int(session.GetPlaybackInfo().PlaybackStatus()))
                               .arg(fromWindows(track.Title()), fromWindows(track.Artist()));
            }
        } catch (const winrt::hresult_error &error) {
            players << "Windows said: " + fromWindows(error.message());
        }
        winrt::uninit_apartment();
    }).join();
    return players;
}

} // namespace
#endif

// Beats are noted once a frame, so each is up to a frame late.
void TranceTests::tempoIsWithinABeat()
{
    for (const double bpm : {90.0, 120.0, 128.0, 140.0, 174.0}) {
        QList<qint64> beats;
        for (int i = 0; i < 9; ++i)
            beats << qint64(std::ceil(i * 60000 / bpm / (1000.0 / 60)) * (1000.0 / 60));
        QVERIFY2(std::abs(AudioInput::tempoOf(beats) - bpm) < 1.5,
                 qPrintable(QString("%1 for %2").arg(AudioInput::tempoOf(beats)).arg(bpm)));
        // One missed throws it no further.
        beats.removeAt(4);
        QVERIFY(std::abs(AudioInput::tempoOf(beats) - bpm) < 2);
    }
    QCOMPARE(AudioInput::tempoOf({0, 500, 1000, 1500}), 0.0);
}

void TranceTests::analyzerHearsTheBeat()
{
    Analyzer analyzer;
    const AudioFrame frame = play(analyzer, 8.0, [](float *out, int frames, qint64 start) {
        synthesize(out, frames, start, 48000);
    });
    QVERIFY(!frame.silent);
    // The test loop is 120 beats a minute: about 16 in 8 seconds.
    QVERIFY2(frame.beats >= 12 && frame.beats <= 20, qPrintable(QString::number(frame.beats)));
    QVERIFY(frame.bassAtt > 0.2f);
    float peak = 0;
    for (float sample : frame.wave[0])
        peak = std::max(peak, std::abs(sample));
    QVERIFY2(peak > 0.2f && peak < 1.6f, qPrintable(QString::number(peak)));
}

void TranceTests::analyzerLevelsQuietAndLoudAlike()
{
    for (const float volume : {0.02f, 0.9f}) {
        Analyzer analyzer;
        std::vector<float> chunk(800 * 2);
        float peak = 0;
        int beats = 0;
        for (int i = 0; i < 4 * 60; ++i) {
            synthesize(chunk.data(), 800, qint64(i) * 800, 48000);
            for (float &sample : chunk)
                sample *= volume;
            analyzer.push(chunk.data(), 800);
            const AudioFrame &frame = analyzer.analyze(1.0 / 60);
            beats = frame.beats;
            // The loudest the waveform gets over the last second.
            if (i >= 3 * 60)
                for (float sample : frame.wave[0])
                    peak = std::max(peak, std::abs(sample));
        }
        QVERIFY2(peak > 0.4f && peak < 1.6f, qPrintable(QString("volume %1 peak %2").arg(volume).arg(peak)));
        QVERIFY(beats > 4);
    }
}

void TranceTests::analyzerPlacesATone()
{
    Analyzer analyzer;
    const AudioFrame frame = play(analyzer, 1.0, [](float *out, int frames, qint64 start) {
        for (int i = 0; i < frames; ++i)
            out[i * 2] = out[i * 2 + 1] = float(0.5 * std::sin(2 * M_PI * 1000.0 * double(start + i) / 48000.0));
    });
    int loudest = 0;
    for (int band = 0; band < AudioFrame::SpectrumSize; ++band)
        if (frame.spectrum[band] > frame.spectrum[loudest])
            loudest = band;
    // Bands are log-spaced from 30 Hz to 16 kHz.
    const double expected = AudioFrame::SpectrumSize * std::log(1000.0 / 30.0) / std::log(16000.0 / 30.0);
    QVERIFY2(std::abs(loudest - expected) <= 3, qPrintable(QString::number(loudest)));
    QVERIFY(frame.spectrum[loudest] > 0.8f);
    QVERIFY(frame.spectrum[10] < 0.2f);
}

// The spectrum climbs as far in a 60th of a second at 240 fps as at 60
// (audit 3): the sound stays the same, only the frames are more.
void TranceTests::spectrumRisesAtAnyRate()
{
    const auto risen = [](int fps) {
        Analyzer analyzer;
        std::vector<float> tone(48000 * 2);
        for (int i = 0; i < 48000; ++i)
            tone[size_t(i) * 2] = tone[size_t(i) * 2 + 1] = float(0.5 * std::sin(2 * M_PI * 1000.0 * i / 48000.0));
        analyzer.push(tone.data(), 48000);
        float shown = 0;
        for (int frame = 0; frame < fps / 60; ++frame) {
            const AudioFrame &now = analyzer.analyze(1.0 / fps);
            shown = *std::max_element(now.spectrum, now.spectrum + AudioFrame::SpectrumSize);
        }
        return shown;
    };
    const float slow = risen(60), fast = risen(240);
    QVERIFY2(slow > 0.3f && std::abs(slow - fast) < 0.02f, qPrintable(QString("%1 at 60 fps, %2 at 240").arg(slow).arg(fast)));
}

// Each narrow range hears its own part of the sound and little of the
// rest, so layers tied to different ones move apart.
void TranceTests::analyzerTellsTheBandsApart()
{
    // A tone that comes and goes in each range in turn, over a quiet
    // bed of all of them so every range has an average to stand out from.
    const double tones[AudioFrame::Bands] = {40, 110, 350, 1100, 3500, 9000};
    for (int loud = 0; loud < AudioFrame::Bands; ++loud) {
        Analyzer analyzer;
        const AudioFrame frame = play(analyzer, 3.0, [&](float *out, int frames, qint64 start) {
            for (int i = 0; i < frames; ++i) {
                const double t = double(start + i) / 48000.0;
                double sample = 0;
                for (int band = 0; band < AudioFrame::Bands; ++band)
                    sample += (band == loud && t > 2.8 ? 0.4 : 0.04) * std::sin(2 * M_PI * tones[band] * t);
                out[i * 2] = out[i * 2 + 1] = float(sample);
            }
        });
        for (int band = 0; band < AudioFrame::Bands; ++band) {
            if (band == loud)
                QVERIFY2(frame.band[band] > 2.0f, qPrintable(QString("%1 is quiet: %2").arg(bandInfo(band).name).arg(frame.band[band])));
            else
                QVERIFY2(frame.band[band] < 1.6f, qPrintable(QString("%1 heard %2: %3").arg(bandInfo(band).name, bandInfo(loud).name).arg(frame.band[band])));
        }
    }
    // Formulas know them by name, plain and smoothed.
    const CompiledPreset preset = presets::compile(fixture(
        "{ 'name': 'Bands', 'feedback': { 'zoom': '1 + 0.01*(sub + low_att + lowmid + highmid_att + presence + air_att)' } }"));
    QVERIFY2(preset.ok(), qPrintable(preset.firstError()));
}

// The wireframe's reading of the spectrum is a different measurement
// from the one bars and terrain share, so the two don't move alike.
void TranceTests::binsReadTheSpectrumTheirOwnWay()
{
    // Two tones, the higher at half the strength of the lower.
    const auto tones = [](float *out, int frames, qint64 start) {
        for (int i = 0; i < frames; ++i) {
            const double t = double(start + i) / 48000.0;
            out[i * 2] = out[i * 2 + 1] =
                float(0.4 * std::sin(2 * M_PI * 1050.0 * t) + 0.2 * std::sin(2 * M_PI * 3050.0 * t));
        }
    };
    Analyzer analyzer;
    Bins bins;
    Bins::Settings settings;
    settings.count = 50;
    settings.low = 0;
    settings.high = 5000;
    settings.tilt = 0;
    settings.smooth = 0;
    std::vector<float> chunk(800 * 2), heard;
    qint64 position = 0;
    const auto step = [&](int frames, bool sound) {
        for (int i = 0; i < frames; ++i) {
            if (sound)
                tones(chunk.data(), 800, position);
            else
                std::fill(chunk.begin(), chunk.end(), 0.f);
            position += 800;
            analyzer.push(chunk.data(), 800);
            heard = bins.update(analyzer.analyze(1.0 / 60), settings, 1.0 / 60);
        }
    };
    step(120, true);
    const AudioFrame frame = analyzer.frame();

    // The transform is handed over as it is: even steps from 0 Hz.
    int loudest = 0;
    for (int i = 0; i < AudioFrame::RawSize; ++i)
        if (frame.raw[i] > frame.raw[loudest])
            loudest = i;
    QVERIFY2(std::abs(loudest * frame.rawStep - 1050) < frame.rawStep, qPrintable(QString::number(loudest)));

    // Bins are equal widths of it, 100 Hz each here, and the loudest is 1.
    QCOMPARE(int(heard.size()), 50);
    for (int bin = 0; bin < 50; ++bin)
        QVERIFY2(bin == 10 || bin == 30 || heard[size_t(bin)] < 0.1f,
                 qPrintable(QString("bin %1: %2").arg(bin).arg(heard[size_t(bin)])));
    QVERIFY2(std::abs(heard[10] - 1.f) < 0.1f, qPrintable(QString::number(heard[10])));
    // Half the strength stands half as tall. The spectrum the other
    // layers read is in decibels, where it is nearly as tall.
    QVERIFY2(std::abs(heard[30] / heard[10] - 0.5f) < 0.08f, qPrintable(QString::number(heard[30])));
    const auto band = [](double hz) {
        return int(AudioFrame::SpectrumSize * std::log(hz / 30.0) / std::log(16000.0 / 30.0));
    };
    float lower = 0, higher = 0;
    for (int k = -2; k <= 2; ++k) {
        lower = std::max(lower, frame.spectrum[band(1050) + k]);
        higher = std::max(higher, frame.spectrum[band(3050) + k]);
    }
    QVERIFY2(higher / lower > 0.8f, qPrintable(QString("%1 %2").arg(lower).arg(higher)));
    // And the two are laid out differently: evenly here, by octave there.
    QVERIFY(band(1050) > AudioFrame::SpectrumSize / 2);

    // The top of the stretch can be weighted up.
    settings.tilt = 10;
    step(60, true);
    QVERIFY2(heard[30] > heard[10], qPrintable(QString("%1 %2").arg(heard[10]).arg(heard[30])));
    settings.tilt = 0;
    step(300, true);

    // A bin sinks back over its fall time instead of dropping.
    settings.fade = 0.5;
    step(1, true);
    const float before = heard[10];
    step(30, false);
    QVERIFY2(heard[10] > before * 0.25f && heard[10] < before * 0.6f, qPrintable(QString::number(heard[10])));
    step(240, false);
    QVERIFY(heard[10] < 0.02f);

    // Quiet and loud sources fill it alike, and silence leaves it flat.
    for (const float volume : {0.02f, 0.9f}) {
        Analyzer other;
        Bins reading;
        float peak = 0;
        for (int i = 0; i < 4 * 60; ++i) {
            synthesize(chunk.data(), 800, qint64(i) * 800, 48000);
            for (float &sample : chunk)
                sample *= volume;
            other.push(chunk.data(), 800);
            const std::vector<float> &values = reading.update(other.analyze(1.0 / 60), Bins::Settings(), 1.0 / 60);
            if (i >= 3 * 60)
                peak = std::max(peak, *std::max_element(values.begin(), values.end()));
        }
        QVERIFY2(peak > 0.6f && peak <= 2.f, qPrintable(QString("volume %1 peak %2").arg(volume).arg(peak)));
    }
    Bins quiet;
    const std::vector<float> &nothing = quiet.update(AudioFrame(), Bins::Settings(), 1.0 / 60);
    QCOMPARE(*std::max_element(nothing.begin(), nothing.end()), 0.f);
}

void TranceTests::analyzerKnowsSilence()
{
    Analyzer analyzer;
    const AudioFrame frame = play(analyzer, 2.0, [](float *out, int frames, qint64) {
        std::fill(out, out + frames * 2, 0.f);
    });
    QVERIFY(frame.silent);
    QCOMPARE(frame.bass, 0.f);
    QCOMPARE(frame.beats, 0);
}

// A broken player can send a sample that is infinite or not a number. It
// is heard as silence, and the music after it is heard as before: once
// the level went infinite and the averages NaN, and the bands and the
// beat stayed at 0 until Trance restarted.
void TranceTests::analyzerOutlivesABrokenSample()
{
    Analyzer analyzer;
    const int before =
        play(analyzer, 1.0, [](float *out, int frames, qint64 start) { synthesize(out, frames, start, 48000); }).beats;
    // Finite, but far past any sound, does as much harm as infinity.
    const float broken[] = {INFINITY, NAN, -INFINITY, NAN, 1e30f, 1e30f};
    analyzer.push(broken, 3);
    analyzer.analyze(1.0 / 60);
    const AudioFrame frame = play(analyzer, 4.0, [](float *out, int frames, qint64 start) {
        synthesize(out, frames, start, 48000);
    });
    QVERIFY(!frame.silent);
    QVERIFY2(frame.bassAtt > 0.2f, qPrintable(QString::number(frame.bassAtt)));
    // The test loop is 120 beats a minute: about 8 in 4 seconds.
    QVERIFY2(frame.beats - before >= 4, qPrintable(QString::number(frame.beats - before)));
    for (float sample : frame.wave[0])
        QVERIFY(std::isfinite(sample));
}

// The kicks of a loop at 120 beats a minute are found whatever the frame
// rate: at 25 frames a second half of them were missed, and at 20 all.
void TranceTests::beatsAreFoundAtAnyFrameRate()
{
    const int seconds = 20;
    std::vector<float> loop(size_t(seconds) * 48000 * 2);
    synthesize(loop.data(), seconds * 48000, 0, 48000);
    for (const double rate : {20.0, 25.0, 30.0, 60.0, 144.0, 240.0}) {
        Analyzer analyzer(48000);
        int beats = 0;
        for (int frame = 0; frame < int(seconds * rate); ++frame) {
            const int from = int(frame * 48000 / rate), to = int((frame + 1) * 48000 / rate);
            analyzer.push(&loop[size_t(from) * 2], to - from);
            beats = analyzer.analyze(1.0 / rate).beats;
        }
        QVERIFY2(beats >= 38 && beats <= 41, qPrintable(QString("%1 beats at %2 fps").arg(beats).arg(rate)));
    }
}

// Music that starts after a long silence, as when a player is started
// with Trance already open, is measured against itself straight away,
// as at Trance's own start. The kick and the bass are there from the
// first beat, so their ranges are off the ceiling within a quarter of a
// second (the hats, which come in later, rightly jump when they do), and
// the first kicks are found.
void TranceTests::analyzerSettlesAfterSilence()
{
    Analyzer analyzer;
    play(analyzer, 30.0, [](float *out, int frames, qint64) { std::fill(out, out + frames * 2, 0.f); });
    std::vector<float> chunk(800 * 2);
    float highest = 0;
    for (int i = 0; i < 66; ++i) {
        synthesize(chunk.data(), 800, qint64(i) * 800, 48000);
        analyzer.push(chunk.data(), 800);
        const AudioFrame &frame = analyzer.analyze(1.0 / 60);
        if (i >= 15)
            highest = std::max({highest, frame.bandAtt[0], frame.bandAtt[1], frame.bandAtt[2]});
    }
    QVERIFY2(highest < 4, qPrintable(QString::number(highest)));
    QVERIFY2(analyzer.frame().beats >= 2, qPrintable(QString::number(analyzer.frame().beats)));
}

// A listening that was stopped can't slip its sound in after the next
// has begun: the analyzer drops what comes from an earlier one.
void TranceTests::analyzerDropsAStoppedListening()
{
    Analyzer analyzer;
    std::vector<float> loud(1600, 0.f);
    for (size_t i = 0; i < loud.size(); i += 2)
        loud[i] = loud[i + 1] = float(0.5 * std::sin(i * 0.05));
    analyzer.setGeneration(2);
    for (int frame = 0; frame < 120; ++frame) {
        analyzer.push(loud.data(), 800, 1);
        analyzer.analyze(1.0 / 60);
    }
    QVERIFY(analyzer.latest().silent);
    for (int frame = 0; frame < 120; ++frame) {
        analyzer.push(loud.data(), 800, 2);
        analyzer.analyze(1.0 / 60);
    }
    QVERIFY(!analyzer.latest().silent);
}

// A listening that ends, and an output with nothing playing, send nothing
// at all: no silence either. The analyzer takes that for silence itself,
// or it would show the last sound it was given for as long as it lasts.
// Each platform used to fill the gap on its own; Windows stopped doing so
// once a listening had ended, as when the application listened to quit.
void TranceTests::analyzerFallsSilentWhenNothingArrives()
{
    Analyzer analyzer;
    std::vector<float> chunk(800 * 2);
    for (int i = 0; i < 120; ++i) {
        synthesize(chunk.data(), 800, qint64(i) * 800, 48000);
        analyzer.push(chunk.data(), 800);
        analyzer.analyze(1.0 / 60);
    }
    QVERIFY(!analyzer.frame().silent);
    // Nothing for a whole second: silent, with the picture's sound gone.
    for (int i = 0; i < 60; ++i)
        analyzer.analyze(1.0 / 60);
    QVERIFY(analyzer.frame().silent);
    QCOMPARE(analyzer.frame().bass, 0.f);
    for (const float sample : analyzer.frame().wave[0])
        QCOMPARE(sample, 0.f);
    // Sound that arrives slower than frames are drawn is not silence.
    for (int i = 120; i < 240; ++i) {
        if (i % 8 == 0) {
            std::vector<float> longer(800 * 8 * 2);
            synthesize(longer.data(), 800 * 8, qint64(i) * 800, 48000);
            analyzer.push(longer.data(), 800 * 8);
        }
        analyzer.analyze(1.0 / 60);
        if (i >= 180)
            QVERIFY2(!analyzer.frame().silent, qPrintable(QString::number(i)));
    }
}

// The sound arrives on the capture's thread while the frames are made on
// the one that draws and the window changes the sensitivity: under
// ThreadSanitizer (bin/tsan) this is what shows the three don't race.
void TranceTests::analyzerTakesSoundFromAnotherThread()
{
    Analyzer analyzer;
    std::atomic<bool> done{false};
    std::thread capture([&] {
        std::vector<float> chunk(1600);
        for (qint64 at = 0; !done; at += 800) {
            synthesize(chunk.data(), 800, at, 48000);
            analyzer.push(chunk.data(), 800, 0);
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    });
    std::thread drawing([&] {
        for (int frame = 0; frame < 60; ++frame) {
            analyzer.analyze(1.0 / 60);
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    });
    for (int i = 0; i < 30; ++i) {
        analyzer.setSensitivity(i % 2 ? 1.5 : 0.8);
        QTest::qWait(30);
    }
    drawing.join();
    done = true;
    capture.join();
    QVERIFY(!analyzer.latest().silent);
}

// A picture on each of several screens means a thread drawing for each,
// all asking for the music every frame while the window reads the
// newest. Under ThreadSanitizer (bin/tsan) this is what shows they don't
// race over the analysis (C9, audit 2). The frames fall 1 to 3 ms apart,
// so some are analysed afresh and some share the one before.
void TranceTests::windowsShareTheAnalysis()
{
    AudioInput input(false);
    std::atomic<int> heard{0};
    auto drawing = [&] {
        for (int frame = 0; frame < 60; ++frame) {
            const AudioFrame audio = input.analyze();
            heard += audio.silent ? 1 : 0;
            std::this_thread::sleep_for(std::chrono::milliseconds(1 + frame % 3));
        }
    };
    std::thread first(drawing), second(drawing);
    for (int i = 0; i < 30; ++i) {
        input.setSensitivity(i % 2 ? 1.5 : 0.8);
        QVERIFY(input.latest().silent);
        QTest::qWait(2);
    }
    first.join();
    second.join();
    // Nothing was listened to, so every frame of both is silence.
    QCOMPARE(heard.load(), 120);
}

void TranceTests::captureListsWhatThereIsToHear()
{
#ifdef Q_OS_LINUX
    const QByteArray dump = QByteArray(
        "[ { 'id': 80, 'type': 'PipeWire:Interface:Node', 'info': { 'state': 'running', 'props': { 'media.class': "
        "'Stream/Output/Audio', 'application.name': 'Spotify', 'node.name': 'spotify', 'object.serial': 292 } } "
        "}, { 'id': 81, 'type': 'PipeWire:Interface:Node', 'info': { 'props': { 'media.class': "
        "'Stream/Input/Audio', 'node.name': 'trance' } } }, { 'id': 58, 'type': 'PipeWire:Interface:Node', "
        "'info': { 'props': { 'media.class': 'Audio/Sink', 'node.name': 'alsa_output.speaker', "
        "'node.description': 'Speaker', 'object.serial': 58 } } }, { 'id': 60, 'type': "
        "'PipeWire:Interface:Node', 'info': { 'props': { 'media.class': 'Audio/Source', 'node.name': "
        "'alsa_input.mic', 'node.description': 'Digital Microphone' } } }, { 'id': 3, 'type': "
        "'PipeWire:Interface:Link', 'info': {} } ]").replace('\'', '"');
    const auto nodes = AudioCapture::parseNodes(dump);
    QCOMPARE(nodes.size(), 3);
    QCOMPARE(nodes.first().application, QString("Spotify"));
    QCOMPARE(nodes.first().serial, 292);
    // A stream that is playing is told from one paused or idle.
    QVERIFY(nodes.first().running);
    QVERIFY(!nodes.at(1).running);
    QStringList ids;
    for (const auto &entry : AudioCapture::describe(nodes, "app:Firefox"))
        ids << entry.toMap().value("id").toString();
    // One output and one input are what "system" and "microphone" already
    // mean, so neither is listed a second time.
    QCOMPARE(ids, (QStringList{"system", "demo", "app:Spotify", "app:Firefox", "microphone"}));
    QVERIFY(AudioCapture::isSource("app:Spotify"));
    QVERIFY(AudioCapture::isSource("output:alsa_output.speaker"));
    QVERIFY(!AudioCapture::isSource("app:"));
    QVERIFY(!AudioCapture::isSource("speakers"));
    // An empty answer from PipeWire still leaves the three that always work.
    QCOMPARE(AudioCapture::describe(AudioCapture::parseNodes("not json"), "system").size(), 3);
#else
    QSKIP("What PipeWire says is only read where PipeWire is");
#endif
}

// A laptop's sound card as PipeWire reports it: a node for every socket,
// most with nothing plugged in, all named after the chipset.
void TranceTests::captureLeavesOutWhatIsNotPluggedIn()
{
#ifdef Q_OS_LINUX
    const auto node = [](int id, const char *mediaClass, const char *name, const char *description, int socket) {
        return QString("{ 'id': %1, 'type': 'PipeWire:Interface:Node', 'info': { 'props': { 'media.class': '%2', "
                       "'node.name': '%3', 'node.description': 'Alder Lake Audio Controller %4', 'device.id': 48, "
                       "'card.profile.device': %5 } } }")
            .arg(id).arg(mediaClass, name, description).arg(socket);
    };
    const auto route = [](const char *direction, const char *available, int socket) {
        return QString("{ 'direction': '%1', 'available': '%2', 'devices': [ %3 ] }").arg(direction, available).arg(socket);
    };
    const QString card = QString("{ 'id': 48, 'type': 'PipeWire:Interface:Device', 'info': { 'props': { "
                                 "'device.description': 'Alder Lake Audio Controller', 'device.bus': 'pci' }, "
                                 "'params': { 'EnumRoute': [ %1 ] } } }")
                             .arg(QStringList{route("Output", "no", 0), route("Output", "no", 1),
                                              route("Output", "unknown", 3), route("Input", "no", 4),
                                              route("Input", "unknown", 5), route("Output", "no", 6)}
                                      .join(", "));
    const QStringList laptop{node(55, "Audio/Sink", "hdmi2", "HDMI / DisplayPort 2 Output", 1),
                             node(56, "Audio/Sink", "hdmi1", "HDMI / DisplayPort 1 Output", 0),
                             node(58, "Audio/Sink", "speaker", "Speaker", 3),
                             node(59, "Audio/Source", "mic2", "Stereo Microphone", 4),
                             node(60, "Audio/Source", "mic1", "Digital Microphone", 5), card};
    const auto parse = [](const QStringList &objects) {
        return AudioCapture::parseNodes(("[ " + objects.join(", ") + " ]").replace('\'', '"').toUtf8());
    };
    const auto listed = [](const QVariantList &list) {
        QStringList lines;
        for (const auto &entry : list)
            lines << entry.toMap().value("id").toString() + "=" + entry.toMap().value("label").toString();
        return lines;
    };

    // Nothing plugged in: the speaker and the built-in microphone are
    // the only things there, and they need no entries of their own.
    auto nodes = parse(laptop);
    QCOMPARE(nodes.size(), 5);
    QVERIFY(!nodes[0].available);
    QVERIFY(nodes[2].available);
    QCOMPARE(nodes[2].label, QString("Speaker"));
    QCOMPARE(listed(AudioCapture::describe(nodes, "system")),
             (QStringList{"system=Everything that's playing", "demo=Demo track", "microphone=Microphone"}));

    // A device that was chosen stays on the list, by its short name, and
    // says so when it has been unplugged.
    QCOMPARE(listed(AudioCapture::describe(nodes, "output:speaker")),
             (QStringList{"system=Everything that's playing", "demo=Demo track", "output:speaker=Speaker",
                          "microphone=Microphone"}));
    QCOMPARE(listed(AudioCapture::describe(nodes, "output:hdmi1")).at(2),
             QString("output:hdmi1=HDMI / DisplayPort 1 Output (not connected)"));
    QCOMPARE(listed(AudioCapture::describe(nodes, "input:gone")).last(), QString("input:gone=gone (not connected)"));

    // A screen on HDMI 1 and a USB microphone make both a real choice.
    QStringList docked = laptop;
    docked.last().replace("'direction': 'Output', 'available': 'no', 'devices': [ 0 ]",
                          "'direction': 'Output', 'available': 'yes', 'devices': [ 0 ]");
    docked << QString("{ 'id': 70, 'type': 'PipeWire:Interface:Device', 'info': { 'props': { 'device.description': "
                      "'Yeti Nano', 'device.bus': 'usb' } } }")
           << QString("{ 'id': 71, 'type': 'PipeWire:Interface:Node', 'info': { 'props': { 'media.class': "
                      "'Audio/Source', 'node.name': 'yeti', 'node.description': 'Yeti Nano Analog Stereo', "
                      "'device.id': 70, 'card.profile.device': 0 } } }");
    nodes = parse(docked);
    const QVariantList choice = AudioCapture::describe(nodes, "system");
    QCOMPARE(listed(choice),
             (QStringList{"system=Everything that's playing", "demo=Demo track", "output:hdmi1=HDMI / DisplayPort 1 Output",
                          "output:speaker=Speaker", "microphone=Default microphone",
                          "input:mic1=Digital Microphone", "input:yeti=Yeti Nano"}));
    QCOMPARE(choice.at(2).toMap().value("section").toString(), QString("Outputs"));
    QCOMPARE(choice.at(4).toMap().value("section").toString(), QString("Inputs"));
    QVERIFY(choice.at(0).toMap().value("section").toString().isEmpty());
#else
    QSKIP("What PipeWire says is only read where PipeWire is");
#endif
}

// The listening is threads of the sound system's own (PipeWire's on
// Linux, one a listening on Windows). Without a sound card to hear, what
// can be checked is that each kind of source starts, says what is wrong
// when something is, and stops without waiting or falling over, however
// quickly it is asked to. On Linux it needs a PipeWire to talk to, as
// tests/pipewire-sandbox gives.
void TranceTests::captureStartsAndStops()
{
#ifndef Q_OS_WIN
    if (!qEnvironmentVariableIsSet("TRANCE_TEST_HEARS"))
        QSKIP("Needs PipeWire, or on macOS a sound card and permission: set TRANCE_TEST_HEARS");
#endif
    Analyzer analyzer;
    {
        AudioCapture capture(&analyzer);
        capture.start("app:no-such-application");
        QTRY_COMPARE_WITH_TIMEOUT(capture.error(), QString("Waiting for no-such-application to play something."),
                                  8000);
    }
    for (const QString &source : {QString("output:no-such-device"), QString("input:no-such-device")}) {
        AudioCapture capture(&analyzer);
        capture.start(source);
        QTRY_COMPARE_WITH_TIMEOUT(capture.error(), QString("Audio capture stopped: the device is not connected."),
                                  8000);
    }
    // Whether these can be heard depends on the computer, so what
    // happened is only noted. The demo track also plays.
    for (const QString &source : {QString("system"), QString("microphone"), QString("demo")}) {
        AudioCapture capture(&analyzer);
        capture.start(source);
        QTest::qWait(1500);
        qInfo().noquote() << source << "gives:"
                          << (capture.error().isEmpty() ? QString("sound, or silence") : capture.error());
        for (int i = 0; i < 20; ++i) {
            capture.start(source);
            QTest::qWait(i * 5);
        }
        capture.stop();
    }
    // The list always has everything and the microphone on it.
    AudioCapture capture(&analyzer);
    QSignalSpy listed(&capture, &AudioCapture::sourcesChanged);
    capture.refreshSources();
    capture.refreshSources();
    QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, 8000);
    QVERIFY(capture.sources().size() >= 2);
    QList<AudioCapture::Node> nodes;
    QString error;
    QVERIFY2(AudioCapture::listNodes(&nodes, &error), qPrintable(error));
    for (const auto &entry : AudioCapture::describe(nodes, {}))
        qInfo().noquote() << "source:" << entry.toMap().value("id").toString() << "="
                          << entry.toMap().value("label").toString();
}

// With a sound card, and a tone that comes and goes playing on it, each
// kind of source has to hear the tone, hear it stop, and hear it come
// back. Hearing it stop is the part that depends on silence being passed
// on: the analyzer holds on to the last sound it was given. GitHub runs
// this with a virtual cable for a sound card and tests/tone.ps1 for the
// tone; TRANCE_TEST_HEARS names the application that plays it.
void TranceTests::captureHearsWhatPlays()
{
#ifndef Q_OS_LINUX
    const QString player = qEnvironmentVariable("TRANCE_TEST_HEARS");
    if (player.isEmpty())
        QSKIP("Needs a sound card and a tone playing on it: see tests/tone.ps1");
    // The player is on the list while its tone sounds, and the devices are.
    QStringList sources;
    QElapsedTimer waited;
    waited.start();
    for (bool found = false; !found;) {
        QList<AudioCapture::Node> nodes;
        QString error;
        QVERIFY2(AudioCapture::listNodes(&nodes, &error), qPrintable(error));
        sources = {"system", "app:" + player, "microphone"};
        for (const AudioCapture::Node &node : nodes) {
            if (node.kind == AudioCapture::Node::Application)
                found = found || node.application.compare(player, Qt::CaseInsensitive) == 0;
            else if (node.available && node.label.contains(qEnvironmentVariable("TRANCE_TEST_DEVICE")))
                sources << (node.kind == AudioCapture::Node::Output ? "output:" : "input:") + node.name;
        }
        QVERIFY2(found || waited.elapsed() < 20000, "The application playing the tone never got on the list");
        if (!found)
            QTest::qWait(200);
    }
    QVERIFY2(sources.size() >= 5, "No output and input to hear the tone through");

    for (const QString &source : sources) {
        Analyzer analyzer;
        AudioCapture capture(&analyzer);
        capture.start(source);
        QElapsedTimer since;
        since.start();
        const auto silent = [&] { return analyzer.analyze(since.restart() / 1000.0).silent; };
        QTRY_VERIFY2_WITH_TIMEOUT(!silent(), qPrintable(source + " was not heard. " + capture.error()), 20000);
        QTRY_VERIFY2_WITH_TIMEOUT(silent(), qPrintable(source + " was not heard to stop"), 20000);
        QTRY_VERIFY2_WITH_TIMEOUT(!silent(), qPrintable(source + " was not heard again. " + capture.error()), 20000);
        // Said on this thread, a few milliseconds after the sound is there.
        QTRY_VERIFY2_WITH_TIMEOUT(capture.error().isEmpty(), qPrintable(capture.error()), 1000);
        qInfo().noquote() << "heard, heard to stop, and heard again:" << source;
    }
#else
    QSKIP("How Windows and macOS are listened to is only tried there");
#endif
}

// The demo track is what scripts/demo.mjs of the website wrote: one whole
// cycle of the beat, sixteen seconds of it. Played, it has to be heard,
// beats and all, through the listening every other source has.
// TRANCE_TEST_HEARS asks for that, as it plays out loud.
void TranceTests::demoTrackIsHeard()
{
    QCOMPARE(AudioCapture::demoTrack().size(), qsizetype(16 * AudioCapture::DemoRate * 2 * 2));
    QVERIFY(AudioCapture::isSource("demo"));
    if (!qEnvironmentVariableIsSet("TRANCE_TEST_HEARS"))
        QSKIP("Plays the demo track out loud: set TRANCE_TEST_HEARS");
    Analyzer analyzer;
    AudioCapture capture(&analyzer);
    capture.start("demo");
    QElapsedTimer since;
    since.start();
    // Looked at as often as a picture is drawn: a beat is a rise in the
    // bass, which a slower look can step over.
    const auto heard = [&] {
        QTest::qWait(16);
        return analyzer.analyze(since.restart() / 1000.0);
    };
    for (QElapsedTimer waited; heard().silent;) {
        if (!waited.isValid())
            waited.start();
        QVERIFY2(waited.elapsed() < 10000, qPrintable("The demo track was not heard. " + capture.error()));
    }
    const int before = analyzer.frame().beats;
    for (QElapsedTimer waited; heard().beats < before + 4;) {
        if (!waited.isValid())
            waited.start();
        QVERIFY2(waited.elapsed() < 10000, "The demo track's kicks were not heard");
    }
    QVERIFY2(capture.error().isEmpty(), qPrintable(capture.error()));
}

// When a player quits, nothing may arrive any more: an application's
// stream is gone, and an output with nothing playing can go to sleep.
// The analyzer holds on to the last sound it was given, so it has to be
// told that it is quiet. pw-cat, or on macOS afplay, plays the demo track
// here and is stopped in the middle of it.
#ifdef Q_OS_MACOS
#define PLAYER "afplay"
#else
#define PLAYER "pw-cat"
#endif
void TranceTests::aPlayerThatQuitsIsHeardToStop_data()
{
    QTest::addColumn<QString>("source");
    QTest::newRow("everything") << "system";
    QTest::newRow("the application") << "app:" PLAYER;
}

void TranceTests::aPlayerThatQuitsIsHeardToStop()
{
#ifdef Q_OS_WIN
    QSKIP("pw-cat is PipeWire's; analyzerFallsSilentWhenNothingArrives covers what a player that quits leaves");
#else
    if (!qEnvironmentVariableIsSet("TRANCE_TEST_HEARS"))
        QSKIP("Plays the demo track out loud: set TRANCE_TEST_HEARS");
    QFETCH(QString, source);
    // The demo track as a WAV file, which pw-cat knows how to read.
    QTemporaryDir folder;
    QFile file(folder.filePath("demo.wav"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray track = AudioCapture::demoTrack();
    {
        QDataStream out(&file);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("RIFF", 4);
        out << quint32(36 + track.size());
        out.writeRawData("WAVEfmt ", 8);
        out << quint32(16) << quint16(1) << quint16(2) << quint32(AudioCapture::DemoRate)
            << quint32(AudioCapture::DemoRate * 4) << quint16(4) << quint16(16);
        out.writeRawData("data", 4);
        out << quint32(track.size());
        out.writeRawData(track.constData(), int(track.size()));
    }
    file.close();
    QProcess player;
#ifdef Q_OS_MACOS
    player.start(PLAYER, {file.fileName()});
#else
    player.start(PLAYER, {"-p", file.fileName()});
#endif
    QVERIFY(player.waitForStarted());

    Analyzer analyzer;
    AudioCapture capture(&analyzer);
    capture.start(source);
    QElapsedTimer since;
    since.start();
    const auto silent = [&] { return analyzer.analyze(since.restart() / 1000.0).silent; };
    QTRY_VERIFY2_WITH_TIMEOUT(!silent(), qPrintable(PLAYER " was not heard. " + capture.error()), 10000);
    QTest::qWait(1000);
    QVERIFY(!silent());

    player.kill();
    QVERIFY(player.waitForFinished());
    QElapsedTimer quit;
    quit.start();
    QTRY_VERIFY2_WITH_TIMEOUT(silent(), "It was not heard to stop", 3000);
    qInfo() << "heard to stop after" << quit.elapsed() << "ms";
#endif
}

// Without permission macOS lets a program listen and gives it silence, which
// Trance has to tell from nothing playing. The demo track needs none.
// TRANCE_TEST_REFUSED says that permission is refused, as GitHub's runner is
// made to for this.
void TranceTests::aRefusalIsSaid()
{
    if (!qEnvironmentVariableIsSet("TRANCE_TEST_REFUSED"))
        QSKIP("Needs permission to listen refused by macOS: set TRANCE_TEST_REFUSED");
    Analyzer analyzer;
    AudioCapture capture(&analyzer);
    // Each says which permission it is, so that what the one before said
    // doesn't pass for it.
    capture.start("system");
    QTRY_VERIFY2_WITH_TIMEOUT(capture.error().contains("System Audio Recording"), qPrintable(capture.error()), 8000);
    capture.start("microphone");
    QTRY_VERIFY2_WITH_TIMEOUT(capture.error().contains("Microphone"), qPrintable(capture.error()), 8000);
    capture.start("demo");
    QTRY_VERIFY_WITH_TIMEOUT(!analyzer.analyze(0.016).silent, 8000);
    // Said on the window's thread, a moment after the sound is there.
    QTRY_VERIFY2_WITH_TIMEOUT(capture.error().isEmpty(), qPrintable(capture.error()), 8000);
}

// Titles on Windows come from its media controls. The test is the media
// players itself: two of them, saying what they play as a browser does.
// Trance has to take the track of one already playing when it starts,
// follow it to the next, leave a paused player's title be, and stay with
// the player it shows while that one plays, whatever another starts.
// TRANCE_TEST_TITLES asks for it, since a real player playing at the same
// time would be taken instead; GitHub's runner has none.
void TranceTests::titlesFollowWhatWindowsSaysIsPlaying()
{
#ifdef Q_OS_WIN
    if (!qEnvironmentVariableIsSet("TRANCE_TEST_TITLES"))
        QSKIP("Plays the media player to Windows, with no real one playing: set TRANCE_TEST_TITLES");
    const auto told = qScopeGuard([] {
        if (QTest::currentTestFailed())
            for (const QString &player : playersWindowsLists())
                qInfo().noquote() << "player:" << player;
    });
    try {
        FakePlayer first(L"Trance.Tests.First");
        first.announce(L"One", L"Somebody");
        first.play(true);

        // A player already playing when Trance starts.
        NowPlaying nowPlaying;
        QSignalSpy changed(&nowPlaying, &NowPlaying::changed);
        QTRY_COMPARE_WITH_TIMEOUT(nowPlaying.title(), QString("One"), 10000);
        QCOMPARE(nowPlaying.artist(), QString("Somebody"));
        QCOMPARE(changed.count(), 1);

        // Its next track.
        first.announce(L" Two ", L"Somebody else");
        QTRY_COMPARE(nowPlaying.title(), QString("Two"));
        QCOMPARE(nowPlaying.artist(), QString("Somebody else"));

        // Paused, it keeps the title it had, whatever it moves on to...
        first.play(false);
        QTest::qWait(300);
        first.announce(L"Three", L"Somebody");
        QTest::qWait(1500);
        QCOMPARE(nowPlaying.title(), QString("Two"));
        // ...until it plays again.
        first.play(true);
        QTRY_COMPARE(nowPlaying.title(), QString("Three"));

        // Another player starting does not take over from the one shown.
        auto second = std::make_unique<FakePlayer>(L"Trance.Tests.Second");
        second->announce(L"Elsewhere", L"Nobody");
        second->play(true);
        QTest::qWait(1500);
        // Windows lists the two apart, by the ids they gave.
        const QStringList both = playersWindowsLists();
        for (const QString &player : both)
            qInfo().noquote() << "player:" << player;
        QCOMPARE(both.filter(QRegularExpression("^Trance\\.Tests\\.(First|Second): status 4,")).size(), 2);
        QCOMPARE(nowPlaying.title(), QString("Three"));
        // It does once the one shown is paused...
        first.play(false);
        QTRY_COMPARE(nowPlaying.title(), QString("Elsewhere"));
        // ...and is then the one stayed with.
        first.announce(L"Four", L"Somebody");
        first.play(true);
        QTest::qWait(1500);
        QCOMPARE(nowPlaying.title(), QString("Elsewhere"));
        // When it closes, the one still playing is taken.
        second.reset();
        QTRY_COMPARE(nowPlaying.title(), QString("Four"));
        QCOMPARE(changed.count(), 5);
    } catch (const winrt::hresult_error &error) {
        QFAIL(qPrintable("Windows said: " + fromWindows(error.message())));
    }
#else
    QSKIP("Windows' media controls are only asked on Windows");
#endif
}
