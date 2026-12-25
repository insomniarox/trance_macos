// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <cmath>

Theme::~Theme() {
    if (m_asker.joinable())
        m_asker.join();
}

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprland)
    : QObject(parent), m_directory(directory) {
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    // Omarchy is looked for where it would be. Elsewhere there is none to
    // find, and only a directory that was asked for is followed.
    if (m_directory.isEmpty())
        m_directory = defaultDirectory();
#endif
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    followHyprland(hyprland, directory.isEmpty());
#endif
    reload();
}

// Hyprland's answer, when one came (see refreshRounding, in
// theme_hyprland.cpp). Here, as moc calls it on every system.
void Theme::takeAnswer() {
    QByteArray reply;
    {
        const std::lock_guard<std::mutex> lock(m_answerLock);
        reply.swap(m_answer);
    }
    takeRounding(reply);
}

void Theme::takeRounding(const QByteArray &reply) {
    m_asking = false;
    const auto value = QJsonDocument::fromJson(reply).object().value("int");
    if (!value.isDouble() || value.toInt(-1) < 0 || value.toInt() == m_radius)
        return;
    m_radius = value.toInt();
    emit changed();
}

QString Theme::defaultDirectory() { return QDir::homePath() + "/.local/state/omarchy/current"; }

QString Theme::readAccent(const QString &path) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QRegularExpression expression(R"re(^\s*accent\s*=\s*["'](#[0-9a-fA-F]{6})["'])re",
                                            QRegularExpression::MultilineOption);
        const auto match = expression.match(QString::fromUtf8(file.readAll()));
        if (match.hasMatch())
            return match.captured(1);
    }
    return "#FFD60A";
}

// colors.toml is flat `name = "#rrggbb"` lines, which is all this reads.
QHash<QString, QColor> Theme::readColors(const QString &path) {
    QHash<QString, QColor> colors;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return colors;
    static const QRegularExpression expression(R"re(^\s*([a-z_0-9]+)\s*=\s*["'](#[0-9a-fA-F]{6})["'])re",
                                               QRegularExpression::MultilineOption);
    auto matches = expression.globalMatch(QString::fromUtf8(file.readAll()));
    while (matches.hasNext()) {
        const auto match = matches.next();
        colors.insert(match.captured(1), QColor(match.captured(2)));
    }
    return colors;
}

// Black or white, whichever reads on the accent (WCAG relative luminance).
QString Theme::accentForeground() const {
    const QColor c(m_accent);
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    const double luminance = .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
    return luminance > .179 ? "black" : "white";
}

void Theme::reload() {
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    if (m_directory.isEmpty())
        return;
    // A theme switch replaces symlinks and files, so watch the parents too and
    // re-arm after every change. Watching the nearest existing ancestor means
    // installing Omarchy later works without restarting the app.
    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && QFileInfo(ancestor).absolutePath() != ancestor)
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    const auto colors = readColors(m_directory + "/theme/colors.toml");
    const QString accent = readAccent(m_directory + "/theme/colors.toml");
    if (colors != m_colors || accent != m_accent) {
        m_colors = colors;
        m_accent = accent;
        emit changed();
    }
}

namespace {
Theme *sharedTheme = nullptr;
}

void Theme::setShared(Theme *theme) { sharedTheme = theme; }

Theme *Theme::shared() { return sharedTheme; }
