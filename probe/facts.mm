// PROBE: what a macOS runner offers: OpenGL, sound devices, and hearing the
// system through a Core Audio process tap.
#import <CoreAudio/AudioHardwareTapping.h>
#import <CoreAudio/CATapDescription.h>
#import <CoreAudio/CoreAudio.h>
#import <Foundation/Foundation.h>
#define GL_SILENCE_DEPRECATION
#import <OpenGL/OpenGL.h>
#import <OpenGL/gl3.h>
#include <atomic>
#include <cmath>
#include <vector>

static void gl() {
    CGLPixelFormatAttribute want[] = {kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core, (CGLPixelFormatAttribute)0};
    CGLPixelFormatObj format = nullptr; GLint n = 0; CGLContextObj c = nullptr;
    CGLError e = CGLChoosePixelFormat(want, &format, &n);
    if (e || !format || CGLCreateContext(format, nullptr, &c)) { printf("GL: no core context (%d)\n", e); return; }
    CGLSetCurrentContext(c);
    printf("GL: %s | %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER), glGetString(GL_SHADING_LANGUAGE_VERSION));
    const char *source = "#version 330 core\nout vec4 c; void main(){ c = vec4(1); }";
    GLuint s = glCreateShader(GL_FRAGMENT_SHADER); glShaderSource(s, 1, &source, nullptr); glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok); printf("GL: #version 330 core compiles: %d\n", ok);
    GLuint t, f; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 640, 360, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glGenFramebuffers(1, &f); glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    GLint size = 0; glGetIntegerv(GL_MAX_TEXTURE_SIZE, &size);
    printf("GL: RGBA16F framebuffer complete: %d, max texture %d\n", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, size);
}

static NSString *text(AudioObjectID o, AudioObjectPropertySelector p) {
    AudioObjectPropertyAddress a = {p, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    CFStringRef v = nullptr; UInt32 size = sizeof v;
    return AudioObjectGetPropertyData(o, &a, 0, nullptr, &size, &v) ? @"?" : (__bridge_transfer NSString *)v;
}
static std::vector<AudioObjectID> ids(AudioObjectPropertySelector p) {
    AudioObjectPropertyAddress a = {p, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 size = 0; AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &a, 0, nullptr, &size);
    std::vector<AudioObjectID> v(size / sizeof(AudioObjectID));
    if (size) AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &size, v.data());
    return v;
}

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1) { gl(); return 0; }
    for (AudioObjectID d : ids(kAudioHardwarePropertyDevices))
        printf("device: %s (%s)\n", text(d, kAudioObjectPropertyName).UTF8String, text(d, kAudioDevicePropertyDeviceUID).UTF8String);
    AudioObjectID out = 0; UInt32 size = sizeof out;
    AudioObjectPropertyAddress a = {kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &size, &out);
    printf("default output: %u\n", out);
    if (!out) { printf("tap: no output to tap\n"); return 0; }
    CATapDescription *d = [[CATapDescription alloc] initStereoGlobalTapButExcludeProcesses:@[]];
    d.privateTap = YES;
    AudioObjectID tap = 0; OSStatus e = AudioHardwareCreateProcessTap(d, &tap);
    printf("tap: create %d, id %u\n", (int)e, tap);
    if (e) return 0;
    NSDictionary *whole = @{ @kAudioAggregateDeviceNameKey : @"probe", @kAudioAggregateDeviceUIDKey : NSUUID.UUID.UUIDString,
        @kAudioAggregateDeviceIsPrivateKey : @YES,
        @kAudioAggregateDeviceTapListKey : @[ @{@kAudioSubTapUIDKey : d.UUID.UUIDString, @kAudioSubTapDriftCompensationKey : @YES} ] };
    AudioObjectID device = 0; e = AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)whole, &device);
    printf("tap: aggregate %d\n", (int)e);
    AudioObjectPropertyAddress desc = {kAudioTapPropertyDescription, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    CATapDescription *same = d; 
    printf("tap: writing the description again (denied if not 0): %d\n", (int)AudioObjectSetPropertyData(tap, &desc, 0, nullptr, sizeof(void *), &same));
    static std::atomic<long> calls{0}; static double loudest = 0; static unsigned buffers = 0, bytes = 0;
    AudioDeviceIOProcID proc = nullptr;
    e = AudioDeviceCreateIOProcIDWithBlock(&proc, device, nullptr, ^(const AudioTimeStamp *, const AudioBufferList *in, const AudioTimeStamp *, AudioBufferList *, const AudioTimeStamp *) {
        ++calls; buffers = in->mNumberBuffers;
        for (UInt32 b = 0; b < in->mNumberBuffers; ++b) { bytes = in->mBuffers[b].mDataByteSize; const float *x = (const float *)in->mBuffers[b].mData;
            for (UInt32 i = 0; x && i < in->mBuffers[b].mDataByteSize / 4; ++i) loudest = fmax(loudest, fabs(x[i])); } });
    const OSStatus started = AudioDeviceStart(device, proc);
    [NSThread sleepForTimeInterval:1];
    printf("tap: callbacks in a second with nothing playing: %ld\n", calls.load());
    NSTask *play = [NSTask launchedTaskWithLaunchPath:@"/usr/bin/afplay" arguments:@[ @"-t", @"3", @"src/demo.wav" ]];
    [NSThread sleepForTimeInterval:1.5];
    for (AudioObjectID p : ids(kAudioHardwarePropertyProcessObjectList)) printf("process: %s\n", text(p, kAudioProcessPropertyBundleID).UTF8String);
    [play waitUntilExit];
    printf("tap: proc %d, start %d, afplay exit %d, callbacks %ld (%u buffers of %u bytes), LOUDEST %.4f\n", (int)e, (int)started, play.terminationStatus, calls.load(), buffers, bytes, loudest);
    AudioDeviceStop(device, proc); AudioHardwareDestroyAggregateDevice(device); AudioHardwareDestroyProcessTap(tap);
} return 0; }
