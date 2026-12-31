// Formulas, presets and the library.
#include "tests.h"

void TranceTests::formulasFollowTheUsualRules()
{
    QCOMPARE(evaluate("1 + 2 * 3"), 7.0);
    QCOMPARE(evaluate("(1 + 2) * 3"), 9.0);
    QCOMPARE(evaluate("-2 ^ 2"), -4.0);
    QCOMPARE(evaluate("2 ^ 3 ^ 2"), 512.0);
    QCOMPARE(evaluate("7 % 4"), 3.0);
    QCOMPARE(evaluate("3 > 2 ? 10 : 20"), 10.0);
    QCOMPARE(evaluate("1 < 2 && 2 < 1"), 0.0);
    QCOMPARE(evaluate("!0 + !5"), 1.0);
    QCOMPARE(evaluate("max(1, min(9, 4))"), 4.0);
    QCOMPARE(evaluate("if(above(3, 2), 5, 6)"), 5.0);
    // Two zeros have no angle: 0, as on the graphics card, whatever their signs.
    QCOMPARE(evaluate("atan2(-1*0, -1*0)"), 0.0);
    QCOMPARE(evaluate("clamp(12, 0, 1) + mix(10, 20, 0.5)"), 16.0);
    QCOMPARE(evaluate("1e2 + .5"), 100.5);
    QVERIFY(std::abs(evaluate("sin(pi / 2) + cos(0)") - 2.0) < 1e-9);
}

void TranceTests::formulasNeverProduceInfinity()
{
    QCOMPARE(evaluate("1 / 0"), 0.0);
    QCOMPARE(evaluate("5 % 0"), 0.0);
    QCOMPARE(evaluate("sqrt(-4)"), 2.0);
    QVERIFY(std::isfinite(evaluate("log(0) + exp(1000)")));
}

// choose() takes the one its number says, held to those there are, and works
// that number out once, so a random one is as likely to be any of them.
void TranceTests::chooseTakesTheNumbered()
{
    QCOMPARE(evaluate("choose(0, 5, 6, 7)"), 5.0);
    QCOMPARE(evaluate("choose(1, 5, 6, 7)"), 6.0);
    QCOMPARE(evaluate("choose(1.99, 5, 6, 7)"), 6.0);
    QCOMPARE(evaluate("choose(2, 5, 6, 7)"), 7.0);
    QCOMPARE(evaluate("choose(-3, 5, 6, 7) + choose(99, 5, 6, 7)"), 12.0);
    QCOMPARE(evaluate("choose(choose(1, 0, 2), 5, 6, choose(0, 8, 9))"), 8.0);
    QCOMPARE(parseError("choose(1, 2)"), QString("choose() takes 3 to 65 arguments, not 2"));
    QStringList many;
    for (int k = 0; k < 64; ++k)
        many << QString::number(k * 10);
    QCOMPARE(evaluate("choose(63, " + many.join(", ") + ")"), 630.0);
    QCOMPARE(parseError("choose(0, " + many.join(", ") + ", 1)"),
             QString("choose() takes 3 to 65 arguments, not 66"));
    int taken[3] = {};
    for (int k = 0; k < 3000; ++k)
        ++taken[int(evaluate("choose(rand(3), 0, 1, 2)"))];
    for (const int times : taken)
        QVERIFY2(times > 850 && times < 1150, qPrintable(QString::number(times)));
}

void TranceTests::statementsAssignAndCarryOver()
{
    expr::Vars vars;
    expr::Program program;
    QString error;
    QVERIFY2(program.parse("a = 2; b = a * 3\n// a comment\nb += 1\nc = (a +\n  b)", vars, &error), qPrintable(error));
    program.run(vars.values);
    QCOMPARE(vars.get("b"), 7.0);
    QCOMPARE(vars.get("c"), 9.0);
    // The table keeps its values between runs, which is what lets a
    // preset count beats or ease toward a target.
    program.run(vars.values);
    QCOMPARE(vars.get("c"), 9.0);
    QVERIFY(vars.undefined().isEmpty());
    QVERIFY(program.assigns(vars.find("b")));
    expr::Program reader;
    QVERIFY(reader.parse("d = a + b", vars, nullptr));
    QVERIFY(reader.assigns(vars.find("d")));
    QVERIFY(!reader.assigns(vars.find("a")));
}

void TranceTests::formulaMistakesAreExplained()
{
    QCOMPARE(parseError("1 +"), QString("Unfinished expression"));
    QCOMPARE(parseError("sine(2)"), QString("Unknown function 'sine'"));
    QCOMPARE(parseError("lerp(1, 2, 0.5)"), QString("Unknown function 'lerp'; mix(a, b, t) does the same"));
    QCOMPARE(parseError("min(1)"), QString("min() takes 2 argument(s), not 1"));
    QCOMPARE(parseError("(1 + 2"), QString("Missing ')'"));
    QCOMPARE(parseError("2 $ 3"), QString("Unexpected '$'"));
    QCOMPARE(parseError("sin = 3"), QString("'sin' is a function and can't be assigned"));
    // In code of more than one line, a mistake says its line: where the
    // parser found it, or for a statement that went on past a line break
    // (a bracket left open, an operator at the end), the line it broke
    // from, comments after it left out.
    QCOMPARE(parseError("a = 1\nb = a +* 2\nc = 3"), QString("Line 2: Unexpected '*'"));
    QCOMPARE(parseError("a = 1\n\nb = 2 $ 3"), QString("Line 3: Unexpected '$'"));
    QCOMPARE(parseError("a = 1\nb = 2 +\n\n"), QString("Line 2: Unfinished expression"));
    QCOMPARE(parseError("a = 1\nb = sin(a\nc = 2"), QString("Line 2: Missing ')' after sin("));
    QCOMPARE(parseError("a = 1 +\n// note\n"), QString("Line 1: Unfinished expression"));
    QCOMPARE(parseError("a = (1 +\n2 $ 3)"), QString("Line 2: Unexpected '$'"));
    // Too deep for the evaluator's stack is said on the statement's line.
    QString deep = "1";
    for (int i = 0; i < 50; ++i)
        deep = "min(1, " + deep + ")";
    QCOMPARE(parseError("a = 1\nb = " + deep), QString("Line 2: Expression is nested too deeply"));
    QCOMPARE(parseError("  1 +\n"), QString("Unfinished expression"));
    // Names become names in the shaders, which take only plain letters,
    // so any other is turned away here and the mistake is shown at its
    // field rather than as the driver's message about a shader.
    QCOMPARE(parseError("café = 1"), QString("Names are written with a to z, 0 to 9 and _, not 'é'"));
    const CompiledPreset accented = presets::compile(fixture("{ 'name': 'Accent', 'pixel': 'zoom = 1; café = 2' }"));
    QVERIFY(!accented.ok());
    QCOMPARE(accented.problems.first().path, QString("pixel"));
    // However far a formula goes, it is turned away before it can run
    // the parser out of stack, which once took a few hundred brackets.
    const auto repeat = [](const QString &text, int times) {
        QString out;
        for (int i = 0; i < times; ++i)
            out += text;
        return out;
    };
    QCOMPARE(parseError(repeat("(", 20000) + "1" + repeat(")", 20000)), QString("Expression is nested too deeply"));
    QCOMPARE(parseError(repeat("-", 20000) + "1"), QString("Expression is nested too deeply"));
    QCOMPARE(parseError(repeat("2^", 20000) + "1"), QString("Expression is nested too deeply"));
    QCOMPARE(parseError("x = 1" + repeat(" + 1", 200000)),
             QString("Expression is too long: at most 256 operations one after another"));
    // A chain of a ? b : c ? d : ... too, which the parser follows by
    // calling itself (E1): on a 1 MB stack, as Windows gives its main
    // thread, so a limit that only Linux's 8 MB would survive fails here.
    QString chained;
    std::unique_ptr<QThread> onWindowsStack(QThread::create([&] {
        chained = parseError(repeat("1 ? 1 : ", 100000) + "1");
    }));
    onWindowsStack->setStackSize(1 << 20);
    onWindowsStack->start();
    QVERIFY(onWindowsStack->wait(30000));
    QCOMPARE(chained, QString("Expression is too long: at most 256 operations one after another"));
    // However many statements a block holds, what it does each time it
    // runs is held too: a shorter one would have no ceiling on its cost.
    QCOMPARE(parseError(repeat("x = 1\n", 2048)), QString());
    QCOMPARE(parseError(repeat("x = 1\n", 2049)),
             QString("Too much in one block: at most 2048 numbers, names and operations"));
    QCOMPARE(parseError(repeat("x = (1 + 1) + (1 + 1)\n", 300)),
             QString("Too much in one block: at most 2048 numbers, names and operations"));
    // What the parser took before still parses; how far a chain may go
    // after that is the program's stack, as it was.
    QCOMPARE(parseError(repeat("1 ? 1 : ", 20) + "1"), QString());
    QCOMPARE(parseError(repeat("(", 60) + "1" + repeat(")", 60)), QString());
    expr::Vars vars;
    expr::Program chain;
    QVERIFY(chain.parse("x = 1" + repeat(" + 1", 255), vars, nullptr));
    std::vector<double> values(size_t(vars.size()));
    QCOMPARE(chain.run(values), 256.0);
    expr::Program program;
    QVERIFY(program.parse("x = speeed * 2", vars, nullptr));
    QCOMPARE(vars.undefined(), QStringList{"speeed"});
}

