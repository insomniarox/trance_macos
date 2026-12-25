#include "app.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <QUrl>

#include "folders.h"
#include "theme.h"

namespace {

App *sharedApp = nullptr;

QString configPath(const QString &directory) {
    return directory.isEmpty() ? configFolder()
                               : directory;
}

QString compiler() {
#if defined(_MSC_VER) && !defined(__clang__)
    return QString("MSVC %1.%2.%3").arg(_MSC_VER / 100).arg(_MSC_VER % 100).arg(_MSC_FULL_VER % 100000);
#elif defined(__clang__)
    return QString("Clang %1.%2.%3").arg(__clang_major__).arg(__clang_minor__).arg(__clang_patchlevel__);
#elif defined(__GNUC__)
    return QString("GCC %1.%2.%3").arg(__GNUC__).arg(__GNUC_MINOR__).arg(__GNUC_PATCHLEVEL__);
#else
    return QString("an unknown compiler");
#endif
}

} // namespace

App::App(const QString &configDirectory, bool listen, QObject *parent)
    : QObject(parent), m_settings(configPath(configDirectory) + "/settings.ini"),
      m_catalog(configPath(configDirectory) + "/presets", configPath(configDirectory) + "/lists.json", m_settings.file()),
      m_editor(m_catalog), m_audio(listen), m_show(m_settings, m_catalog, m_editor, m_audio) {
    // What any part has to say, the window shows.
    connect(&m_catalog, &Catalog::notice, this, &App::notice);
    connect(&m_editor, &Editor::notice, this, &App::notice);
    connect(&m_show, &Show::notice, this, &App::notice);
    connect(&m_catalog, &Catalog::libraryChanged, this, &App::aboutChanged);

    // What you've set that the music depends on, which belongs to no part:
    // the settings know only which sources there are (to keep a saved one
    // that is gone from coming back), nothing of the listening, and the
    // music nothing of them. The values loaded are handed on first, as
    // these only follow changes.
    m_audio.setSensitivity(m_settings.sensitivity());
    m_audio.listenTo(m_settings.source());
    connect(&m_settings, &Settings::sensitivityChanged, this,
            [this] { m_audio.setSensitivity(m_settings.sensitivity()); });
    connect(&m_settings, &Settings::sourceChanged, this, [this] { m_audio.listenTo(m_settings.source()); });

    // Wired, the show opens its first preset, which everything above hears.
    m_show.start();
}

App::~App() = default;

void App::setShared(App *app) { sharedApp = app; }

App *App::shared() { return sharedApp; }

void App::setTheme(Theme *theme) {
    m_catalog.setTheme(theme);
    m_editor.setTheme(theme);
    m_show.setTheme(theme);
}

QVariantMap App::about() const {
    int yours = 0;
    for (const auto &preset : m_catalog.library().presets())
        yours += preset.builtin ? 0 : 1;
#ifdef Q_OS_WIN
    const QString sound = "WASAPI", titles = "Windows media controls";
#elif defined(Q_OS_MACOS)
    const QString sound = "none yet", titles = "none yet";
#else
    const QString sound = "PipeWire", titles = "MPRIS";
#endif
    return {{"version", QCoreApplication::applicationVersion()},
            {"qt", QString::fromLatin1(qVersion())},
            {"qtBuilt", QString::fromLatin1(QT_VERSION_STR)},
            {"compiler", compiler()},
            {"system", QSysInfo::prettyProductName()},
            {"kernel", QSysInfo::kernelVersion()},
            {"architecture", QSysInfo::currentCpuArchitecture()},
            {"display", QGuiApplication::platformName()},
            {"sound", sound},
            {"titles", titles},
            {"builtinPresets", int(m_catalog.library().presets().size()) - yours},
            {"yourPresets", yours},
            // theme and accent are the desktop theme's, and counted apart.
            {"palettes", int(presets::paletteNames().size()) - 2},
            {"visitors", int(m_show.visitorPool().size())},
            {"presetsFolder", QDir::toNativeSeparators(m_catalog.library().userDirectory())},
            {"settingsFile", QDir::toNativeSeparators(m_settings.file().fileName())}};
}

void App::copyText(const QString &text) {
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}

void App::copyPreset(const QString &name) {
    QString text;
    if (m_editor.inLibrary() && m_editor.name() == name) {
        text = m_editor.presetText();
    } else {
        QString error;
        const QJsonObject preset = library().load(library().indexOf(name), &error);
        if (!error.isEmpty()) {
            emit notice(error);
            return;
        }
        text = QString::fromUtf8(QJsonDocument(preset).toJson(QJsonDocument::Indented));
    }
    copyText(text);
    emit notice(tr("Copied %1 as JSON").arg(name));
}

bool App::openFolder(const QString &which) {
    const QString folder = which == "presets"    ? m_catalog.library().userDirectory()
                           : which == "settings" ? QFileInfo(m_settings.file().fileName()).absolutePath()
                                                 : QString();
    if (folder.isEmpty() || !QDir().mkpath(folder))
        return false;
    return QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}
