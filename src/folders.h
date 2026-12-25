#pragma once

#include <QDir>
#include <QStandardPaths>

// Where Trance keeps its settings, lists and presets. On macOS that is
// Application Support, which the system means for files like presets; Qt's
// own answer there is Preferences, meant for its settings lists. Built from
// the home folder, so the tests can move it by HOME.
inline QString configFolder() {
#ifdef Q_OS_MACOS
    return QDir::homePath() + "/Library/Application Support/Trance";
#else
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/trance";
#endif
}