// Points worked out together come out as they would one after the other, to
// the last bit: in their lanes, and in what the last of them leaves behind.
// Every built-in preset's point code, and the ways one point leans on the
// one before it.
void TranceTests::manyPointsComeOutAsOneByOne()
{
    QRandomGenerator random(1);
    const auto number = [&random] {
        const int kind = int(random.bounded(12));
        return kind == 0 ? 0.0 : kind == 1 ? -0.0 : kind == 2 ? 1.0 : kind == 3 ? 1e12 : random.generateDouble() * 4 - 2;
    };
    const auto compare = [&](const expr::Program &program, const expr::Vars &vars, const QStringList &differ,
                             const QString &where) {
        std::vector<int> varying;
        for (const QString &name : differ)
            if (vars.find(name) >= 0)
                varying.push_back(vars.find(name));
        const expr::Plan *plan = varying.empty() ? nullptr : program.together(varying);
        if (!plan)
            return false;
        std::vector<double> alone(size_t(vars.size()));
        for (double &value : alone)
            value = number();
        std::vector<double> together = alone;
        for (const int count : {expr::Plan::Most, 1, 5}) {
            std::vector<std::vector<double>> lanes(varying.size(), std::vector<double>(size_t(count)));
            for (auto &lane : lanes)
                for (double &value : lane)
                    value = number();
            std::vector<std::vector<double>> expected = lanes;
            std::vector<double> results(size_t(count), 0.0), wanted = results;
            for (size_t k = 0; k < size_t(count); ++k) {
                for (size_t n = 0; n < varying.size(); ++n)
                    alone[size_t(varying[n])] = expected[n][k];
                wanted[k] = program.run(alone);
                for (size_t n = 0; n < varying.size(); ++n)
                    expected[n][k] = alone[size_t(varying[n])];
            }
            std::vector<double *> at;
            for (auto &lane : lanes)
                at.push_back(lane.data());
            plan->run(together, at.data(), count, results.data());
            const auto same = [](const std::vector<double> &a, const std::vector<double> &b) {
                return std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
            };
            bool agree = same(together, alone) && same(results, wanted);
            for (size_t n = 0; n < lanes.size(); ++n)
                agree = agree && same(lanes[n], expected[n]);
            if (!agree)
                QTest::qFail(qPrintable(where + QString(", %1 points").arg(count)), __FILE__, __LINE__);
        }
        return true;
    };

    const auto together = [&](const QString &code) {
        expr::Vars vars;
        expr::Program program;
        QString error;
        for (const char *name : {"x", "y", "t", "v"})
            vars.declare(name);
        return program.parse(code, vars, &error) && compare(program, vars, {"x", "y", "t", "v"}, code);
    };
    QVERIFY(together("x = x + bass; y = sin(x) * t"));
    QVERIFY(together("k = k + 1; x = x + k; j = mod(k, 7)"));      // a counter, read before and after
    QVERIFY(together("sum = sum + abs(v); y = sum / 9; w = sum")); // a running sum
    QVERIFY(together("x = 2; x = x + t; q = x; x = 0; u = q"));
    QVERIFY(together("3 + bass"));
    // Every function, and every operator, on numbers of all kinds.
    for (const QString &name : expr::functionNames())
        if (name != "rand")
            for (const QString &call : {name + "(x)", name + "(x, y)", name + "(x, y, t)"}) {
                expr::Vars vars;
                if (expr::Program().parse(call, vars, nullptr))
                    QVERIFY2(together("v = " + call + "; bass = " + QString(call).replace("(x", "(treb")), qPrintable(call));
            }
    for (const char *op : {"+", "-", "*", "/", "%", "^", "<", ">", "<=", ">=", "==", "!=", "&&", "||"})
        QVERIFY2(together(QString("v = x %1 y; t = -x %1 !bass; y = x %1 y ? v : t").arg(op)), op);
    // What needs the point before, in every shape it comes in.
    QVERIFY(together("top = max(top, v); y = sin(top); w = top*x"));            // the most so far
    QVERIFY(together("held = t < 0.5 ? v : held; y = held*2; w = held"));       // held until the next
    QVERIFY(together("y = length(x - last, v); last = x"));                     // only looked back at
    QVERIFY(together("x = x + 0.5*last; last = x"));                            // feeding itself
    QVERIFY(together("y = sum; sum = sum + v"));
    QVERIFY(together("k = k + 1; k = k*2"));
    QVERIFY(together("p = p + cos(q); q = q + sin(p)*v; y = p*q"));             // two feeding each other
    QVERIFY(together("p = p + v; y = sin(p); q = max(q, y); x = q*p; p = 2"));
    QVERIFY(together("a1 = b1; b1 = c1; c1 = v; y = a1 + b1"));                 // three points back
    QVERIFY(together("last = 3; y = other; other = last + bass"));

    // A random number for each point, which two runs can't agree on.
    {
        expr::Vars vars;
        expr::Program program;
        QString error;
        const int y = vars.declare("y");
        QVERIFY(program.parse("y = rand() + rand(2)", vars, &error));
        std::array<double, expr::Plan::Most> lane = {};
        double *const at[1] = {lane.data()};
        program.together({y})->run(vars.values, at, int(lane.size()), nullptr);
        QCOMPARE(std::set<double>(lane.begin(), lane.end()).size(), lane.size());
    }

    int all = 0;
    for (const QString &file : QDir(":/presets").entryList({"*.json"})) {
        const CompiledPreset preset = presets::compile(Library::readFile(":/presets/" + file, nullptr));
        for (const Block &layer : preset.layers)
            if (const expr::Program *code = layer.program("point")) {
                ++all;
                compare(*code, preset.vars, {"t", "i", "v", "v2", "x", "y", "z", "r", "g", "b", "a", "size"}, file);
            }
    }
    QVERIFY(all > 300);
}

void TranceTests::formulasBecomeShaderCode()
{
    expr::Vars vars;
    vars.declare("bass");
    vars.declare("zoom", 1);
    expr::Program program;
    QVERIFY(program.parse("zoom = zoom + 0.1 * sin(rad * 10) * bass; glow = zoom / 2", vars, nullptr));
    expr::GlslScope scope;
    scope.predeclare("rad");
    const QString code = program.glsl(scope, vars);
    // The first assignment reads the frame's zoom and makes a local of it...
    QVERIFY2(code.contains(QString("float l_zoom = (V[%1]+").arg(vars.find("zoom"))), qPrintable(code));
    QVERIFY2(code.contains("sin((l_rad*10.0))"), qPrintable(code));
    // ...which later statements, and the shader around them, then use.
    QVERIFY2(code.contains("float l_glow = f_div(l_zoom,2.0);"), qPrintable(code));
    QCOMPARE(scope.ref("zoom", vars), QString("l_zoom"));
    QCOMPARE(scope.ref("bass", vars), QString("V[%1]").arg(vars.find("bass")));
}

