// The listening on macOS: not there yet. It says so in the window, and the
// picture moves by itself.
#include "audiocapture.h"

struct AudioCapture::Platform {};

void AudioCapture::setUp() {}
void AudioCapture::tearDown() {}
void AudioCapture::open() { setError(tr("Trance can't listen on macOS yet.")); }
void AudioCapture::close() {}
void AudioCapture::refreshSources() { listed({}); }

bool AudioCapture::listNodes(QList<Node> *, QString *error) {
    *error = tr("Trance can't listen on macOS yet.");
    return false;
}
