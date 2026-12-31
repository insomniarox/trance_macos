// Filters, lists and the editor.
#include "tests.h"

// The family comes from the colors themselves, so a palette added later,
// or a preset's own list of colors, is sorted with no table to update.
void TranceTests::colorFamiliesComeFromTheColors()
{
    const QHash<QString, QString> expected = {
        {"crimson", "red"},     {"rose", "red"},      {"fire", "orange"}, {"gold", "orange"},
        {"phosphor", "green"},  {"jade", "green"},    {"ocean", "blue"},  {"cobalt", "blue"},
        {"amethyst", "violet"}, {"rainbow", "many"},  {"neon", "many"},   {"mono", "gray"},
        {"steel", "gray"},      {"theme", "theme"},   {"accent", "theme"}};
    for (auto it = expected.begin(); it != expected.end(); ++it)
        QCOMPARE(presets::colorFamily(presets::paletteStops(it.key())), it.value());
    for (const QString &name : presets::paletteNames())
        QVERIFY2(presets::colorFamilies().contains(presets::colorFamily(presets::paletteStops(name))),
                 qPrintable(name));

    QCOMPARE(presets::colorFamily({"#000000", "#003300", "#22aa44", "#ccffdd"}), QString("green"));
    QCOMPARE(presets::colorFamily({"#000000", "#ffffff"}), QString("gray"));
    QCOMPARE(presets::colorFamily({"#000000", "accent"}), QString("theme"));
    // white and black are fixed colors, not the theme's.
    QCOMPARE(presets::colorFamily({"#ff0000", "#800000", "white"}), QString("red"));
    QCOMPARE(presets::colorFamily({"black", "white"}), QString("gray"));
    QCOMPARE(presets::colorFamily({}), QString());
    QCOMPARE(presets::colorFamily(presets::presetPalette(fixture("{ 'palette': '#ff0000, #800000' }"))),
             QString("red"));
    QCOMPARE(presets::colorFamily(presets::presetPalette(fixture("{ 'palette': ['#2040ff', '#001060'] }"))),
             QString("blue"));
    QCOMPARE(presets::colorFamily(presets::presetPalette(fixture("{ 'name': 'No palette' }"))), QString("theme"));
}

void TranceTests::featuresAreReadFromThePreset()
{
    QCOMPARE(presets::features(fixture(
                 "{ 'layers': [ { 'type': 'wireframe' }, { 'type': 'wave' }, { 'type': 'wave' } ] }")),
             QStringList({"wave", "wireframe"}));
    // A range counts only where a formula or code reads it, not in the
    // words around it.
    QCOMPARE(presets::features(fixture("{ 'description': 'Light as air', 'frame': ['// sub and low', 'x = 1'],"
                                       " 'layers': [ { 'type': 'bars', 'lowest': 'lowmidst' } ] }")),
             QStringList({"bars"}));
    QCOMPARE(presets::features(fixture("{ 'feedback': { 'zoom': '1 + 0.1*presence_att' } }")),
             QStringList({"ranges"}));
    QCOMPARE(presets::features(fixture("{ 'layers': [ { 'type': 'shape', 'radius': '0.2 + sub' } ] }")),
             QStringList({"shape", "ranges"}));
    // A state machine: what builds up over time is tested against a limit,
    // and the test decides its own next value, at once or by another name.
    const auto stages = [](const char *frame) {
        return presets::features({{"frame", QString(frame)}}).contains("stages");
    };
    QVERIFY(stages("fill = min(fill + dt*0.1, 2); go = above(beat, 0.8)*above(fill, 1); fill = fill*(1 - go)"));
    QVERIFY(stages("brew = brew + dt*(storm > 0.5 ? -0.1 : 0.1)\nstorm = brew > 1 ? 1 : brew < 0 ? 0 : storm"));
    QVERIFY(stages("run += dt; run = run >= 4 ? 0 : run"));
    // A glide may be one too, where its own limit decides where it goes.
    QVERIFY(stages("heat = heat + ((heat > 0.9 ? 0 : 1) - heat)*min(1, dt)"));
    // Not one: a clock, a beat that fades, a glide, one faster up than down,
    // a limit nothing comes back from, or code that doesn't parse.
    QVERIFY(!stages("spin = spin + dt*bass_att"));
    QVERIFY(!stages("kick = max(kick - dt*3, above(beat, 0.8))"));
    QVERIFY(!stages("ease = ease + (above(bass, 1) - ease)*min(1, dt*4)"));
    QVERIFY(!stages("e = e + (h - e)*min(1, dt*(h > e ? 20 : 5)); h = min(sub, 2)"));
    QVERIFY(!stages("e = e + (min(sub, 2) + idle - e)*min(1, dt*(above(sub, e) > 0.5 ? 20 : 5))"));
    QVERIFY(!stages("e = e + (h - e)*min(1, dt*(h - e > 0 ? 20 : 5)); h = min(sub, 2)"));
    QVERIFY(!stages("age = age + dt; late = above(age, 9)"));
    QVERIFY(!stages("run = run + dt; run = run > 4 ? 0 : "));

    // A preset of the user's is sorted as soon as it is saved.
    QTemporaryDir dir;
    Library library(dir.path());
    QString error;
    QVERIFY(!library.save(fixture("{ 'name': 'Mine', 'palette': ['#003300', '#33ff66'],"
                                  " 'layers': [ { 'type': 'wireframe', 'yaw': 'air_att' } ] }"), &error)
                 .isEmpty());
    const PresetInfo mine = library.presets()[library.indexOf("Mine")];
    QCOMPARE(mine.family, QString("green"));
    QCOMPARE(mine.features, QStringList({"wireframe", "ranges"}));
    const PresetInfo terraces = library.presets()[library.indexOf("Terraces")];
    QVERIFY(terraces.features.contains("wireframe") && terraces.features.contains("ranges"));
    QVERIFY(library.presets()[library.indexOf("Radar")].features.contains("stages"));
}

