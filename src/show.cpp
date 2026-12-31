#include "show.h"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#undef small // windows.h has it for char
#else
#include <unistd.h>
#endif

#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonArray>
#include <QPainter>
#include <QRandomGenerator>

#include "theme.h"

#include <algorithm>

namespace {

Show *sharedShow = nullptr;

// The memory this process has in use, 0 where the system won't say: the
// working set on Windows, what top calls RES on Linux.
qint64 processBytes() {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS counters = {};
    return K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters) ? qint64(counters.WorkingSetSize) : 0;
#else
    QFile file("/proc/self/statm");
    return file.open(QIODevice::ReadOnly) ? file.readAll().split(' ').value(1).toLongLong() * sysconf(_SC_PAGESIZE) : 0;
#endif
}

} // namespace

Show::Show(Settings &settings, Catalog &catalog, Editor &editor, AudioInput &audio, QObject *parent)
    : QObject(parent), m_settings(settings), m_catalog(catalog), m_editor(editor), m_audio(audio) {
    // What becomes of the document is what is drawn.
    connect(&m_editor, &Editor::documentChanged, this, &Show::documentChanged);
    // A preset saved under a new name is the one to open on next time. A
    // mash-up saved is a preset of its own, with its own row, and no parts.
    connect(&m_editor, &Editor::saved, this, [this](const QString &name) {
        store("lastPreset", name);
        m_showing = {name, {}, {}};
        setMashupParts({});
    });
    // Deleted while showing, it makes way for what is now in its place.
    connect(&m_editor, &Editor::showingDeleted, this, [this](int place) { load(place, m_settings.blendSeconds()); });
    // Being edited, the preset holds, and shows its own palette.
    connect(&m_editor, &Editor::editingChanged, this, [this] {
        m_sinceChange.restart();
        emit paletteChanged();
    });
    for (const QJsonObject &visitor : Library::visitors()) {
        CompiledPreset compiled = presets::compile(visitor);
        if (compiled.ok())
            m_visitorPool.append(compiled);
    }
    m_sinceDrift.start();
    // A new pace, or let go of, the time to the next change starts over.
    connect(&m_settings, &Settings::cycleSecondsChanged, this, [this] { m_sinceChange.restart(); });
    connect(&m_settings, &Settings::lockedChanged, this, [this] { m_sinceChange.restart(); });
    // A palette picked while the colors drift is what they drift on from,
    // and shows at once, rather than waiting under the drift's own.
    connect(&m_settings, &Settings::paletteOverrideChanged, this, [this] {
        if (m_settings.colorDrift()) {
            m_driftPalette = m_settings.paletteOverride().isEmpty() ? QString() : m_settings.paletteOverride();
            m_sinceDrift.restart();
        }
        emit paletteChanged();
    });
    connect(&m_settings, &Settings::colorDriftChanged, this, [this] {
        m_driftPalette = QString();
        m_sinceDrift.restart();
        m_driftAfter = 12;
        emit paletteChanged();
    });
    m_tick.setInterval(50);
    connect(&m_tick, &QTimer::timeout, this, &Show::tick);
}

Show::~Show() = default;

void Show::setShared(Show *show) { sharedShow = show; }

Show *Show::create(QQmlEngine *, QJSEngine *) {
    // Made and kept by its owner, not by the engine.
    if (sharedShow)
        QJSEngine::setObjectOwnership(sharedShow, QJSEngine::CppOwnership);
    return sharedShow;
}

void Show::start() {
    m_tick.start();
    m_sinceChange.start();
    if (!m_catalog.library().presets().isEmpty())
        load(lastIndex(), 0);
    m_starting = false;
}

int Show::lastIndex() const {
    const int index = m_catalog.library().indexOf(m_settings.file().value("lastPreset").toString());
    return index >= 0 ? index : qMax(0, m_catalog.library().indexOf("Neon Tunnel"));
}

void Show::showLast() {
    if (!m_catalog.library().presets().isEmpty())
        load(lastIndex(), quickBlend());
}

