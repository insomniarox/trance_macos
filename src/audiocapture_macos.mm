// Listening on macOS: through Core Audio, the sound system's own interface.
//
// What programs play is heard through a tap, which leaves the sound on its way
// to the speakers: of everything, of one application's processes, or of one
// output. A tap is read as the only input of a device made up for it, which
// nobody else sees. A real input is read as it is. The demo track needs no
// tap, and so no permission: Trance plays it, and the analyzer is handed each
// piece as the output takes it, which is when a tap would hear it.
//
// Starting to listen waits for the user while macOS asks for permission, and
// for a headset while it changes over. So each listening has a queue of its
// own that Core Audio is asked on; one told to stop is left to finish there,
// and holds nobody up. The sound arrives on Core Audio's own thread.
#include "audiocapture.h"

#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreAudio/AudioHardwareTapping.h>
#import <CoreAudio/CATapDescription.h>
#import <CoreAudio/CoreAudio.h>
#include <QFileInfo>
#include <algorithm>
#include <atomic>
#include <dlfcn.h>
#include <libproc.h>
#include <memory>
#include <unistd.h>
#include <vector>

#include "audio.h"

namespace {

const AudioObjectID System = kAudioObjectSystemObject;
// What the devices made up for the taps are known by, to leave them off the
// list: to Trance itself they show.
const QString Own = QStringLiteral("com.eoschaos.trance.");

AudioObjectPropertyAddress address(AudioObjectPropertySelector what,
                                   AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
    return {what, scope, kAudioObjectPropertyElementMain};
}

// One value, or none if it could not be had.
template <typename T> T ask(AudioObjectID of, AudioObjectPropertySelector what, T none = {}) {
    const AudioObjectPropertyAddress at = address(what);
    T value = none;
    UInt32 size = sizeof(value);
    return AudioObjectGetPropertyData(of, &at, 0, nullptr, &size, &value) == noErr ? value : none;
}

QString askText(AudioObjectID of, AudioObjectPropertySelector what) {
    const CFStringRef text = ask<CFStringRef>(of, what);
    return text ? QString::fromNSString((__bridge_transfer NSString *)text) : QString();
}

QList<AudioObjectID> askAll(AudioObjectID of, AudioObjectPropertySelector what,
                            AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal, bool *asked = nullptr) {
    const AudioObjectPropertyAddress at = address(what, scope);
    UInt32 size = 0;
    OSStatus status = AudioObjectGetPropertyDataSize(of, &at, 0, nullptr, &size);
    QList<AudioObjectID> all(size / sizeof(AudioObjectID));
    if (status == noErr && size)
        status = AudioObjectGetPropertyData(of, &at, 0, nullptr, &size, all.data());
    all.resize(status == noErr ? size / sizeof(AudioObjectID) : 0);
    if (asked)
        *asked = status == noErr;
    return all;
}

template <typename T> OSStatus tell(AudioObjectID whom, AudioObjectPropertySelector what, T value) {
    const AudioObjectPropertyAddress at = address(what);
    return AudioObjectSetPropertyData(whom, &at, 0, nullptr, sizeof(value), &value);
}

// The process another works for, as Safari for the one that plays its sound,
// or that one itself. The call is in no header of Apple's, which has no other
// way to ask, so it is looked up here: without it only the name is lost.
pid_t responsibleFor(pid_t process) {
    static const auto ask =
        reinterpret_cast<pid_t (*)(pid_t)>(dlsym(RTLD_DEFAULT, "responsibility_get_pid_responsible_for_pid"));
    const pid_t found = ask ? ask(process) : -1;
    return found > 0 ? found : process;
}

// The application a process with sound belongs to, by its name in the
// Applications folder. A browser plays from a helper inside its own folder,
// or, as Safari, from one of macOS' that works for it. A program that is no
// application goes by its file's name.
QString applicationOf(pid_t process) {
    const auto path = [](pid_t of) {
        char path[PROC_PIDPATHINFO_MAXSIZE];
        const int size = proc_pidpath(of, path, sizeof(path));
        return size > 0 ? QString::fromUtf8(path, size) : QString();
    };
    const QString own = path(process);
    for (const QString &whole : {own, path(responsibleFor(process))})
        for (const QString &part : whole.split('/'))
            if (part.endsWith(".app"))
                return part.chopped(4);
    return QFileInfo(own).fileName();
}

// Every process with sound open, by what Core Audio calls it, that belongs to
// this application; playing or not, as a paused player goes on.
NSArray<NSNumber *> *processesOf(const QString &application) {
    NSMutableArray<NSNumber *> *found = [NSMutableArray array];
    for (const AudioObjectID process : askAll(System, kAudioHardwarePropertyProcessObjectList))
        if (applicationOf(ask<pid_t>(process, kAudioProcessPropertyPID)).compare(application, Qt::CaseInsensitive) == 0)
            [found addObject:@(process)];
    return found;
}

// The device with this id, which stays the same when it is plugged in again,
// or kAudioObjectUnknown while it isn't there.
AudioObjectID deviceCalled(const QString &id) {
    for (const AudioObjectID device : askAll(System, kAudioHardwarePropertyDevices))
        if (askText(device, kAudioDevicePropertyDeviceUID) == id)
            return device;
    return kAudioObjectUnknown;
}

// What there is to listen to: the applications playing right now, and every
// output and input. Half of macOS keeps sound open without ever playing any,
// so what is open and quiet is left out.
bool askNodes(QList<AudioCapture::Node> *nodes) {
    using Node = AudioCapture::Node;
    nodes->clear();
    for (const AudioObjectID process : askAll(System, kAudioHardwarePropertyProcessObjectList)) {
        const pid_t number = ask<pid_t>(process, kAudioProcessPropertyPID);
        if (number == getpid() || !ask<UInt32>(process, kAudioProcessPropertyIsRunningOutput))
            continue;
        Node node;
        node.application = node.name = node.description = node.label = applicationOf(number);
        node.serial = number;
        node.running = true;
        nodes->append(node);
    }
    bool asked = false;
    for (const AudioObjectID device :
         askAll(System, kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, &asked)) {
        Node node;
        node.name = askText(device, kAudioDevicePropertyDeviceUID);
        node.description = node.label = askText(device, kAudioObjectPropertyName);
        if (node.name.startsWith(Own) || ask<UInt32>(device, kAudioDevicePropertyIsHidden))
            continue;
        for (const Node::Kind kind : {Node::Output, Node::Input}) {
            node.kind = kind;
            if (!askAll(device, kAudioDevicePropertyStreams, kind == Node::Output ? kAudioObjectPropertyScopeOutput
                                                                                  : kAudioObjectPropertyScopeInput)
                     .isEmpty())
                nodes->append(node);
        }
    }
    return asked;
}

// macOS asks the user the first time, which is waited for.
bool microphoneAllowed() {
    __block bool allowed = false;
    const dispatch_semaphore_t answered = dispatch_semaphore_create(0);
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
        allowed = granted;
        dispatch_semaphore_signal(answered);
    }];
    dispatch_semaphore_wait(answered, DISPATCH_TIME_FOREVER);
    return allowed;
}