// Lists of presets: Favorites always there, more of the user's own,
// picked like a filter and kept to like one, by name, so a preset keeps
// its places when it is renamed and leaves them when it is deleted.
// A list is changed on disk first: where it can't be, it isn't changed here
// either, or a star would show until a restart and then be gone.
void TranceTests::listsThatCantBeWrittenStayAsTheyWere()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Catalog &catalog = app.catalog();
    QVERIFY(catalog.newList("Late night", "Borehole"));
    catalog.setFilterList("Late night");
    const QVariantList before = catalog.presetLists();
    QSignalSpy notices(&app, &App::notice);
    // A folder where the file was, which nothing can be written over.
    const QString file = dir.filePath("lists.json");
    QVERIFY(QFile::remove(file) && QDir().mkpath(file));
    QVERIFY(!catalog.toggleFavorite("Aurora"));
    QVERIFY(!catalog.newList("Early"));
    QVERIFY(!catalog.renameList("Late night", "Later"));
    QVERIFY(!catalog.deleteList("Late night"));
    QCOMPARE(notices.size(), 4);
    QVERIFY(notices.last().first().toString().startsWith("Could not write"));
    QCOMPARE(catalog.presetLists(), before);
    QCOMPARE(catalog.filterList(), QString("Late night"));
    // Once it can be written again, so can the lists.
    QVERIFY(QDir().rmdir(file));
    QVERIFY(catalog.toggleFavorite("Aurora"));
    QVERIFY(QFileInfo(file).isFile());
}

void TranceTests::listsGatherPresetsByName()
{
    QTemporaryDir dir;
    {
        App app(dir.path(), false);
        QSignalSpy notices(&app, &App::notice);
        QCOMPARE(app.catalog().presetLists().size(), 2);
        QCOMPARE(app.catalog().presetLists().first().toMap().value("name").toString(), QString("Favorites"));
        QCOMPARE(app.catalog().presetLists().at(1).toMap().value("name").toString(), QString("Skipped"));

        QVERIFY(app.show().select("Aurora"));
        QVERIFY(app.show().toggleFavorite());
        QCOMPARE(notices.last().first().toString(), QString("Added Aurora to Favorites"));
        QVERIFY(app.catalog().toggleFavorite("skyline"));
        QCOMPARE(app.catalog().presetLists().first().toMap().value("count").toInt(), 2);
        QVERIFY(app.show().toggleFavorite());
        QCOMPARE(notices.last().first().toString(), QString("Took Aurora out of Favorites"));

        QVERIFY(app.catalog().newList("Late night", "Borehole"));
        QVERIFY(!app.catalog().newList("late NIGHT"));
        QCOMPARE(notices.last().first().toString(), QString("There is already a list called late NIGHT"));
        QVERIFY(app.catalog().toggleInList("Late night", "Corona"));
        app.catalog().setFilterList("late night");
        QCOMPARE(app.catalog().filterList(), QString("Late night"));
        QCOMPARE(app.catalog().matchCount(), 2);
        app.catalog().setKeepToFilter(true);
        QVERIFY(app.show().select("Borehole"));
        app.show().next();
        QCOMPARE(app.editor().name(), QString("Corona"));
        app.show().next();
        QCOMPARE(app.editor().name(), QString("Borehole"));

        // A preset of the user's, renamed, keeps its place; deleted,
        // it leaves.
        QVERIFY(app.editor().newPreset("Glow"));
        QVERIFY(app.editor().save());
        QVERIFY(app.catalog().toggleInList("Late night", "Glow"));
        app.editor().setParam("name", "Glow Two");
        QVERIFY(app.editor().save());
        const auto late = [&] {
            for (const QVariant &list : app.catalog().presetLists())
                if (list.toMap().value("name") == "Late night")
                    return list.toMap().value("count").toInt();
            return -1;
        };
        QCOMPARE(late(), 3);
        QVERIFY(app.catalog().rotation().listsOf("Glow Two")
                    .contains("Late night"));
        QVERIFY(app.editor().deletePreset("Glow Two"));
        QCOMPARE(late(), 2);

        // Renamed to a built-in's name in a list that has the built-in, it
        // is there once; a change of case alone is a plain rename.
        QVERIFY(app.editor().newPreset("Mine"));
        QVERIFY(app.editor().save());
        QVERIFY(app.catalog().toggleInList("Late night", "Mine"));
        QVERIFY(app.catalog().toggleInList("Late night", "Skyline"));
        QCOMPARE(late(), 4);
        app.editor().setParam("name", "mine");
        QVERIFY(app.editor().save());
        QCOMPARE(late(), 4);
        app.editor().setParam("name", "Skyline");
        QVERIFY(app.editor().save());
        QCOMPARE(late(), 3);
        // Deleted, the copy leaves the built-in under the name, still listed.
        QVERIFY(app.editor().deletePreset("Skyline"));
        QCOMPARE(late(), 3);
        QVERIFY(app.catalog().toggleInList("Late night", "Skyline"));
        QCOMPARE(late(), 2);

        // Neither a mash-up nor Favorites' own name and place can be had.
        // (A mash-up kept to two presets has too few to draw from.)
        QVERIFY(!app.show().mashup());
        app.catalog().setKeepToFilter(false);
        QVERIFY(app.show().mashup());
        QVERIFY(!app.show().toggleFavorite());
        QCOMPARE(notices.last().first().toString(), QString("Save %1 first to put it in a list").arg(app.editor().name()));
        QVERIFY(!app.catalog().deleteList("Favorites"));
        QVERIFY(!app.catalog().renameList("Favorites", "Best"));
        QVERIFY(!app.catalog().deleteList("Skipped"));
        QVERIFY(!app.catalog().renameList("Skipped", "Never"));
        QVERIFY(app.catalog().renameList("Late night", "Late"));
        QCOMPARE(app.catalog().filterList(), QString("Late"));
    }
    {
        // All of it is there again on the next start.
        App app(dir.path(), false);
        QCOMPARE(app.catalog().filterList(), QString("Late"));
        QCOMPARE(app.catalog().matchCount(), 2);
        QVERIFY(app.catalog().rotation().contains(Catalog::favorites(), "Skyline"));
        QVERIFY(app.catalog().deleteList("Late"));
        QCOMPARE(app.catalog().filterList(), QString());
        QCOMPARE(app.catalog().presetLists().size(), 2);
    }
    // A file of lists that can't be read is left as it is, never
    // written over; nor is one that reads but isn't lists as Trance
    // writes them, whose rest the next star would lose (B13).
    for (const QByteArray &text : {QByteArray("{ broken"), QByteArray("[1, 2]"),
                                   QByteArray("{\"lists\": {\"Late\": [\"Aurora\"]}}"),
                                   QByteArray("{\"lists\": [\"Late\"]}"),
                                   QByteArray("{\"lists\": [{\"presets\": [\"Aurora\"]}]}"),
                                   QByteArray("{\"lists\": [{\"name\": \"Late\", \"presets\": \"Aurora\"}]}")}) {
        write(dir.path() + "/lists.json", text);
        App app(dir.path(), false);
        QSignalSpy notices(&app, &App::notice);
        QVERIFY2(!app.catalog().toggleFavorite("Aurora"), text.constData());
        QVERIFY(notices.last().first().toString().contains("could not be read"));
        QFile file(dir.path() + "/lists.json");
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), text);
    }
}

