#include "editor.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include <QColor>
#include <QFile>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>

#include "catalog.h"
#include "theme.h"

namespace {

Editor *sharedEditor = nullptr;

const QStringList CodeKeys = {"init", "frame", "pixel", "shade"};

QString joined(const QJsonValue &value) {
    QStringList lines;
    for (const auto &line : value.toArray())
        lines << line.toString();
    return lines.join('\n');
}

} // namespace

// ------------------------------------------------------------ a setting

EditorField::EditorField(const QString &path, Editor *editor) : QObject(editor), m_editor(*editor), m_path(path) {
    refresh();
}

void EditorField::refresh() {
    const QVariant value = m_editor.param(m_path);
    const bool set = m_editor.isSet(m_path), edited = m_editor.isEdited(m_path);
    const QString problem = m_editor.problemAt(m_path);
    const bool error = m_editor.problemIsErrorAt(m_path);
    // Told by type too: a formula and a number of the same digits differ
    // to a row, which shows the one as text and the other as a slider.
    if (value != m_value || value.typeId() != m_value.typeId()) {
        m_value = value;
        emit valueChanged();
    }
    if (set != m_set) {
        m_set = set;
        emit setChanged();
    }
    if (edited != m_edited) {
        m_edited = edited;
        emit editedChanged();
    }
    if (problem != m_problem || error != m_error) {
        m_problem = problem;
        m_error = error;
        emit problemChanged();
    }
}

EditorField *Editor::field(const QString &path) {
    EditorField *&field = m_fields[path];
    // Its parent keeps it: QML would take one without, and collect it.
    if (!field)
        field = new EditorField(path, this);
    return field;
}

void Editor::refreshFields(const QString &path) {
    for (auto it = m_fields.cbegin(); it != m_fields.cend(); ++it)
        if (path.isEmpty() || it.key() == path || path.startsWith(it.key() + '.'))
            it.value()->refresh();
}

// ----------------------------------------------------------- the document

Editor::Editor(Catalog &catalog, QObject *parent) : QObject(parent), m_catalog(catalog) {
    // Saving or deleting another of your presets may make this one yours,
    // or no longer stand in for a built-in.
    connect(&m_catalog, &Catalog::libraryChanged, this, &Editor::yoursChanged);
}

void Editor::setShared(Editor *editor) { sharedEditor = editor; }

Editor *Editor::create(QQmlEngine *, QJSEngine *) {
    // Made and kept by its owner, not by the engine.
    if (sharedEditor)
        QJSEngine::setObjectOwnership(sharedEditor, QJSEngine::CppOwnership);
    return sharedEditor;
}

void Editor::setTheme(Theme *theme) {
    if (m_theme)
        disconnect(m_theme, nullptr, this, nullptr);
    m_theme = theme;
    if (!theme)
        return;
    // The color previews show the theme's colors by name.
    connect(theme, &Theme::changed, this, [this] {
        ++m_themeRevision;
        emit themeRevisionChanged();
    });
}

void Editor::open(const QJsonObject &preset, const QString &name, bool saved, bool secret, bool fromLibrary) {
    m_json = preset;
    m_saved = saved ? preset : QJsonObject();
    m_raw = m_rawSaved = QString();
    m_typed = false;
    m_name = name;
    m_secret = secret;
    m_fromLibrary = fromLibrary;
    m_nameFromText = false;
    m_file = fileNow();
    m_undo.clear();
    m_redo.clear();
    m_lastEditKey.clear();
    m_engineError.clear();
    ++m_document;
    emit nameChanged();
    emit yoursChanged();
    changed(Replaced, true);
}

void Editor::openBroken(const QString &path, const QString &name) {
    QFile file(path);
    QString text = file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    if (text.isNull())
        text = QString("");
    m_raw = m_rawSaved = text;
    m_typed = false;
    m_json = m_saved = QJsonObject();
    m_shownLayers = QJsonArray();
    m_name = name;
    m_secret = false;
    m_fromLibrary = true;
    m_nameFromText = false;
    m_file = fileNow();
    m_undo.clear();
    m_redo.clear();
    m_lastEditKey.clear();
    m_engineError.clear();
    ++m_document;
    // Its mistake, as the JSON tab reports one; the picture stays as it
    // was, as nothing compiles.
    setPresetText(text);
    refreshFields();
    emit nameChanged();
    emit yoursChanged();
    emit revisionChanged();
    emit layersChanged();
    emit documentChanged(Replaced);
}