void TranceTests::everyBuiltinPresetIsClean()
{
    const Library library(QDir::tempPath() + "/trance-tests-no-such-folder");
    QVERIFY(library.presets().size() >= 25);
    for (const auto &info : library.presets()) {
        QString error;
        const QJsonObject json = library.load(library.indexOf(info.name), &error);
        QVERIFY2(!json.isEmpty(), qPrintable(info.path + ": " + error));
        const CompiledPreset compiled = presets::compile(json);
        for (const auto &problem : compiled.problems)
            QFAIL(qPrintable(info.name + ": " + problem.path + ": " + problem.message));
        QVERIFY2(!json.value("description").toString().isEmpty(), qPrintable(info.name));
        QCOMPARE(Library::slug(info.name) + ".json", QFileInfo(info.path).fileName());
    }
}

// resources.qrc names each preset by hand: one left out there would be
// missing from Trance, and every count would still agree with itself.
void TranceTests::everyPresetFileIsBuiltIn()
{
    for (const QString &folder : {QString("presets"), QString("visitors"), QString("secret")}) {
        const QStringList files =
            QDir(TRANCE_ROOT "/src/" + folder).entryList({"*.json"}, QDir::Files, QDir::Name);
        const QStringList built = QDir(":/" + folder).entryList({"*.json"}, QDir::Files, QDir::Name);
        QVERIFY2(!files.isEmpty(), qPrintable(folder));
        QCOMPARE(built, files);
    }
}

// The README's counts follow the presets and palettes as they are, and
// it asks for what Trance needs, as CMakeLists.txt does.
void TranceTests::readmeIsCurrent()
{
    QFile file(TRANCE_ROOT "/README.md");
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString readme = QString::fromUtf8(file.readAll()).simplified();
    for (const QString &needs : {QString("Qt %1 or newer").arg(requirements::qt),
                                 QString("OpenGL %1").arg(requirements::opengl),
                                 QString("Windows %1 or later").arg(requirements::windows)})
        QVERIFY2(readme.contains(needs), qPrintable("The README should say " + needs));
    QFile cmake(TRANCE_ROOT "/CMakeLists.txt");
    QVERIFY(cmake.open(QIODevice::ReadOnly));
    const QString lists = QString::fromUtf8(cmake.readAll());
    for (const QString &asks : {QString("REQUIRES %1)").arg(requirements::qt),
                                QString("VERSION_LESS %1.0)").arg(requirements::qt)})
        QVERIFY2(lists.contains(asks), qPrintable("CMakeLists.txt should say " + asks));
    const Library library(QDir::tempPath() + "/trance-tests-no-such-folder");
    const qsizetype presetCount = library.presets().size();
    QVERIFY2(readme.contains(QString("**%1 presets**").arg(presetCount)),
             qPrintable(QString("The README should say %1 presets").arg(presetCount)));
    // theme and accent are the desktop theme's, which the README names apart.
    const qsizetype paletteCount = presets::paletteNames().size() - 2;
    QVERIFY2(readme.contains(QString("one of %1 palettes").arg(paletteCount)),
             qPrintable(QString("The README should say %1 palettes").arg(paletteCount)));
    int wireframes = 0;
    for (const auto &info : library.presets())
        for (const Block &layer : presets::compile(library.load(library.indexOf(info.name))).layers)
            if (layer.type == "wireframe") {
                ++wireframes;
                break;
            }
    static const QStringList words{"", "One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine",
                                   "Ten", "Eleven", "Twelve", "Thirteen", "Fourteen", "Fifteen", "Sixteen",
                                   "Seventeen", "Eighteen", "Nineteen", "Twenty", "Twenty-one", "Twenty-two",
                                   "Twenty-three", "Twenty-four", "Twenty-five", "Twenty-six", "Twenty-seven",
                                   "Twenty-eight", "Twenty-nine", "Thirty", "Thirty-one", "Thirty-two",
                                   "Thirty-three", "Thirty-four", "Thirty-five", "Thirty-six", "Thirty-seven",
                                   "Thirty-eight", "Thirty-nine", "Forty", "Forty-one", "Forty-two",
                                   "Forty-three", "Forty-four", "Forty-five", "Forty-six", "Forty-seven",
                                   "Forty-eight", "Forty-nine", "Fifty"};
    const QString said = wireframes < words.size() ? words[wireframes] : QString::number(wireframes);
    QVERIFY2(readme.contains(said + " presets are built on it"),
             qPrintable(QString("The README should say %1 presets are built on the wireframe").arg(said)));
}

// docs/info.json is what `trance info --json` prints, for the website to
// read at any ref. Compared as JSON, so line ends Git changes don't count.
void TranceTests::infoFileIsCurrent()
{
    QFile file(TRANCE_ROOT "/docs/info.json");
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY2(QJsonDocument::fromJson(file.readAll()).object() == info(),
             "docs/info.json is out of date: build/trance info --json > docs/info.json");
}

// The Arch package says the version CMakeLists.txt does. release.yml
// checks it too, but only once a tag is pushed, after both runs passed.
void TranceTests::packageVersionIsCurrent()
{
    QFile file(TRANCE_ROOT "/pkgbuild/PKGBUILD");
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    const QRegularExpressionMatch found =
        QRegularExpression("^pkgver=(.*)$", QRegularExpression::MultilineOption).match(file.readAll());
    QVERIFY(found.hasMatch());
    QCOMPARE(found.captured(1).trimmed(), QString(TRANCE_VERSION));
}

// Every setting has a name and an explanation for the editor, and the
// manual covers every one of them by the name it has in the file.
void TranceTests::everySettingIsExplained()
{
    QFile file(":/manual.md");
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString manual = QString::fromUtf8(file.readAll());
    QStringList sections{"feedback", "post", "background"};
    sections << presets::layerTypes();
    for (const auto &section : sections) {
        for (const Field &field : presets::fields(section)) {
            const QString key = QString::fromLatin1(field.key);
            const FieldDoc doc = presets::fieldDoc(section, key);
            QVERIFY2(doc.label != key && !doc.help.isEmpty(), qPrintable(section + "." + key + " has no name"));
            QVERIFY2(manual.contains("`" + key + "`"), qPrintable("The manual leaves out " + section + "." + key));
            QVERIFY2(manual.contains(doc.label), qPrintable("The manual doesn't use the name " + doc.label));
        }
    }
    for (const auto &type : presets::layerTypes())
        QVERIFY(!presets::fieldDoc("type", type).help.isEmpty());
    for (const auto &name : presets::variableNames())
        QVERIFY2(manual.contains("`" + name + "`") || name.endsWith("_att"), qPrintable("The manual leaves out " + name));
}

// The editor shows the feedback and post settings under headings and says
// they run top to bottom: they must, in the shaders that run them. Inside a
// heading the order is free.
void TranceTests::sectionsRunInOrder()
{
    // Where a setting takes effect, when that isn't its own %name%.
    const QHash<QString, QString> at{
        {"edge", "vec3 c = texture(u_prev, uv)"}, // wrap, mirror and clamp act as the picture is read
        {"warpSpeed", "= u_warpTime"},             // the warp's clock
        {"darkenCenter", ""},                      // a pass of its own, after the feedback step
        {"mirror", "%MIRROR%"},
        {"echoFlip", "%ECHO%"},
        {"bloomThreshold", "%bloom%"}, // the glow is made before and added there
    };
    const auto group = [&](const QString &section, const QByteArray &name) {
        QStringList anchors;
        for (const Field &field : presets::fields(section))
            if (field.group == name) {
                const QString key = QString::fromLatin1(field.key);
                anchors << at.value(key, "%" + key + "%");
            }
        return anchors;
    };
    // The headings as EditorPanel.qml lays them out, with the code blocks and
    // the background where it puts them.
    const QList<std::pair<QString, QList<QStringList>>> stages{
        {presets::shaderTemplate("warp"), {group("feedback", "flow") << "%CODE%", group("feedback", "trail")}},
        {presets::shaderTemplate("composite"),
         {group("post", "fold"), group("post", "light"), group("post", "color"), {"%CODE%"}, {"%bg_intensity%"},
          group("post", "screen")}},
    };
    for (const auto &[text, sections] : stages) {
        int previous = -1;
        QString previousAnchor;
        for (const QStringList &anchors : sections) {
            QVERIFY(!anchors.isEmpty());
            int first = int(text.size()), last = -1;
            QString firstAnchor, lastAnchor;
            for (const QString &anchor : anchors) {
                const int here = anchor.isEmpty() ? int(text.size()) : int(text.indexOf(anchor));
                QVERIFY2(here >= 0, qPrintable(anchor + " is not in the shader"));
                if (here < first)
                    first = here, firstAnchor = anchor;
                if (here > last)
                    last = here, lastAnchor = anchor;
            }
            QVERIFY2(first > previous, qPrintable(firstAnchor + " runs before " + previousAnchor +
                                                  ", which is under the heading above it"));
            previous = last;
            previousAnchor = lastAnchor;
        }
    }
    // Every setting is under one of those headings, so none is left out.
    const QList<std::pair<QString, QList<QByteArray>>> headings{{"feedback", {"flow", "trail"}},
                                                                {"post", {"fold", "light", "color", "screen"}}};
    for (const auto &[section, names] : headings)
        for (const Field &field : presets::fields(section))
            QVERIFY2(names.contains(field.group), qPrintable(section + "." + field.key + " has no heading"));
}

