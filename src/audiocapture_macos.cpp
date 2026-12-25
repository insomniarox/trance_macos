// PROBE: a stand-in that hears nothing.
#include "audiocapture.h"
struct AudioCapture::Platform {};
void AudioCapture::setUp() {}
void AudioCapture::tearDown() {}
void AudioCapture::open() { setError("Listening is not there yet on macOS."); }
void AudioCapture::close() {}
void AudioCapture::refreshSources() { listed({}); }
bool AudioCapture::listNodes(QList<Node> *nodes, QString *) { nodes->clear(); return true; }
QList<AudioCapture::Node> AudioCapture::parseNodes(const QByteArray &) { return {}; }