bool Editor::inLibrary() const { return m_fromLibrary && m_catalog.library().indexOf(m_name) >= 0; }

bool Editor::yours() const {
    const int index = m_fromLibrary ? m_catalog.library().indexOf(m_name) : -1;
    return index >= 0 && !m_catalog.library().presets()[index].builtin;
}

bool Editor::shadowsBuiltin() const {
    const int index = m_fromLibrary ? m_catalog.library().indexOf(m_name) : -1;
    return index >= 0 && m_catalog.library().presets()[index].shadowsBuiltin;
}

bool Editor::dirty() const { return m_typed || (broken() ? m_raw != m_rawSaved : refused() || m_json != m_saved); }

void Editor::setTyped(bool typed) {
    if (typed == m_typed)
        return;
    m_typed = typed;
    emit revisionChanged();
}

void Editor::setEditing(bool editing) {
    if (editing == m_editing)
        return;
    m_editing = editing;
    // Its boxes go with it.
    if (!editing)
        setTyped(false);
    emit editingChanged();
}

namespace {
// The problem a setting shows when it has several: the first error, or the
// first warning when it has no error.
const Problem *shownAt(const QList<Problem> &problems, const QString &path) {
    const Problem *shown = nullptr;
    for (const Problem &problem : problems)
        if (problem.path == path && (!shown || (problem.error && !shown->error)))
            shown = &problem;
    return shown;
}
} // namespace

void Editor::setProblems(const QList<Problem> &problems) {
    const QList<Problem> before = m_problems;
    m_problems = problems;
    // Only the settings whose shown problem changed ask again.
    for (auto it = m_fields.cbegin(); it != m_fields.cend(); ++it) {
        const Problem *was = shownAt(before, it.key()), *is = shownAt(m_problems, it.key());
        if (bool(was) != bool(is) || (was && (was->message != is->message || was->error != is->error)))
            it.value()->refresh();
    }
}

namespace {
// What keeps a text from being a preset, if anything; the preset, if nothing.
std::optional<Problem> mistakeIn(const QString &text, QJsonObject *preset = nullptr) {
    QJsonParseError error;
    const QByteArray bytes = text.toUtf8();
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError)
        return Problem{"json",
                       Editor::tr("%1 (line %2)").arg(error.errorString()).arg(bytes.left(error.offset).count('\n') + 1),
                       true};
    if (!document.isObject())
        return Problem{"json", Editor::tr("A preset is a JSON object"), true};
    if (preset)
        *preset = document.object();
    return {};
}
} // namespace

void Editor::compile() {
    CompiledPreset result = presets::compile(m_json);
    QList<Problem> problems = result.problems;
    if (refused())
        if (const auto mistake = mistakeIn(m_raw))
            problems.prepend(*mistake);
    setProblems(problems);
    // A preset with a mistake in it keeps showing its last good version, so
    // typing a formula never blanks the screen.
    if (result.ok()) {
        m_compiled = std::move(result);
        m_compiled.document = m_document;
        ++m_compiledRevision;
    }
    emit problemsChanged();
}

namespace {
// For each layer of after, its place in before, or -1. Layers are matched by
// what is in them first; those left over are paired in order, as a layer
// that was changed is still that layer.
QVariantList follow(const QJsonArray &before, const QJsonArray &after) {
    QList<int> from(after.size(), -1);
    QList<bool> taken(before.size(), false);
    for (qsizetype i = 0; i < after.size(); ++i)
        for (qsizetype j = 0; j < before.size(); ++j)
            if (!taken[j] && before[j] == after[i]) {
                from[i] = int(j);
                taken[j] = true;
                break;
            }
    qsizetype left = 0;
    for (qsizetype i = 0; i < after.size(); ++i) {
        if (from[i] >= 0)
            continue;
        while (left < before.size() && taken[left])
            ++left;
        if (left == before.size())
            break;
        from[i] = int(left);
        taken[left] = true;
    }
    QVariantList list;
    for (const int place : from)
        list << place;
    return list;
}
} // namespace

void Editor::changed(Kind kind, bool structure, const QString &path) {
    compile();
    refreshFields(path);
    emit revisionChanged();
    const QJsonArray before = std::exchange(m_shownLayers, m_json.value("layers").toArray());
    if (structure) {
        if (kind == Edited)
            emit layersRearranged(follow(before, m_shownLayers));
        emit layersChanged();
    }
    emit documentChanged(kind);
}

void Editor::setEngineError(const QString &error) {
    if (error == m_engineError)
        return;
    m_engineError = error;
    emit problemsChanged();
}