// The manual's tables of feedback and post settings list them as the editor
// does, so a reader finds them in the same place in both.
void TranceTests::manualListsSettingsInTheEditorsOrder()
{
    QFile file(":/manual.md");
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString manual = QString::fromUtf8(file.readAll());
    const QRegularExpression name("`(\\w+)`");
    const QList<std::tuple<QString, QString, QString>> tables{{"feedback", "\n## 7.", "\n## 8."},
                                                              {"post", "\n## 11.", "\n## 12."}};
    for (const auto &[section, from, to] : tables) {
        const int start = int(manual.indexOf(from)), end = int(manual.indexOf(to));
        QVERIFY(start >= 0 && end > start);
        QStringList keys;
        for (const Field &field : presets::fields(section))
            keys << QString::fromLatin1(field.key);
        QStringList listed;
        for (const QString &line : manual.mid(start, end - start).split('\n')) {
            const QStringList cells = line.split('|');
            if (!line.startsWith("| ") || cells.size() < 3)
                continue;
            for (const auto &match : name.globalMatch(cells[2]))
                if (keys.contains(match.captured(1)))
                    listed << match.captured(1);
        }
        QCOMPARE(listed, keys);
    }
}

void TranceTests::presetProblemsPointAtTheField()
{
    const QJsonObject json = fixture(
        "{ 'name': 'Broken', 'palette': 'nope', 'glitter': 3, 'feedback': { 'zoom': '1 + basss', "
        "'edge': 'soft', 'rot': 'rad' }, 'layers': [ { 'type': 'wave', 'color': 'chartreuse', "
        "'thicknes': 2 }, { 'type': 'laser' } ], 'post': { 'bloom': 'min(1)' } } ");
    const CompiledPreset compiled = presets::compile(json);
    QVERIFY(!compiled.ok());
    QHash<QString, Problem> byPath;
    for (const auto &problem : compiled.problems)
        byPath.insert(problem.path, problem);
    QCOMPARE(byPath.value("feedback.zoom").message, QString("Unknown variable 'basss'"));
    // rad only exists per pixel; a per-frame setting can't read it.
    QCOMPARE(byPath.value("feedback.rot").message, QString("Unknown variable 'rad'"));
    QVERIFY(byPath.value("feedback.edge").message.startsWith("'soft' is not one of"));
    QVERIFY(byPath.value("layers.0.color").message.startsWith("Unknown color 'chartreuse'"));
    QVERIFY(byPath.value("layers.1.type").message.startsWith("'laser' is not a layer type"));
    QVERIFY(byPath.value("palette").message.startsWith("Unknown palette 'nope'"));
    QCOMPARE(byPath.value("post.bloom").message, QString("min() takes 2 argument(s), not 1"));
    // Misspelled settings are warnings: the preset would still run.
    QCOMPARE(byPath.value("layers.0.thicknes").error, false);
    QCOMPARE(byPath.value("glitter").error, false);
    // So is a palette that isn't there (perhaps since dropped): the
    // preset runs in the theme's colors.
    QCOMPARE(byPath.value("palette").error, false);
    QVERIFY(presets::compile(fixture("{ 'name': 'Gone', 'palette': 'lichen', 'layers': [ { 'type': 'wave' } ] }"))
                .ok());
    // A layer of no known type still counts, so the one after it is named
    // as the file numbers it.
    QStringList paths;
    for (const auto &problem : presets::compile(fixture("{ 'name': 'Skipped', 'layers': [ { 'type': 'wav' }, "
                                                        "{ 'type': 'wave', 'point': 'junk = v*2' } ] }"))
                                   .problems)
        paths << problem.path;
    QCOMPARE(paths, (QStringList{"layers.0.type", "layers.1.point"}));
}

// Outside a shape's copies, t, i and v reach only the color and the
// point code; anywhere else in a layer they are 0, so check says so.
void TranceTests::pointNamesInLayerSettingsAreWarned()
{
    const CompiledPreset compiled = presets::compile(fixture(
        "{ 'name': 'Points', 'layers': [ { 'type': 'terrain', 'alpha': '1 - 0.7*i', "
        "'color': 'palette(t + i)' }, { 'type': 'particles', 'size': 'v*2' }, "
        "{ 'type': 'shape', 'instances': 4, 'radius': '0.1*t' } ] }"));
    QVERIFY(compiled.ok());
    QHash<QString, Problem> byPath;
    for (const auto &problem : compiled.problems)
        byPath.insert(problem.path, problem);
    QVERIFY(byPath.value("layers.0.alpha").message.startsWith("'i' is always 0 here"));
    QCOMPARE(byPath.value("layers.0.alpha").error, false);
    QVERIFY(byPath.value("layers.1.size").message.startsWith("'v' is always 0 here"));
    QVERIFY(!byPath.contains("layers.0.color"));
    QVERIFY(!byPath.contains("layers.2.radius"));
}

// Away from the layers the point names hold what the last point drawn
// left, and lum is the shade code's alone, so check says so; x and y are
// the pixel and shade code's own.
void TranceTests::pointNamesOutsideLayersAreWarned()
{
    const CompiledPreset compiled = presets::compile(fixture(
        "{ 'name': 'Leftovers', 'feedback': { 'rot': '0.01*sin(t*6)' }, 'post': { 'vignette': '0.3 + 0.3*x' }, "
        "'frame': 'q = v', 'pixel': 'rot = 0.01*lum + 0.001*x', 'shade': 'r = r*q + 0.1*y', "
        "'layers': [ { 'type': 'wave' } ] }"));
    QVERIFY(compiled.ok());
    QHash<QString, QString> byPath;
    for (const auto &problem : compiled.problems)
        byPath.insert(problem.path, problem.message);
    QVERIFY(byPath.value("feedback.rot").startsWith("'t' is worked out only while a layer draws"));
    QVERIFY(byPath.value("post.vignette").startsWith("'x' is worked out only while a layer draws"));
    QVERIFY(byPath.value("frame").startsWith("'v' is worked out only while a layer draws"));
    QVERIFY(byPath.value("pixel").startsWith("'lum' is known only to the shade code"));
    QVERIFY2(!byPath.contains("shade"), qPrintable(byPath.value("shade")));
}