// Stereo from one rate to another, for an input that has a rate of its own.
class Resampler {
public:
    ~Resampler() {
        if (m_converter)
            AudioConverterDispose(m_converter);
    }
    const std::vector<float> &convert(const std::vector<float> &samples, double from, double to) {
        if (from != m_from) {
            if (m_converter)
                AudioConverterDispose(m_converter);
            m_converter = nullptr;
            const AudioStreamBasicDescription in = stereo(from), out = stereo(to);
            AudioConverterNew(&in, &out, &m_converter);
            m_from = from;
        }
        m_left = samples.data();
        m_leftFrames = UInt32(samples.size() / 2);
        UInt32 frames = UInt32(m_leftFrames * to / from) + 64;
        m_out.resize(size_t(frames) * 2);
        AudioBufferList list = {1, {{2, UInt32(m_out.size() * sizeof(float)), m_out.data()}}};
        if (m_converter)
            AudioConverterFillComplexBuffer(m_converter, feed, this, &frames, &list, nullptr);
        m_out.resize(m_converter ? size_t(frames) * 2 : 0);
        return m_out;
    }
    static AudioStreamBasicDescription stereo(double rate) {
        AudioStreamBasicDescription format = {};
        format.mSampleRate = rate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
        format.mBytesPerPacket = format.mBytesPerFrame = 2 * sizeof(float);
        format.mFramesPerPacket = 1;
        format.mChannelsPerFrame = 2;
        format.mBitsPerChannel = 32;
        return format;
    }

private:
    // Asked for more than there is, it says so by an error of our own, which
    // ends the piece but not the conversion: the next one goes on from it.
    static OSStatus feed(AudioConverterRef, UInt32 *frames, AudioBufferList *into, AudioStreamPacketDescription **,
                         void *user) {
        Resampler *self = static_cast<Resampler *>(user);
        *frames = std::min(*frames, self->m_leftFrames);
        into->mBuffers[0] = {2, UInt32(*frames * 2 * sizeof(float)), const_cast<float *>(self->m_left)};
        self->m_left += size_t(*frames) * 2;
        self->m_leftFrames -= *frames;
        return *frames ? noErr : 1;
    }
    AudioConverterRef m_converter = nullptr;
    double m_from = 0;
    const float *m_left = nullptr;
    UInt32 m_leftFrames = 0;
    std::vector<float> m_out;
};

} // namespace