// Custom is a filter beside the layer types: the user's own presets, a
// copy of a built-in included, offered only while there are any. A
// filter, not a list, so nothing of it is kept in lists.json, and a
// list may be called Custom like any other.
void TranceTests::customFilterGathersTheUsersPresets()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Catalog &catalog = app.catalog();
    const auto written = [&] {
        QFile file(dir.path() + "/lists.json");
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    QVariantMap chip;
    for (const QVariant &feature : catalog.featureList())
        if (feature.toMap().value("name") == "custom")
            chip = feature.toMap();
    QCOMPARE(chip.value("kind").toString(), QString("trait"));
    QCOMPARE(catalog.customCount(), 0);
    catalog.toggleFeature("custom");
    QVERIFY(catalog.filterFeatures().isEmpty());

    QSignalSpy library(&catalog, &Catalog::libraryChanged);
    QVERIFY(app.editor().newPreset("Glow"));
    QVERIFY(app.editor().save());
    QVERIFY(library.count() > 0);
    QCOMPARE(catalog.customCount(), 1);
    // A copy of a built-in is the user's too.
    QVERIFY(app.show().select("Aurora"));
    QVERIFY(app.editor().save());
    QCOMPARE(catalog.customCount(), 2);
    catalog.toggleFeature("custom");
    QCOMPARE(catalog.filterFeatures(), QStringList{"custom"});
    QCOMPARE(catalog.matchCount(), 2);
    PresetModel &rows = *catalog.presets();
    QCOMPARE(rows.rowCount(), 2);
    QSet<QString> shown;
    for (int row = 0; row < rows.rowCount(); ++row) {
        QVERIFY(!rows.data(rows.index(row), PresetModel::Builtin).toBool());
        shown << rows.nameAt(row);
    }
    QCOMPARE(shown, QSet<QString>({"Glow", "Aurora"}));
    // With a layer type too, both have to hold.
    catalog.toggleFeature("wave");
    QVERIFY(catalog.matchCount() <= 2);
    catalog.toggleFeature("wave");
    catalog.setKeepToFilter(true);
    for (int i = 0; i < 4; ++i) {
        app.show().next();
        QVERIFY2(shown.contains(app.editor().name()), qPrintable(app.editor().name()));
    }

    // A list may have the name, and nothing of the filter is written.
    QVERIFY(catalog.newList("Custom"));
    QVERIFY(catalog.toggleFavorite("Glow"));
    QVERIFY(!written().isEmpty());
    QVERIFY2(!written().contains("custom"), written().constData());

    // Deleting the copy brings the built-in back, out of Custom;
    // deleting the last takes the filter away.
    QVERIFY(app.editor().deletePreset("Aurora"));
    QCOMPARE(catalog.customCount(), 1);
    QCOMPARE(catalog.matchCount(), 1);
    QVERIFY(app.editor().deletePreset("Glow"));
    QCOMPARE(catalog.customCount(), 0);
    QVERIFY(catalog.filterFeatures().isEmpty());
    QCOMPARE(rows.rowCount(), catalog.count());

    // A file put in the folder by hand is found on the next read.
    write(app.library().userDirectory() + "/by-hand.json", "{\"name\": \"By hand\"}");
    catalog.reload();
    QCOMPARE(catalog.customCount(), 1);
}

// A skipped preset never comes by itself: not by Space, Backspace, R, a
// mash-up's parts, nor a filter kept to, Favorites' included. Picked by
// hand it still shows; kept to Skipped, the changes are among those;
// with everything skipped, everything comes back rather than nothing.
// The secret preset is as clean as a built-in, but no list has it, and
// showing it never puts it in one: it can't be saved, so it never
// becomes a file of the user's.
void TranceTests::secretPresetStaysSecret()
{
    QString error;
    const QJsonObject json = Library::readFile(":/secret/night-drive.json", &error);
    QVERIFY2(!json.isEmpty(), qPrintable(error));
    const CompiledPreset compiled = presets::compile(json);
    for (const auto &problem : compiled.problems)
        QFAIL(qPrintable(problem.path + ": " + problem.message));
    QVERIFY(!json.value("description").toString().isEmpty());

    QTemporaryDir dir;
    App app(dir.path(), false);
    const QString name = json.value("name").toString();
    QCOMPARE(app.library().indexOf(name), -1);
    app.settings().setPaletteOverride("fire");
    app.show().showSecret();
    QCOMPARE(app.editor().name(), name);
    // Its colors are its own, whatever T or the drift has picked.
    QCOMPARE(app.show().effectivePalette(), QString());
    QVERIFY(!app.editor().save());
    QVERIFY(!app.editor().saveAs("Mine now"));
    QCOMPARE(app.editor().name(), name);
    QVERIFY(QDir(app.library().userDirectory()).entryList({"*.json"}, QDir::Files).isEmpty());
    QCOMPARE(app.library().indexOf(name), -1);
    QCOMPARE(app.library().indexOf("Mine now"), -1);
    // Gone on to another, saving works again.
    QVERIFY(app.editor().newPreset("After"));
    QVERIFY(app.editor().save());
    QCOMPARE(app.show().effectivePalette(), QString("fire"));
}

