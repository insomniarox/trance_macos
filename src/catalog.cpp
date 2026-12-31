#include "catalog.h"

#include <QFileInfo>
#include <QJSEngine>
#include <algorithm>

#include "preset.h"
#include "theme.h"

namespace {

Catalog *sharedCatalog = nullptr;

} // namespace

// ---------------------------------------------------------- the browser's rows

PresetModel::PresetModel(const Catalog &catalog, QObject *parent) : QAbstractListModel(parent), m_catalog(catalog) {}

int PresetModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }

QHash<int, QByteArray> PresetModel::roleNames() const {
    return {{Name, "name"},           {Builtin, "builtin"},   {ShadowsBuiltin, "shadowsBuiltin"},
            {Duplicate, "duplicate"}, {Favorite, "favorite"}, {Skipped, "skipped"},
            {Lists, "lists"}};
}

// The library's place a row stands for, or -1: a guard, as a change to the
// library starts the rows over before it is made (beginRefill).
int PresetModel::presetAt(int row) const {
    if (row < 0 || row >= m_rows.size() || m_rows[row] >= m_catalog.library().presets().size())
        return -1;
    return m_rows[row];
}

QVariant PresetModel::data(const QModelIndex &index, int role) const {
    const int at = index.isValid() ? presetAt(index.row()) : -1;
    if (at < 0)
        return {};
    const PresetInfo &preset = m_catalog.library().presets()[at];
    const Rotation &rotation = m_catalog.rotation();
    switch (role) {
    case Name: return preset.name;
    case Builtin: return preset.builtin;
    case ShadowsBuiltin: return preset.shadowsBuiltin;
    case Duplicate: return preset.duplicate;
    case Favorite: return rotation.contains(Rotation::favorites(), preset.name);
    case Skipped: return rotation.contains(Rotation::skipped(), preset.name);
    case Lists: return rotation.listsOf(preset.name);
    default: return {};
    }
}

QString PresetModel::nameAt(int row) const {
    const int at = presetAt(row);
    return at >= 0 ? m_catalog.library().presets()[at].name : QString();
}

bool PresetModel::shows(int preset) const {
    const PresetInfo &info = m_catalog.library().presets()[preset];
    const QString needle = m_catalog.search().trimmed();
    return m_catalog.rotation().matches(info) && (needle.isEmpty() || info.name.contains(needle, Qt::CaseInsensitive));
}

void PresetModel::refill() {
    beginRefill();
    endRefill();
}

void PresetModel::beginRefill() { beginResetModel(); }

void PresetModel::endRefill() {
    m_rows.clear();
    for (int i = 0; i < m_catalog.library().presets().size(); ++i)
        if (shows(i))
            m_rows << i;
    endResetModel();
}

void PresetModel::changed(int preset) {
    if (preset < 0 || preset >= m_catalog.library().presets().size())
        return;
    // The rows are in the library's order, so its place is where it is or
    // would go.
    const auto at = std::lower_bound(m_rows.begin(), m_rows.end(), preset);
    const int row = int(at - m_rows.begin());
    const bool there = at != m_rows.end() && *at == preset;
    if (there && shows(preset)) {
        emit dataChanged(index(row), index(row), {Favorite, Skipped, Lists});
    } else if (there) {
        beginRemoveRows({}, row, row);
        m_rows.removeAt(row);
        endRemoveRows();
    } else if (shows(preset)) {
        beginInsertRows({}, row, row);
        m_rows.insert(row, preset);
        endInsertRows();
    }
}

// ------------------------------------------------------------------ the catalog

Catalog::Catalog(const QString &presetsFolder, const QString &listsFile, QSettings &settings, QObject *parent)
    : QObject(parent), m_library(presetsFolder), m_rotation(m_library, listsFile), m_settings(settings),
      m_model(*this) {
    m_rotation.setColor(m_settings.value("filterColor").toString());
    m_rotation.setFeatures(m_settings.value("filterFeatures").toStringList());
    m_rotation.setList(m_settings.value("filterList").toString());
    m_rotation.setKeep(m_settings.value("keepToFilter", false).toBool());
    m_model.refill();
    m_matchCount = m_rotation.matchCount();
}

void Catalog::setShared(Catalog *catalog) { sharedCatalog = catalog; }