void Show::setTheme(Theme *theme) {
    m_theme = theme;
    if (!theme)
        return;
    connect(theme, &Theme::changed, this, [this] {
        ++m_themeRevision;
        emit paletteChanged();
    });
    ++m_themeRevision;
}

ThemeColors Show::themeColors() const { return m_theme ? m_theme->colors() : ThemeColors(); }

void Show::store(const QString &key, const QVariant &value) {
    // Showing the remembered preset at startup is not a change worth writing.
    if (!m_starting)
        m_settings.file().setValue(key, value);
}

// --------------------------------------------------------------- the music

double Show::progress() const {
    return m_settings.cycleSeconds() > 0 ? qBound(0.0, m_sinceChange.elapsed() / 1000.0 / m_settings.cycleSeconds(), 1.0) : 0.0;
}

void Show::setHeld(bool held) {
    if (held == m_held)
        return;
    m_held = held;
    if (!held) {
        m_sinceChange.restart();
        m_sinceDrift.restart();
    }
}

void Show::tick() {
    const AudioFrame frame = m_audio.latest();
    // The debug overlay names what is being listened to and says whether it
    // is there, so while it is up that is looked into now and then.
    if (m_settings.debug() && (!m_sinceSources.isValid() || m_sinceSources.elapsed() > 5000)) {
        m_sinceSources.restart();
        m_audio.refreshSources();
    }
    if (m_held)
        return;
    // Colors drifting on their own, apart from everything else: the engine
    // fades each new palette in.
    if (m_settings.colorDrift() && m_sinceDrift.elapsed() / 1000.0 > m_driftAfter) {
        m_sinceDrift.restart();
        m_driftAfter = 22 + QRandomGenerator::global()->bounded(20.0);
        // Kept to a family of colors, the drift stays in it too.
        m_driftPalette =
            presets::driftPalette(m_driftPalette, m_catalog.rotation().keep() ? m_catalog.rotation().color() : QString());
        emit paletteChanged();
    }
    // Moving on: when the time is up, wait for the next beat (a few seconds
    // at most) so the change lands with the music. Never while a preset is
    // being edited or has unsaved work.
    if (m_settings.cycleSeconds() <= 0 || m_settings.locked() || m_editor.editing() || m_editor.dirty())
        return;
    const double elapsed = m_sinceChange.elapsed() / 1000.0;
    if (elapsed >= m_settings.cycleSeconds() && (frame.beat > 0.75f || frame.silent || elapsed >= m_settings.cycleSeconds() + 4) &&
        m_catalog.rotation().pool().size() >= 2)
        advance(true);
}

// ----------------------------------------------------------- which preset

bool Show::toggleFavorite() { return toggleCurrentIn(Rotation::favorites()); }

bool Show::toggleSkipped() {
    return toggleCurrentIn(Rotation::skipped()) && m_catalog.rotation().contains(Rotation::skipped(), m_editor.name());
}

bool Show::toggleCurrentIn(const QString &list) {
    if (!m_editor.inLibrary()) {
        emit notice(tr("Save %1 first to put it in a list").arg(m_editor.name()));
        return false;
    }
    if (!m_catalog.toggleInList(list, m_editor.name()))
        return false;
    emit notice(m_catalog.rotation().contains(list, m_editor.name()) ? tr("Added %1 to %2").arg(m_editor.name(), list)
                                                         : tr("Took %1 out of %2").arg(m_editor.name(), list));
    return true;
}