// Names the engine works from, set or read where it doesn't look, are said:
// music names kept in init or frame, a point name another kind of layer
// draws by, a color that only sparks have, a motion setting set too late.
// Used as the code's own scratch, or by the layer that has them, they aren't.
void TranceTests::namesSetInVainAreWarned()
{
    const auto warned = [](const char *json) {
        QStringList paths;
        const CompiledPreset compiled = presets::compile(fixture(json));
        for (const auto &problem : compiled.problems)
            paths << problem.path + " " + problem.message.section('\'', 1, 1);
        paths.sort();
        return paths;
    };
    QCOMPARE(warned("{ 'name': 'Music', 'init': 'low = 2', 'frame': 'mid = mid + dt; vol = 1', 'layers': ["
                    "{ 'type': 'wave', 'angle': 'mid + low + vol' } ] }"),
             QStringList({"frame mid", "init low"}));
    QCOMPARE(warned("{ 'name': 'Points', 'layers': [ { 'type': 'mesh', 'point': 'size = 8*v' },"
                    "{ 'type': 'bars', 'point': 'x = 0.1' }, { 'type': 'wave', 'color': 'rgb(r, g, b)' } ] }"),
             QStringList({"layers.0.point size", "layers.1.point x", "layers.2.color r"}));
    QCOMPARE(warned("{ 'name': 'Late', 'pixel': 'darkenCenter = 1; q = size; dx = 0.01*q', 'shade': 'zoom = 2; r = r*n',"
                    "'layers': [ { 'type': 'wave', 'point': 'rot = 1' } ] }"),
             QStringList({"layers.0.point rot", "pixel darkenCenter", "pixel size", "shade n", "shade zoom"}));
    QCOMPARE(warned("{ 'name': 'Fine', 'pixel': 'zoom = 1.02', 'shade': 'r = r*0.5', 'layers': ["
                    "{ 'type': 'wave', 'point': 'radius = 0.3 + v; x = radius*cos(t); size = 4' },"
                    "{ 'type': 'particles', 'color': 'rgb(r, g, b)' },"
                    "{ 'type': 'shape', 'color': 'palette(n/count)', 'code': 'radius = 0.1; r2 = 1' } ] }"),
             QStringList());
}

// Code that doesn't parse sets nothing, so the names it would have set
// were unknown wherever they are read: one mistake in frame gave four
// errors. Only its own is said until it parses.
void TranceTests::oneMistakeIsSaidOnce()
{
    const CompiledPreset compiled = presets::compile(fixture(
        "{ 'name': 'Once', 'frame': 'spin = spin + dt*(0.2 + bass_att\\nsway = sin(time)\\nglow = 0.5*bass', "
        "'feedback': { 'rot': 'sway' }, 'post': { 'bloom': 'glow' } }"));
    QCOMPARE(compiled.problems.size(), 1);
    QCOMPARE(compiled.problems[0].path, QString("frame"));
    QCOMPARE(compiled.problems[0].message, QString("Line 1: Missing ')'"));
}

// What init or frame keeps in a name the engine sets again is lost: a
// layer writes the point names for every point, and the feedback settings
// are worked out every frame, after init (ADR 17).
void TranceTests::namesTheEngineSetsAgainAreWarned()
{
    const CompiledPreset compiled = presets::compile(fixture(
        "{ 'name': 'Lost', 'init': 'cx = 0.3\nspin = 0', 'frame': 'a2 = a2 + dt\nspin = spin + dt\nzoom = 1.01', "
        "'layers': [ { 'type': 'shape', 'angle': 'a2 + spin' } ] }"));
    QVERIFY(compiled.ok());
    QStringList said;
    for (const auto &problem : compiled.problems) {
        QCOMPARE(problem.error, false);
        said << problem.path + ": " + problem.message.section(' ', 0, 0);
    }
    said.sort();
    // spin is the preset's own; zoom set in frame is the way to change a
    // feedback setting.
    QCOMPARE(said, QStringList({"frame: 'a2'", "init: 'cx'"}));
}

// A name only a layer's per-point code makes is scratch for that point:
// anything else that reads it gets what some other point left, so check
// says so. One frame also sets is the preset's own and may be carried from
// point to point; a name set before it is read is the code's own scratch.
void TranceTests::pointCodeNamesStayWithThePoint()
{
    const CompiledPreset compiled = presets::compile(fixture(
        "{ 'name': 'Scratch', 'frame': 'acc = 0', 'shade': 'r = r + 0.1*lift',"
        "  'pixel': 'lift = 0.5\ndx = 0.01*lift',"
        "  'layers': [ { 'type': 'wave', 'color': 'palette(s)', 'point': 's = t\nlift = v*0.2\ny = y + lift\nacc = acc + v\nx = x + 0.001*acc' },"
        "              { 'type': 'shape', 'radius': '0.1 + lift', 'code': 'rr = rr + 1\nangle = rr' },"
        "              { 'type': 'wave', 'point': 's = 1 - t\nx = x + 0.1*s' } ] }"));
    QVERIFY2(compiled.ok(), qPrintable(compiled.firstError()));
    QStringList said;
    for (const auto &problem : compiled.problems) {
        QCOMPARE(problem.error, false);
        said << problem.path + ": " + problem.message.section(' ', 0, 0);
    }
    said.sort();
    QCOMPARE(said, QStringList({"layers.0.color: 's'", "layers.1.code: 'rr'", "layers.1.radius: 'lift'", "shade: 'lift'"}));
}

// A box gives its setting one value and sets nothing, so no box changes
// what another reads, whatever order they run in (ADR 20).
void TranceTests::boxesSetNothing()
{
    const CompiledPreset compiled = presets::compile(fixture(
        "{ 'name': 'Boxes', 'feedback': { 'zoom': 'k = bass\n1 + k' }, 'post': { 'bloom': 'm = 1; m' },"
        "  'layers': [ { 'type': 'wave', 'alpha': 'w = 0.5; w' } ] }"));
    QStringList said;
    for (const auto &problem : compiled.problems)
        if (problem.error)
            said << problem.path + ": " + problem.message.section('.', 0, 0);
    said.sort();
    QCOMPARE(said, QStringList({"feedback.zoom: A box works out one value and sets nothing",
                                "layers.0.alpha: A box works out one value and sets nothing",
                                "post.bloom: A box works out one value and sets nothing"}));
    QVERIFY(presets::compile(fixture("{ 'name': 'Pure', 'feedback': { 'zoom': '1 + 0.02*bass' } }")).problems.isEmpty());
    // One formula: a statement before the last could only set something,
    // which is turned away above, or have its value lost.
    const CompiledPreset two = presets::compile(fixture("{ 'name': 'Two', 'post': { 'bloom': 'bass; 1' } }"));
    QCOMPARE(two.problems.size(), 1);
    QCOMPARE(two.problems.first().path + ": " + two.problems.first().message,
             QString("post.bloom: A box holds one formula. Work other values out in frame and read them here"));
    QVERIFY(two.problems.first().error);
}

// A name of the preset's own that is set and never read is dead code, most
// often a setting written in code: bloom in frame, alpha in copy code.
void TranceTests::variablesNothingReadsAreWarned()
{
    const CompiledPreset compiled = presets::compile(fixture(
        "{ 'name': 'Unread', 'init': 'ph = rand(6)\nka = 2', 'frame': 'bloom = 3\nspin = spin + dt\nangle0 = spin',"
        "  'layers': [ { 'type': 'shape', 'instances': 3, 'radius': '0.1*ka',"
        "                'code': 'x = 0.2*n\nalpha = 0.5' } ] }"));
    QVERIFY2(compiled.ok(), qPrintable(compiled.firstError()));
    QStringList said;
    for (const auto &problem : compiled.problems)
        said << problem.path + ": " + problem.message;
    said.sort();
    QCOMPARE(said.size(), 4);
    QVERIFY2(said[0] == "frame: 'angle0' is set here, but nothing reads it", qPrintable(said[0]));
    QVERIFY2(said[1].startsWith("frame: 'bloom' is set here, but nothing reads it. It is a variable of your own: "
                                "the bloom setting is set only in its box"),
             qPrintable(said[1]));
    QVERIFY2(said[2] == "init: 'ph' is set here, but nothing reads it", qPrintable(said[2]));
    QVERIFY2(said[3].startsWith("layers.0.code: 'alpha'") && said[3].endsWith("opacity is a"), qPrintable(said[3]));

    // Updating a name from itself is no use of it: the value still goes nowhere.
    const auto unread = [](const char *json) {
        QStringList names;
        for (const auto &problem : presets::compile(fixture(json)).problems)
            names << problem.message.section('\'', 1, 1);
        return names;
    };
    QCOMPARE(unread("{ 'name': 'Smooth', 'frame': 'bloom = bloom*0.9 + 0.1*bass' }"), QStringList{"bloom"});
    QCOMPARE(unread("{ 'name': 'Kept', 'frame': 'spin = spin + dt', 'pixel': 'rot = 0.01*sin(spin)' }"),
             QStringList());
}