QVariantList Editor::problems() const {
    QVariantList list;
    for (const auto &problem : m_problems)
        list << QVariantMap{{"path", problem.path}, {"message", problem.message}, {"error", problem.error}};
    if (!m_engineError.isEmpty())
        list << QVariantMap{{"path", QString()}, {"message", m_engineError}, {"error", true}};
    // The errors first: the list shows only so many, and a warning stops
    // nothing.
    std::stable_partition(list.begin(), list.end(),
                          [](const QVariant &problem) { return problem.toMap().value("error").toBool(); });
    return list;
}

QString Editor::firstError() const {
    for (const auto &problem : m_problems)
        if (problem.error)
            return problem.message;
    return {};
}

QString Editor::problemAt(const QString &path) const {
    const Problem *shown = shownAt(m_problems, path);
    return shown ? shown->message : QString();
}

bool Editor::problemIsErrorAt(const QString &path) const {
    const Problem *shown = shownAt(m_problems, path);
    return shown && shown->error;
}

void Editor::pushUndo(const QString &key) {
    const bool sameEdit = !key.isEmpty() && key == m_lastEditKey && m_lastEdit.isValid() && m_lastEdit.elapsed() < 1000;
    m_lastEditKey = key;
    m_lastEdit.restart();
    if (sameEdit)
        return;
    m_undo.append(m_json);
    if (m_undo.size() > 200)
        m_undo.removeFirst();
    m_redo.clear();
}

// ------------------------------------------------------- reading and editing

const Field *Editor::fieldAt(const QStringList &parts) const {
    QString section, key;
    if (parts.size() == 2 && (parts[0] == "feedback" || parts[0] == "post" || parts[0] == "background")) {
        section = parts[0];
        key = parts[1];
    } else if (parts.size() == 3 && parts[0] == "layers") {
        section = m_json.value("layers").toArray().at(parts[1].toInt()).toObject().value("type").toString();
        key = parts[2];
    } else {
        return nullptr;
    }
    for (const Field &field : presets::fields(section))
        if (QLatin1String(field.key) == key)
            return &field;
    return nullptr;
}

QVariant Editor::param(const QString &path) const {
    const QStringList parts = path.split('.');
    QJsonValue value;
    if (parts.size() == 1) {
        value = m_json.value(path);
        if (path == "palette") {
            if (value.isArray()) {
                QStringList stops;
                for (const auto &stop : value.toArray())
                    stops << stop.toString();
                return stops.join(", ");
            }
            return value.isString() ? value.toString() : QString("theme");
        }
        return value.isArray() ? joined(value) : value.toString();
    }
    if (parts[0] == "layers" && parts.size() == 3)
        value = m_json.value("layers").toArray().at(parts[1].toInt()).toObject().value(parts[2]);
    else if (parts.size() == 2)
        value = m_json.value(parts[0]).toObject().value(parts[1]);
    const Field *field = fieldAt(parts);
    if (value.isArray())
        return joined(value);
    if (!value.isUndefined() && !value.isNull())
        return value.toVariant();
    if (!field)
        return {};
    switch (field->type) {
    case Field::Number:
    case Field::Integer: return field->def;
    case Field::Toggle: return field->def != 0;
    case Field::Choice:
    case Field::Color: return field->text;
    case Field::Code: return QString();
    }
    return {};
}

bool Editor::isSet(const QString &path) const {
    const QStringList parts = path.split('.');
    if (parts.size() == 1)
        return m_json.contains(path);
    if (parts[0] == "layers" && parts.size() == 3)
        return m_json.value("layers").toArray().at(parts[1].toInt()).toObject().contains(parts[2]);
    return parts.size() == 2 && m_json.value(parts[0]).toObject().contains(parts[1]);
}

bool Editor::isEdited(const QString &path) const {
    // A preset that has never been saved has nothing to differ from.
    if (m_saved.isEmpty())
        return false;
    const QStringList parts = path.split('.');
    const auto at = [&parts](const QJsonObject &preset) {
        QJsonValue value = preset.value(parts[0]);
        for (int i = 1; i < parts.size(); ++i)
            value = value.isArray() ? value.toArray().at(parts[i].toInt()) : value.toObject().value(parts[i]);
        return value;
    };
    return at(m_json) != at(m_saved);
}