struct AudioCapture::Platform {
    struct Listening;
    // Everything still at work on a queue, a stopped listening too.
    const dispatch_group_t working = dispatch_group_create();
    std::atomic<bool> gone{false};
    // Both the window's thread's.
    std::shared_ptr<Listening> listening;
    bool listing = false;
};

// One listening from start to end. Its own queue's, but for what is said.
struct AudioCapture::Platform::Listening : std::enable_shared_from_this<Listening> {
    // How it came to its end: something gone, which is tried again in a
    // while; the user's refusal, which is too, as they may change their mind;
    // or what its source means having become another, started again at once.
    enum Ended { Lost, Refused, Again };

    Listening(AudioCapture *capture, const QString &source)
        : q(capture), analyzer(capture->m_analyzer), source(source), mine(capture->m_generation) {}

    void begin();
    void end();
    // Reports to the window's thread, from any.
    void ended(Ended how, const QString &why = {});
    bool beginDemo();
    bool beginTap();
    bool beginInput();
    // Reads a device, a real one or a tap's.
    bool read(AudioObjectID device);
    void heard(const AudioBufferList *in);
    void deliver(const float *samples, int frames);
    void followApplication();
    // Calls then, on the queue, whenever this changes, until the end.
    void watch(AudioObjectID whom, AudioObjectPropertySelector what, void (^then)(Listening *));

    AudioCapture *const q;
    Analyzer *const analyzer;
    const QString source;
    const quint64 mine;
    const dispatch_queue_t queue = dispatch_queue_create("com.eoschaos.trance.sound", DISPATCH_QUEUE_SERIAL);
    // From any thread. After it, nothing touches the capture or the analyzer.
    std::atomic<bool> stopped{false};

    CATapDescription *description = nil;
    AudioObjectID tap = kAudioObjectUnknown, made = kAudioObjectUnknown, device = kAudioObjectUnknown;
    AudioDeviceIOProcID reading = nullptr;
    struct Watch {
        AudioObjectID whom;
        AudioObjectPropertyAddress what;
        AudioObjectPropertyListenerBlock block;
    };
    std::vector<Watch> watches;

    // The demo track's player.
    AudioUnit player = nullptr;
    QByteArray track;

    // What the sound's thread keeps.
    std::atomic<double> rate{0};
    qsizetype at = 0;
    bool toldSound = false;
    std::vector<float> samples;
    Resampler resampler;
};

void AudioCapture::Platform::Listening::ended(Ended how, const QString &why) {
    if (stopped)
        return;
    QMetaObject::invokeMethod(q, [q = q, mine = mine, how, why] {
        if (mine != q->m_generation)
            return;
        q->nextGeneration();
        q->close();
        if (how == Again)
            q->launch();
        else if (how == Refused)
            q->retryLater(why);
        else
            q->lost(why);
    }, Qt::QueuedConnection);
}