void TranceTests::skippedPresetsNeverComeByThemselves()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    const auto &all = app.library().presets();
    QVERIFY(all.size() >= 8);
    QStringList skipped;
    for (int i = 0; i < all.size(); i += 2) {
        QVERIFY(app.catalog().toggleInList("Skipped", all[i].name));
        skipped << all[i].name;
    }
    QVERIFY(app.catalog().rotation().contains(Catalog::skipped(), all[0].name));
    QVERIFY(!app.catalog().rotation().contains(Catalog::skipped(), all[1].name));

    // K on the one showing: true when it is skipped now, so the window
    // moves on; false when let back in, or when it isn't saved.
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(app.show().select(all[1].name));
    QVERIFY(app.show().toggleSkipped());
    QCOMPARE(notices.last().first().toString(), QString("Added %1 to Skipped").arg(all[1].name));
    QVERIFY(!app.show().toggleSkipped());
    QCOMPARE(notices.last().first().toString(), QString("Took %1 out of Skipped").arg(all[1].name));
    QVERIFY(!app.catalog().rotation().contains(Catalog::skipped(), all[1].name));
    QVERIFY(app.editor().newPreset("Unsaved"));
    QVERIFY(!app.show().toggleSkipped());
    QCOMPARE(notices.last().first().toString(), QString("Save Unsaved first to put it in a list"));

    QVERIFY(app.show().select(all[0].name));
    QCOMPARE(app.editor().name(), all[0].name);
    for (int i = 0; i < all.size(); ++i) {
        app.show().next();
        QVERIFY2(!skipped.contains(app.editor().name()), qPrintable(app.editor().name()));
    }
    for (int i = 0; i < all.size(); ++i) {
        app.show().previous();
        QVERIFY2(!skipped.contains(app.editor().name()), qPrintable(app.editor().name()));
    }
    for (int i = 0; i < 3 * all.size(); ++i) {
        app.show().random();
        QVERIFY2(!skipped.contains(app.editor().name()), qPrintable(app.editor().name()));
    }
    for (int i = 0; i < 10; ++i) {
        QVERIFY(app.show().mashup());
        for (const QString &part : app.show().stats().value("parts").toStringList())
            QVERIFY2(!skipped.contains(part), qPrintable(part));
    }

    // A favorite that is skipped stays out, even kept to Favorites.
    QVERIFY(app.catalog().toggleFavorite(all[0].name));
    QVERIFY(app.catalog().toggleFavorite(all[1].name));
    QVERIFY(app.catalog().toggleFavorite(all[3].name));
    app.catalog().setFilterList("Favorites");
    app.catalog().setKeepToFilter(true);
    QVERIFY(app.show().select(all[1].name));
    for (int i = 0; i < 4; ++i) {
        app.show().next();
        QVERIFY(app.editor().name() == all[1].name || app.editor().name() == all[3].name);
    }

    // Kept to Skipped itself, the changes are among the skipped.
    app.catalog().setFilterList("Skipped");
    for (int i = 0; i < 6; ++i) {
        app.show().next();
        QVERIFY2(skipped.contains(app.editor().name()), qPrintable(app.editor().name()));
    }

    // Everything skipped: the changes go on among all of them.
    app.catalog().setKeepToFilter(false);
    app.catalog().setFilterList("");
    for (int i = 1; i < all.size(); i += 2)
        QVERIFY(app.catalog().toggleInList("Skipped", all[i].name));
    QVERIFY(app.show().select(all[0].name));
    app.show().next();
    QCOMPARE(app.editor().name(), all[1].name);
}

void TranceTests::changesKeepToTheFilter()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    const auto &all = app.library().presets();
    const auto wireframes = [&] {
        QStringList names;
        for (const PresetInfo &preset : all)
            if (preset.features.contains("wireframe") && preset.features.contains("ranges"))
                names << preset.name;
        return names;
    }();
    QVERIFY(wireframes.size() >= 3);

    app.catalog().setFilterFeatures({"ranges", "wireframe", "no such feature"});
    QCOMPARE(app.catalog().filterFeatures(), QStringList({"wireframe", "ranges"}));
    QCOMPARE(app.catalog().matchCount(), int(wireframes.size()));
    QCOMPARE(app.catalog().presets()->rowCount(), int(wireframes.size()));

    // Not kept to, the filters only narrow the list.
    QVERIFY(app.show().select("Aurora"));
    app.show().next();
    QCOMPARE(app.editor().name(), all[app.library().indexOf("Aurora") + 1].name);

    // Kept to, every way of moving on stays among those that match,
    // and comes back to them from one that doesn't.
    app.catalog().setKeepToFilter(true);
    QVERIFY(app.show().select("Aurora"));
    app.show().next();
    QVERIFY2(wireframes.contains(app.editor().name()), qPrintable(app.editor().name()));
    QStringList visited;
    for (int i = 0; i < int(wireframes.size()); ++i) {
        app.show().next();
        visited << app.editor().name();
    }
    visited.sort();
    QCOMPARE(visited, wireframes);
    for (int i = 0; i < 20; ++i) {
        const QString before = app.editor().name();
        i % 2 ? app.show().previous() : app.show().random();
        QVERIFY2(wireframes.contains(app.editor().name()), qPrintable(app.editor().name()));
        QVERIFY(app.editor().name() != before);
    }

    // The filters and keeping to them are remembered.
    app.catalog().setFilterColor("blue");
    app.catalog().setFilterColor("no such color");
    QCOMPARE(app.catalog().filterColor(), QString());
    app.catalog().setFilterColor("violet");
    {
        App again(dir.path(), false);
        QCOMPARE(again.catalog().filterColor(), QString("violet"));
        QCOMPARE(again.catalog().filterFeatures(), QStringList({"wireframe", "ranges"}));
        QVERIFY(again.catalog().keepToFilter());
    }

    // When nothing matches, the changes fall back to every preset.
    app.catalog().setFilterColor("gray");
    app.catalog().setFilterFeatures({"terrain", "wireframe", "vectors"});
    QCOMPARE(app.catalog().matchCount(), 0);
    QVERIFY(app.show().select("Aurora"));
    app.show().next();
    QVERIFY(app.editor().name() != "Aurora");
    app.catalog().clearFilter();
    QVERIFY(!app.catalog().filtering());
    QCOMPARE(app.catalog().matchCount(), int(all.size()));
}

// The editor shows the preset's own palette, so one picked there is
// the one on screen; the Colors setting comes back when it closes.
void TranceTests::editorShowsThePresetsOwnPalette()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    QVERIFY(app.show().select("Terraces"));
    app.settings().setPaletteOverride("fire");
    QCOMPARE(app.show().effectivePalette(), QString("fire"));
    QSignalSpy changed(&app.show(), &Show::paletteChanged);
    app.editor().setEditing(true);
    QCOMPARE(app.show().effectivePalette(), QString());
    QVERIFY(!changed.isEmpty());
    app.editor().setParam("palette", "cobalt");
    QCOMPARE(app.show().paletteColors(), presets::paletteStops("cobalt"));
    app.editor().setEditing(false);
    QCOMPARE(app.show().effectivePalette(), QString("fire"));
}