Catalog *Catalog::create(QQmlEngine *, QJSEngine *) {
    // Made and kept by its owner, not by the engine.
    if (sharedCatalog)
        QJSEngine::setObjectOwnership(sharedCatalog, QJSEngine::CppOwnership);
    return sharedCatalog;
}

void Catalog::setTheme(Theme *theme) {
    if (m_theme)
        disconnect(m_theme, nullptr, this, nullptr);
    m_theme = theme;
    if (theme)
        connect(theme, &Theme::changed, this, &Catalog::colorFamiliesChanged);
    emit colorFamiliesChanged();
}

QString Catalog::save(const QJsonObject &preset, const QString &replacing, QString *error) {
    // The file it replaces, unless that is the one it is written to (a name
    // that only differs in how the file name is made of it).
    const int was = replacing.isEmpty() ? -1 : m_library.indexOf(replacing);
    const QString wasPath = was >= 0 ? QFileInfo(m_library.presets()[was].path).absoluteFilePath() : QString();
    m_model.beginRefill();
    const QString path = m_library.save(preset, error, wasPath);
    if (!path.isEmpty() && was >= 0 && QFileInfo(path).absoluteFilePath() != wasPath) {
        QString removing;
        if (m_library.remove(replacing, &removing))
            m_rotation.renamed(replacing, preset.value("name").toString().trimmed());
        else if (error)
            *error = removing;
    } else if (!path.isEmpty() && was >= 0) {
        m_rotation.renamed(replacing, preset.value("name").toString().trimmed());
    }
    m_model.endRefill();
    libraryChanges();
    return path;
}

bool Catalog::remove(const QString &name, QString *error) {
    m_model.beginRefill();
    const bool removed = m_library.remove(name, error);
    if (removed)
        m_rotation.removed(name);
    m_model.endRefill();
    libraryChanges();
    return removed;
}

void Catalog::reload() {
    m_model.beginRefill();
    m_library.reload();
    m_model.endRefill();
    libraryChanges();
}

void Catalog::libraryChanges() {
    // What was left out for not compiling may be fixed in what was read.
    m_rotation.clearLeftOut();
    // Custom, picked, goes with the last of the user's presets.
    if (m_rotation.setFeatures(m_rotation.features()))
        filtered("filterFeatures", m_rotation.features());
    countMatches();
    emit libraryChanged();
    emit listsChanged();
}

void Catalog::countMatches() {
    const int count = m_rotation.matchCount();
    if (count == m_matchCount)
        return;
    m_matchCount = count;
    emit matchCountChanged();
}

void Catalog::setSearch(const QString &search) {
    if (search == m_search)
        return;
    m_search = search;
    m_model.refill();
    emit searchChanged();
}

void Catalog::filtered(const char *key, const QVariant &value) {
    m_settings.setValue(key, value);
    m_model.refill();
    countMatches();
    emit filtersChanged();
}

void Catalog::setFilterColor(const QString &family) {
    if (m_rotation.setColor(family))
        filtered("filterColor", m_rotation.color());
}

void Catalog::setFilterFeatures(const QStringList &features) {
    if (m_rotation.setFeatures(features))
        filtered("filterFeatures", m_rotation.features());
}

void Catalog::setFilterList(const QString &list) {
    if (m_rotation.setList(list))
        filtered("filterList", m_rotation.list());
}

void Catalog::setKeepToFilter(bool keep) {
    if (!m_rotation.setKeep(keep))
        return;
    // What shows is the same; only what the changes keep to isn't.
    m_settings.setValue("keepToFilter", keep);
    emit filtersChanged();
}

void Catalog::toggleFeature(const QString &feature) {
    QStringList features = m_rotation.features();
    if (!features.removeAll(feature))
        features << feature;
    setFilterFeatures(features);
}

void Catalog::clearFilter() {
    setFilterColor({});
    setFilterFeatures({});
    setFilterList({});
}

QString Catalog::first() const { return m_library.presets().isEmpty() ? QString() : m_library.presets().first().name; }