void AudioCapture::Platform::Listening::watch(AudioObjectID whom, AudioObjectPropertySelector what,
                                              void (^then)(Listening *)) {
    const std::weak_ptr<Listening> self = weak_from_this();
    const Watch watch{whom, address(what), ^(UInt32, const AudioObjectPropertyAddress *) {
        const std::shared_ptr<Listening> still = self.lock();
        if (still && !still->stopped)
            then(still.get());
    }};
    if (AudioObjectAddPropertyListenerBlock(whom, &watch.what, queue, watch.block) == noErr)
        watches.push_back(watch);
}

void AudioCapture::Platform::Listening::begin() {
    if (stopped)
        return;
    watch(System, kAudioHardwarePropertyServiceRestarted, ^(Listening *self) { self->ended(Again); });
    const bool began = source == "demo"                                               ? beginDemo()
                       : source == "microphone" || source.startsWith("input:") ? beginInput()
                                                                                      : beginTap();
    // Started, so whatever went wrong before is over.
    if (began && !stopped)
        QMetaObject::invokeMethod(q, [q = q, mine = mine] {
            if (mine == q->m_generation)
                q->hearing(false);
        }, Qt::QueuedConnection);
}

void AudioCapture::Platform::Listening::end() {
    for (const Watch &watch : watches)
        AudioObjectRemovePropertyListenerBlock(watch.whom, &watch.what, queue, watch.block);
    watches.clear();
    if (player) {
        AudioOutputUnitStop(player);
        AudioComponentInstanceDispose(player);
        player = nullptr;
    }
    if (reading) {
        AudioDeviceStop(device, reading);
        AudioDeviceDestroyIOProcID(device, reading);
        reading = nullptr;
    }
    if (made)
        AudioHardwareDestroyAggregateDevice(made);
    if (tap)
        AudioHardwareDestroyProcessTap(tap);
    made = tap = kAudioObjectUnknown;
}

// On whichever output is the default: the player moves with it by itself.
bool AudioCapture::Platform::Listening::beginDemo() {
    const AudioComponentDescription output = {kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput,
                                              kAudioUnitManufacturer_Apple, 0, 0};
    const AURenderCallbackStruct callback = {
        [](void *user, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32, UInt32 frames,
           AudioBufferList *out) -> OSStatus {
            Listening *self = static_cast<Listening *>(user);
            const qint16 *track = reinterpret_cast<const qint16 *>(self->track.constData());
            const qsizetype size = self->track.size() / qsizetype(sizeof(qint16));
            float *into = static_cast<float *>(out->mBuffers[0].mData);
            for (UInt32 i = 0; i < frames * 2; ++i) {
                into[i] = track[self->at] / 32768.f;
                self->at = (self->at + 1) % size;
            }
            self->deliver(into, int(frames));
            return noErr;
        },
        this};
    const AudioStreamBasicDescription format = Resampler::stereo(DemoRate);
    OSStatus status = AudioComponentInstanceNew(AudioComponentFindNext(nullptr, &output), &player);
    if (status == noErr)
        status = AudioUnitSetProperty(player, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format,
                                      sizeof(format));
    if (status == noErr)
        status = AudioUnitSetProperty(player, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0,
                                      &callback, sizeof(callback));
    if (status == noErr)
        status = AudioUnitInitialize(player);
    if (status == noErr)
        status = AudioOutputUnitStart(player);
    if (status != noErr)
        ended(Lost, tr("macOS reported error %1.").arg(status));
    return status == noErr;
}

bool AudioCapture::Platform::Listening::beginInput() {
    if (!microphoneAllowed()) {
        ended(Refused, tr("macOS is keeping Trance from the microphone. Allow it in System Settings, under Privacy & "
                          "Security, Microphone."));
        return false;
    }
    // The microphone is whichever input is the default one, so a change of
    // that is followed. A device chosen by name is kept to.
    const bool any = source == "microphone";
    if (any)
        watch(System, kAudioHardwarePropertyDefaultInputDevice, ^(Listening *self) { self->ended(Again); });
    const AudioObjectID input = any ? ask<AudioObjectID>(System, kAudioHardwarePropertyDefaultInputDevice)
                                    : deviceCalled(source.section(':', 1));
    if (!input) {
        ended(Lost, any ? tr("there is no microphone.") : tr("the device is not connected."));
        return false;
    }
    return read(input);
}