void TranceTests::editorEditsUndoesAndSaves()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    QVERIFY(app.show().select("Skyline"));
    QVERIFY(!app.editor().dirty());
    QCOMPARE(app.editor().param("feedback.decay").toDouble(), 0.9);
    QCOMPARE(app.editor().param("feedback.zoom").toDouble(), 1.0); // the default, not set in the file
    QVERIFY(!app.editor().isSet("feedback.zoom"));

    const int compiledBefore = app.show().compiledRevision();
    app.editor().setParam("feedback.zoom", "1.02 + 0.1*bass");
    QVERIFY(app.editor().dirty());
    QCOMPARE(app.editor().param("feedback.zoom").toString(), QString("1.02 + 0.1*bass"));
    QVERIFY(app.show().compiledRevision() > compiledBefore);
    QVERIFY(app.editor().problems().isEmpty());

    // A formula with a mistake is kept and reported, while the picture
    // goes on showing the last version that worked.
    const int compiledGood = app.show().compiledRevision();
    app.editor().setParam("feedback.zoom", "1.02 + ");
    QCOMPARE(app.editor().problemAt("feedback.zoom"), QString("Unfinished expression"));
    QCOMPARE(app.show().compiledRevision(), compiledGood);

    app.editor().setParam("feedback.zoom", "1.5"); // typed numbers are stored as numbers
    QCOMPARE(app.editor().json().value("feedback").toObject().value("zoom"), QJsonValue(1.5));
    // Not "inf" or "nan", which Qt reads as numbers but a file can't hold.
    for (const QString &typed : {QString("inf"), QString("-inf"), QString("nan")}) {
        app.editor().setParam("feedback.zoom", typed);
        QCOMPARE(app.editor().json().value("feedback").toObject().value("zoom"), QJsonValue(typed));
        QVERIFY(!app.editor().problemAt("feedback.zoom").isEmpty());
    }
    app.editor().setParam("layers.0.count", 31.6);
    QCOMPARE(app.editor().param("layers.0.count").toDouble(), 32.0);
    app.editor().setParam("layers.0.peaks", false);
    QCOMPARE(app.editor().param("layers.0.peaks").toBool(), false);

    app.editor().undo();
    QCOMPARE(app.editor().param("layers.0.peaks").toBool(), true);
    app.editor().redo();
    QCOMPARE(app.editor().param("layers.0.peaks").toBool(), false);

    app.editor().resetParam("feedback.zoom");
    QVERIFY(!app.editor().isSet("feedback.zoom"));

    QSignalSpy notices(&app, &App::notice);
    QVERIFY(app.editor().save());
    QVERIFY(!app.editor().dirty());
    QVERIFY(app.editor().yours());
    QVERIFY(QFile::exists(dir.path() + "/presets/skyline.json"));
    QCOMPARE(notices.last().first().toString(), QString("Saved Skyline"));

    // The saved copy is what a fresh start finds.
    App again(dir.path(), false);
    QCOMPARE(again.editor().name(), QString("Skyline"));
    QCOMPARE(again.editor().param("layers.0.count").toDouble(), 32.0);
}

// The editor marks what has been changed since the save, down to the
// one setting, and stops marking it once it is saved or put back.
void TranceTests::editorKnowsWhatWasEdited()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    QVERIFY(app.show().select("Neon Tunnel"));
    QVERIFY(!app.editor().isEdited("feedback.decay"));
    QVERIFY(!app.editor().isEdited("feedback"));
    QVERIFY(!app.editor().isEdited("layers"));

    app.editor().setParam("feedback.decay", 0.5);
    QVERIFY(app.editor().isEdited("feedback.decay"));
    QVERIFY(app.editor().isEdited("feedback"));
    QVERIFY(!app.editor().isEdited("feedback.zoom"));
    QVERIFY(!app.editor().isEdited("post"));

    app.editor().setParam("layers.0.thickness", 9);
    QVERIFY(app.editor().isEdited("layers.0.thickness"));
    QVERIFY(app.editor().isEdited("layers.0"));
    QVERIFY(app.editor().isEdited("layers"));
    QVERIFY(!app.editor().isEdited("layers.0.color"));

    app.editor().setParam("pixel", "rot = 0.01");
    QVERIFY(app.editor().isEdited("pixel"));

    app.editor().revert();
    QVERIFY(!app.editor().isEdited("feedback.decay"));
    QVERIFY(!app.editor().isEdited("layers.0"));
    QVERIFY(!app.editor().isEdited("pixel"));

    app.editor().setParam("post.bloom", 2);
    QVERIFY(app.editor().isEdited("post.bloom"));
    QVERIFY(app.editor().save());
    QVERIFY(!app.editor().isEdited("post.bloom"));

    // A preset that was never saved has nothing to differ from.
    QVERIFY(app.editor().newPreset("Blank Slate"));
    app.editor().setParam("feedback.decay", 0.7);
    QVERIFY(!app.editor().isEdited("feedback.decay"));
}

// Where each layer went after a change, so the editor's cards keep their
// folding with their layers, through undo and redo too; a new one is -1.
void TranceTests::editorFollowsEachLayer()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QVERIFY(editor.newPreset("Scratch"));
    editor.addLayer("particles");
    editor.addLayer("bars"); // wave, particles, bars
    QSignalSpy spy(&editor, &Editor::layersRearranged);
    const auto from = [&] {
        QList<int> places;
        for (const QVariant &place : spy.last().first().toList())
            places << place.toInt();
        return places;
    };
    editor.moveLayer(2, -1); // wave, bars, particles
    QCOMPARE(from(), (QList<int>{0, 2, 1}));
    editor.duplicateLayer(0); // wave, its copy, bars, particles
    QCOMPARE(from(), (QList<int>{0, -1, 1, 2}));
    editor.removeLayer(2);
    QCOMPARE(from(), (QList<int>{0, 1, 3}));
    editor.undo();
    QCOMPARE(from(), (QList<int>{0, 1, -1, 2}));
    editor.undo();
    QCOMPARE(from(), (QList<int>{0, 2, 3}));
    editor.undo();
    QCOMPARE(from(), (QList<int>{0, 2, 1}));
    editor.redo();
    QCOMPARE(from(), (QList<int>{0, 2, 1}));
    // A layer that changed is still the one in its place: a setting's
    // change rebuilds no cards, and undoing it is followed.
    const qsizetype before = spy.count();
    editor.setParam("layers.1.color", "palette(0.5)");
    QCOMPARE(spy.count(), before);
    editor.undo();
    QCOMPARE(from(), (QList<int>{0, 1, 2}));
    // Another preset is not followed: its cards start folded.
    const qsizetype heard = spy.count();
    editor.open(Library::readFile(":/presets/aurora.json", nullptr), "Aurora", true, false, true);
    QCOMPARE(spy.count(), heard);
}