bool Show::load(int index, double blend) {
    if (index < 0 || index >= m_catalog.library().presets().size())
        return false;
    const PresetInfo info = m_catalog.library().presets()[index];
    QString error;
    QJsonObject json = m_catalog.library().load(index, &error);
    // A file that doesn't parse opens as its text, to be fixed in the
    // editor; the picture stays as it was until it is.
    if (json.isEmpty() && info.broken && !info.builtin) {
        m_catalog.rotation().shown(info.name);
        m_editor.openBroken(info.path, info.name);
        emit notice(tr("%1 has a mistake in it: open the editor to fix it").arg(info.name));
        return true;
    }
    // Gone, or broken, since the folder was read: read it again, so that
    // from now on it is left out or listed as broken, and start the time to
    // the next change over, so that it isn't tried again at every tick.
    if (json.isEmpty()) {
        emit notice(tr("Could not open %1: %2").arg(info.name, error));
        m_catalog.reload();
        m_sinceChange.restart();
        return false;
    }
    // A duplicate takes the name it is listed under, so saving it writes its
    // own file and settles the clash.
    if (info.duplicate || json.value("name").toString().trimmed().isEmpty())
        json["name"] = info.name;
    adopt(json, info.name, true, blend, false, false, true);
    // It reads, but doesn't compile: the picture stays the one before. Say
    // why, and leave it out of the changes that come by themselves; opened
    // by hand it stays open, its problems in the editor.
    if (!m_editor.drawn()) {
        emit notice(tr("%1 has a mistake in it: %2").arg(info.name, m_editor.firstError()));
        m_catalog.rotation().leaveOut(info.name);
        return false;
    }
    // Only one that came on is the one to open on next time.
    store("lastPreset", info.name);
    return true;
}

void Show::adopt(const QJsonObject &json, const QString &name, bool saved, double blend, bool remember,
                    bool secret, bool fromLibrary) {
    m_catalog.rotation().shown(name);
    m_opening = blend;
    m_editor.open(json, name, saved, secret, fromLibrary);
    m_opening = -1;
    if (saved && remember)
        store("lastPreset", name);
}

void Show::documentChanged(Editor::Kind kind) {
    if (kind == Editor::Replaced) {
        keepPast();
        setMashupParts({});
        m_sinceChange.restart();
    }
    // Only a version that compiled is drawn, and only that one's change is
    // set: an edit that doesn't compile leaves a fade under way as it was.
    if (m_editor.compiledRevision() != m_drawnRevision) {
        m_drawnRevision = m_editor.compiledRevision();
        m_blend = kind == Editor::Edited ? 0 : m_opening >= 0 ? m_opening : m_settings.blendSeconds();
    }
    emit paletteChanged();
}

bool Show::open(const QString &nameOrPath, QString *error) {
    const Library &library = m_catalog.library();
    int index = library.indexOf(nameOrPath);
    // A file in the user's own folder is their preset, as if picked in the
    // list, so saving goes back to it. Perhaps it is newer than the list.
    if (index < 0)
        index = library.indexOfFile(nameOrPath);
    if (index < 0 && QFileInfo(QFileInfo(nameOrPath).absolutePath()) == QFileInfo(library.userDirectory())) {
        m_catalog.reload();
        index = library.indexOfFile(nameOrPath);
    }
    if (index >= 0) {
        load(index, 0);
        return true;
    }
    QString message;
    QJsonObject json = m_catalog.library().find(nameOrPath, &message);
    if (json.isEmpty()) {
        if (error)
            *error = message;
        return false;
    }
    if (json.value("name").toString().trimmed().isEmpty())
        json["name"] = QFileInfo(nameOrPath).completeBaseName();
    adopt(json, json.value("name").toString(), true, 0);
    return true;
}

// A change asked for by hand is quick; one that comes round by itself takes
// its time.
// Next goes on from the row the list lights, and previous when there is
// nothing to go back to: for a mash-up, its first part's, as it has no place
// in the list of its own.
QString Show::listedName() const { return m_mashupParts.isEmpty() ? m_editor.name() : m_mashupParts.first(); }

void Show::next() { load(m_catalog.rotation().step(listedName(), 1), quickBlend()); }

void Show::previous() {
    // Gone back from, a preset is not gone back to: Backspace twice is two
    // steps back, not there and back again.
    m_goingBack = true;
    bool back = false;
    while (!back && !m_past.isEmpty())
        back = goBackTo(m_past.takeLast());
    if (!back)
        load(m_catalog.rotation().step(listedName(), -1), quickBlend());
    m_goingBack = false;
}

bool Show::goBackTo(const Shown &shown) {
    if (shown.json.isEmpty()) {
        const int index = m_catalog.library().indexOf(shown.name);
        return index >= 0 && shown.name != m_editor.name() && m_catalog.rotation().pool().contains(index) &&
               load(index, quickBlend());
    }
    adopt(shown.json, shown.name, true, quickBlend(), false);
    setMashupParts(shown.parts);
    return true;
}