void Editor::setParam(const QString &path, const QVariant &value) {
    if (broken())
        return;
    const QStringList parts = path.split('.');
    const Field *field = fieldAt(parts);
    const bool isText = value.typeId() == QMetaType::QString;
    const QString text = value.toString().trimmed();

    // What goes in the file: a number when it is one, a formula otherwise;
    // nothing at all (so the default applies) when the box is emptied.
    QJsonValue json;
    if (parts.size() == 1) {
        if (path == "palette" && text.contains(',')) {
            QJsonArray stops;
            for (const auto &stop : text.split(',', Qt::SkipEmptyParts))
                stops.append(stop.trimmed());
            json = stops;
        } else if (CodeKeys.contains(path)) {
            json = value.toString().trimmed().isEmpty() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(value.toString());
        } else if (!text.isEmpty() || path == "name") {
            json = text;
        } else {
            json = QJsonValue(QJsonValue::Undefined);
        }
    } else if (!field) {
        return;
    } else if (field->type == Field::Code) {
        json = text.isEmpty() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(value.toString());
    } else if (field->type == Field::Choice || field->type == Field::Color) {
        json = text.isEmpty() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(text);
    } else if (isText) {
        bool isNumber = false;
        const double number = text.toDouble(&isNumber);
        if (text.isEmpty())
            json = QJsonValue(QJsonValue::Undefined);
        else if (field->type == Field::Toggle && (text == "true" || text == "false"))
            json = text == "true";
        // Qt reads "inf" and "nan" as numbers, which a file can't hold:
        // they stay what was typed, and are reported as unknown names.
        else if (isNumber && std::isfinite(number))
            json = field->type == Field::Integer ? double(qRound64(number)) : number;
        else
            json = text;
    } else if (field->type == Field::Toggle) {
        json = value.toBool();
    } else {
        json = field->type == Field::Integer ? double(qRound64(value.toDouble())) : value.toDouble();
    }

    auto assign = [&](QJsonObject object, const QString &key) {
        if (json.isUndefined())
            object.remove(key);
        else
            object[key] = json;
        return object;
    };
    QJsonObject updated = m_json;
    if (parts.size() == 1) {
        updated = assign(updated, path);
    } else if (parts[0] == "layers") {
        QJsonArray layers = updated.value("layers").toArray();
        const int index = parts[1].toInt();
        if (index < 0 || index >= layers.size())
            return;
        QJsonObject layer = assign(layers[index].toObject(), parts[2]);
        // Solid paints black over what is behind it, which only blend over
        // does, so turning it on sets that too.
        const QString type = layer.value("type").toString();
        if (parts[2] == "solid" && (type == "wireframe" || type == "mesh") && !json.isUndefined() &&
            json != QJsonValue(false))
            layer["blend"] = "over";
        layers[index] = layer;
        updated["layers"] = layers;
    } else {
        updated[parts[0]] = assign(updated.value(parts[0]).toObject(), parts[1]);
    }
    if (updated == m_json)
        return;
    // Renamed from its own name, the pasted text undone or never there. One
    // pasted and then given another name is still the pasted one.
    if (path == "name" && m_json.value("name").toString().trimmed().compare(m_name, Qt::CaseInsensitive) == 0)
        m_nameFromText = false;
    pushUndo(path);
    m_json = updated;
    // Only what the list of layers shows rebuilds it, and with it every
    // card: turning a layer off would take the keyboard from another's code.
    changed(Edited, parts.value(2) == "name", path);
    if (parts.value(2) == "solid")
        refreshFields(parts.mid(0, 2).join('.') + ".blend");
}

void Editor::resetParam(const QString &path) {
    if (isSet(path) && path != "name")
        setParam(path, QString());
}

QString Editor::colorPreview(const QString &color, int) const {
    const QString text = color.trimmed();
    if (text.startsWith('#') || text == "white" || text == "black")
        return QColor(text).isValid() ? QColor(text).name() : QString();
    if (presets::themeColorNames().contains(text))
        return presets::resolveColor(text, m_theme ? m_theme->colors() : ThemeColors()).name();
    return {};
}

QVariantList Editor::layers() const {
    QVariantList list;
    for (const auto &value : m_json.value("layers").toArray()) {
        const QJsonObject layer = value.toObject();
        list << QVariantMap{{"type", layer.value("type").toString()}, {"name", layer.value("name").toString()}};
    }
    return list;
}

void Editor::addLayer(const QString &type) {
    if (broken() || !presets::layerTypes().contains(type))
        return;
    QJsonArray layers = m_json.value("layers").toArray();
    if (layers.size() >= 24) {
        emit notice(tr("A preset can have at most 24 layers"));
        return;
    }
    pushUndo({});
    layers.append(presets::starterLayer(type));
    m_json["layers"] = layers;
    changed(Edited, true);
}

