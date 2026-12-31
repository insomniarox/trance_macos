// Shuffle, settings, the catalog, and what the show and documents say changed.
#include "tests.h"

// Shuffled, every preset is shown once before any comes round again,
// and one shown at the end of a round is not back at the start of the
// next: two showings are at least a quarter of the list apart.
void TranceTests::shuffleShowsEveryPresetOnceARound()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    const int count = app.catalog().count();
    QVERIFY(count > 8);
    QStringList shown{app.editor().name()};
    for (int i = 1; i < 4 * count; ++i) {
        app.show().random();
        shown << app.editor().name();
    }
    for (int round = 0; round < 4; ++round) {
        const QStringList one = shown.mid(round * count, count);
        QCOMPARE(QSet<QString>(one.begin(), one.end()).size(), count);
    }
    int closest = int(shown.size());
    for (int i = 0; i < shown.size(); ++i)
        for (int j = i + 1; j < shown.size(); ++j)
            if (shown[j] == shown[i]) {
                closest = qMin(closest, j - i);
                break;
            }
    QVERIFY2(closest >= count / 4, qPrintable(QString("%1 of %2").arg(closest).arg(count)));
}

// A mash-up is none of the library's presets, so the rounds go on round
// it as if it hadn't been shown: once each, a quarter of the list apart.
void TranceTests::shuffleRoundsLeaveMashupsOut()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    const int count = app.catalog().count();
    QStringList shown{app.editor().name()};
    for (int i = 1; i < 3 * count; ++i) {
        if (i % 2)
            app.show().mashup();
        app.show().random();
        shown << app.editor().name();
    }
    for (int round = 0; round < 3; ++round) {
        const QStringList one = shown.mid(round * count, count);
        QCOMPARE(QSet<QString>(one.begin(), one.end()).size(), count);
    }
    for (int i = 0; i < shown.size(); ++i)
        for (int j = i + 1; j < shown.size(); ++j)
            if (shown[j] == shown[i]) {
                QVERIFY2(j - i >= count / 4, qPrintable(QString("%1 at %2 and %3").arg(shown[i]).arg(i).arg(j)));
                break;
            }
}

// Kept to a filter, the rounds are of the presets that match, and going
// through them doesn't start the whole library's round over: once the
// filter is let go of, what was shown before it is still left out.
void TranceTests::shuffleRoundOutlastsAFilter()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    const QList<PresetInfo> &all = app.library().presets();
    const int count = int(all.size());
    QHash<QString, QStringList> families;
    for (const PresetInfo &preset : all)
        families[preset.family] << preset.name;
    QString family;
    for (auto it = families.constBegin(); it != families.constEnd(); ++it)
        if (!it.key().isEmpty() && it->size() >= 3 && it->size() <= count / 6 &&
            (family.isEmpty() || it->size() > families[family].size()))
            family = it.key();
    QVERIFY(!family.isEmpty());
    const QStringList matching = families[family];

    QStringList before{app.editor().name()};
    for (int i = 0; i < count / 2; ++i) {
        app.show().random();
        before << app.editor().name();
    }
    app.catalog().setFilterColor(family);
    app.catalog().setKeepToFilter(true);
    for (int i = 0; i < 2 * matching.size(); ++i) {
        app.show().random();
        QVERIFY(matching.contains(app.editor().name()));
    }
    app.catalog().setKeepToFilter(false);
    for (const QString &name : matching)
        before.removeAll(name);
    for (int i = 0; i < 12; ++i) {
        app.show().random();
        QVERIFY2(!before.contains(app.editor().name()), qPrintable(app.editor().name()));
    }
}

// The preset the overlay names as next is the one the shuffle brings,
// whatever was done since the last change: another list or filter kept to,
// presets put in lists or skipped, one picked by hand, a mash-up, one
// deleted. Told any number of times, it stays the same and changes nothing.
void TranceTests::overlayTellsWhatTheShuffleBrings()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    app.settings().setShuffle(true);
    app.settings().setMashups(true);
    QString error;
    Rotation &rotation = app.catalog().rotation();
    QVERIFY(rotation.addList("Five", &error));
    const QList<PresetInfo> all = app.library().presets();
    for (int i = 0; i < 5; ++i)
        QVERIFY(rotation.toggle("Five", all[i * 20].name, &error));
    for (int i = 0; i < 6; ++i) {
        QVERIFY(app.show().select(all[i].name));
        QVERIFY(app.editor().newPreset(QString("Mine %1").arg(i)) && app.editor().save());
    }
    QVERIFY(!rotation.lists().isEmpty());
    const auto next = [&] { return app.show().stats().value("upNext").toMap(); };
    auto *dice = QRandomGenerator::global();
    int kept = 0, rounds = 0, deleted = 0;
    for (int turn = 0; turn < 1500; ++turn) {
        const QString any = app.library().presets()[dice->bounded(app.catalog().count())].name;
        switch (dice->bounded(40)) {
        case 0: app.catalog().setFilterList("Five"); app.catalog().setKeepToFilter(true); break;
        case 1: app.catalog().setFilterList({}); break;
        case 2: app.catalog().setKeepToFilter(!app.catalog().keepToFilter()); break;
        case 3: rotation.toggle("Five", any, &error); break;
        case 4: rotation.toggle(Rotation::skipped(), any, &error); break;
        case 5: QVERIFY(app.show().select(any)); break;
        case 6: app.show().next(); break;
        case 7: app.show().previous(); break;
        case 8: app.show().mashup(); break;
        case 9: app.catalog().setFilterList(Rotation::skipped()); app.catalog().setKeepToFilter(true); break;
        case 10: app.catalog().toggleFeature("terrain"); break;
        case 11:
            if (deleted < 6 && app.editor().deletePreset(QString("Mine %1").arg(deleted)))
                ++deleted;
            break;
        default: break;
        }
        const QVariantMap told = next();
        if (told.isEmpty()) // a list of one, or none
            continue;
        QCOMPARE(next(), told);
        const QList<int> pool = rotation.pool();
        app.show().random();
        const QString came = app.editor().name();
        QCOMPARE(came, told.value("name").toString());
        QVERIFY(pool.contains(app.library().indexOf(came)));
        QCOMPARE(told.value("pool").toInt(), int(pool.size()));
        // Each change takes one off what the round has left, and the first
        // of a new one leaves all but itself.
        const int left = told.value("left").toInt(), now = rotation.unshown();
        QVERIFY2(now == left - 1 || now == pool.size() - 1, qPrintable(QString("%1 then %2").arg(left).arg(now)));
        rounds += now == pool.size() - 1;
        kept += app.catalog().keepToFilter() && app.catalog().filterList() == "Five";
    }
    QVERIFY(kept > 50 && rounds > 10);
    // In order, it is the next in the list.
    app.settings().setShuffle(false);
    app.catalog().clearFilter();
    QVERIFY(!next().contains("left"));
    const QString told = next().value("name").toString();
    app.show().next();
    QCOMPARE(app.editor().name(), told);
}