void TranceTests::editorManagesLayersAndText()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    QVERIFY(app.editor().newPreset("Scratch"));
    QVERIFY(app.editor().dirty());
    QCOMPARE(app.editor().layers().size(), 1);
    app.editor().addLayer("particles");
    app.editor().addLayer("bars");
    QCOMPARE(app.editor().layers().size(), 3);
    app.editor().moveLayer(2, -2);
    QCOMPARE(app.editor().layers().first().toMap().value("type").toString(), QString("bars"));
    app.editor().duplicateLayer(0);
    app.editor().removeLayer(3);
    QCOMPARE(app.editor().layers().size(), 3);
    QCOMPARE(app.editor().layers().at(1).toMap().value("type").toString(), QString("bars"));
    QVERIFY(app.editor().problems().isEmpty());

    QVERIFY(!app.editor().setPresetText("{ not json"));
    QVERIFY(!app.editor().problemAt("json").isEmpty());
    QCOMPARE(app.editor().layers().size(), 3);
    QVERIFY(app.editor().setPresetText(
        QString("{'name': 'Scratch', 'palette': '#000000, accent', 'layers': []}").replace('\'', '"')));
    QCOMPARE(app.editor().layers().size(), 0);
    QCOMPARE(app.editor().param("palette").toString(), QString("#000000, accent"));
    QCOMPARE(app.show().paletteColors().size(), 2);

    QVERIFY(app.editor().saveAs("Scratch Two"));
    QCOMPARE(app.editor().name(), QString("Scratch Two"));
    QVERIFY(app.editor().deletePreset(app.editor().name()));
    QVERIFY(app.library().indexOf("Scratch Two") < 0);
    QVERIFY(!app.editor().deletePreset(app.editor().name())); // back on a built-in
}

// The JSON tab's text stays while it doesn't parse, whatever else is done:
// the preset runs on, isn't saved without it, and undo takes the text back.
void TranceTests::textThatDoesNotParseIsKept()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(editor.newPreset("Typed") && editor.save());
    const QString good = editor.presetText(), bad = good.chopped(3);
    const int drawn = editor.compiledRevision();
    QVERIFY(!editor.setPresetText(bad));
    QCOMPARE(editor.presetText(), bad);
    QCOMPARE(editor.compiledRevision(), drawn);
    QVERIFY(!editor.broken() && editor.dirty());
    QVERIFY(!editor.save() && !editor.saveAs("Other"));
    QVERIFY(notices.last().first().toString().contains("mistake"));
    // The rows still work, and the text and its mistake stay.
    editor.setParam("feedback.zoom", 1.07);
    QCOMPARE(editor.presetText(), bad);
    QVERIFY(!editor.problemAt("json").isEmpty());
    // Undo takes back the text, which came last, and then the row.
    editor.undo();
    QVERIFY(editor.presetText() != bad && editor.problemAt("json").isEmpty());
    QCOMPARE(editor.param("feedback.zoom").toDouble(), 1.07);
    editor.undo();
    QCOMPARE(editor.presetText(), good);
    QVERIFY(!editor.dirty());
    // Put right, it is the preset; and neither a revert nor another preset
    // leaves any of it behind.
    QVERIFY(!editor.setPresetText(bad) && editor.setPresetText(good));
    QVERIFY(!editor.dirty() && editor.problems().isEmpty());
    QVERIFY(!editor.setPresetText(bad));
    editor.revert();
    QVERIFY(!editor.dirty() && editor.problems().isEmpty());
    QCOMPARE(editor.presetText(), good);
    QVERIFY(!editor.setPresetText(bad) && app.show().select("Aurora"));
    QVERIFY(!editor.dirty() && editor.problems().isEmpty());

    // The errors come first, for a list that shows only a few.
    QVERIFY(editor.setPresetText(R"({ "name": "Many", "frame": "zoom = 1; rot = 1; warp = 1; cx = 1; cy = 1",
        "feedback": { "zoom": 1.1, "rot": 0.1, "warp": 0.1, "cx": 0.4, "cy": 0.4 }, "post": { "bloom": "k +" }, "layers": [] })"));
    const QVariantList problems = editor.problems();
    QVERIFY(problems.size() > 4);
    QVERIFY(problems.first().toMap().value("error").toBool());
}

