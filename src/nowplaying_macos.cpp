// Track titles are left out on macOS, see docs/adr/0002, so none ever shows.
#include "nowplaying.h"

NowPlaying::NowPlaying(QObject *parent) : QObject(parent) {}