void Show::keepPast() {
    // Opened once more, it isn't something before itself.
    const bool again = m_showing.json.isEmpty() && m_editor.inLibrary() && m_showing.name == m_editor.name();
    if (!m_goingBack && !again && !m_showing.name.isEmpty()) {
        m_past.append(m_showing);
        if (m_past.size() > PastKept)
            m_past.removeFirst();
    }
    // The secret preset stays one, and a new one not saved yet is only kept
    // once it is (see saved, above).
    if (m_editor.secret() || m_editor.dirty())
        m_showing = {};
    else
        m_showing = {m_editor.name(), m_editor.inLibrary() ? QJsonObject() : m_editor.json(), {}};
}

void Show::setMashupParts(const QStringList &parts) {
    m_showing.parts = parts;
    if (parts == m_mashupParts)
        return;
    m_mashupParts = parts;
    emit mashupPartsChanged();
}

void Show::random() { load(m_catalog.rotation().random(m_editor.name()), quickBlend()); }

bool Show::select(const QString &name, bool *found) {
    int index = m_catalog.library().indexOf(name);
    // Perhaps it was added since the folder was read, by hand or by
    // `trance new`.
    if (index < 0) {
        m_catalog.reload();
        index = m_catalog.library().indexOf(name);
    }
    if (found)
        *found = index >= 0;
    return index >= 0 && load(index, quickBlend());
}

void Show::showSecret() {
    QString error;
    const QJsonObject json = Library::readFile(":/secret/night-drive.json", &error);
    if (json.isEmpty()) {
        emit notice(error);
        return;
    }
    // Not remembered as the last preset, so a restart never opens on it.
    adopt(json, json.value("name").toString(), true, quickBlend(), false, true);
    emit notice(m_editor.name());
}

void Show::advance(bool automatic) {
    const double blend = automatic ? m_settings.blendSeconds() : quickBlend();
    if (m_catalog.library().presets().isEmpty())
        return;
    if (m_settings.mashups() && QRandomGenerator::global()->bounded(100) < 40 && mashup(blend))
        return;
    const auto pick = [this] {
        return m_settings.shuffle() ? m_catalog.rotation().random(m_editor.name())
                                    : m_catalog.rotation().step(listedName(), 1);
    };
    // One that can't be shown is stepped past once, at once, rather than
    // left under its name for a whole cycle; no more than once, so that a
    // folder where nothing can be shown never spins.
    if (!load(pick(), blend) && automatic)
        load(pick(), blend);
}

bool Show::mashup() { return mashup(quickBlend()); }