// Saving under a new name renames one of your presets, in place of
// leaving a copy behind; save as copies. Neither writes over another of
// yours, however its name is typed.
void TranceTests::editorRenamesAndNeverWritesOverAnother()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    const QString folder = dir.path() + "/presets/";
    const auto zoomOf = [&](const QString &name) {
        return app.library().find(name, nullptr).value("feedback").toObject().value("zoom").toDouble();
    };
    QVERIFY(app.editor().newPreset("Glow"));
    app.editor().setParam("feedback.zoom", 1.07);
    QVERIFY(app.editor().save());

    QSignalSpy notices(&app, &App::notice);
    QVERIFY(app.show().select("Neon Tunnel"));
    app.editor().setParam("name", "glow");
    QVERIFY(!app.editor().save());
    QCOMPARE(notices.last().first().toString(), QString("There is already a preset called glow"));
    QCOMPARE(zoomOf("Glow"), 1.07);
    QVERIFY(!app.editor().saveAs("GLOW"));
    QCOMPARE(zoomOf("Glow"), 1.07);

    // A built-in under a new name becomes yours, and stays itself.
    app.editor().setParam("name", "Tunnel Two");
    QVERIFY(app.editor().save());
    QVERIFY(app.editor().yours());
    QVERIFY(app.library().presets()[app.library().indexOf("Neon Tunnel")].builtin);

    app.editor().setParam("name", "Tunnel Three");
    QVERIFY(app.editor().save());
    QCOMPARE(notices.last().first().toString(), QString("Renamed Tunnel Two to Tunnel Three"));
    QVERIFY(app.library().indexOf("Tunnel Two") < 0);
    QVERIFY(!QFile::exists(folder + "tunnel-two.json"));
    QCOMPARE(app.editor().name(), QString("Tunnel Three"));
    QVERIFY(!app.editor().dirty());

    // Only the case changing keeps the file.
    const int count = int(app.library().presets().size());
    app.editor().setParam("name", "tunnel three");
    QVERIFY(app.editor().save());
    QCOMPARE(int(app.library().presets().size()), count);
    QCOMPARE(app.library().presets()[app.library().indexOf("Tunnel Three")].name, QString("tunnel three"));

    QVERIFY(app.editor().saveAs("Tunnel Copy"));
    QVERIFY(app.library().indexOf("tunnel three") >= 0);

    // Your copy of a built-in, renamed, gives the built-in back.
    QVERIFY(app.show().select("Skyline"));
    app.editor().setParam("feedback.zoom", 1.01);
    QVERIFY(app.editor().save());
    QVERIFY(app.editor().shadowsBuiltin());
    app.editor().setParam("name", "My Skyline");
    QVERIFY(app.editor().save());
    QVERIFY(app.library().presets()[app.library().indexOf("Skyline")].builtin);
    QVERIFY(app.library().indexOf("My Skyline") >= 0);

    // Deleting goes by the name asked about, not whatever shows by then.
    QVERIFY(app.editor().deletePreset("Glow"));
    QVERIFY(app.library().indexOf("Glow") < 0);
    QCOMPARE(app.editor().name(), QString("My Skyline"));
    QVERIFY(app.show().mashup());
    QVERIFY(!app.editor().deletePreset(app.editor().name()));
    QCOMPARE(notices.last().first().toString(),
             QString("%1 isn't one of your presets, so there is nothing to delete").arg(app.editor().name()));
}

// A preset pasted over one of yours in the JSON tab is another preset: saved,
// it goes beside yours, whatever it is called by then, and yours keeps its
// file and its place in the lists. Renamed in the Name box, yours is still
// renamed, also after a paste that was undone.
void TranceTests::presetPastedOverYoursLeavesItThere()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    const auto theirs = [&](const QString &name) { return QFile::exists(dir.filePath("presets/" + name + ".json")); };
    const auto paste = [&](const QString &name) {
        return editor.setPresetText(QString(R"({ "name": "%1", "layers": [ { "type": "wave" } ] })").arg(name));
    };
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(editor.newPreset("Glow") && editor.save());
    QVERIFY(app.catalog().toggleFavorite("Glow"));
    QVERIFY(paste("Friend") && editor.save());
    QCOMPARE(notices.last().first().toString(), QString("Saved Friend"));
    QCOMPARE(editor.name(), QString("Friend"));
    QVERIFY(theirs("glow") && theirs("friend"));
    const Rotation &lists = app.catalog().rotation();
    QVERIFY(lists.contains("Favorites", "Glow") && !lists.contains("Favorites", "Friend"));

    // The saved one is yours now, and renames as any other.
    editor.setParam("name", "Pal");
    QVERIFY(editor.save());
    QVERIFY(theirs("pal") && !theirs("friend"));

    // Given another name before the save, it is still the pasted one.
    QVERIFY(app.show().select("Glow") && paste("Guest"));
    editor.setParam("name", "Visitor");
    QVERIFY(editor.save());
    QVERIFY(theirs("glow") && theirs("visitor"));

    // Undone and redone, too; undone for good, a new name renames.
    QVERIFY(app.show().select("Glow") && paste("Guest"));
    editor.undo();
    editor.redo();
    QVERIFY(editor.save());
    QVERIFY(theirs("glow") && theirs("guest"));
    QVERIFY(app.show().select("Glow") && paste("Nobody"));
    editor.undo();
    editor.setParam("name", "Gleam");
    QVERIFY(editor.save());
    QVERIFY(theirs("gleam") && !theirs("glow") && !theirs("nobody"));
}

// A preset's file changed by something else while it is open here, by hand
// or by a script, isn't written over unasked: the first save says so, the
// second does it.
void TranceTests::saveMindsAFileChangedOnDisk()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    const QString path = dir.filePath("presets/mine.json");
    const auto decay = [&] { return Library::readFile(path, nullptr).value("feedback").toObject().value("decay").toDouble(); };
    const auto changeOutside = [&](double value) {
        QJsonObject preset = Library::readFile(path, nullptr);
        QJsonObject feedback = preset.value("feedback").toObject();
        feedback["decay"] = value;
        preset["feedback"] = feedback;
        write(path, QJsonDocument(preset).toJson());
    };
    QVERIFY(editor.newPreset("Mine"));
    QVERIFY(editor.save());
    // Its own saves are no change by something else.
    editor.setParam("feedback.decay", 0.5);
    QVERIFY(editor.save());

    QSignalSpy notices(&app, &App::notice);
    changeOutside(0.6);
    editor.setParam("feedback.decay", 0.7);
    QVERIFY(!editor.save());
    QVERIFY(notices.last().first().toString().contains("changed on disk"));
    QCOMPARE(decay(), 0.6);
    QVERIFY(editor.dirty());
    // Changed again meanwhile, it is said again.
    changeOutside(0.65);
    QVERIFY(!editor.save());
    QCOMPARE(decay(), 0.65);
    QVERIFY(editor.save());
    QCOMPARE(decay(), 0.7);
    QVERIFY(!editor.dirty());

    // Renamed, the file would go, so the same is asked first.
    changeOutside(0.8);
    editor.setParam("name", "Mine Two");
    QVERIFY(!editor.save());
    QCOMPARE(decay(), 0.8);
    // A copy leaves it alone, and needs no asking.
    QVERIFY(editor.saveAs("Mine Three"));
    QCOMPARE(decay(), 0.8);
    // Opened again, it is as it is on disk, and saves at once.
    QVERIFY(app.show().select("Mine"));
    editor.setParam("feedback.decay", 0.9);
    QVERIFY(editor.save());
    QCOMPARE(decay(), 0.9);
    // Gone from the disk, there is nothing to write over.
    QVERIFY(QFile::remove(path));
    editor.setParam("feedback.decay", 0.4);
    QVERIFY(editor.save());
    QCOMPARE(decay(), 0.4);
}