bool AudioCapture::Platform::Listening::beginTap() {
    if (source.startsWith("app:")) {
        watch(System, kAudioHardwarePropertyProcessObjectList, ^(Listening *self) { self->followApplication(); });
        NSArray<NSNumber *> *processes = processesOf(source.mid(4));
        if (!processes.count) {
            ended(Lost);
            return false;
        }
        description = [[CATapDescription alloc] initStereoMixdownOfProcesses:processes];
    } else if (source.startsWith("output:")) {
        const AudioObjectID output = deviceCalled(source.mid(7));
        if (!output) {
            ended(Lost, tr("the device is not connected."));
            return false;
        }
        watch(output, kAudioDevicePropertyDeviceIsAlive,
              ^(Listening *self) { self->ended(Lost, tr("the device is not connected.")); });
        // All its channels: macOS makes noise of sixteen mixed into two.
        description = [[CATapDescription alloc] initExcludingProcesses:@[]
                                                          andDeviceUID:source.mid(7).toNSString()
                                                            withStream:0];
    } else {
        description = [[CATapDescription alloc] initStereoGlobalTapButExcludeProcesses:@[]];
    }
    description.name = @"Trance";
    description.privateTap = YES;
    OSStatus status = AudioHardwareCreateProcessTap(description, &tap);
    if (status == noErr) {
        NSDictionary *whole = @{
            @kAudioAggregateDeviceNameKey : @"Trance",
            @kAudioAggregateDeviceUIDKey : [Own.toNSString() stringByAppendingString:NSUUID.UUID.UUIDString],
            @kAudioAggregateDeviceIsPrivateKey : @YES,
            @kAudioAggregateDeviceTapListKey : @[ @{
                @kAudioSubTapUIDKey : description.UUID.UUIDString,
                @kAudioSubTapDriftCompensationKey : @YES
            } ]
        };
        status = AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)whole, &made);
    }
    if (status != noErr) {
        ended(Lost, tr("macOS reported error %1.").arg(status));
        return false;
    }
    // It starts out at the output's rate, and converts when asked for another.
    tell(made, kAudioDevicePropertyNominalSampleRate, Float64(analyzer->sampleRate()));
    if (!read(made))
        return false;
    // Without permission a tap is as good as any, but silent. Only changing it
    // is refused, so it is changed to what it is.
    if (tell(tap, kAudioTapPropertyDescription, (__bridge void *)description) == kAudioDevicePermissionsError) {
        ended(Refused, tr("macOS is keeping Trance from the sound. Allow it in System Settings, under Privacy & "
                          "Security, Screen & System Audio Recording."));
        return false;
    }
    return true;
}

// An application may open and close processes for its sound as it goes, as a
// browser does.
void AudioCapture::Platform::Listening::followApplication() {
    if (!tap)
        return;
    NSArray<NSNumber *> *processes = processesOf(source.mid(4));
    if ([processes isEqual:description.processes])
        return;
    description.processes = processes;
    if (!processes.count)
        ended(Lost);
    else if (tell(tap, kAudioTapPropertyDescription, (__bridge void *)description) != noErr)
        ended(Again);
}