// frame runs after the motion boxes and may start from their values; one
// that sets a setting without reading it throws its box away, which the
// box's row says, as frame is on another tab. pixel code isn't warned
// about: the box still gives the frame's value the CPU reads.
void TranceTests::frameThrowingABoxAwayIsSaidOnItsRow()
{
    const auto said = [](const char *json) {
        QStringList paths;
        for (const auto &problem : presets::compile(fixture(json)).problems)
            paths << problem.path;
        return paths;
    };
    QCOMPARE(said("{ 'name': 'Thrown', 'frame': 'zoom = 1.05', 'feedback': { 'zoom': 1.1 } }"),
             QStringList{"feedback.zoom"});
    QCOMPARE(said("{ 'name': 'Formula', 'frame': 'rot = 0.01', 'feedback': { 'rot': 'bass*0.01' } }"),
             QStringList{"feedback.rot"});
    QCOMPARE(said("{ 'name': 'Built on', 'frame': 'zoom = zoom + 0.02*bass', 'feedback': { 'zoom': 1.1 } }"),
             QStringList());
    QCOMPARE(said("{ 'name': 'Empty box', 'frame': 'zoom = 1.05' }"), QStringList());
    QCOMPARE(said("{ 'name': 'Per pixel', 'pixel': 'decay = 0.6', 'feedback': { 'decay': 0.97 } }"),
             QStringList());
    QCOMPARE(said("{ 'name': 'Switch', 'frame': 'darkenCenter = 0', 'feedback': { 'darkenCenter': true } }"),
             QStringList{"feedback.darkenCenter"});
}

// Code shares one set of names with the engine: a name the engine takes
// later takes over any preset's own variable of that name, silently, in
// files nobody here can check. So a new one has to be added on purpose.
void TranceTests::engineNamesAreDeliberate()
{
    const CompiledPreset blank = presets::compile(QJsonObject{{"name", "Blank"}});
    QStringList names;
    for (int slot = 0; slot < blank.vars.size(); ++slot)
        if (!blank.vars.name(slot).contains('.'))
            names << blank.vars.name(slot);
    names.sort();
    const QStringList known = {
        "a", "a2", "air", "air_att", "ang", "angle", "aspect", "b", "b2", "bass", "bass_att", "beat", "beats",
        "blur", "colorFade", "count", "cx", "cy", "darkenCenter", "decay", "drain", "dt", "dx", "dy", "fps", "frame", "g", "g2",
        "highmid", "highmid_att", "hueshift", "i", "lightFlow", "low", "low_att", "lowmid", "lowmid_att", "lum",
        "mid", "mid_att", "n", "pi", "presence", "presence_att", "progress", "r", "r2", "rad", "radius", "rippleFlow", "rot",
        "sharpen", "size", "sub", "sub_att", "sx", "sy", "t", "tau", "time", "travel", "treb", "treb_att", "v",
        "v2", "vol", "vol_att", "warp", "warpScale", "warpSpeed", "x", "y", "z", "zoom", "zoomexp"
    };
    for (const QString &name : names)
        QVERIFY2(known.contains(name),
                 qPrintable(QString("New engine name '%1'. A preset that already uses it as its own variable "
                                    "loses it to the engine, with no warning. Pick a name people are unlikely "
                                    "to use (ADR 17), check that no built-in assigns it, then add it here.")
                                .arg(name)));
    QCOMPARE(names, known);
}

// A key a mash-up takes from none of its presets is dropped from every
// mash-up, with nothing failing.
void TranceTests::mashupsTakeEveryPart()
{
    const presets::MashupParts &parts = presets::mashupParts();
    QStringList taken = QStringList{"name", "author", "description"};
    for (const QStringList *part : {&parts.motion, &parts.drawn, &parts.look, &parts.back})
        for (const QString &key : *part) {
            QVERIFY2(!taken.contains(key), qPrintable(key + " is in two parts"));
            taken << key;
        }
    for (const QString &key : presets::topLevelKeys())
        QVERIFY2(taken.contains(key), qPrintable(key + " is in no part of a mash-up"));
    QCOMPARE(taken.size(), presets::topLevelKeys().size());
}

// The engine reads settings by name, and a name no field has reads 0 with
// nothing said: a misspelt key would draw as if the setting were unset.
void TranceTests::engineReadsOnlySettingsThatExist()
{
    QSet<QString> keys;
    for (const QString &section : QStringList{"feedback", "post", "background"} + presets::layerTypes())
        for (const Field &field : presets::fields(section))
            keys << QString::fromLatin1(field.key);
    QFile source(TRANCE_ROOT "/src/engine.cpp");
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(source.readAll());
    static const QRegularExpression read(R"(\b(?:num|choice|color)\("(\w+)\")");
    int found = 0;
    for (auto it = read.globalMatch(text); it.hasNext(); ++found) {
        const QString key = it.next().captured(1);
        QVERIFY2(keys.contains(key), qPrintable("engine.cpp reads '" + key + "', which no setting has"));
    }
    QVERIFY(found > 50);
}

void TranceTests::presetCodeReachesTheShaders()
{
    const QJsonObject json = fixture(
        "{ 'name': 'Shaded', 'frame': 'swing = sin(time)', 'pixel': 'zoom = zoom + swing * rad', "
        "'shade': 'r = r * (1 - rad); glow = lum * swing', 'feedback': { 'edge': 'black' }, "
        "'post': { 'mirror': 'x', 'echoFlip': 'y' } } ");
    const CompiledPreset compiled = presets::compile(json);
    QVERIFY2(compiled.ok(), qPrintable(compiled.firstError()));
    const QString swing = QString("V[%1]").arg(compiled.vars.find("swing"));
    QVERIFY(compiled.warpShader.contains("float l_zoom = (V["));
    QVERIFY(compiled.warpShader.contains(swing + "*l_rad"));
    QVERIFY(compiled.warpShader.contains("float zoom = max(l_zoom, 0.01)"));
    QVERIFY(compiled.warpShader.contains("step(0.0, uv.x)"));
    QVERIFY(compiled.compositeShader.contains("l_r = (l_r*(1.0-l_rad));"));
    QVERIFY(compiled.compositeShader.contains("p.x = -abs(p.x);"));
    QVERIFY(compiled.compositeShader.contains("e.y = -e.y;"));
    QVERIFY(!compiled.warpShader.contains('%') && !compiled.compositeShader.contains('%'));
}