// A mash-up: the parts of a picture are separate things, so the motion
// comes from one preset, what is drawn from another, the colors and finish
// from a third, the background from a fourth. Parts that lean on each other's variables don't always fit, so a
// draw that doesn't compile is thrown back and another is tried.
bool Show::mashup(double blend) {
    const auto &all = m_catalog.library().presets();
    // Kept to the filters, the parts come from the presets that match.
    const QList<int> from = m_catalog.rotation().pool();
    if (from.size() < 3)
        return false;
    auto *dice = QRandomGenerator::global();
    const auto draw = [&] { return from.at(dice->bounded(int(from.size()))); };
    for (int attempt = 0; attempt < 32; ++attempt) {
        const int motionIndex = draw(), layersIndex = draw();
        const int lookIndex = draw(), backIndex = draw();
        if (motionIndex == layersIndex)
            continue;
        const QJsonObject motion = m_catalog.library().load(motionIndex), drawn = m_catalog.library().load(layersIndex);
        const QJsonObject look = m_catalog.library().load(lookIndex), back = m_catalog.library().load(backIndex);
        if (motion.isEmpty() || drawn.isEmpty() || look.isEmpty())
            continue;
        // Some presets move only through their layers (a pendulum, a train
        // of gears) and have a still picture underneath. Lending that
        // stillness to another preset's layers leaves them standing there,
        // under a name that promises the lender.
        if (!presets::moves(motion))
            continue;
        // A preset with nothing to draw leaves a mash-up of its layers black.
        if (!presets::draws(drawn))
            continue;
        const QString name = all[motionIndex].name + " × " + all[layersIndex].name;
        QJsonObject json{{"name", name}, {"description", tr("A mash-up. Save it to keep it.")}};
        const auto take = [&json](const QJsonObject &from, const QStringList &keys) {
            for (const auto &key : keys)
                if (from.contains(key))
                    json[key] = from.value(key);
        };
        const presets::MashupParts &parts = presets::mashupParts();
        take(motion, parts.motion);
        take(drawn, parts.drawn);
        take(look, parts.look);
        // Many shades paint with what their own preset's code works out, on
        // layers that are only their canvas: without it Umbra is a blank
        // plate and others are black. So a shade stays with its layers.
        take(drawn, {"shade"});
        take(back, parts.back);
        // How much light builds up, how bright it comes out and whether it
        // is colored by brightness go with what is drawn: each preset sets
        // these against its own layers. Dense layers made for a quick fade,
        // under a slow one, burn out, a strong glow made for faint layers
        // burns out dense ones, and layers drawn in white for colorize stay
        // white without it.
        for (const auto &[section, key] : presets::lightSettings()) {
            QJsonObject part = json.value(section).toObject();
            const QJsonValue value = drawn.value(section).toObject().value(key);
            if (value.isUndefined())
                part.remove(key);
            else
                part[key] = value;
            if (part.isEmpty())
                json.remove(section);
            else
                json[section] = part;
        }
        const CompiledPreset compiled = presets::compile(json);
        if (!compiled.ok())
            continue;
        // Pixel code that sets the decay itself would bring the lender's
        // fade back with its motion, so such a preset lends no motion.
        if (compiled.pixel.assigns(compiled.vars.find("decay")))
            continue;
        // A slow fade under a fast zoom outward gathers light until the
        // picture is one bright wash. Of 168 mash-ups measured, those
        // that burned this way were over 1.02 and none of the 143 normal
        // ones was; at 1.01 four of those would go too.
        if (presets::trailGain(compiled) > 1.02)
            continue;
        adopt(json, name, true, blend, false);
        setMashupParts({all[motionIndex].name, all[layersIndex].name, all[lookIndex].name, all[backIndex].name});
        return true;
    }
    return false;
}

QStringList Show::paletteColors() const {
    const QString palette = effectivePalette();
    QStringList stops = palette.isEmpty() ? m_editor.compiled().palette : presets::paletteStops(palette);
    QStringList colors;
    for (const auto &stop : stops)
        colors << presets::resolveColor(stop, themeColors()).name();
    return colors;
}

// ------------------------------------------------------------- the title

// The title as a picture: white letters on nothing, for the engine to tint
// and draw. Made here because fonts belong to the window's thread.
void Show::setTrack(const QString &title, const QString &artist) {
    QImage image;
    if (!title.trimmed().isEmpty()) {
        QFont big = QGuiApplication::font();
        big.setPixelSize(120);
        big.setWeight(QFont::Bold);
        QFont small = QGuiApplication::font();
        small.setPixelSize(56);
        const int limit = 1900;
        const QFontMetrics bigMetrics(big), smallMetrics(small);
        const QString top = bigMetrics.elidedText(title.trimmed(), Qt::ElideRight, limit);
        const QString bottom = smallMetrics.elidedText(artist.trimmed(), Qt::ElideRight, limit);
        const int width = qMax(bigMetrics.horizontalAdvance(top), smallMetrics.horizontalAdvance(bottom)) + 48;
        const int height = bigMetrics.height() + (bottom.isEmpty() ? 0 : smallMetrics.height() + 8) + 32;
        image = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::TextAntialiasing);
        painter.setPen(Qt::white);
        painter.setFont(big);
        painter.drawText(QRect(0, 16, width, bigMetrics.height()), Qt::AlignHCenter | Qt::AlignVCenter, top);
        if (!bottom.isEmpty()) {
            painter.setFont(small);
            painter.drawText(QRect(0, 16 + bigMetrics.height() + 8, width, smallMetrics.height()),
                             Qt::AlignHCenter | Qt::AlignVCenter, bottom);
        }
    }
    m_titleImage = image;
    ++m_titleRevision;
}