// What shows over the picture is the user's to ask for: nothing does
// until they have, and what they choose is remembered.
void TranceTests::showKeepsThePictureClearUnlessAsked()
{
    QTemporaryDir dir;
    {
        App app(dir.path(), false);
        QVERIFY(!app.settings().showNames());
        QVERIFY(!app.settings().debug());
        app.settings().setShowNames(true);
        app.settings().setDebug(true);

        const QVariantMap stats = app.show().stats();
        QCOMPARE(stats.value("waiting").toString(), QString());
        QVERIFY(stats.value("nextIn").toDouble() > 0 && stats.value("nextIn").toDouble() <= app.settings().cycleSeconds());
        QVERIFY(stats.value("layers").toInt() > 0);
        QCOMPARE(stats.value("sampleRate").toInt(), 48000);
        app.settings().setLocked(true);
        QCOMPARE(app.show().stats().value("waiting").toString(), QString("held"));
        app.settings().setLocked(false);
        app.editor().setEditing(true);
        QCOMPARE(app.show().stats().value("waiting").toString(), QString("editing"));
        app.editor().setEditing(false);
        app.settings().setCycleSeconds(0);
        QCOMPARE(app.show().stats().value("waiting").toString(), QString("never"));

        // What is being listened to goes by its plain name until
        // PipeWire has said whether it is there.
        AudioInput &audio = app.audio();
        QCOMPARE(audio.sourceLabel(), QString("Everything that's playing"));
        app.settings().setSource("app:Spotify");
        QCOMPARE(audio.sourceLabel(), QString("Spotify"));
        app.settings().setSource("output:alsa_output.speaker");
        QCOMPARE(audio.sourceLabel(), QString("alsa_output.speaker"));
        // The window is told when that name may have changed.
        QSignalSpy relabelled(&audio, &AudioInput::sourcesChanged);
        app.settings().setSource("system");
        QCOMPARE(relabelled.count(), 1);
        const QMetaProperty label = audio.metaObject()->property(audio.metaObject()->indexOfProperty("sourceLabel"));
        QCOMPARE(label.notifySignal().name(), QByteArray("sourcesChanged"));
        QCOMPARE(label.read(&audio).toString(), QString("Everything that's playing"));
        app.settings().setSource("demo");
        QCOMPARE(audio.sourceLabel(), QString("Demo track"));

        // The levels are announced only while something is showing them.
        QSignalSpy levels(&audio, &AudioInput::levelsChanged);
        QTest::qWait(160);
        QCOMPARE(levels.count(), 0);
        audio.setMetering(true);
        QTRY_VERIFY(levels.count() > 0);
    }
    App again(dir.path(), false);
    QVERIFY(again.settings().showNames());
    QVERIFY(again.settings().debug());
    // The demo track was a try: the next start is on what's playing.
    QCOMPARE(again.settings().source(), QString("system"));

    // How dark the glass is: clear unless asked, kept, and held in range.
    QCOMPARE(again.settings().glassOpacity(), 0.0);
    again.settings().setGlassOpacity(0.35);
    again.settings().setGlassOpacity(7);
    QCOMPARE(again.settings().glassOpacity(), 1.0);
    again.settings().setGlassOpacity(0.35);
    App third(dir.path(), false);
    QCOMPARE(third.settings().glassOpacity(), 0.35);

    // Settings from before there were title styles: titles turned off
    // stay off.
    QTemporaryDir older;
    write(older.path() + "/settings.ini", "[General]\nshowTitles=false\n");
    QCOMPARE(App(older.path(), false).settings().titleStyle(), QString("off"));
}