bool AudioCapture::Platform::Listening::read(AudioObjectID from) {
    device = from;
    watch(device, kAudioDevicePropertyDeviceIsAlive,
          ^(Listening *self) { self->ended(Lost, tr("the device is not connected.")); });
    // A headset changes its rate as its microphone is opened.
    watch(device, kAudioDevicePropertyNominalSampleRate, ^(Listening *self) {
        self->rate = ask<Float64>(self->device, kAudioDevicePropertyNominalSampleRate);
    });
    rate = ask<Float64>(device, kAudioDevicePropertyNominalSampleRate);
    OSStatus status = AudioDeviceCreateIOProcID(device,
        [](AudioObjectID, const AudioTimeStamp *, const AudioBufferList *in, const AudioTimeStamp *, AudioBufferList *,
           const AudioTimeStamp *, void *user) -> OSStatus {
            static_cast<Listening *>(user)->heard(in);
            return noErr;
        }, this, &reading);
    if (status == noErr)
        status = AudioDeviceStart(device, reading);
    if (status != noErr)
        ended(Lost, tr("macOS reported error %1.").arg(status));
    return status == noErr;
}

// The first two channels of what a device has, or its only one twice.
void AudioCapture::Platform::Listening::heard(const AudioBufferList *in) {
    if (!in->mNumberBuffers || !in->mBuffers[0].mData || !in->mBuffers[0].mNumberChannels)
        return;
    const AudioBuffer &buffer = in->mBuffers[0];
    const float *from = static_cast<const float *>(buffer.mData);
    const size_t channels = buffer.mNumberChannels, frames = buffer.mDataByteSize / sizeof(float) / channels;
    samples.resize(frames * 2);
    for (size_t i = 0; i < frames; ++i) {
        samples[i * 2] = from[i * channels];
        samples[i * 2 + 1] = from[i * channels + (channels > 1)];
    }
    const double now = rate, wanted = analyzer->sampleRate();
    const std::vector<float> &out = now > 0 && now != wanted ? resampler.convert(samples, now, wanted) : samples;
    deliver(out.data(), int(out.size() / 2));
}

// Straight to the analyzer, which drops it if this listening has been stopped
// meanwhile. The window hears once that there is more than silence.
void AudioCapture::Platform::Listening::deliver(const float *sound, int frames) {
    if (stopped)
        return;
    analyzer->push(sound, frames, mine);
    if (toldSound || std::all_of(sound, sound + frames * 2, [](float sample) { return sample == 0.f; }))
        return;
    toldSound = true;
    QMetaObject::invokeMethod(q, [q = q, mine = mine] {
        if (mine == q->m_generation)
            q->hearing(true);
    }, Qt::QueuedConnection);
}

void AudioCapture::setUp() { m_platform = new Platform; }

void AudioCapture::tearDown() {
    m_platform->gone = true;
    // Not for long: macOS may be asking the user something, and Trance be
    // quit instead. What is left waiting then ends with the program.
    if (dispatch_group_wait(m_platform->working, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) == 0)
        delete m_platform;
    m_platform = nullptr;
}

void AudioCapture::open() {
    if (m_platform->listening)
        return;
    const auto own = std::make_shared<Platform::Listening>(this, m_source);
    if (m_source == "demo") {
        own->track = demoTrack();
        // Not tried again: what is built in doesn't mend.
        if (own->track.isEmpty()) {
            setError(tr("The demo track could not be read."));
            return;
        }
    }
    m_platform->listening = own;
    dispatch_group_async(m_platform->working, own->queue, ^{ own->begin(); });
}

void AudioCapture::close() {
    const std::shared_ptr<Platform::Listening> own = std::move(m_platform->listening);
    m_platform->listening.reset();
    if (!own)
        return;
    own->stopped = true;
    dispatch_group_async(m_platform->working, own->queue, ^{ own->end(); });
}

void AudioCapture::refreshSources() {
    // Asked elsewhere, as it can take a moment and the picture is drawn on
    // this thread. One asking at a time.
    Platform *p = m_platform;
    if (p->listing)
        return;
    p->listing = true;
    dispatch_group_async(p->working, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        QList<Node> nodes;
        const bool asked = askNodes(&nodes);
        if (p->gone)
            return;
        QMetaObject::invokeMethod(this, [this, p, nodes, asked] {
            p->listing = false;
            if (asked)
                listed(nodes);
        }, Qt::QueuedConnection);
    });
}

bool AudioCapture::listNodes(QList<Node> *nodes, QString *error) {
    if (askNodes(nodes))
        return true;
    *error = "Could not ask macOS what is playing.";
    return false;
}