void Editor::removeLayer(int index) {
    QJsonArray layers = m_json.value("layers").toArray();
    if (index < 0 || index >= layers.size())
        return;
    pushUndo({});
    layers.removeAt(index);
    m_json["layers"] = layers;
    changed(Edited, true);
}

void Editor::moveLayer(int index, int delta) {
    QJsonArray layers = m_json.value("layers").toArray();
    const int target = index + delta;
    if (index < 0 || index >= layers.size() || target < 0 || target >= layers.size())
        return;
    pushUndo({});
    const QJsonValue moved = layers.takeAt(index);
    layers.insert(target, moved);
    m_json["layers"] = layers;
    changed(Edited, true);
}

void Editor::duplicateLayer(int index) {
    QJsonArray layers = m_json.value("layers").toArray();
    if (index < 0 || index >= layers.size() || layers.size() >= 24)
        return;
    pushUndo({});
    layers.insert(index + 1, layers.at(index));
    m_json["layers"] = layers;
    changed(Edited, true);
}

QString Editor::presetText() const {
    return m_raw.isNull() ? QString::fromUtf8(QJsonDocument(m_json).toJson(QJsonDocument::Indented)) : m_raw;
}

bool Editor::setPresetText(const QString &text) {
    QJsonObject preset;
    if (const auto mistake = mistakeIn(text, &preset)) {
        setProblems({*mistake});
        // What was typed is kept, unsaved, to be put right.
        if (text != m_raw || m_raw.isNull()) {
            m_raw = text.isNull() ? QString("") : text;
            emit revisionChanged();
        }
        emit problemsChanged();
        return false;
    }
    // A broken file fixed: from now on a preset, shown for the first time.
    // It isn't saved until it is, so the changes wait for it.
    if (broken()) {
        m_raw = m_rawSaved = QString();
        m_json = preset;
        m_saved = QJsonObject();
        ++m_document;
        changed(Replaced, true);
        return true;
    }
    const bool wasRefused = refused();
    m_raw = QString();
    if (preset == m_json) {
        compile();
        if (wasRefused)
            emit revisionChanged();
        return true;
    }
    if (preset.value("name") != m_json.value("name"))
        m_nameFromText = true;
    pushUndo("json");
    m_json = preset;
    changed(Edited, true);
    return true;
}

void Editor::undo() {
    // Text that was never the preset is taken back first.
    if (refused()) {
        m_raw = QString();
        compile();
        emit revisionChanged();
        return;
    }
    if (m_undo.isEmpty())
        return;
    m_redo.append(m_json);
    m_json = m_undo.takeLast();
    m_lastEditKey.clear();
    changed(Edited, true);
}

void Editor::redo() {
    if (m_redo.isEmpty())
        return;
    m_undo.append(m_json);
    m_json = m_redo.takeLast();
    m_lastEditKey.clear();
    changed(Edited, true);
}

void Editor::revert() {
    if (broken()) {
        if (m_raw != m_rawSaved)
            setPresetText(m_rawSaved);
        return;
    }
    if (refused())
        undo();
    if (m_json == m_saved || m_saved.isEmpty())
        return;
    pushUndo({});
    m_json = m_saved;
    changed(Edited, true);
}

// ------------------------------------------------------------- keeping it

bool Editor::save() { return write(m_json, !m_nameFromText); }

bool Editor::saveAs(const QString &name) {
    const QString wanted = name.trimmed();
    if (wanted.isEmpty() || unfinished())
        return false;
    if (takenByAnother(wanted)) {
        emit notice(tr("There is already a preset called %1").arg(wanted));
        return false;
    }
    QJsonObject copy = m_json;
    if (copy.value("name").toString() != wanted) {
        copy["name"] = wanted;
        copy.remove("author");
    }
    return write(copy, false);
}