// Each setting says it changed, and nothing else does: no one setting
// asks everything that depends on any setting again. The few that set
// off something more say that too, and only that.
void TranceTests::eachSettingSaysOnlyItsOwnChange()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Settings &settings = app.settings();
    // What else changing each one is expected to say, besides its own.
    const QHash<QString, QStringList> alsoSaid{{"paletteOverride", {"Show::paletteChanged"}},
                                               {"colorDrift", {"Show::paletteChanged"}},
                                               {"source", {"AudioInput::sourcesChanged"}}};
    QList<std::pair<QString, QSignalSpy *>> spies;
    const auto watch = [&](QObject *object, const QString &owner) {
        const QMetaObject *meta = object->metaObject();
        for (int i = meta->methodOffset(); i < meta->methodCount(); ++i)
            if (meta->method(i).methodType() == QMetaMethod::Signal)
                spies.append({owner + "::" + meta->method(i).name(), new QSignalSpy(object, meta->method(i))});
    };
    watch(&settings, "Settings");
    watch(&app, "App");
    watch(&app.show(), "Show");
    watch(&app.audio(), "AudioInput");
    const QMetaObject *meta = settings.metaObject();
    int checked = 0;
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        const QMetaProperty property = meta->property(i);
        const QVariant was = property.read(&settings);
        QVariant other;
        switch (was.typeId()) {
        case QMetaType::Bool: other = !was.toBool(); break;
        case QMetaType::Int: other = property.name() == QByteArray("maxLines") ? 2160 : was.toInt() + 7; break;
        case QMetaType::Double: other = was.toDouble() > 0.5 ? 0.4 : 0.6; break;
        default:
            other = QHash<QString, QString>{{"source", "microphone"}, {"transition", "wipe"},
                                            {"paletteOverride", "fire"}, {"titleStyle", "off"}}
                        .value(property.name());
        }
        for (auto &[name, spy] : spies)
            spy->clear();
        QVERIFY2(property.write(&settings, other), property.name());
        QStringList said;
        for (auto &[name, spy] : spies)
            if (!spy->isEmpty())
                said << name;
        QStringList expected{"Settings::" + QString(property.name()) + "Changed"};
        expected += alsoSaid.value(property.name());
        said.sort();
        expected.sort();
        QCOMPARE(said, expected);
        ++checked;
    }
    QCOMPARE(checked, 18);
    // Nor does anything else make the settings speak: a favorite, say.
    for (auto &[name, spy] : spies)
        spy->clear();
    QVERIFY(app.catalog().toggleFavorite("Aurora"));
    for (auto &[name, spy] : spies)
        QVERIFY2(!name.startsWith("Settings::") || spy->isEmpty(), qPrintable(name));
    for (auto &[name, spy] : spies)
        delete spy;
}

// settings.ini as 0.3.5 left it reads the same: the same keys, the same
// limits, and reading it writes nothing back.
void TranceTests::settingsReadAsBefore()
{
    QTemporaryDir dir;
    const QByteArray saved = "[General]\nblendSeconds=25\ncolorDrift=true\ncycleSeconds=-5\ndebug=true\n"
                             "glass=true\nglassOpacity=1.7\nlastPreset=Wisteria\nlocked=true\nmashups=true\n"
                             "maxLines=1800\npaletteOverride=no-such-palette\nquality=0.1\nsensitivity=9\n"
                             "showNames=true\nshuffle=false\nsource=demo\ntitleStyle=sideways\n"
                             "transition=no-such-transition\nvisitors=false\n";
    write(dir.path() + "/settings.ini", saved);
    {
        App app(dir.path(), false);
        const Settings &settings = app.settings();
        QCOMPARE(settings.blendSeconds(), 20.0);
        QVERIFY(settings.colorDrift());
        QCOMPARE(settings.cycleSeconds(), 0);
        QVERIFY(settings.debug());
        QVERIFY(settings.glass());
        QCOMPARE(settings.glassOpacity(), 1.0);
        QVERIFY(settings.locked());
        QVERIFY(settings.mashups());
        QCOMPARE(settings.maxLines(), 1440);
        QCOMPARE(settings.paletteOverride(), QString());
        QCOMPARE(settings.quality(), 0.25);
        QCOMPARE(settings.sensitivity(), 4.0);
        QVERIFY(settings.showNames());
        QVERIFY(!settings.shuffle());
        // The demo track is a try, not where Trance starts.
        QCOMPARE(settings.source(), QString("system"));
        QCOMPARE(settings.titleStyle(), QString("corner"));
        QCOMPARE(settings.transition(), QString("mixed"));
        QVERIFY(!settings.visitors());
        QCOMPARE(app.editor().name(), QString("Wisteria"));
    }
    QFile file(dir.path() + "/settings.ini");
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), saved);
}

// What a setting's change sets off elsewhere still happens.
void TranceTests::settingsReachWhatTheyDrive()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Settings &settings = app.settings();
    // The sensitivity reaches the analysis, the source the listening.
    settings.setSensitivity(2.5);
    QCOMPARE(app.audio().analyze().sensitivity, 2.5f);
    settings.setSource("microphone");
    QCOMPARE(app.audio().source(), QString("microphone"));
    // Locking, or a new pace, starts the time to the next change over.
    settings.setCycleSeconds(60);
    QTest::qWait(1100);
    QVERIFY(app.show().stats().value("nextIn").toDouble() < 59.5);
    settings.setLocked(true);
    QVERIFY(app.show().stats().value("nextIn").toDouble() > 59.5);
    QTest::qWait(1100);
    settings.setCycleSeconds(90);
    QVERIFY(app.show().stats().value("nextIn").toDouble() > 89.5);
}

// Every chip in the browser's filters has an icon drawn for it, and
// says whether it is a kind of layer or a trait of the preset; the
// lists' chips use the icons the preset rows already show.
// The accent means on, chosen, or changed by you (see Ui.qml). Every use
// is counted, so a new one is a choice someone makes, not a habit.
void TranceTests::accentMeansOnChosenOrChanged()
{
    const QHash<QString, int> allowed{
        // A field's focus, and the colours of its selected text.
        {"CompactField.qml", 3},
        // The same of a box of code, and the mark of code changed since the
        // save; its selected text is LiveText's.
        {"CodeField.qml", 2}, {"LiveText.qml", 2},
        // The tab showing, and the mark of a tab with changes; the JSON
        // box's focus.
        {"EditorPanel.qml", 3},
        // The mark of a layer changed since the save.
        {"LayerCard.qml", 1},
        // The music's ranges in the meter, on while sound comes in; the
        // beat stays white.
        {"LevelMeter.qml", 1},
        // Material's own controls, for their checked and focused states.
        {"Main.qml", 1},
        // The bar beside a setting changed since the save.
        {"ParamRow.qml", 1},
        // A ticked entry.
        {"Picker.qml", 1}, {"PopupMenu.qml", 1},
        // Chosen chips and their text, the preset showing (for a
        // mash-up, its second part's name too), and a star, skip or
        // list a preset is in.
        {"PresetBrowser.qml", 12},
        // A switch that is on.
        {"Toggle.qml", 2}};
    QHash<QString, int> found;
    QDirIterator files(TRANCE_ROOT "/src", {"*.qml"}, QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        QFile file(files.next());
        QVERIFY(file.open(QIODevice::ReadOnly));
        if (const int uses = int(file.readAll().count("Theme.accent")))
            found.insert(QFileInfo(file).fileName(), uses);
    }
    for (auto it = found.cbegin(); it != found.cend(); ++it)
        QVERIFY2(allowed.value(it.key()) == it.value(),
                 qPrintable(QString("%1 uses the accent %2 times, where %3 are counted for on, chosen or changed")
                                .arg(it.key()).arg(it.value()).arg(allowed.value(it.key()))));
    for (auto it = allowed.cbegin(); it != allowed.cend(); ++it)
        QVERIFY2(found.contains(it.key()), qPrintable(it.key() + " no longer uses the accent: take it off the count"));
}