QVariantList Catalog::presetLists() const {
    QVariantList lists;
    const auto &saved = m_rotation.lists();
    for (int i = 0; i < saved.size(); ++i) {
        int count = 0;
        for (const QString &name : saved[i].presets)
            count += m_library.indexOf(name) >= 0;
        lists << QVariantMap{{"name", saved[i].name},
                             {"count", count},
                             {"kind", i == 0 ? "favorites" : i == 1 ? "skipped" : "list"}};
    }
    return lists;
}

bool Catalog::toggleInList(const QString &list, const QString &preset) {
    QString error;
    if (!m_rotation.toggle(list, preset, &error)) {
        emit notice(error);
        return false;
    }
    m_model.changed(m_library.indexOf(preset));
    countMatches();
    emit listsChanged();
    return true;
}

bool Catalog::toggleFavorite(const QString &preset) { return toggleInList(Rotation::favorites(), preset); }

bool Catalog::newList(const QString &name, const QString &preset) {
    QString error;
    const bool made = m_rotation.addList(name, &error);
    if (made && (preset.isEmpty() || m_rotation.toggle(name, preset, &error))) {
        if (!preset.isEmpty())
            m_model.changed(m_library.indexOf(preset));
        emit listsChanged();
        return true;
    }
    emit notice(error);
    // Made, but the preset couldn't go in it.
    if (made)
        emit listsChanged();
    return false;
}

bool Catalog::renameList(const QString &from, const QString &to) {
    QString error;
    const QString picked = m_rotation.list();
    if (!m_rotation.renameList(from, to, &error)) {
        emit notice(error);
        return false;
    }
    // Every row in it names it anew, and a filter on it follows the name.
    m_model.refill();
    emit listsChanged();
    if (m_rotation.list() != picked) {
        m_settings.setValue("filterList", m_rotation.list());
        emit filtersChanged();
    }
    return true;
}

bool Catalog::deleteList(const QString &name) {
    QString error;
    const QString picked = m_rotation.list();
    if (!m_rotation.removeList(name, &error)) {
        emit notice(error);
        return false;
    }
    m_model.refill();
    countMatches();
    emit listsChanged();
    if (m_rotation.list() != picked) {
        m_settings.setValue("filterList", m_rotation.list());
        emit filtersChanged();
    }
    emit notice(tr("Deleted the list %1").arg(name.trimmed()));
    return true;
}

// ------------------------------------------------------------ the filters

QVariantList Catalog::colorFamilies() const {
    // Each family's swatch, with every hue round the wheel for many and the
    // desktop's own colors for the theme.
    static const QList<std::pair<QString, QStringList>> labels = {
        {"Reds and pinks", {"#ff4d6d"}},     {"Oranges and yellows", {"#ffa62b"}},
        {"Greens", {"#3ccf6e"}},             {"Blues and teals", {"#2f8cff"}},
        {"Violets", {"#9b6bff"}},            {"Many colors", {"#ff0040", "#ffe600", "#00e5ff", "#b400ff"}},
        {"Grays", {"#9aa3ad"}},              {"The desktop theme's colors", {}}};
    const ThemeColors themeColors = m_theme ? m_theme->colors() : ThemeColors();
    QVariantList list;
    const QStringList names = presets::colorFamilies();
    for (int i = 0; i < names.size(); ++i) {
        QStringList colors = labels.value(i).second;
        if (names[i] == "theme")
            for (const QString &stop : presets::paletteStops("theme").mid(0, 4))
                colors << presets::resolveColor(stop, themeColors).name();
        list << QVariantMap{{"name", names[i]}, {"label", labels.value(i).first}, {"colors", colors}};
    }
    return list;
}

QVariantList Catalog::featureList() const {
    const QStringList layers = presets::layerTypes();
    QVariantList list;
    for (const QString &feature : presets::featureNames()) {
        const FeatureDoc doc = presets::featureDoc(feature);
        list << QVariantMap{{"name", feature},
                            {"label", doc.label},
                            {"kind", layers.contains(feature) ? "layer" : "trait"},
                            {"icon", doc.icon}};
    }
    // The user's own, shown while there are any (customCount). No preset
    // brings it, so it has no icon of its own: the chip draws the person
    // that marks the user's presets in the list.
    list << QVariantMap{{"name", Rotation::custom()}, {"label", QString("Custom")}, {"kind", "trait"}, {"icon", ""}};
    return list;
}