void TranceTests::paletteTakesNamesListsAndThemeColors()
{
    auto palette = [](const QJsonValue &value) {
        return presets::compile(QJsonObject{{"name", "P"}, {"palette", value}}).palette;
    };
    QCOMPARE(palette("fire"), presets::paletteStops("fire"));
    QCOMPARE(palette("#ff0000, accent"), (QStringList{"#ff0000", "accent"}));
    QCOMPARE(palette(QJsonArray{"#000000", "#ffffff", "red"}), (QStringList{"#000000", "#ffffff", "red"}));
    QCOMPARE(palette(QJsonValue::Undefined), presets::paletteStops("theme"));
    // Every name the docs and the T key offer is there, each named once,
    // and compiles without a problem.
    const QStringList names = presets::paletteNames();
    QCOMPARE(QSet<QString>(names.begin(), names.end()).size(), names.size());
    for (const QString &name : names) {
        QVERIFY2(presets::paletteStops(name).size() >= 2, qPrintable(name));
        const CompiledPreset compiled = presets::compile(QJsonObject{{"name", "P"}, {"palette", name}});
        QVERIFY2(compiled.problems.isEmpty(), qPrintable(name + ": " + compiled.firstError()));
    }
    QFile manual(":/manual.md");
    QVERIFY(manual.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(manual.readAll());
    for (const QString &name : names)
        QVERIFY2(text.contains("`" + name + "`"), qPrintable("The manual leaves out the palette " + name));
    ThemeColors theme{{"accent", QColor("#123456")}};
    QCOMPARE(presets::resolveColor("accent", theme).name(), QString("#123456"));
    QCOMPARE(presets::resolveColor("red", theme), presets::defaultThemeColors().value("red"));
    QCOMPARE(presets::resolveColor("#abcdef", theme).name(), QString("#abcdef"));
}

void TranceTests::librarySavesBesideTheBuiltins()
{
    QTemporaryDir dir;
    Library library(dir.path() + "/presets");
    const int builtins = library.presets().size();
    QString error;
    const QString path = library.save(presets::blank("My First"), &error);
    QCOMPARE(path, dir.path() + "/presets/my-first.json");
    QCOMPARE(library.presets().size(), builtins + 1);
    QVERIFY(!library.presets()[library.indexOf("my first")].builtin);

    // A changed built-in is saved as the user's copy and stands in for it.
    QJsonObject tunnel = library.find("Neon Tunnel", &error);
    tunnel["author"] = "Me";
    QVERIFY(!library.save(tunnel, &error).isEmpty());
    QCOMPARE(library.presets().size(), builtins + 1);
    const PresetInfo mine = library.presets()[library.indexOf("Neon Tunnel")];
    QVERIFY(!mine.builtin && mine.shadowsBuiltin);
    QCOMPARE(mine.author, QString("Me"));

    // Deleting it brings the built-in back; built-ins themselves stay.
    QVERIFY(library.remove("Neon Tunnel", &error));
    QVERIFY(library.presets()[library.indexOf("Neon Tunnel")].builtin);
    QVERIFY(!library.remove("Neon Tunnel", &error));
    QCOMPARE(error, QString("Built-in presets can't be deleted"));
}

// Names that come down to the same file name each get a file of their
// own; saving the second never writes over the first.
void TranceTests::librarySavesLookalikeNamesApart()
{
    QTemporaryDir dir;
    Library library(dir.path());
    QString error;
    const QString first = library.save(fixture("{ 'name': 'Night!', 'layers': [] }"), &error);
    const QString second = library.save(fixture("{ 'name': 'Night?', 'layers': [] }"), &error);
    QVERIFY2(!first.isEmpty() && !second.isEmpty(), qPrintable(error));
    QVERIFY(first != second);
    QVERIFY(library.indexOf("Night!") >= 0 && library.indexOf("Night?") >= 0);
    // Saving one of them again goes back to its own file.
    QCOMPARE(library.save(fixture("{ 'name': 'Night?', 'layers': [], 'palette': 'fire' }"), &error), second);
    QCOMPARE(library.find("Night!", &error).value("palette").toString(), QString());
}

// A file that couldn't be read goes by its file name. Mended and given its
// real name, it is written where it was, not beside it.
void TranceTests::aMendedFileKeepsItsPlace()
{
    QTemporaryDir dir;
    const QString path = QFileInfo(dir.filePath("neon-tide.json")).absoluteFilePath();
    write(path, "{ broken");
    Library library(dir.path());
    QString error;
    const QJsonObject mended = fixture("{ 'name': 'Neon Tide', 'layers': [] }");
    QCOMPARE(QFileInfo(library.save(mended, &error, path)).absoluteFilePath(), path);
    QCOMPARE(QDir(dir.path()).entryList({"*.json"}), QStringList{"neon-tide.json"});
    // Another's file is still left alone.
    const QString other = library.save(fixture("{ 'name': 'Neon! Tide', 'layers': [] }"), &error, dir.filePath("gone.json"));
    QVERIFY(!other.isEmpty() && QFileInfo(other).absoluteFilePath() != path);
}

// The list files presets by the palette the engine draws them with.
void TranceTests::palettesAreReadOneWay()
{
    for (const char *palette : {"' fire '", "'fire'", "['#112233', ' #445566 ']", "'#112233, #445566'"}) {
        const QJsonObject json = fixture("{ 'name': 'Test', 'layers': [], 'palette': " + QByteArray(palette) + " }");
        const CompiledPreset compiled = presets::compile(json);
        QVERIFY2(compiled.problems.isEmpty(), palette);
        QCOMPARE(compiled.palette, presets::presetPalette(json));
    }
    const CompiledPreset none = presets::compile(fixture("{ 'name': 'Test', 'layers': [], 'palette': ',' }"));
    QVERIFY(none.ok() && !none.problems.isEmpty() && !none.palette.isEmpty());
}

void TranceTests::libraryExplainsABrokenFile()
{
    QTemporaryDir dir;
    write(dir.path() + "/bad.json", "{\n  \"name\": \"Bad\",\n  oops\n}");
    QString error;
    QVERIFY(Library::readFile(dir.path() + "/bad.json", &error).isEmpty());
    QVERIFY2(error.endsWith("(line 3)"), qPrintable(error));
    QCOMPARE(Library::slug("  Ça va? Très BIEN!  "), QString("ça-va-très-bien"));
}

// A file that doesn't parse sits in the list, but the changes step past
// it: otherwise Next, which goes on from the preset showing, would land
// on it every time.
void TranceTests::rotationStepsPastABrokenFile()
{
    QTemporaryDir dir;
    QDir().mkpath(dir.path() + "/presets");
    write(dir.path() + "/presets/aurorb.json", "{ not json");
    App app(dir.path(), false);
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(app.show().select("Aurora"));
    app.show().next();
    QVERIFY(app.editor().name() != "Aurora");
    QVERIFY(app.editor().name() != "aurorb");
    app.show().previous();
    QCOMPARE(app.editor().name(), QString("Aurora"));
    QCOMPARE(notices.count(), 0);
}

// A file that goes, or breaks, while Trance runs (B9, audit 2): the
// change that reaches it says so once and steps past it, rather than
// trying it again at every tick.
void TranceTests::rotationStepsPastAFileThatChangedWhileRunning()
{
    QTemporaryDir dir;
    QDir().mkpath(dir.path() + "/presets");
    QJsonObject preset = Library::readFile(":/presets/aurora.json", nullptr);
    preset["name"] = "Aurorb";
    const QString path = dir.path() + "/presets/aurorb.json";
    write(path, QJsonDocument(preset).toJson());
    App app(dir.path(), false);
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(app.show().select("Aurora"));
    QVERIFY(QFile::remove(path));
    app.show().next();
    QCOMPARE(notices.count(), 1);
    QVERIFY(notices.last().first().toString().startsWith("Could not open Aurorb"));
    QCOMPARE(app.library().indexOf("Aurorb"), -1);
    app.show().next();
    QVERIFY(app.editor().name() != "Aurora" && app.editor().name() != "Aurorb");
    QCOMPARE(notices.count(), 1);

    // Broken now, it is listed as broken, and the changes leave it out.
    write(path, QJsonDocument(preset).toJson());
    QVERIFY(app.show().select("Aurorb"));
    write(path, "{ broken");
    QVERIFY(app.show().select("Aurora"));
    app.show().next();
    QVERIFY(app.library().presets()[app.library().indexOf("aurorb")].broken);
    app.show().previous();
    app.show().next();
    QVERIFY(app.editor().name() != "aurorb");
}

// Timed, a change that lands on a file gone since the folder was read
// says so once, and never again at every tick: that once trapped the
// rotation, telling the same error twenty times a second.
void TranceTests::timedChangeNeverSpinsOnAFailingFile()
{
    QTemporaryDir dir;
    QDir().mkpath(dir.path() + "/presets");
    QJsonObject preset = Library::readFile(":/presets/aurora.json", nullptr);
    preset["name"] = "Aurorb";
    const QString path = dir.path() + "/presets/aurorb.json";
    write(path, QJsonDocument(preset).toJson());
    App app(dir.path(), false);
    Catalog &catalog = app.catalog();
    QVERIFY(catalog.newList("Pair", "Aurora"));
    QVERIFY(catalog.toggleInList("Pair", "Aurorb"));
    catalog.setFilterList("Pair");
    catalog.setKeepToFilter(true);
    app.settings().setShuffle(false);
    QVERIFY(app.show().select("Aurora"));
    QSignalSpy notices(&app, &App::notice);
    app.settings().setCycleSeconds(1);
    QVERIFY(QFile::remove(path));
    QTRY_VERIFY_WITH_TIMEOUT(notices.count() >= 1, 5000);
    QTest::qWait(1500);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(app.editor().name(), QString("Aurora"));
}

// One that reads but doesn't compile (B11): opened by hand it opens,
// and says why the picture stayed; a timed change steps past it at
// once, and the changes leave it out until the folder is read again.
void TranceTests::presetThatDoesNotCompileIsToldAndLeftOut()
{
    QTemporaryDir dir;
    QDir().mkpath(dir.path() + "/presets");
    QJsonObject preset = Library::readFile(":/presets/aurora.json", nullptr);
    preset["name"] = "Aurorb";
    QJsonObject feedback = preset.value("feedback").toObject();
    feedback["zoom"] = "1 + basss";
    preset["feedback"] = feedback;
    write(dir.path() + "/presets/aurorb.json", QJsonDocument(preset).toJson());
    App app(dir.path(), false);
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(app.show().select("Aurora"));
    const quint64 aurora = app.show().compiled().document;
    QVERIFY(!app.show().select("Aurorb"));
    QCOMPARE(app.editor().name(), QString("Aurorb"));
    QCOMPARE(app.show().compiled().document, aurora);
    QVERIFY(notices.last().first().toString().contains("basss"));
    QVERIFY(!app.catalog().rotation().pool().contains(app.library().indexOf("Aurorb")));

    // Timed, from the one before it, the change goes on past it.
    app.catalog().reload();
    QVERIFY(app.catalog().rotation().pool().contains(app.library().indexOf("Aurorb")));
    app.settings().setShuffle(false);
    QVERIFY(app.show().select("Aurora"));
    app.settings().setCycleSeconds(1);
    QTRY_VERIFY_WITH_TIMEOUT(app.editor().name() != "Aurora", 5000);
    QVERIFY(app.editor().name() != "Aurorb");
    QVERIFY(app.show().compiled().document != aurora);
}

// Only a preset from the library is yours (B10, audit 2): a file from
// elsewhere, a mash-up or the secret preset named like one of yours is
// not that preset, so Save meets "There is already a preset called",
// and Delete, H and K never reach your file through it. Saved under a
// name that is free, it is yours from then on.
void TranceTests::onlyALibraryPresetIsYours()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QSignalSpy notices(&app, &App::notice);
    QVERIFY(editor.newPreset("Mine"));
    QVERIFY(editor.save());
    QVERIFY(editor.yours());
    const QString mine = dir.path() + "/presets/mine.json";
    const QByteArray saved = [&] {
        QFile f(mine);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }();
    QVERIFY(!saved.isEmpty());

    // A file from elsewhere, named Mine.
    QJsonObject other = Library::readFile(":/presets/aurora.json", nullptr);
    other["name"] = "Mine";
    const QString elsewhere = dir.path() + "/elsewhere.json";
    write(elsewhere, QJsonDocument(other).toJson());
    QVERIFY(app.show().open(elsewhere));
    QCOMPARE(editor.name(), QString("Mine"));
    QVERIFY(!editor.yours());
    QVERIFY(!editor.inLibrary());
    editor.setParam("feedback.decay", 0.5);
    QVERIFY(!editor.save());
    QVERIFY(notices.last().first().toString().contains("There is already a preset called Mine"));
    QVERIFY(!app.show().toggleFavorite());
    QVERIFY(notices.last().first().toString().startsWith("Save Mine first"));
    QFile file(mine);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), saved);
    file.close();

    // A mash-up named like yours is opened the same way: not from the
    // library.
    editor.open(other, "Mine", true, false, false);
    QVERIFY(!editor.yours());
    QVERIFY(!editor.save());

    // The secret preset, after a preset of yours took its name.
    QVERIFY(editor.newPreset("Night Drive"));
    QVERIFY(editor.save());
    app.show().showSecret();
    QCOMPARE(editor.name(), QString("Night Drive"));
    QVERIFY(!editor.yours());
    QVERIFY(!app.show().toggleFavorite());
    QVERIFY(QFile::exists(dir.path() + "/presets/night-drive.json"));

    // Deleting your Mine from the browser while another document of
    // that name shows deletes the file, and leaves what shows alone.
    QVERIFY(app.show().open(elsewhere));
    QVERIFY(editor.deletePreset("Mine"));
    QVERIFY(!QFile::exists(mine));
    QCOMPARE(editor.name(), QString("Mine"));

    // Saved where the name is free now, it is in the library, and yours.
    QVERIFY(editor.save());
    QVERIFY(editor.yours());
    QVERIFY(editor.inLibrary());
    QVERIFY(QFile::exists(mine));
}