void TranceTests::everyFilterHasAnIcon()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    QFile file(":/qt/qml/Trance/Glyph.qml");
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString glyphs = QString::fromUtf8(file.readAll());
    const auto drawn = [&](const QString &name) { return glyphs.contains("\"" + name + "\": \""); };

    // The preset's features, which bring their icons, and Custom, which is
    // drawn as the person below.
    const QVariantList features = app.catalog().featureList();
    QCOMPARE(features.size(), presets::featureNames().size() + 1);
    int traits = 0;
    for (const QVariant &item : features) {
        const QVariantMap feature = item.toMap();
        const QString name = feature.value("name").toString();
        QCOMPARE(feature.value("icon").toString().startsWith('M'), name != "custom");
        QVERIFY2(!feature.value("label").toString().isEmpty(), qPrintable("No name for the filter " + name));
        const bool layer = presets::layerTypes().contains(name);
        QCOMPARE(feature.value("kind").toString(), QString(layer ? "layer" : "trait"));
        traits += layer ? 0 : 1;
    }
    QCOMPARE(traits, 3); // Six ranges, State machine and Custom
    for (const char *name : {"star", "skip", "list", "person"})
        QVERIFY2(drawn(name), name);
}

// A star, a skip or a list changes the one row it is on, or takes it
// out or puts it in when the rows are picked out by that list. Only a
// new search, filter or library starts the rows over.
void TranceTests::catalogChangesOneRow()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Catalog &catalog = app.catalog();
    PresetModel &rows = *catalog.presets();
    QCOMPARE(rows.rowCount(), catalog.count());
    const int aurora = catalog.library().indexOf("Aurora");
    QCOMPARE(rows.nameAt(aurora), QString("Aurora"));
    QCOMPARE(rows.nameAt(rows.rowCount()), QString());

    QSignalSpy reset(&rows, &QAbstractItemModel::modelReset), data(&rows, &QAbstractItemModel::dataChanged),
        removed(&rows, &QAbstractItemModel::rowsRemoved), inserted(&rows, &QAbstractItemModel::rowsInserted);
    QVERIFY(catalog.toggleFavorite("Aurora"));
    QCOMPARE(reset.size(), 0);
    QCOMPARE(data.size(), 1);
    QCOMPARE(data.first().at(0).toModelIndex().row(), aurora);
    QCOMPARE(data.first().at(1).toModelIndex().row(), aurora);
    QVERIFY(rows.data(rows.index(aurora), PresetModel::Favorite).toBool());
    QVERIFY(catalog.toggleInList(Catalog::skipped(), "Aurora"));
    QVERIFY(rows.data(rows.index(aurora), PresetModel::Skipped).toBool());
    QCOMPARE(rows.data(rows.index(aurora), PresetModel::Lists).toStringList(),
             QStringList({Catalog::favorites(), Catalog::skipped()}));
    QCOMPARE(reset.size(), 0);

    // Picked out by Favorites, a star taken off is a row taken out, and
    // one put on a row put in, in its place.
    catalog.setFilterList(Catalog::favorites());
    QCOMPARE(reset.size(), 1);
    QCOMPARE(rows.rowCount(), 1);
    QVERIFY(catalog.toggleFavorite("Borehole"));
    QCOMPARE(inserted.size(), 1);
    QCOMPARE(rows.rowCount(), 2);
    QCOMPARE(rows.nameAt(0), QString("Aurora"));
    QCOMPARE(rows.nameAt(1), QString("Borehole"));
    QVERIFY(catalog.toggleFavorite("Aurora"));
    QCOMPARE(removed.size(), 1);
    QCOMPARE(rows.rowCount(), 1);
    QCOMPARE(rows.nameAt(0), QString("Borehole"));
    QCOMPARE(catalog.matchCount(), 1);
    QCOMPARE(reset.size(), 1);

    // A delete starts the rows over before the library changes, so no
    // row ever stands for the library as it was.
    catalog.setFilterList({});
    QVERIFY(app.editor().newPreset("Zzz Last"));
    QVERIFY(app.editor().save());
    int countAtReset = -1;
    const auto watch = connect(&rows, &QAbstractItemModel::modelAboutToBeReset, this,
                               [&] { countAtReset = catalog.count(); });
    const int before = catalog.count();
    QString error;
    QVERIFY(catalog.remove("Zzz Last", &error));
    disconnect(watch);
    QCOMPARE(countAtReset, before);
    QCOMPARE(rows.rowCount(), before - 1);

    // The search narrows the rows, not what the changes keep to.
    catalog.setSearch("  AUR ");
    QVERIFY(rows.rowCount() >= 1);
    for (int row = 0; row < rows.rowCount(); ++row)
        QVERIFY(rows.nameAt(row).contains("aur", Qt::CaseInsensitive));
    QCOMPARE(catalog.matchCount(), catalog.count());

    // And should anything change it behind the rows' back, a row past
    // the library's end gives nothing rather than reading past it.
    catalog.setSearch({});
    QVERIFY(app.editor().newPreset("Zzz Last"));
    QVERIFY(app.editor().save());
    const int last = rows.rowCount() - 1;
    QCOMPARE(rows.nameAt(last), QString("Zzz Last"));
    QVERIFY(catalog.library().remove("Zzz Last", &error));
    QCOMPARE(rows.nameAt(last), QString());
    QVERIFY(!rows.data(rows.index(last), PresetModel::Name).isValid());
    rows.refill();
    QCOMPARE(rows.rowCount(), last);
}