// `trance ~/.config/trance/presets/mine.json` is the preset Mine, not a
// stranger of the same name that can't be saved.
void TranceTests::ownPresetOpenedByItsPathIsYours()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QVERIFY(editor.newPreset("Mine"));
    QVERIFY(editor.save());
    QVERIFY(app.show().select("Aurora"));
    QVERIFY(app.show().open(dir.filePath("presets/../presets/mine.json")));
    QCOMPARE(editor.name(), QString("Mine"));
    QVERIFY(editor.yours());
    editor.setParam("feedback.decay", 0.5);
    QVERIFY(editor.save());
    QCOMPARE(Library::readFile(dir.filePath("presets/mine.json"), nullptr).value("feedback").toObject().value("decay").toDouble(),
             0.5);
    // One put there since the folder was read.
    QJsonObject late = Library::readFile(":/presets/aurora.json", nullptr);
    late["name"] = "Late";
    write(dir.filePath("presets/late.json"), QJsonDocument(late).toJson());
    QVERIFY(app.show().open(dir.filePath("presets/late.json")));
    QCOMPARE(editor.name(), QString("Late"));
    QVERIFY(editor.yours());
}

// A copy that couldn't be written leaves the preset under its own name, so
// the next save goes to its own file rather than rename it.
void TranceTests::failedSaveAsChangesNothing()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QVERIFY(editor.newPreset("Mine"));
    QVERIFY(editor.save());
    const QString text = editor.presetText();
    // A file where the folder was.
    QVERIFY(QDir(dir.path()).rename("presets", "away"));
    write(dir.filePath("presets"), "");
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(!editor.saveAs("Other"));
    QVERIFY(notices.last().first().toString().startsWith("Could not write"));
    QCOMPARE(editor.presetText(), text);
    QVERIFY(!editor.canUndo());
    QVERIFY(QFile::remove(dir.filePath("presets")) && QDir(dir.path()).rename("away", "presets"));
    app.catalog().reload();
    QVERIFY(editor.save());
    QCOMPARE(QDir(dir.filePath("presets")).entryList(QDir::Files), QStringList{"mine.json"});
    QCOMPARE(editor.name(), QString("Mine"));
}

// The steps before a Save as go along to the copy: taken back and saved, they
// are still the copy's, in its own file.
void TranceTests::undoStaysWithTheCopy()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QVERIFY(app.show().select("Aurora"));
    const QJsonValue before = editor.json().value("feedback");
    editor.setParam("feedback.decay", 0.5);
    QVERIFY(editor.saveAs("Mine"));
    QVERIFY(!editor.dirty());
    editor.undo();
    QCOMPARE(editor.json().value("feedback"), before);
    QCOMPARE(editor.json().value("name").toString(), QString("Mine"));
    QVERIFY(!editor.json().contains("author"));
    QVERIFY(editor.dirty());
    QVERIFY(editor.save());
    QCOMPARE(QDir(dir.filePath("presets")).entryList(QDir::Files), QStringList{"mine.json"});
    QCOMPARE(editor.name(), QString("Mine"));
    editor.redo();
    QCOMPARE(editor.json().value("name").toString(), QString("Mine"));
    QVERIFY(editor.json().value("feedback") != before);
}

void TranceTests::showMovesThroughPresets()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    const QString first = app.editor().name();
    app.show().next();
    const QString second = app.editor().name();
    QVERIFY(first != second);
    app.show().previous();
    QCOMPARE(app.editor().name(), first);
    app.show().random();
    QVERIFY(app.editor().name() != first);
    QVERIFY(!app.show().select("No Such Preset"));
    QCOMPARE(app.settings().cyclePalette(), QString("theme"));
    app.settings().setPaletteOverride("fire");
    QCOMPARE(app.show().paletteColors().first(), QString("#000000"));
}

// Backspace goes back through what was showing, a mash-up as it was, and
// from the start of that through the list.
void TranceTests::previousGoesBackToWhatWasShowing()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Show &show = app.show();
    const auto name = [&] { return app.editor().name(); };
    const QString first = name();
    QVERIFY(show.select("Aurora"));
    QVERIFY(show.select("Interstate"));
    QVERIFY(show.mashup());
    const QString mix = name();
    const QStringList parts = show.mashupParts();
    const QJsonObject json = app.editor().json();
    QVERIFY(show.select("Crystal"));
    // The one showing, picked again, is not something before itself.
    QVERIFY(show.select("Crystal"));

    show.previous();
    QCOMPARE(name(), mix);
    QCOMPARE(app.editor().json(), json);
    QCOMPARE(show.mashupParts(), parts);
    QVERIFY(!app.editor().dirty());
    show.previous();
    QCOMPARE(name(), QString("Interstate"));
    QVERIFY(show.mashupParts().isEmpty());
    // Moving on from there, that is what comes before.
    QVERIFY(show.select("Prism"));
    show.previous();
    QCOMPARE(name(), QString("Interstate"));
    show.previous();
    show.previous();
    QCOMPARE(name(), first);
    // Nothing is left: back through the list, one row at a time.
    const auto &rotation = app.catalog().rotation();
    for (int i = 0; i < 3; ++i) {
        const QString before = app.library().presets()[rotation.step(name(), -1)].name;
        show.previous();
        QCOMPARE(name(), before);
    }

    // Passed over: one skipped since, a new one thrown away, the secret one.
    QVERIFY(show.select("Aurora"));
    QVERIFY(show.select("Interstate"));
    QVERIFY(show.toggleSkipped());
    show.showSecret();
    QVERIFY(app.editor().secret());
    QVERIFY(app.editor().newPreset("Thrown away"));
    QVERIFY(show.select("Crystal"));
    show.previous();
    QCOMPARE(name(), QString("Aurora"));

    // A new one that was saved is gone back to, as saved.
    QVERIFY(app.editor().newPreset("Kept"));
    QVERIFY(app.editor().save());
    QVERIFY(show.select("Crystal"));
    show.previous();
    QCOMPARE(name(), QString("Kept"));
    QVERIFY(app.editor().yours());
}