// What the timed change waits on, if anything, for the debug overlay.
QString Show::waitingFor() const {
    if (m_settings.cycleSeconds() <= 0)
        return "never";
    if (m_settings.locked())
        return "held";
    if (m_held)
        return "hidden";
    if (m_editor.editing())
        return "editing";
    if (m_editor.dirty())
        return "unsaved";
    if (m_catalog.rotation().pool().size() < 2)
        return "alone";
    return {};
}

// The preset the next change brings, if no mash-up comes instead, and how
// far through its round a shuffle is.
QVariantMap Show::upNext() const {
    const Rotation &rotation = m_catalog.rotation();
    const bool shuffle = m_settings.shuffle();
    const int index = shuffle ? rotation.upcoming(m_editor.name()) : rotation.step(listedName(), 1);
    const qsizetype pool = rotation.pool().size();
    if (index < 0 || pool < 2)
        return {};
    QVariantMap next{{"name", m_catalog.library().presets()[index].name},
                     {"mashup", m_settings.mashups() && pool >= 3}, {"pool", pool}};
    if (shuffle)
        next.insert("left", rotation.unshown());
    return next;
}

QVariantMap Show::stats() const {
    const AudioFrame frame = m_audio.latest();
    // Why the preset isn't about to change, in the order tick() checks.
    const QString waiting = waitingFor();
    QVariantList bands;
    for (int band = 0; band < AudioFrame::Bands; ++band)
        bands << QVariantMap{{"name", QString(bandInfo(band).name)}, {"level", frame.bandAtt[band]}};
    // What the preset is made of, kind by kind, with how each kind's light
    // meets what is under it: "wave ×6 add, bars over".
    QList<std::pair<QString, QString>> kinds;
    QList<int> counts;
    const QJsonObject json = m_editor.json();
    for (const auto &value : json.value("layers").toArray()) {
        const QJsonObject layer = value.toObject();
        const QString type = layer.value("type").toString();
        QString blend = layer.value("blend").toString();
        for (const Field &field : presets::fields(type))
            if (blend.isEmpty() && field.key == "blend")
                blend = field.text;
        const qsizetype at = kinds.indexOf(std::pair(type, blend));
        if (at < 0) {
            kinds.append({type, blend});
            counts.append(1);
        } else {
            ++counts[at];
        }
    }
    QStringList layerSummary;
    for (qsizetype i = 0; i < kinds.size(); ++i) {
        const QString many = counts[i] > 1 ? QString(" ×%1").arg(counts[i]) : QString();
        layerSummary << (kinds[i].first + many + " " + kinds[i].second).trimmed();
    }
    int errors = 0, warnings = 0;
    for (const auto &problem : m_editor.problemList())
        ++(problem.error ? errors : warnings);
    if (!m_editor.engineError().isEmpty())
        ++errors;
    const int index = m_editor.inLibrary() ? m_catalog.library().indexOf(m_editor.name()) : -1;
    const QString path = index >= 0 && !m_catalog.library().presets()[index].builtin ? m_catalog.library().presets()[index].path : QString();
    return {{"waiting", waiting},
            {"bands", bands},
            {"nextIn", qMax(0.0, m_settings.cycleSeconds() - m_sinceChange.elapsed() / 1000.0)},
            {"layers", int(json.value("layers").toArray().size())},
            {"sampleRate", m_audio.sampleRate()},
            {"bass", frame.bassAtt},
            {"mid", frame.midAtt},
            {"treb", frame.trebAtt},
            {"vol", frame.volAtt},
            {"beat", frame.beat},
            {"beats", frame.beats},
            {"tempo", m_audio.tempo()},
            {"layerSummary", layerSummary.join(", ")},
            {"parts", m_mashupParts},
            {"upNext", upNext()},
            {"memory", processBytes()},
            {"errors", errors},
            {"warnings", warnings},
            {"path", path},
            {"sensitivity", m_settings.sensitivity()},
            {"source", m_audio.sourceLabel()}};
}