// Each of the Catalog's changes says so with its own signal, and only
// what it changes: the bindings on the others aren't asked again.
void TranceTests::eachCatalogChangeSaysOnlyItsOwn()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Catalog &catalog = app.catalog();
    const QStringList signalNames{"libraryChanged", "searchChanged", "filtersChanged", "matchCountChanged",
                                  "listsChanged", "colorFamiliesChanged"};
    std::map<QString, std::unique_ptr<QSignalSpy>> spies;
    for (const QString &name : signalNames)
        spies[name] = std::make_unique<QSignalSpy>(
            &catalog, QByteArray("2" + name.toLatin1() + "()").constData());
    const auto said = [&] {
        QStringList names;
        for (auto &[name, spy] : spies) {
            if (!spy->isEmpty())
                names << name;
            spy->clear();
        }
        return names;
    };
    const std::vector<std::pair<std::function<void()>, QStringList>> changes{
        {[&] { catalog.setSearch("aur"); }, {"searchChanged"}},
        {[&] { catalog.setFilterColor("blue"); }, {"filtersChanged", "matchCountChanged"}},
        {[&] { catalog.setKeepToFilter(true); }, {"filtersChanged"}},
        {[&] { catalog.clearFilter(); }, {"filtersChanged", "matchCountChanged"}},
        {[&] { catalog.toggleFavorite("Aurora"); }, {"listsChanged"}},
        {[&] { catalog.newList("Late night"); }, {"listsChanged"}},
        {[&] { catalog.setFilterList("Late night"); }, {"filtersChanged", "matchCountChanged"}},
        {[&] { catalog.toggleInList("Late night", "Aurora"); }, {"listsChanged", "matchCountChanged"}},
        {[&] { catalog.renameList("Late night", "Late"); }, {"filtersChanged", "listsChanged"}},
        {[&] { catalog.deleteList("Late"); }, {"filtersChanged", "listsChanged", "matchCountChanged"}},
        // A preset more: with no filter, one more matches too.
        {[&] { QVERIFY(app.editor().newPreset("Mine")); QVERIFY(app.editor().save()); }, {"libraryChanged", "listsChanged", "matchCountChanged"}},
    };
    for (int i = 0; i < int(changes.size()); ++i) {
        changes[i].first();
        QStringList got = said(), wanted = changes[i].second;
        got.sort();
        wanted.sort();
        QVERIFY2(got == wanted, qPrintable(QString("change %1 said %2").arg(i).arg(got.join(", "))));
    }
}

// What the Show and the App show QML: what is on screen (a mash-up's
// parts among it) and its colors, and the About screen. A property put back on either, or one gone
// that wasn't meant to, fails it.
void TranceTests::showAndAppShowQmlOnlyTheirOwn()
{
    const auto names = [](const QMetaObject &meta) {
        QStringList list;
        for (int i = meta.propertyOffset(); i < meta.propertyCount(); ++i)
            list << meta.property(i).name();
        list.sort();
        return list;
    };
    QCOMPARE(names(Show::staticMetaObject), QStringList({"activePalette", "glassHeld", "mashupParts", "paletteColors"}));
    QCOMPARE(names(App::staticMetaObject), QStringList({"about"}));
}