QByteArray Editor::fileNow() const {
    if (!yours())
        return {};
    const Library &library = m_catalog.library();
    QFile file(library.presets()[library.indexOf(m_name)].path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool Editor::takenByAnother(const QString &name) const {
    const int index = m_catalog.library().indexOf(name);
    // The document's own name is its own only if it came from the library.
    return index >= 0 && !m_catalog.library().presets()[index].builtin &&
           (!m_fromLibrary || name.trimmed().compare(m_name, Qt::CaseInsensitive) != 0);
}

bool Editor::unfinished() {
    // Saved, the secret preset would be one of the user's: listed, and
    // in the changes.
    if (m_secret)
        emit notice(tr("%1 can't be saved").arg(m_name));
    // Only ever written as a preset, so the file is never left broken by it.
    else if (broken())
        emit notice(tr("Fix the mistake in %1 first").arg(m_name));
    else if (refused())
        emit notice(tr("Fix the mistake in the JSON first, or undo it"));
    else
        return false;
    return true;
}

bool Editor::write(const QJsonObject &preset, bool rename) {
    if (unfinished())
        return false;
    const QString name = preset.value("name").toString().trimmed();
    if (name.isEmpty()) {
        emit notice(tr("Give the preset a name first"));
        return false;
    }
    // The name typed may be another of the user's presets, whose file the
    // library would otherwise write this over.
    if (takenByAnother(name)) {
        emit notice(tr("There is already a preset called %1").arg(name));
        return false;
    }
    // Its own file, changed by something else since it was opened, is written
    // over only by saving once more.
    if (rename || name.compare(m_name, Qt::CaseInsensitive) == 0) {
        const QByteArray now = fileNow();
        if (!now.isEmpty() && now != m_file) {
            m_file = now;
            emit notice(tr("%1 was changed on disk since you opened it: save again to write over that").arg(m_name));
            return false;
        }
    }
    // One of the user's own presets under a new name: once it is written
    // under that, the file it was in goes, and a built-in it stood in for
    // comes back.
    const QString was = rename && yours() && name.compare(m_name, Qt::CaseInsensitive) != 0 ? m_name : QString();
    QString error;
    if (m_catalog.save(preset, was, &error).isEmpty()) {
        emit notice(error);
        return false;
    }
    const QString message = was.isEmpty()      ? tr("Saved %1").arg(name)
                            : error.isEmpty() ? tr("Renamed %1 to %2").arg(was, name)
                                              : tr("Saved %1 (%2)").arg(name, error);
    const bool renamed = name != m_name;
    if (preset != m_json) {
        // The steps before belong to the new preset now. Undo that brought
        // the old name back would have the next save rename its file.
        for (QList<QJsonObject> *steps : {&m_undo, &m_redo})
            for (QJsonObject &step : *steps) {
                step["name"] = preset.value("name");
                step.remove("author");
            }
        m_json = preset;
        changed(Edited, false);
    }
    m_saved = m_json;
    // A drag that goes on after the save is a step of its own, so undo
    // comes back to what was saved rather than past it.
    m_lastEditKey.clear();
    m_name = name;
    // Saved, it is in the library now, whatever it was opened from.
    m_fromLibrary = true;
    m_nameFromText = false;
    m_file = fileNow();
    // What differs from the saved preset is nothing now.
    refreshFields();
    if (renamed)
        emit nameChanged();
    emit yoursChanged();
    emit revisionChanged();
    emit saved(name);
    emit notice(message);
    return true;
}

bool Editor::newPreset(const QString &name) {
    const QString wanted = name.trimmed();
    if (wanted.isEmpty())
        return false;
    if (m_catalog.library().indexOf(wanted) >= 0) {
        emit notice(tr("There is already a preset called %1").arg(wanted));
        return false;
    }
    open(presets::blank(wanted), wanted, false);
    return true;
}

bool Editor::deletePreset(const QString &name) {
    const Library &library = m_catalog.library();
    const int index = library.indexOf(name);
    if (index < 0) {
        emit notice(tr("%1 isn't one of your presets, so there is nothing to delete").arg(name));
        return false;
    }
    if (library.presets()[index].builtin) {
        emit notice(tr("Built-in presets can't be deleted"));
        return false;
    }
    const QString deleted = library.presets()[index].name;
    const bool showing = m_fromLibrary && index == library.indexOf(m_name);
    QString error;
    if (!m_catalog.remove(deleted, &error)) {
        emit notice(error);
        return false;
    }
    // A built-in the deleted preset stood in for is back.
    const int builtin = library.indexOf(deleted);
    emit notice(builtin >= 0 ? tr("Deleted your copy of %1; the built-in is back").arg(deleted)
                             : tr("Deleted %1").arg(deleted));
    // Showing, it makes way for that built-in, or otherwise whatever now
    // sits in its place in the list.
    if (showing)
        emit showingDeleted(builtin >= 0 ? builtin : qMin(index, int(library.presets().size()) - 1));
    else
        emit yoursChanged();
    return true;
}