// A new preset thrown away goes back to the one shown before it, not
// to the first of the library (Q2).
void TranceTests::discardedNewPresetGoesBack()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    QVERIFY(app.show().select("Borehole"));
    QVERIFY(app.editor().newPreset("Unsaved"));
    app.editor().revert();
    QVERIFY(app.editor().dirty());
    app.show().showLast();
    QCOMPARE(app.editor().name(), QString("Borehole"));
}

// A save says nothing of a new name when the name stayed, and isn't
// another preset, so the editor keeps its layer cards open (A9).
void TranceTests::saveIsNotAnotherPreset()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    Editor &editor = app.editor();
    QVERIFY(editor.newPreset("Mine"));
    QVERIFY(editor.save());
    QSignalSpy names(&editor, &Editor::nameChanged), yours(&editor, &Editor::yoursChanged),
        documents(&editor, &Editor::documentChanged);
    editor.setParam("feedback.decay", 0.5);
    documents.clear();
    QVERIFY(editor.save());
    QCOMPARE(names.count(), 0);
    QVERIFY(yours.count() >= 1);
    QCOMPARE(documents.count(), 0);
}

// A preset added since the folder was read is found when asked for by
// name, as `trance new X` and then `trance preset X` do.
void TranceTests::presetAddedWhileRunningIsFoundByName()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    QDir().mkpath(dir.path() + "/presets");
    QJsonObject preset = Library::readFile(":/presets/aurora.json", nullptr);
    preset["name"] = "Fresh";
    write(dir.path() + "/presets/fresh.json", QJsonDocument(preset).toJson());
    QVERIFY(app.show().select("Fresh"));
    QCOMPARE(app.editor().name(), QString("Fresh"));
    QVERIFY(!app.show().select("No Such Preset"));
}

// Two of the user's files with one name: the second is listed under its
// file name, and saving or deleting either reaches its own file.
void TranceTests::duplicateNamesKeepTheirOwnFiles()
{
    QTemporaryDir dir;
    QDir().mkpath(dir.path() + "/presets");
    QJsonObject preset = Library::readFile(":/presets/aurora.json", nullptr);
    preset["name"] = "Twin";
    const QByteArray text = QJsonDocument(preset).toJson();
    const QString one = dir.path() + "/presets/one.json", two = dir.path() + "/presets/two.json";
    write(one, text);
    write(two, text);
    App app(dir.path(), false);
    const auto entry = [&](const QString &name) {
        const PresetModel &rows = *app.catalog().presets();
        for (int row = 0; row < rows.rowCount(); ++row)
            if (rows.nameAt(row) == name)
                return rows.data(rows.index(row), PresetModel::Duplicate);
        return QVariant();
    };
    QVERIFY(entry("Twin").isValid());
    QVERIFY(!entry("Twin").toBool());
    QVERIFY(entry("two").toBool());

    QVERIFY(app.show().select("two"));
    QCOMPARE(app.editor().json().value("name").toString(), QString("two"));
    QVERIFY(!app.editor().dirty());
    app.editor().setParam("feedback.decay", 0.9);
    QVERIFY(app.editor().save());
    QCOMPARE(Library::readFile(one, nullptr).value("name").toString(), QString("Twin"));
    QCOMPARE(Library::readFile(two, nullptr).value("name").toString(), QString("two"));
    QVERIFY(!entry("two").toBool());

    QVERIFY(app.editor().deletePreset("two"));
    QVERIFY(!QFile::exists(two));
    QVERIFY(QFile::exists(one));
    QVERIFY(entry("Twin").isValid());
}