// Who uses whom, one way only. The Show uses the others, the Editor
// the Catalog, the Catalog neither; the renderer and the remote are
// given the Show (and the settings and the editor), never the App,
// which only main() knows. A file that includes what it shouldn't
// fails it, so the arrows can't turn round unnoticed.
void TranceTests::partsUseEachOtherOneWay()
{
    const QDir src(TRANCE_ROOT "/src");
    QVERIFY(!src.exists("backend.h"));
    const QHash<QString, QStringList> mayNot{
        {"brush", {"engine.h", "preset.h", "audio.h"}},
        {"shadertext", {"engine.h"}},
        {"cover", {"engine.h", "preset.h", "brush.h"}},
        {"sparks", {"engine.h", "preset.h", "audio.h"}},
        {"settings", {"catalog.h", "editor.h", "show.h", "app.h"}},
        {"library", {"catalog.h", "editor.h", "show.h", "app.h"}},
        {"rotation", {"catalog.h", "editor.h", "show.h", "app.h"}},
        {"catalog", {"editor.h", "show.h", "app.h"}},
        {"editor", {"show.h", "app.h"}},
        {"audioinput", {"settings.h", "show.h", "app.h"}},
        {"show", {"app.h"}},
        {"visualizeritem", {"app.h"}},
        {"remote", {"app.h"}},
    };
    int files = 0;
    for (const QFileInfo &file : src.entryInfoList({"*.h", "*.cpp"}, QDir::Files)) {
        QFile source(file.filePath());
        QVERIFY(source.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(source.readAll());
        const QString part = file.completeBaseName();
        QStringList forbidden = mayNot.value(part);
        // Only main() and the App itself know the App.
        if (part != "main" && part != "app")
            forbidden << "app.h";
        for (const QString &header : forbidden)
            QVERIFY2(!text.contains("#include \"" + header + "\""),
                     qPrintable(file.fileName() + " includes " + header));
        ++files;
    }
    QVERIFY(files > 20);
}

// The graphics engine knows nothing of the window (ADR 27). Its files include
// each other, the standard library, and from Qt only what is listed here: a
// new one is a decision, not a detail.
void TranceTests::engineKnowsNothingOfTheWindow()
{
    const QStringList engine{"audio", "brush", "cover", "engine", "expr", "mesh", "morph",
                             "preset", "presetdocs", "shadertext", "sparks", "wake"};
    const QStringList qt{"QByteArray", "QColor", "QHash", "QImage", "QJsonArray", "QJsonObject",
                         "QList", "QOpenGLContext", "QOpenGLExtraFunctions", "QRandomGenerator",
                         "QRegularExpression", "QSet", "QString", "QStringList", "QVariant",
                         "QtGlobal"};
    static const QRegularExpression line("^\\s*#\\s*include\\s*([<\"])([^>\"]+)",
                                         QRegularExpression::MultilineOption);
    QStringList read;
    for (const QFileInfo &file : QDir(TRANCE_ROOT "/src").entryInfoList({"*.h", "*.cpp"}, QDir::Files)) {
        if (!engine.contains(file.completeBaseName()))
            continue;
        QFile source(file.filePath());
        QVERIFY(source.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(source.readAll());
        for (const QRegularExpressionMatch &include : line.globalMatch(text)) {
            const QString header = include.captured(2);
            const bool ours = include.captured(1) == "\"";
            const bool allowed = ours ? header.endsWith(".h") && engine.contains(header.chopped(2))
                                      : !header.startsWith('Q') || qt.contains(header);
            QVERIFY2(allowed, qPrintable(file.fileName() + " includes " + header));
        }
        read << file.completeBaseName();
    }
    read.removeDuplicates();
    QCOMPARE(read, engine);
}

// B4: your copy of a built-in, deleted with the change-over at 0, makes
// way for the built-in as another document, so nothing of your copy's
// (its particles, the values it built up) carries over into it.
void TranceTests::deletedCopyMakesWayForAnotherDocument()
{
    QTemporaryDir dir;
    QString builtin;
    {
        App app(dir.path(), false);
        for (const PresetInfo &info : app.library().presets())
            if (info.builtin && info.features.contains("particles")) {
                builtin = info.name;
                break;
            }
    }
    QVERIFY(!builtin.isEmpty());
    App app(dir.path(), false);
    app.settings().setBlendSeconds(0);
    QVERIFY(app.show().select(builtin));
    app.editor().setParam("feedback.decay", 0.9);
    QVERIFY(app.editor().save());
    QVERIFY(app.editor().shadowsBuiltin());
    const quint64 copy = app.show().compiled().document;
    QVERIFY(app.editor().deletePreset(builtin));
    QCOMPARE(app.editor().name(), builtin);
    QVERIFY(!app.editor().yours());
    QVERIFY(app.show().compiled().document != copy);
    QVERIFY(!app.show().compiled().sameDocument(CompiledPreset()));
}

// Each of the Show's changes says so once, and the rest of the time,
// when nothing changes, it says nothing.
void TranceTests::eachShowChangeSaysOnlyItsOwn()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Show &show = app.show();
    std::map<QString, std::unique_ptr<QSignalSpy>> spies;
    for (QObject *object : std::initializer_list<QObject *>{&show, &app, &app.settings(), &app.catalog()}) {
        const QMetaObject *meta = object->metaObject();
        for (int i = meta->methodOffset(); i < meta->methodCount(); ++i)
            if (meta->method(i).methodType() == QMetaMethod::Signal)
                spies[QString(meta->className()) + "::" + meta->method(i).name()] =
                    std::make_unique<QSignalSpy>(object, meta->method(i));
    }
    const auto said = [&] {
        QStringList names;
        for (auto &[name, spy] : spies) {
            if (!spy->isEmpty())
                names << name;
            spy->clear();
        }
        names.sort();
        return names;
    };
    said();
    QTest::qWait(300);
    QCOMPARE(said(), QStringList());
    const std::vector<std::tuple<const char *, std::function<void()>, QStringList>> changes{
        {"another preset", [&] { QVERIFY(show.select("Borehole")); }, {"Show::paletteChanged"}},
        {"a palette picked", [&] { app.settings().setPaletteOverride("fire"); },
         {"Settings::paletteOverrideChanged", "Show::paletteChanged"}},
        {"the title", [&] { show.setTrack("A Track", "Someone"); }, {}},
        {"a star by H", [&] { QVERIFY(show.toggleFavorite()); }, {"App::notice", "Catalog::listsChanged", "Show::notice"}},
    };
    for (const auto &[what, change, expected] : changes) {
        change();
        QStringList wanted = expected;
        wanted.sort();
        const QStringList got = said();
        QVERIFY2(got == wanted, qPrintable(QString("%1 said %2").arg(what, got.join(", "))));
    }
    QCOMPARE(show.titleRevision() > 0, true);
}

// Each change to the document says so once, as an edit or as another
// preset, and nothing from the catalog or the settings; a star says
// nothing from the editor.
void TranceTests::eachDocumentChangeSaysOnlyItsOwn()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    std::map<QString, std::unique_ptr<QSignalSpy>> spies;
    for (QObject *object : std::initializer_list<QObject *>{&editor, &app.catalog(), &app.settings()}) {
        const QMetaObject *meta = object->metaObject();
        for (int i = meta->methodOffset(); i < meta->methodCount(); ++i)
            if (meta->method(i).methodType() == QMetaMethod::Signal)
                spies[QString(meta->className()) + "::" + meta->method(i).name()] =
                    std::make_unique<QSignalSpy>(object, meta->method(i));
    }
    const auto said = [&] {
        QStringList names;
        for (auto &[name, spy] : spies) {
            if (!spy->isEmpty())
                names << name;
            spy->clear();
        }
        names.sort();
        return names;
    };
    QSignalSpy kinds(&editor, &Editor::documentChanged);
    const std::vector<std::tuple<const char *, std::function<void()>, QStringList>> changes{
        {"a slider", [&] { editor.setParam("feedback.zoom", 1.07); }, {"Editor::documentChanged", "Editor::problemsChanged", "Editor::revisionChanged"}},
        {"a layer", [&] { editor.addLayer("bars"); }, {"Editor::documentChanged", "Editor::layersChanged", "Editor::layersRearranged", "Editor::problemsChanged", "Editor::revisionChanged"}},
        // Not the list of layers: that would rebuild every card, and take
        // the keyboard from a code box in another.
        {"a layer off", [&] { editor.setParam("layers.0.enabled", false); }, {"Editor::documentChanged", "Editor::problemsChanged", "Editor::revisionChanged"}},
        {"an undo", [&] { editor.undo(); }, {"Editor::documentChanged", "Editor::layersChanged", "Editor::layersRearranged", "Editor::problemsChanged", "Editor::revisionChanged"}},
        {"editing", [&] { editor.setEditing(true); }, {"Editor::editingChanged"}},
        {"a star", [&] { app.catalog().toggleFavorite("Borehole"); }, {"Catalog::listsChanged"}},
        {"another preset", [&] { QVERIFY(app.show().select("Borehole")); },
         {"Editor::documentChanged", "Editor::layersChanged", "Editor::nameChanged", "Editor::problemsChanged",
          "Editor::revisionChanged", "Editor::yoursChanged"}},
    };
    said();
    kinds.clear();
    QList<Editor::Kind> expectedKinds{Editor::Edited, Editor::Edited, Editor::Edited, Editor::Edited, Editor::Replaced};
    for (const auto &[what, change, expected] : changes) {
        change();
        QStringList wanted = expected;
        wanted.sort();
        const QStringList got = said();
        QVERIFY2(got == wanted, qPrintable(QString("%1 said %2").arg(what, got.join(", "))));
    }
    QCOMPARE(kinds.size(), expectedKinds.size());
    for (int i = 0; i < kinds.size(); ++i)
        QCOMPARE(kinds[i].first().value<Editor::Kind>(), expectedKinds[i]);
}

// The editor's rows each hold one of the Editor's fields, which says
// only what changed: a slider tick moves its own row, and the marks of
// its layer and section, and nothing else.
void TranceTests::fieldsSayOnlyWhatChanged()
{
    QTemporaryDir dir;
    Theme theme(dir.path(), nullptr, dir.path());
    App app(dir.path(), false);
    app.setTheme(&theme);
    Editor &editor = app.editor();
    QVERIFY(editor.newPreset("Two"));
    editor.addLayer("wave");
    editor.addLayer("bars");
    editor.setParam("layers.0.color", "#ff0000");
    editor.setParam("layers.1.color", "#00ff00");
    QVERIFY(editor.save());

    EditorField *zoom = editor.field("feedback.zoom"), *decay = editor.field("feedback.decay");
    EditorField *feedback = editor.field("feedback"), *first = editor.field("layers.0.color");
    EditorField *layer = editor.field("layers.0");
    QCOMPARE(editor.field("feedback.zoom"), zoom);
    QCOMPARE(first->value().toString(), QString("#ff0000"));
    QVERIFY(!zoom->edited() && !feedback->edited());
    const auto spy = [](EditorField *field) {
        return std::array<std::unique_ptr<QSignalSpy>, 4>{
            std::make_unique<QSignalSpy>(field, &EditorField::valueChanged),
            std::make_unique<QSignalSpy>(field, &EditorField::setChanged),
            std::make_unique<QSignalSpy>(field, &EditorField::editedChanged),
            std::make_unique<QSignalSpy>(field, &EditorField::problemChanged)};
    };
    const auto counts = [](const std::array<std::unique_ptr<QSignalSpy>, 4> &spies) {
        QList<int> list;
        for (const auto &one : spies) {
            list << int(one->size());
            one->clear();
        }
        return list;
    };
    auto zoomSpies = spy(zoom), decaySpies = spy(decay), feedbackSpies = spy(feedback), firstSpies = spy(first);
    // A tick: its value, that it differs from the save, and that it is
    // set, if the preset left it to its default before.
    const int wasSet = zoom->isSet() ? 0 : 1;
    editor.setParam("feedback.zoom", 1.07);
    QCOMPARE(counts(zoomSpies), QList<int>({1, wasSet, 1, 0}));
    QCOMPARE(counts(feedbackSpies), QList<int>({0, 0, 1, 0}));
    QCOMPARE(counts(decaySpies), QList<int>({0, 0, 0, 0}));
    QCOMPARE(counts(firstSpies), QList<int>({0, 0, 0, 0}));
    // The next tick of the drag: only the value.
    editor.setParam("feedback.zoom", 1.08);
    QCOMPARE(counts(zoomSpies), QList<int>({1, 0, 0, 0}));
    QCOMPARE(counts(feedbackSpies), QList<int>({0, 0, 0, 0}));
    QCOMPARE(zoom->value().toDouble(), 1.08);
    // A mistake, then fixed: the problem comes and goes, on that row.
    editor.setParam("feedback.zoom", "1 +");
    QVERIFY(!zoom->problem().isEmpty());
    QCOMPARE(counts(decaySpies), QList<int>({0, 0, 0, 0}));
    editor.setParam("feedback.zoom", 1.08);
    QVERIFY(zoom->problem().isEmpty());
    counts(zoomSpies);
    // A layer's setting marks its layer.
    editor.setParam("layers.0.color", "#0000ff");
    QVERIFY(layer->edited());
    QVERIFY(!editor.field("layers.1")->edited());
    // Undone, each shows the document as it was, and what didn't
    // change says nothing.
    editor.undo();
    QCOMPARE(first->value().toString(), QString("#ff0000"));
    QCOMPARE(counts(decaySpies), QList<int>({0, 0, 0, 0}));
    // Layers renumber: the second layer's color is the first's now.
    editor.removeLayer(0);
    QCOMPARE(first->value().toString(), QString("#00ff00"));
    // Another preset: every field shows it.
    QVERIFY(app.show().select("Aurora"));
    QVERIFY(!zoom->edited());
    QCOMPARE(zoom->value(), editor.param("feedback.zoom"));
    // The desktop's colors change the previews, not the values.
    counts(zoomSpies);
    QSignalSpy themes(&editor, &Editor::themeRevisionChanged);
    emit theme.changed();
    QCOMPARE(themes.size(), 1);
    QCOMPARE(counts(zoomSpies), QList<int>({0, 0, 0, 0}));
}

// A field handed to QML stays the Editor's: a garbage collection leaves
// it, and the next ask gets the same one.
void TranceTests::fieldsOutliveGarbageCollection()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor::setShared(&app.editor());
    QPointer<EditorField> zoom;
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQml\nimport Trance\nQtObject { property QtObject held: Editor.field('feedback.zoom') }",
                          QUrl());
        std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        zoom = qobject_cast<EditorField *>(object->property("held").value<QObject *>());
        QVERIFY(zoom);
        object.reset();
        engine.collectGarbage();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    QVERIFY(zoom);
    QCOMPARE(app.editor().field("feedback.zoom"), zoom.data());
    Editor::setShared(nullptr);
}

// The editor's document numbers, which tell the renderer what carries
// over: one each preset opened, kept through edits and a rename.
void TranceTests::editsKeepTheirDocument()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QVERIFY(app.show().select("Aurora"));
    const quint64 aurora = editor.compiled().document;
    QVERIFY(aurora != 0);
    editor.setParam("feedback.zoom", 1.07);
    editor.setParam("name", "Aurora Mine");
    QCOMPARE(editor.compiled().document, aurora);
    QVERIFY(editor.compiled().sameDocument(editor.compiled()));
    QVERIFY(app.show().select("Borehole"));
    QVERIFY(editor.compiled().document != aurora);
    // Two mash-ups of one pair share a name, never a document.
    CompiledPreset a, b;
    a.name = b.name = "One × Two";
    QVERIFY(!a.sameDocument(b));
}

// A file of yours that doesn't parse opens as its text, to be fixed:
// the picture stays as it was, the changes wait once it is typed into,
// it can't be saved broken, and fixed, it is a preset again.
void TranceTests::brokenFileOpensAsText()
{
    QTemporaryDir dir;
    QDir().mkpath(dir.path() + "/presets");
    const QString path = dir.path() + "/presets/cracked.json";
    write(path, "{ \"name\": \"Cracked\", ");
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(app.show().select("Aurora"));
    const int drawn = editor.compiledRevision();
    QVERIFY(app.show().select("cracked"));
    QCOMPARE(editor.name(), QString("cracked"));
    QVERIFY(editor.broken());
    QCOMPARE(editor.compiledRevision(), drawn);
    QCOMPARE(editor.presetText(), QString("{ \"name\": \"Cracked\", "));
    QVERIFY(!editor.problemAt("json").isEmpty());
    QVERIFY(notices.last().first().toString().contains("mistake"));
    QVERIFY(!editor.dirty());
    QVERIFY(!editor.setPresetText("{ \"name\": \"Cracked\", \"layers\": "));
    QVERIFY(editor.dirty());
    QCOMPARE(app.show().stats().value("waiting").toString(), QString("unsaved"));
    QVERIFY(!editor.save());
    QVERIFY(notices.last().first().toString().contains("Fix the mistake"));
    QCOMPARE(QString::fromUtf8(Library::readFile(path, nullptr).isEmpty() ? "broken" : "fixed"), QString("broken"));

    QVERIFY(editor.setPresetText("{ \"name\": \"Cracked\", \"layers\": [ { \"type\": \"wave\" } ] }"));
    QVERIFY(!editor.broken());
    QVERIFY(editor.compiledRevision() > drawn);
    QVERIFY(editor.dirty());
    QVERIFY(editor.save());
    QCOMPARE(Library::readFile(path, nullptr).value("name").toString(), QString("Cracked"));
    QCOMPARE(app.library().indexOf("cracked"), app.library().indexOf("Cracked"));
    QVERIFY(!app.library().presets()[app.library().indexOf("Cracked")].broken);
    QCOMPARE(QDir(dir.path() + "/presets").entryList({"*.json"}).size(), 1);
}

// Saved under a new name, a preset is the one the next start opens on.
void TranceTests::renamedIsWhatOpensNextTime()
{
    QTemporaryDir dir;
    {
        App app(dir.path(), false);
        QVERIFY(app.editor().newPreset("Mine"));
        QVERIFY(app.editor().save());
        app.editor().setParam("name", "Mine Renamed");
        QVERIFY(app.editor().save());
    }
    App again(dir.path(), false);
    QCOMPARE(again.editor().name(), QString("Mine Renamed"));
}

// A palette picked while the colors drift shows, and the drift goes on
// from it. (The first drift comes 12 seconds after drifting is turned on.)
void TranceTests::pickedPaletteShowsWhileDrifting()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Settings &settings = app.settings();
    QSignalSpy changes(&app.show(), &Show::paletteChanged);
    settings.setColorDrift(true);
    // Its first step, which may land on each preset's own colors: no name.
    QTRY_COMPARE_WITH_TIMEOUT(changes.size(), 2, 15000);
    const QString drifted = app.show().effectivePalette();
    const QString picked = drifted == "fire" ? "ocean" : "fire";
    settings.setPaletteOverride(picked);
    QCOMPARE(app.show().effectivePalette(), picked);
    // Each preset's own colors, until the drift moves on again.
    settings.setPaletteOverride({});
    QCOMPARE(app.show().effectivePalette(), QString());
}
