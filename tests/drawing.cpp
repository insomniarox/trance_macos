// What the engine draws: every preset, wireframes, meshes, solid, check.
#include "tests.h"
#include "cover.h"

#include <QOpenGLFunctions>

// The presets go in rows of 40, so Qt Test's five-minute limit holds for
// each row, not for all of them: one function for every preset passed five
// minutes under ASan at 220 presets. Each row is a fresh engine, and the
// presets within it change one to the next, as before.
void TranceTests::engineDrawsEveryPreset_data()
{
    QTest::addColumn<int>("first");
    const int count = Library(QDir::tempPath() + "/trance-tests-no-such-folder").presets().size();
    for (int first = 0; first < count; first += 40)
        QTest::newRow(qPrintable(QString("%1-%2").arg(first + 1).arg(qMin(first + 40, count)))) << first;
}

void TranceTests::engineDrawsEveryPreset()
{
    QFETCH(int, first);
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    // What draws, in the log: Windows' software drawing ran about five times
    // slower than Linux's on runners of the same size.
    if (first == 0)
        qInfo("OpenGL: %s, %s; %d threads",
              reinterpret_cast<const char *>(context.functions()->glGetString(GL_RENDERER)),
              reinterpret_cast<const char *>(context.functions()->glGetString(GL_VERSION)), QThread::idealThreadCount());

    const Library library(QDir::tempPath() + "/trance-tests-no-such-folder");
    Analyzer analyzer;
    std::vector<float> chunk(1600 * 2);
    qint64 position = 0;
    QOpenGLFramebufferObject target(320, 200);
    Engine engine;
    engine.setTheme(presets::defaultThemeColors());
    // A second and a half of each at 30 fps, which the engine allows
    // for: at 60 the Windows runner's software GL took four minutes for
    // 132 presets, close to Qt Test's five.
    for (const auto &info : library.presets().mid(first, 40)) {
        engine.setPreset(presets::compile(library.load(library.indexOf(info.name))), 0.5);
        for (int frame = 0; frame < 45; ++frame) {
            synthesize(chunk.data(), 1600, position, 48000);
            position += 1600;
            analyzer.push(chunk.data(), 1600);
            engine.render(analyzer.analyze(1.0 / 30), 1.0 / 30, target.handle(), 320, 200);
        }
        QVERIFY2(engine.error().isEmpty(), qPrintable(info.name + ": " + engine.error()));
        // Every preset puts something on the screen within a second and a half.
        const QImage image = target.toImage();
        int lit = 0;
        for (int y = 0; y < image.height(); y += 2)
            for (int x = 0; x < image.width(); x += 2)
                lit += qGray(image.pixel(x, y)) > 24;
        QVERIFY2(lit > 40, qPrintable(info.name + " is black"));
    }
}

// max keeps the brighter of the layer and what is under it, so a layer
// drawn over and over on a picture that never fades stays its own
// color, where add burns it to white. A dark color shows only on
// darker ground.
// A preset may have 384 variables of its own however many names the engine
// has: a setting added later takes no room from it. The shaders' table
// holds both, so a preset at the limit still has to compile and draw.
void TranceTests::ownVariablesKeepTheirRoom()
{
    const auto withOwn = [](int count) {
        QStringList init;
        for (int k = 0; k < count; ++k)
            init << QString("q%1 = %2").arg(k).arg(k);
        return QJsonObject{{"name", "Own"},
                           {"init", init.join('\n')},
                           {"pixel", QString("zoom = zoom + 0.0001*q%1").arg(count - 1)},
                           {"shade", QString("r = r*(1 - 0.0001*q%1)").arg(count - 1)},
                           {"layers", QJsonArray{QJsonObject{{"type", "shape"}, {"radius", 0.5}}}}};
    };
    const CompiledPreset full = presets::compile(withOwn(presets::OwnVariables));
    QVERIFY2(full.ok(), qPrintable(full.firstError()));
    const CompiledPreset over = presets::compile(withOwn(presets::OwnVariables + 1));
    QVERIFY(!over.ok());
    QVERIFY(over.firstError().startsWith("Too many variables"));
    QCOMPARE(presets::OwnVariables, 384);

    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject target(64, 36);
    Engine engine;
    engine.setTheme(presets::defaultThemeColors());
    engine.setPreset(full, 0);
    for (int frame = 0; frame < 3; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 36);
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
}

// check says a setting past what the engine holds "draws as" the end it
// passed; this holds it to that. Each held feedback, post and background
// setting, past its end, draws the very picture it draws at the end.
void TranceTests::heldSettingsDrawAtTheirEnd()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject target(64, 36);
    const auto draw = [&](const QString &section, const QString &key, double value) {
        QJsonObject json{{"name", "Held"},
                         {"palette", "rainbow"},
                         {"background", QJsonObject{{"style", "plasma"}}},
                         {"layers", QJsonArray{QJsonObject{{"type", "shape"}, {"sides", 5}, {"radius", 0.6},
                                                           {"color", "palette(time*0.3)"}, {"alpha2", 0.5}}}}};
        QJsonObject part = json.value(section).toObject();
        part[key] = value;
        json[section] = part;
        Engine engine;
        engine.setTheme(presets::defaultThemeColors());
        engine.setPreset(presets::compile(json), 0);
        for (int frame = 0; frame < 4; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 36);
        return target.toImage();
    };
    int checked = 0;
    for (const QString &section : {QString("feedback"), QString("post"), QString("background")})
        for (const Field &field : presets::fields(section)) {
            if (field.type != Field::Number)
                continue;
            const QString key = QString::fromLatin1(field.key);
            for (const double end : {field.heldLow, field.heldHigh}) {
                if (std::isinf(end))
                    continue;
                const double past = end == field.heldLow ? end - 1 : end + 1;
                QVERIFY2(draw(section, key, past) == draw(section, key, end),
                         qPrintable(QString("%1.%2 %3 draws unlike %4").arg(section, key).arg(past).arg(end)));
                ++checked;
            }
        }
    QVERIFY(checked > 20);
}

// A textured shape shows the picture, never its own flat color: at the
// smallest texZoom its rim's texture coordinates go far below 0, and once
// part of it drew white there, the mark for "no texture".
void TranceTests::texturedShapesShowThePictureAtAnyZoom()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject target(160, 90);
    Engine engine;
    engine.setTheme(presets::defaultThemeColors());
    engine.setPreset(presets::compile(fixture(
                         "{ 'name': 'Lens', 'background': { 'style': 'plasma' }, 'feedback': { 'decay': 0 }, "
                         "'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ { 'type': 'shape', 'sides': 64, "
                         "'radius': 0.9, 'textured': true, 'texZoom': 0.2, 'color': '#ffffff', 'alpha2': 1, "
                         "'color2': '#ffffff' } ] }")),
                     0);
    for (int frame = 0; frame < 6; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 160, 90);
    const QImage image = target.toImage();
    int white = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            white += qGray(image.pixel(x, y)) > 200;
    QCOMPARE(white, 0);
}

void TranceTests::maxBlendNeverGrowsPastTheLayer()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    const auto middle = [](const char *blend, const char *second) {
        const CompiledPreset preset = presets::compile(fixture(QString(
            "{ 'feedback': { 'decay': 1 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
            "{ 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '#808080', 'alpha': 0.5, 'blend': '%1' },"
            "{ 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '%2', 'alpha': 1, 'blend': '%1' } ] }")
            .arg(blend, second).toUtf8().constData()));
        QOpenGLFramebufferObject target(64, 64);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 60; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        return qGray(target.toImage().pixel(32, 32));
    };
    // Half of mid grey, as alpha weighs it, and the darker second layer
    // shows nowhere.
    QVERIFY2(std::abs(middle("max", "#202020") - 64) <= 4, qPrintable(QString::number(middle("max", "#202020"))));
    QVERIFY(middle("add", "#202020") >= 250);
    // Over covers: the second layer is what is left.
    QVERIFY(std::abs(middle("over", "#202020") - 32) <= 4);
    // A brighter color under max takes over.
    QVERIFY(std::abs(middle("max", "#c0c0c0") - 192) <= 6);

    // Opacity past 1 is 1, on every card: it neither brightens a color
    // nor takes away what is under it.
    const CompiledPreset strong = presets::compile(fixture(
        "{ 'feedback': { 'decay': 1 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
        "{ 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '#404040', 'alpha': '3', 'blend': 'add' } ] }"));
    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setPreset(strong, 0);
    engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY2(std::abs(qGray(target.toImage().pixel(32, 32)) - 64) <= 4,
             qPrintable(QString::number(qGray(target.toImage().pixel(32, 32)))));
}

// A line's width held by check is held where it is drawn too, so a
// formula that swings past the hold draws no wider than the hold. A wave's point
// code may set each point's own width, which is held the same way.
void TranceTests::engineHoldsLineWidths()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // How many pixels down the middle a layer lights.
    const auto lit = [](const QString &layer) {
        const CompiledPreset preset = presets::compile(fixture(
            ("{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ " + layer + " ] }")
                .toUtf8().constData()));
        QOpenGLFramebufferObject target(256, 256);
        Engine engine;
        engine.setPreset(preset, 0);
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 256, 256);
        const QImage image = target.toImage();
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
            count += qGray(image.pixel(128, y)) > 64;
        return count;
    };
    const auto wave = [&](const char *thickness) {
        return lit(QString("{ 'type': 'wave', 'color': '#ffffff', 'thickness': %1 }").arg(thickness));
    };
    QVERIFY2(wave("40") < wave("80"), qPrintable(QString("%1 %2").arg(wave("40")).arg(wave("80"))));
    QCOMPARE(wave("'500 + 0*time'"), wave("80"));
    // A point code that sets size gives each point its own thickness,
    // starting from the layer's, and held the same way.
    const auto sized = [&](const char *thickness, const char *code) {
        return lit(QString("{ 'type': 'wave', 'color': '#ffffff', 'thickness': %1, 'point': '%2' }")
                       .arg(thickness, code));
    };
    QCOMPARE(sized("10", "size = size*4"), wave("40"));
    QCOMPARE(sized("40", "y = y"), wave("40"));
    QCOMPARE(sized("10", "size = 500"), wave("80"));
    QVERIFY(sized("10", "size = t < 0.6 ? 10 : 40") < wave("40"));
    const auto border = [&](const char *width) {
        return lit(QString("{ 'type': 'shape', 'alpha': 0, 'radius': 0.5, 'border': '#ffffff', "
                           "'borderAlpha': 1, 'borderWidth': %1 }").arg(width));
    };
    QVERIFY(border("20") < border("40"));
    QCOMPARE(border("'500 + 0*time'"), border("40"));
}

// A spark's color code reads r, g, b as the color drawn where it was born:
// sparks shed by a red wave with rgb(r, g, b) are red, and the same code on
// sparks born where nothing is drawn gives white.
void TranceTests::sparksTakeTheColorWhereTheyAreBorn()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // How many pixels have green in them, over a red wave and its sparks.
    const auto green = [](const char *origin, const char *color) {
        const CompiledPreset preset = presets::compile(fixture(
            QString("{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ "
                    "{ 'type': 'wave', 'color': '#ff0000', 'thickness': 4 }, "
                    "{ 'type': 'particles', 'emit': '%1', 'rate': 2000, 'count': 400, 'speed': 0, 'size': 8, "
                    "  'color': '%2', 'blend': 'over' } ] }")
                .arg(QLatin1String(origin), QLatin1String(color)).toUtf8().constData()));
        QOpenGLFramebufferObject target(256, 256);
        Engine engine;
        engine.setPreset(preset, 0);
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 256, 256);
        const QImage image = target.toImage();
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                count += qGreen(image.pixel(x, y)) > 64;
        return count;
    };
    QVERIFY(green("wave", "#ffffff") > 0);          // the sparks are there to see
    QCOMPARE(green("wave", "rgb(r, g, b)"), 0);     // and take the wave's red
    QVERIFY(green("screen", "rgb(r, g, b)") > 0);   // born where nothing is drawn: white
}

// Sparks born at a shape start at the corners of its copies, in the color
// drawn there, more of them where the copy code sets a higher v and none
// where nothing of the copy shows.
void TranceTests::sparksAreBornAtAShapesCorners()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // The green pixels left and right of the middle, and at the middle of
    // either copy: two red squares, 0 on the left and 1 on the right.
    struct Green {
        int left = 0, right = 0, inside = 0;
    };
    const auto green = [](const char *outline, const char *code, const char *color, double speed) {
        const CompiledPreset preset = presets::compile(fixture(
            QString("{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ "
                    "{ 'type': 'shape', 'sides': 4, 'instances': 2, 'x': 'n - 0.5', 'radius': 0.3, 'alpha': 0, "
                    "  'border': '#ff0000', 'borderAlpha': '%1', 'code': '%2' }, "
                    "{ 'type': 'particles', 'emit': 'shape', 'rate': 2000, 'count': 400, 'speed': %4, 'size': 6, "
                    "  'color': '%3', 'blend': 'over' } ] }")
                .arg(QLatin1String(outline), QLatin1String(code), QLatin1String(color)).arg(speed)
                .toUtf8().constData()));
        QOpenGLFramebufferObject target(256, 256);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 12; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 256, 256);
        const QImage image = target.toImage();
        Green count;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qGreen(image.pixel(x, y)) > 64) {
                    ++(x < 128 ? count.left : count.right);
                    count.inside += std::abs(y - 128) < 12 && std::abs(std::abs(x - 128) - 64) < 12;
                }
        return count;
    };
    const Green still = green("1", "", "#00ff00", 0);
    QVERIFY(still.left > 0 && still.right > 0);
    QCOMPARE(still.inside, 0);
    const Green own = green("1", "", "rgb(r, g, b)", 0); // the outline's red
    QCOMPARE(own.left + own.right, 0);
    const Green half = green("n", "", "#00ff00", 0);     // copy 0 doesn't show
    QCOMPARE(half.left, 0);
    QVERIFY(half.right > 0);
    const Green first = green("1", "v = 1 - n", "#00ff00", 0.5), second = green("1", "v = n", "#00ff00", 0.5);
    QVERIFY2(first.left > 1.5 * first.right, qPrintable(QString("%1 %2").arg(first.left).arg(first.right)));
    QVERIFY2(second.right > 1.5 * second.left, qPrintable(QString("%1 %2").arg(second.left).arg(second.right)));
}

// What doesn't show sheds no sparks, whatever hides it: the layer's opacity
// or its own code. A wave does, so that they can come from any line.
void TranceTests::onlyAWaveShedsSparksUnseen()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // The green pixels of the sparks born at a red layer.
    const auto sparks = [](const char *layer, const char *place) {
        const CompiledPreset preset = presets::compile(fixture(
            QString("{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ { %1 }, "
                    "{ 'type': 'particles', 'emit': '%2', 'rate': 2000, 'count': 400, 'speed': 0, 'size': 6, "
                    "  'color': '#00ff00', 'blend': 'over' } ] }")
                .arg(QLatin1String(layer), QLatin1String(place)).toUtf8().constData()));
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 6; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        const QImage image = target.toImage();
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                count += qGreen(image.pixel(x, y)) > 64;
        return count;
    };
    for (const auto &[type, place] : {std::pair("bars", "bars"), std::pair("wireframe", "wave"),
                                      std::pair("mesh", "wave"), std::pair("wave", "wave")}) {
        const auto with = [&, type = type, place = place](const char *alpha, const char *point) {
            const QString layer = QString("'type': '%1', 'color': '#ff0000', 'alpha': %2, 'point': '%3'")
                                      .arg(QLatin1String(type), QLatin1String(alpha), QLatin1String(point));
            return sparks(layer.toUtf8().constData(), place);
        };
        const bool wave = QLatin1String(type) == QLatin1String("wave");
        QVERIFY2(with("1", "") > 0, type);
        QVERIFY2((with("0", "") > 0) == wave, type);
        QVERIFY2((with("1", "a = 0") > 0) == wave, type);
    }
}

// The map of what is solid, by its own: a ball turned every way covers all of
// its disc, whichever way round its faces go, and hides only what is behind.
void TranceTests::coverHasNoHoles()
{
    const mesh::Geometry ball = mesh::build("sphere", 2);
    constexpr float Distance = 3, Radius = 0.6f;
    for (int turn = 0; turn < 24; ++turn) {
        const float yaw = float(turn) * 0.37f, pitch = float(turn) * 0.23f;
        const auto corner = [&](int k) {
            const float *p = &ball.place[size_t(ball.corners[size_t(k)]) * 3];
            const float x = p[0] * std::cos(yaw) + p[2] * std::sin(yaw), back = p[2] * std::cos(yaw) - p[0] * std::sin(yaw);
            const float y = p[1] * std::cos(pitch) + back * std::sin(pitch), z = back * std::cos(pitch) - p[1] * std::sin(pitch);
            const float scale = Radius * Distance / (Distance + z * Radius);
            return Cover::Corner{x * scale, y * scale, z * Radius};
        };
        Cover cover;
        QVERIFY(!cover.hides(0, 0, 100));
        for (int f = 0; f < ball.faces(); ++f) {
            const int at = ball.first[size_t(f)];
            if (f % 2)
                cover.add(corner(at), corner(at + 1), corner(at + 2), Distance);
            else
                cover.add(corner(at), corner(at + 2), corner(at + 1), Distance);
        }
        for (float r = 0; r < Radius * 0.9f; r += 0.013f)
            for (float a = 0; a < 6.28f; a += 0.1f) {
                const float x = r * std::cos(a), y = r * std::sin(a);
                QVERIFY2(cover.hides(x, y, 0), qPrintable(QString("a hole at %1, %2, turn %3").arg(x).arg(y).arg(turn)));
                QVERIFY(!cover.hides(x, y, -Radius));
            }
        QVERIFY(!cover.hides(0.8f, 0, 100));
        cover.clear();
        QVERIFY(!cover.hides(0, 0, 100));
    }
    // A face that leans away hides more on its near side than on its far one.
    Cover leaning;
    leaning.add({-0.9f, -0.9f, -1}, {-0.9f, 0.9f, -1}, {0.9f, 0, 2}, Distance);
    QVERIFY(leaning.hides(-0.85f, 0, -0.7f));
    QVERIFY(!leaning.hides(0.7f, 0, 0));
    QVERIFY(leaning.hides(0.7f, 0, 2));
}

// A change takes sparks out of one room into another that is turned another
// way. On the screen they go on the way they went.
void TranceTests::sparksFlyStraightIntoTheNextRoom()
{
    const auto room = [](float depth, float yaw, float pitch) {
        return Sparks{0, 0, 0.4f, 0.4f, 0.5f, 1, 0, 0, 100, 0, 0, 1, 0, 0, 0, 0, 0.01f, 1, depth, 0,
                      "point", "none", Brush::Turn(yaw, pitch, 0), Brush::SheetView{3, 1, 0, 0, 0, 0, 1}, 1.6f};
    };
    const Sparks flat = room(0, 0, 0), quarter = room(1.5f, 1.57f, 0), back = room(1.5f, 3.14f, 0.4f);
    const float white[3] = {1, 1, 1};
    for (const auto &[from, into] : {std::pair{&flat, &quarter}, {&flat, &back}, {&quarter, &flat}, {&back, &flat},
                                     {&quarter, &back}, {&flat, &flat}}) {
        Dice dice;
        Brush brush;
        std::vector<Sparks::Seen> seen;
        std::vector<Spark> left, came;
        for (int i = 0; i < 200; ++i)
            left.push_back(from->born({}, dice));
        // Where each is seen, frame by frame: how far it goes on the screen.
        const auto fly = [&](const Sparks &in, std::vector<Spark> &sparks) {
            std::vector<QPointF> before, gone;
            for (int frame = 0; frame < 2; ++frame) {
                in.move(sparks, 1.f / 60, 0);
                for (size_t i = 0; i < sparks.size(); ++i) {
                    in.draw(sparks[i], white, 1, 1, brush, seen);
                    const QPointF at(sparks[i].look.x, sparks[i].look.y);
                    if (frame == 0)
                        before.push_back(at);
                    else
                        gone.push_back(at - before[i]);
                }
            }
            return gone;
        };
        const std::vector<QPointF> went = fly(*from, left);
        Sparks::handOver(left, came, 1, dice);
        into->land(came, 4, dice);
        const std::vector<QPointF> goes = fly(*into, came);
        QCOMPARE(goes.size(), went.size());
        double off = 0, all = 0;
        for (size_t i = 0; i < went.size(); ++i) {
            off += std::hypot(goes[i].x() - went[i].x(), goes[i].y() - went[i].y());
            all += std::hypot(went[i].x(), went[i].y());
        }
        // What flies towards the camera or away seems to turn a little: a flat
        // preset has no such way to go.
        QVERIFY2(off < 0.2 * all, qPrintable(QString("%1 of the way is off").arg(off / all)));
    }
}

// The flight of sparks, worked out with no graphics card and no preset.
void TranceTests::sparksKeepToTheirRoom()
{
    Sparks s{0.2f, -0.1f, 0.5f, 2.f, 1.f, 6.28f, 0.5f, 0.2f, 1e6f, 0, 0.3f, 2, 0.1f, 0.4f, 0.6f, 0, 0.01f, 1, 1.5f, 0,
             "point", "bounce", Brush::Turn(0.7f, 0.4f, 0.2f), Brush::SheetView{3, 1, 0.2f, -0.1f, 0, 0, 1}, 1.6f};
    Dice dice;
    std::vector<Spark> sparks;
    for (int i = 0; i < Sparks::Run; ++i)
        sparks.push_back(s.born({}, dice));
    const Sparks::Flow still = [](float *, float *, int) {};
    for (int frame = 0; frame < 600; ++frame) {
        s.move(sparks, 1.f / 60, frame / 60.0);
        s.carry(sparks.data(), int(sparks.size()), still);
        for (const Spark &p : sparks)
            QVERIFY(std::abs(p.x) <= 1.6f && std::abs(p.y) <= 1 && std::abs(p.z) <= 1.5f);
    }
    QCOMPARE(sparks.size(), size_t(Sparks::Run));
    // A flow that moves nothing leaves each where it is, though its place goes
    // to the screen and back.
    const std::vector<Spark> before = sparks;
    s.flow = 1;
    s.carry(sparks.data(), int(sparks.size()), still);
    for (size_t i = 0; i < sparks.size(); ++i)
        QVERIFY(std::abs(sparks[i].x - before[i].x) + std::abs(sparks[i].y - before[i].y) +
                    std::abs(sparks[i].z - before[i].z) < 1e-4f);
    // A change hands over all that are left at a share of 1, up to the most.
    std::vector<Spark> left(size_t(Sparks::Most) + 500, before.front()), came;
    Sparks::handOver(left, came, 1, dice);
    QCOMPARE(came.size(), size_t(Sparks::Most));
    QCOMPARE(left.size(), size_t(500));
}

// A formula that runs away throws a mesh's corners past what a float holds.
// Such a face is left out; it used to write outside the map and crash.
void TranceTests::coverOutlivesHugeNumbers()
{
    constexpr float Endless = std::numeric_limits<float>::infinity(), Nothing = std::numeric_limits<float>::quiet_NaN();
    const float values[] = {0, -0.5f, 1, 1e8f, -3e38f, 3e38f, Endless, -Endless, Nothing};
    Cover cover;
    for (float a : values)
        for (float b : values)
            for (float c : values)
                for (float d : values)
                    for (float e : values)
                        for (float f : values)
                            cover.add({a, b, 0}, {c, d, 0.5f}, {e, f, -1}, 3);
    cover.clear();
    cover.add({-0.5f, -0.5f, 0}, {0.5f, -0.5f, 0}, {0, 0.5f, 0}, 3);
    QVERIFY(cover.hides(0, 0, 1));
    QVERIFY(!cover.hides(0, 0, -1));
}

// Sparks left in the middle of a solid ball are behind its near side: only
// with depth do they know it, and only a ball that shows and paints hides them.
void TranceTests::solidLayersHideDeepSparksBehindThem()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // The sparks are some pixels wide in a picture this small, so that the one
    // looked at is well inside them, whoever draws.
    const char *body = "";
    const auto shown = [&body](const char *ball, const char *room) {
        const CompiledPreset preset = presets::compile(fixture(
            QString("{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ "
                    "{ %3, 'color': '#ff0000', 'fill': 1, %1 }, "
                    "{ 'type': 'particles', 'rate': 2000, 'count': 100, 'speed': 0, 'size': 40, "
                    "  'color': '#00ff00', 'blend': 'over', %2 } ] }")
                .arg(QLatin1String(ball), QLatin1String(room), QLatin1String(body)).toUtf8().constData()));
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 6; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        return qGreen(target.toImage().pixel(64, 64)) > 64;
    };
    const char *const solid = "'solid': true, 'blend': 'over'";
    for (const char *const each : {"'type': 'mesh', 'shape': 'sphere'", "'type': 'wireframe', 'form': 'sphere'"}) {
        body = each;
        QVERIFY(shown(solid, "'depth': 0"));
        QVERIFY(shown(solid, "'depth': 0, 'streak': 0.1")); // at rest, a streak is a dot
        QVERIFY(!shown(solid, "'depth': 1"));
        QVERIFY(!shown(solid, "'depth': 1, 'streak': 0.1"));
        QVERIFY(shown("'solid': false, 'blend': 'over'", "'depth': 1"));
        QVERIFY(shown("'solid': true, 'blend': 'add'", "'depth': 1"));
        QVERIFY(shown("'solid': true, 'blend': 'over', 'alpha': 0", "'depth': 1"));
        // Beside the ball nothing hides them.
        QVERIFY(shown("'solid': true, 'blend': 'over', 'x': 0.9, 'radius': 0.3", "'depth': 1"));
    }
}

// Sparks sent to the right fly to the right, and away once the room is turned
// a quarter: then they stay in the middle. Born on a mesh, they start as far
// away as the corner is, so turned with it they stay on it.
void TranceTests::sparksWithDepthTurnWithTheirRoom()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // The columns from the first green pixel to the last.
    const auto columns = [](const char *layers) {
        const CompiledPreset preset = presets::compile(fixture(
            QString("{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ %1 ] }")
                .arg(QLatin1String(layers)).toUtf8().constData()));
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 30; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        const QImage image = target.toImage();
        int first = 128, last = -1;
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x)
                if (qGreen(image.pixel(x, y)) > 64) {
                    first = std::min(first, x);
                    last = std::max(last, x);
                }
        return std::pair(first, last);
    };
    const auto sent = [&](const char *room) {
        return columns(QString("{ 'type': 'particles', 'rate': 2000, 'count': 1000, 'speed': 1, 'angle': 0, "
                               "  'spread': 0, 'drag': 0, 'size': 4, 'fog': 0, 'color': '#00ff00', %1 }")
                           .arg(QLatin1String(room)).toUtf8().constData());
    };
    QVERIFY(sent("'depth': 2").second > 85);
    const auto [first, last] = sent("'depth': 2, 'yaw': 1.5708");
    QVERIFY2(first > 58 && last < 70, qPrintable(QString("%1 to %2").arg(first).arg(last)));

    const auto shed = [&](const char *turned) {
        return columns(QString("{ 'type': 'mesh', 'shape': 'sphere', 'color': '#ff0000', 'radius': 0.5, 'pitch': 0, "
                               "  'thickness': 0 }, "
                               "{ 'type': 'particles', 'emit': 'wave', 'rate': 2000, 'count': 1000, 'speed': 0, "
                               "  'size': 4, 'fog': 0, 'color': '#00ff00', 'depth': 1, %1 }")
                           .arg(QLatin1String(turned)).toUtf8().constData());
    };
    // Spun fast enough to leave the corners' places on the screen, a ball of
    // sparks is as wide as ever; sparks on a flat disc would narrow to a line.
    const auto still = shed("'yaw': 0"), spun = shed("'yaw': 'above(time, 0.4)*1.5708'");
    QVERIFY(still.second - still.first > 50);
    QVERIFY2(std::abs((spun.second - spun.first) - (still.second - still.first)) < 8,
             qPrintable(QString("%1 to %2, %3 to %4").arg(still.first).arg(still.second).arg(spun.first).arg(spun.second)));
}

// A solid wireframe paints black under its lines, so what is behind it
// (here a white layer drawn first) is hidden, in every style.
void TranceTests::solidWireframeHidesWhatIsBehindIt()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // The sheet seen from above, flat, filling the middle of the screen.
    const auto middle = [](const QString &style, bool solid) {
        const CompiledPreset preset = presets::compile(fixture(QString(
            "{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
            "{ 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '#ffffff', 'alpha': 1, 'blend': 'over' },"
            "{ 'type': 'wireframe', 'style': '%1', 'solid': %2, 'blend': 'over', 'pitch': 1.5708, 'height': 0,"
            "  'bins': 8, 'rows': 4, 'thickness': 0.5, 'width': 1, 'depth': 1, 'size': 1, 'fog': 0,"
            "  'color': '#ff0000' } ] }")
            .arg(style, solid ? "true" : "false").toUtf8().constData()));
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 4; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        // Blue, which neither the lines nor the black have.
        const QImage image = target.toImage();
        int blue = 0;
        for (int y = 48; y < 80; ++y)
            for (int x = 48; x < 80; ++x)
                blue += qBlue(image.pixel(x, y));
        return blue / 1024;
    };
    for (const QString style : {"mesh", "lines", "strands", "dots"}) {
        const int clear = middle(style, false), solid = middle(style, true);
        QVERIFY2(clear > 150 && solid < 10, qPrintable(QString("%1: %2 without solid, %3 with").arg(style).arg(clear).arg(solid)));
    }
}

// Every mesh shape closes on itself: each edge lies between two faces,
// and corners less edges plus faces is 2 for the solids, 0 for the torus.
void TranceTests::meshShapesAreClosed()
{
    for (const QString &shape : mesh::shapeNames())
        for (int detail = 1; detail <= 3; ++detail) {
            const mesh::Geometry g = mesh::build(shape, detail);
            const int edges = int(g.edges.size() / 2);
            QVERIFY2(g.count() - edges + g.faces() == (shape == "torus" ? 0 : 2),
                     qPrintable(QString("%1 at %2: %3 corners, %4 edges, %5 faces")
                                    .arg(shape).arg(detail).arg(g.count()).arg(edges).arg(g.faces())));
            for (int e = 0; e < edges; ++e)
                QVERIFY(g.faceOf[size_t(e * 2)] >= 0 && g.faceOf[size_t(e * 2 + 1)] >= 0);
            for (int k = 0; k < g.count(); ++k)
                QVERIFY(g.height[size_t(k)] >= 0 && g.height[size_t(k)] <= 1 && g.around[size_t(k)] >= 0 &&
                        g.around[size_t(k)] <= 1);
        }
    QCOMPARE(mesh::build("cube", 1).count(), 8);
    QCOMPARE(mesh::build("cube", 1).faces(), 6);
    QCOMPARE(mesh::build("octahedron", 1).faces(), 8);
    QCOMPARE(mesh::build("icosahedron", 1).faces(), 20);
    QCOMPARE(mesh::build("sphere", 3).count(), 642);
    // An unknown name is the cube, and detail is held to 1 to 3.
    QCOMPARE(mesh::build("blob", 9).count(), 8);
    QCOMPARE(mesh::build("torus", 9).count(), mesh::build("torus", 3).count());
}

// A solid cube seen face on hides the white behind it; see-through, the
// white shows between its edges.
void TranceTests::solidMeshHidesWhatIsBehindIt()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    const auto middle = [](const QString &style, bool solid) {
        const CompiledPreset preset = presets::compile(fixture(QString(
            "{ 'name': 'Mesh', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
            "{ 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '#ffffff', 'alpha': 1, 'blend': 'over' },"
            "{ 'type': 'mesh', 'shape': 'cube', 'style': '%1', 'solid': %2, 'blend': 'over', 'pitch': 0,"
            "  'yaw': 0, 'height': 0, 'radius': 1, 'thickness': 0.5, 'fog': 0, 'color': '#ff0000' } ] }")
            .arg(style, solid ? "true" : "false").toUtf8().constData()));
        if (!preset.ok())
            return -1;
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 4; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        // Blue, which neither the edges nor the black have.
        const QImage image = target.toImage();
        int blue = 0;
        for (int y = 52; y < 76; ++y)
            for (int x = 52; x < 76; ++x)
                blue += qBlue(image.pixel(x, y));
        return blue / 576;
    };
    for (const QString style : {"edges", "dots"}) {
        const int clear = middle(style, false), solid = middle(style, true);
        QVERIFY2(clear > 150 && solid < 10, qPrintable(QString("%1: %2 without solid, %3 with").arg(style).arg(clear).arg(solid)));
    }
}

// Filled, the faces of a solid mesh or wireframe take its color, the more the
// further they are turned to the light, which stands at the top left unless it
// is placed; at 0 they are black.
void TranceTests::filledFacesAreLitFromWhereTheLightIs()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // How red the picture is left and right of the middle.
    const auto sides = [](const QString &layer, double fill) {
        const CompiledPreset preset = presets::compile(fixture(QString(
            "{ 'name': 'Lit', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
            "{ %1, 'solid': true, 'fill': %2, 'blend': 'over', 'height': 0, 'radius': 0.8, 'thickness': 0.5,"
            "  'fog': 0, 'alpha': 1, 'color': '#ff0000' } ] }").arg(layer).arg(fill).toUtf8().constData()));
        if (!preset.ok())
            return std::pair(-1, -1);
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 4; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        const QImage image = target.toImage();
        int left = 0, right = 0;
        for (int y = 58; y < 70; ++y)
            for (int x = 50; x < 60; ++x) {
                left += qRed(image.pixel(x, y));
                right += qRed(image.pixel(127 - x, y));
            }
        return std::pair(left / 120, right / 120);
    };
    // A cube with an edge towards the camera, a face either side of it.
    const QString cube = "'type': 'mesh', 'shape': 'cube', 'pitch': 0, 'yaw': 0.7854";
    const auto black = sides(cube, 0), lit = sides(cube, 1), half = sides(cube, 0.5);
    QVERIFY2(black.first >= 0 && black.first < 10 && black.second < 10,
             qPrintable(QString("%1 and %2 without fill").arg(black.first).arg(black.second)));
    QVERIFY2(lit.first > 150 && lit.second > 15 && lit.first > lit.second * 2,
             qPrintable(QString("%1 left, %2 right").arg(lit.first).arg(lit.second)));
    QVERIFY(half.first < lit.first && half.first > black.first + 40);
    // A tube seen from the side is lit from its left too. Its middle faces the
    // camera, so there the two sides are only a little apart.
    const auto tube = sides("'type': 'wireframe', 'form': 'tube', 'pitch': 1.5708, 'depth': 2, 'bins': 32", 1);
    QVERIFY2(tube.first > tube.second + 20 && tube.second > 60,
             qPrintable(QString("tube: %1 left, %2 right").arg(tube.first).arg(tube.second)));
    // Placed on the other side, by a formula too, the light falls there; from
    // behind, both faces are in the shade.
    const auto moved = sides(cube + ", 'lightX': '2 + 3'", 1);
    QVERIFY2(moved.second > 150 && moved.second > moved.first * 2,
             qPrintable(QString("moved: %1 left, %2 right").arg(moved.first).arg(moved.second)));
    const auto behind = sides(cube + ", 'lightX': 0, 'lightY': 0, 'lightZ': 5", 1);
    QVERIFY2(behind.first < 60 && std::abs(behind.first - behind.second) < 10,
             qPrintable(QString("behind: %1 left, %2 right").arg(behind.first).arg(behind.second)));
    // Without Solid there are no faces to fill, and check says so.
    const CompiledPreset seeThrough = presets::compile(fixture(
        "{ 'name': 'Lit', 'layers': [ { 'type': 'mesh', 'fill': 0.5 } ] }"));
    QVERIFY(std::any_of(seeThrough.problems.begin(), seeThrough.problems.end(),
                        [](const auto &problem) { return problem.path == "layers.0.fill" && !problem.error; }));
}

// At a thickness of 0 a sheet and a mesh have no lines and no dots, solid or
// not, where a thin one would still draw them a pixel wide.
void TranceTests::thicknessZeroDrawsNoLines()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    const auto brightest = [](const QString &layer, bool solid, double thickness) {
        const CompiledPreset preset = presets::compile(fixture(QString(
            "{ 'name': 'Bare', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
            "{ %1, 'solid': %2, 'blend': 'over', 'thickness': %3, 'fog': 0, 'alpha': 1, 'color': '#ffffff' } ] }")
            .arg(layer, solid ? "true" : "false").arg(thickness).toUtf8().constData()));
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 4; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        const QImage image = target.toImage();
        int most = 0;
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x)
                most = std::max(most, qRed(image.pixel(x, y)));
        return most;
    };
    for (const QString layer : {"'type': 'wireframe', 'style': 'mesh'", "'type': 'wireframe', 'style': 'dots'",
                                "'type': 'mesh', 'style': 'edges'", "'type': 'mesh', 'style': 'dots'"})
        for (const bool solid : {false, true}) {
            const int none = brightest(layer, solid, 0), thin = brightest(layer, solid, 0.5);
            QVERIFY2(none < 10 && thin > 100, qPrintable(QString("%1, solid %2: %3 at 0, %4 at 0.5")
                                                             .arg(layer).arg(solid).arg(none).arg(thin)));
        }
}

// Copies of a mesh are the layers they stand for: each has its own place,
// turn, color and code by n, and hears a stretch of the sound of its own.
void TranceTests::meshCopiesDrawAsLayers()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    Analyzer analyzer;
    const AudioFrame frame = play(analyzer, 1.0, [](float *out, int frames, qint64 start) {
        for (int i = 0; i < frames; ++i) {
            const double at = 2 * M_PI * double(start + i) / 48000.0;
            out[i * 2] = out[i * 2 + 1] = float(0.3 * std::sin(80 * at) + 0.2 * std::sin(900 * at));
        }
    });
    // Overlapping, so the order they go on in counts too.
    const QString layer = "{ 'type': 'mesh', 'shape': 'sphere', 'detail': 1, %1 'solid': true, 'fill': 0.8, 'blend': 'over',"
                          "  'radius': 0.3, 'x': '-0.6 + 0.4*(%2)', 'yaw': 'time + (%2)', 'low': '40*pow(4, %2)',"
                          "  'high': '160*pow(4, %2)', 'thickness': '1 + (%2)', 'color': 'hsv(0.2*(%2), 1, 1)',"
                          "  'point': 'y = y + 0.05*(%2) + 0.001*count\ncount = 5' }";
    const auto draw = [&](const QStringList &layers) {
        const CompiledPreset preset = presets::compile(fixture(
            QString("{ 'name': 'Row', 'layers': [ %1 ] }").arg(layers.join(", ")).toUtf8().constData()));
        for (const Problem &problem : preset.problems)
            qWarning("%s: %s", qPrintable(problem.path), qPrintable(problem.message));
        QOpenGLFramebufferObject target(256, 144);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int k = 0; k < 20; ++k)
            engine.render(frame, 1.0 / 60, target.handle(), 256, 144);
        return target.toImage();
    };
    QStringList layers;
    for (int n = 0; n < 4; ++n)
        layers << layer.arg("", QString::number(n));
    QTest::failOnWarning();
    const QImage apart = draw(layers), together = draw({layer.arg("'instances': 4,", "n")});
    QCOMPARE(together, apart);
    QVERIFY(together != draw({layers[0]}));
}

// Two windows, each drawing the preset of the moment on a thread of its own,
// as two screens' wallpapers do. They are handed the same compiled preset,
// and what one keeps in it to draw faster the other must not see: the
// ThreadSanitizer run fails if it does.
void TranceTests::twoWindowsDrawOnePresetApart()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOffscreenSurface surfaces[2];
    for (QOffscreenSurface &surface : surfaces) {
        surface.setFormat(format);
        surface.create();
    }
    const CompiledPreset preset = presets::compile(fixture(
        "{ 'name': 'Shared', 'pixel': 'zoom = 1 + 0.01*rad', 'layers': ["
        "  { 'type': 'wave', 'color': 'palette(t)', 'point': 'y = y + 0.1*sin(9*t)' },"
        "  { 'type': 'terrain', 'color': 'hsv(t, 1, v)' },"
        "  { 'type': 'particles', 'color': 'palette(t)', 'rate': 600, 'flow': 1 },"
        "  { 'type': 'vectors', 'color': 'palette(v)' } ] }"));
    QVERIFY(preset.ok());
    // Made here in turn, as Qt makes windows, and only drawn with there.
    QOpenGLContext contexts[2];
    for (QOpenGLContext &context : contexts) {
        context.setFormat(format);
        if (!context.create())
            QSKIP("No OpenGL context here");
    }
    std::atomic<int> drawn = 0;
    std::mutex turn;
    const auto draw = [&](int window) {
        std::unique_lock lock(turn);
        QVERIFY(contexts[window].makeCurrent(&surfaces[window]));
        QOpenGLFramebufferObject target(64, 64);
        Engine engine;
        engine.setPreset(preset, 0);
        lock.unlock();
        for (int frame = 0; frame < 10; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        drawn += engine.error().isEmpty();
        lock.lock();
    };
    QThread *threads[2];
    for (int window = 0; window < 2; ++window) {
        threads[window] = QThread::create(draw, window);
        contexts[window].moveToThread(threads[window]);
        threads[window]->start();
    }
    for (QThread *thread : threads) {
        thread->wait();
        delete thread;
    }
    QCOMPARE(drawn.load(), 2);
}

// Four stripes, each a brightness choose() takes by where the pixel is, with
// the numbers below the first and past the last held to those there are.
void TranceTests::chooseIsTheSameInAShader()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setPreset(presets::compile(fixture(
        "{ 'name': 'Stripes', 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [],"
        "  'shade': 'k = x*4 + 1; r = choose(k, 0, 0.3, 0.6); g = choose(k, 0.6, 0, choose(k - 2, 0.3, 0.6)); b = 0' }")), 0);
    for (int frame = 0; frame < 3; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    const QImage image = target.toImage();
    // k is -3 at the left edge and 5 at the right one, 8 pixels to one.
    for (int x = 4; x < 64; x += 8) {
        const int k = x / 8 - 3;
        const double r = k < 1 ? 0 : k < 2 ? 0.3 : 0.6, g = k < 1 ? 0.6 : k < 2 ? 0 : k < 3 ? 0.3 : 0.6;
        const QColor color = image.pixelColor(x, 32);
        QVERIFY2(std::abs(color.redF() - r) < 0.03 && std::abs(color.greenF() - g) < 0.03,
                 qPrintable(QString("%1 at k = %2").arg(color.name()).arg(k)));
    }
}

// A mesh is pushed out where it reads the sound: seen from the side,
// with bass at the bottom, a low tone stretches it down and a high one up.
void TranceTests::meshFollowsItsPitch()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    const CompiledPreset preset = presets::compile(fixture(
        "{ 'name': 'Mesh', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
        "{ 'type': 'mesh', 'shape': 'sphere', 'map': 'height', 'pitch': 0, 'radius': 0.3, 'height': 0.5,"
        "  'fade': 3, 'thickness': 2, 'fog': 0, 'color': '#ff0000', 'blend': 'over' } ] }"));
    QVERIFY(preset.ok());
    // How far the mesh reaches above and below the middle, in rows.
    const auto reach = [&](double hz) {
        Analyzer analyzer;
        const AudioFrame frame = play(analyzer, 1.0, [hz](float *out, int frames, qint64 start) {
            for (int i = 0; i < frames; ++i)
                out[i * 2] = out[i * 2 + 1] = float(0.5 * std::sin(2 * M_PI * hz * double(start + i) / 48000.0));
        });
        QOpenGLFramebufferObject target(256, 256);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int k = 0; k < 30; ++k)
            engine.render(frame, 1.0 / 60, target.handle(), 256, 256);
        const QImage image = target.toImage();
        int top = 256, bottom = -1;
        for (int y = 0; y < 256; ++y)
            for (int x = 0; x < 256; ++x)
                if (qRed(image.pixel(x, y)) > 60) {
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
        return std::pair<int, int>{128 - top, bottom - 128};
    };
    const auto [lowUp, lowDown] = reach(80);
    const auto [highUp, highDown] = reach(4000);
    QVERIFY2(lowDown > lowUp + 8 && highUp > highDown + 8,
             qPrintable(QString("80 Hz reaches %1 up, %2 down; 4 kHz %3 up, %4 down")
                            .arg(lowUp).arg(lowDown).arg(highUp).arg(highDown)));
}

// time and frame count from when the preset started, not from when
// Trance did, and an edit of the same preset carries them on.
void TranceTests::clocksStartWithThePreset()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    // A white square that shows while the formula holds.
    const auto preset = [](const char *shows, quint64 document) {
        CompiledPreset compiled = presets::compile(fixture(QString(
            "{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
            "{ 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '#ffffff', 'alpha': '%1', 'blend': 'over' } ] }")
            .arg(shows).toUtf8().constData()));
        compiled.document = document;
        return compiled;
    };
    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    const auto shown = [&](int frames) {
        for (int frame = 0; frame < frames; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        return qGray(target.toImage().pixel(32, 32)) > 128;
    };
    const char *early = "time < 1 && frame < 60";
    engine.setPreset(preset(early, 1), 0);
    QVERIFY(shown(1));
    QVERIFY(!shown(119));
    // Another preset starts at 0, two seconds into Trance.
    engine.setPreset(preset(early, 2), 0);
    QVERIFY(shown(1));
    QVERIFY(!shown(119));
    // The same one edited carries on from two seconds.
    engine.setPreset(preset("time > 1.5 && frame > 90", 2), 0);
    QVERIFY(shown(1));
}

// Solid paints black, which only blend over does: check says so, and
// turning it on in the editor sets blend over in the same step.
void TranceTests::solidNeedsBlendOver()
{
    const auto blendWarnings = [](const char *layer) {
        QStringList paths;
        for (const auto &problem : presets::compile(fixture(
                 QString("{ 'name': 'Solid', 'layers': [ %1 ] }").arg(layer).toUtf8().constData())).problems)
            paths << problem.path + (problem.error ? " error" : "");
        return paths;
    };
    QCOMPARE(blendWarnings("{ 'type': 'wireframe', 'solid': true }"), QStringList{"layers.0.blend"});
    QCOMPARE(blendWarnings("{ 'type': 'wireframe', 'solid': true, 'blend': 'max' }"), QStringList{"layers.0.blend"});
    QCOMPARE(blendWarnings("{ 'type': 'wireframe', 'solid': 'above(bass, 1)' }"), QStringList{"layers.0.blend"});
    QVERIFY(blendWarnings("{ 'type': 'wireframe', 'solid': true, 'blend': 'over' }").isEmpty());
    QVERIFY(blendWarnings("{ 'type': 'wireframe', 'solid': false }").isEmpty());
    QCOMPARE(blendWarnings("{ 'type': 'mesh', 'solid': true }"), QStringList{"layers.0.blend"});
    QVERIFY(blendWarnings("{ 'type': 'mesh', 'solid': true, 'blend': 'over' }").isEmpty());

    QTemporaryDir dir;
    App app(dir.path(), false);
    QVERIFY(app.show().select("Whitecaps"));
    int index = -1;
    for (int k = 0; k < app.editor().layers().size() && index < 0; ++k)
        if (app.editor().layers()[k].toMap().value("type") == "wireframe")
            index = k;
    QVERIFY(index >= 0);
    const QString layer = QString("layers.%1.").arg(index);
    QCOMPARE(app.editor().param(layer + "blend").toString(), QString("add"));
    app.editor().setParam(layer + "solid", true);
    QCOMPARE(app.editor().param(layer + "blend").toString(), QString("over"));
    QVERIFY(app.editor().problems().isEmpty());
    // One step: undo takes back both.
    app.editor().undo();
    QCOMPARE(app.editor().param(layer + "solid").toBool(), false);
    QCOMPARE(app.editor().param(layer + "blend").toString(), QString("add"));
    // Turning it off leaves the blend alone, and blend away from over warns.
    app.editor().setParam(layer + "solid", true);
    app.editor().setParam(layer + "solid", false);
    QCOMPARE(app.editor().param(layer + "blend").toString(), QString("over"));
    app.editor().setParam(layer + "solid", true);
    app.editor().setParam(layer + "blend", "add");
    QCOMPARE(app.editor().problemAt(layer + "blend"), QString("Solid hides what is behind it only with blend over"));
}

// Three mistakes that ran without a word: a line that starts with an
// operator, meant to go on from the one before, is a statement of its
// own whose value is dropped; a name the pixel code sets is 0 in the
// shade code, which runs in another shader; and a section of the wrong
// kind was read as empty.
void TranceTests::checkWarnsOfCodeThatDoesNothing()
{
    const auto said = [](const char *text) {
        QStringList paths;
        for (const auto &problem : presets::compile(fixture(text)).problems)
            paths << problem.path + (problem.error ? " error" : "");
        return paths;
    };
    QCOMPARE(said("{ 'name': 'Wrap', 'frame': [ 'spin = 0.5', '  + 0.01*bass' ], 'pixel': 'rot = spin' }"),
             QStringList{"frame"});
    QCOMPARE(said("{ 'name': 'Wrap', 'frame': [ 'spin = 0.5 +', '  0.01*bass' ], 'pixel': 'rot = spin' }"),
             QStringList());
    QCOMPARE(said("{ 'name': 'Wrap', 'pixel': 'rot = 0.03*sin(rad*6)\\n - 0.01' }"), QStringList{"pixel"});
    // A formula's value is its last statement, and one before it may not
    // set anything (ADR 20).
    QCOMPARE(said("{ 'name': 'Wrap', 'feedback': { 'zoom': 'a = 0.01; 1 + a' } }"),
             QStringList{"feedback.zoom error"});
    QCOMPARE(said("{ 'name': 'Wrap', 'feedback': { 'zoom': 'bass; 1' } }"), QStringList{"feedback.zoom error"});

    QCOMPARE(said("{ 'name': 'Glow', 'pixel': 'glow = 1', 'shade': 'r = r + glow' }"), QStringList{"shade"});
    QCOMPARE(said("{ 'name': 'Glow', 'frame': 'glow = 0', 'pixel': 'glow = 1', 'shade': 'r = r + glow' }"),
             QStringList());
    // The engine's names and each shader's own are not the preset's.
    QCOMPARE(said("{ 'name': 'Glow', 'pixel': 'zoom = 1.01; rad = rad*0.5', 'shade': 'r = r*zoom*rad' }"),
             QStringList());

    QCOMPARE(said("{ 'name': 'Kinds', 'feedback': [ { 'zoom': 1.5 } ], 'post': 'bloom', 'frame': { 'a': 1 },"
                  "  'init': 42, 'pixel': [ 'zoom = 1', 3 ] }"),
             (QStringList{"feedback error", "post error", "init error", "frame error", "pixel error"}));

    // Particles born at the wave or the bars need one drawn before them.
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'particles', 'emit': 'wave' }, { 'type': 'wave' } ] }"),
             QStringList{"layers.0.emit"});
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'wave' }, { 'type': 'particles', 'emit': 'bars' } ] }"),
             QStringList{"layers.1.emit"});
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'wireframe' }, { 'type': 'particles', 'emit': 'wave' },"
                  "  { 'type': 'bars' }, { 'type': 'particles', 'emit': 'screen' } ] }"),
             QStringList());
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'mesh' }, { 'type': 'particles', 'emit': 'wave' } ] }"),
             QStringList());
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'wave' }, { 'type': 'particles', 'emit': 'shape' } ] }"),
             QStringList{"layers.1.emit"});
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'shape', 'code': 'v = bass' },"
                  "  { 'type': 'particles', 'emit': 'shape' } ] }"),
             QStringList());

    // One that never shows sheds none, unless it is a wave with opacity 0.
    for (const auto &[layer, warned] :
         {std::pair("'type': 'mesh', 'alpha': 0", true), std::pair("'type': 'wireframe', 'alpha': 0", true),
          std::pair("'type': 'wave', 'enabled': false", true), std::pair("'type': 'wave', 'alpha': 0", false),
          std::pair("'type': 'mesh', 'alpha': 'bass'", false), std::pair("'type': 'mesh', 'enabled': 'beat'", false),
          std::pair("'type': 'mesh', 'alpha': 0, 'point': 'a = v'", false),
          std::pair("'type': 'mesh', 'alpha': 0 }, { 'type': 'wave'", false)}) {
        const QStringList paths = said(QString("{ 'name': 'Sparks', 'layers': [ { %1 }, { 'type': 'particles', 'emit': 'wave' } ] }")
                                           .arg(QLatin1String(layer)).toUtf8().constData());
        QVERIFY2(paths.join(' ').contains(".emit") == warned, layer);
    }
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'shape', 'alpha': 0, 'borderAlpha': 1 },"
                  "  { 'type': 'particles', 'emit': 'shape' } ] }"),
             QStringList());

    // Their camera shows only with depth.
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'particles', 'pitch': 1 } ] }"), QStringList{"layers.0.pitch"});
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'particles', 'depth': 0, 'yaw': 'time' } ] }"),
             QStringList{"layers.0.yaw"});
    QCOMPARE(said("{ 'name': 'Sparks', 'layers': [ { 'type': 'particles', 'pitch': 1, 'depth': 'bass' } ] }"),
             QStringList());
}

// Where the engine holds a setting to a range, a number past it draws
// as the end it passed, so check says so; a formula may swing past.
// The editor's ranges are not such limits: a built-in may go past them.
void TranceTests::checkWarnsWhereTheEngineHoldsAValue()
{
    const CompiledPreset held = presets::compile(fixture(
        "{ 'name': 'Held', 'feedback': { 'decay': 1.2, 'zoom': 0, 'rot': 5 },"
        "  'layers': [ { 'type': 'wave', 'samples': 9999 }, { 'type': 'particles', 'y': 1.2, 'size': 61 },"
        "              { 'type': 'terrain', 'speed': -18 }, { 'type': 'wireframe', 'speed': -1 },"
        "              { 'type': 'shape', 'borderWidth': 40 }, { 'type': 'vectors', 'thickness': 25 } ] }"));
    QVERIFY(held.ok());
    QStringList paths;
    for (const auto &problem : held.problems) {
        QVERIFY(!problem.error);
        paths << problem.path;
    }
    // A speed that went back would bring rows from behind the camera.
    // A line's width and a dot's size past twice the editor's top would
    // have no ceiling on what they cost.
    QCOMPARE(paths, (QStringList{"feedback.zoom", "feedback.decay", "layers.0.samples", "layers.1.size",
                                 "layers.2.speed", "layers.3.speed", "layers.5.thickness"}));
    QCOMPARE(held.problems.at(paths.indexOf("feedback.decay")).message, QString("Held to 0 to 1, so 1.2 draws as 1"));
    QVERIFY(presets::compile(fixture("{ 'name': 'Swing', 'feedback': { 'decay': '0.9 + 0.2*beat' } }"))
                .problems.isEmpty());

    // The built-ins keep to what the engine draws.
    const Library library(QDir::tempPath() + "/trance-tests-no-such-folder");
    for (const auto &info : library.presets()) {
        const CompiledPreset preset = presets::compile(library.load(library.indexOf(info.name)));
        for (const auto &problem : preset.problems)
            QVERIFY2(!problem.message.startsWith("Held"), qPrintable(info.name + ": " + problem.path));
    }
    for (const QJsonObject &visitor : Library::visitors())
        for (const auto &problem : presets::compile(visitor).problems)
            QVERIFY2(!problem.message.startsWith("Held"), qPrintable(problem.path));
}

// The overlay's live line: the settings a formula or frame code drives,
// as worked out for the last frame, in the editor's order. A number is not
// driven; anything typed as a formula is, as the editor counts it, even a
// sum. Frame code can't set a post setting, whose own formula runs after it.
void TranceTests::engineReportsTheSettingsInEffect()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setPreset(presets::compile(fixture("{ 'name': 'Live', 'init': 'seen = 3; still = 8',"
                                              " 'frame': 'zoom = 1.05; seen += 1; half = seen / 2',"
                                              " 'feedback': { 'decay': '0.5 + 0.25 * min(1, time * 1000)',"
                                              " 'rot': 0.01, 'warp': '0.5 + 0.25' },"
                                              " 'post': { 'bloom': '1.5 + vol' },"
                                              " 'background': { 'style': 'plasma', 'speed': '2 + vol' } }")),
                     0);
    engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    const QVariantMap live = engine.liveSettings();
    QStringList names;
    QList<double> values;
    for (const QVariant &item : live.value("driven").toList()) {
        names << item.toMap().value("name").toString();
        values << item.toMap().value("value").toDouble();
    }
    QStringList expected;
    for (const QString &section : QStringList{"feedback", "post"})
        for (const Field &field : presets::fields(section))
            if (QStringList{"decay", "zoom", "warp", "bloom"}.contains(QString(field.key)))
                expected << (section == "post" ? "post." : "") + QString(field.key);
    expected << "bg.speed";
    QCOMPARE(names, expected);
    QCOMPARE(values.value(names.indexOf("decay")), 0.75);
    QCOMPARE(values.value(names.indexOf("zoom")), 1.05);
    QCOMPARE(values.value(names.indexOf("warp")), 0.75);
    QCOMPARE(values.value(names.indexOf("post.bloom")), 1.5);
    QCOMPARE(values.value(names.indexOf("bg.speed")), 2.0);
    // What frame code works out of its own, and not what only init sets or
    // what is a setting of the engine's.
    const auto own = [](const QVariantMap &from) {
        QStringList all;
        for (const QVariant &item : from.value("own").toList())
            all << item.toMap().value("name").toString() + " " + item.toMap().value("value").toString();
        all.sort();
        return all;
    };
    QCOMPARE(own(live), (QStringList{"half 2", "seen 4"}));
    QCOMPARE(live.value("frame").toInt(), 1);
    QCOMPARE(live.value("time").toDouble(), 1.0 / 60);
    // Nothing costly runs, and the buffers are counted: two pictures and a
    // third for a change, at eight bytes a pixel or four, and the rest.
    QCOMPARE(engine.passes().value("ripples").toBool(), false);
    QCOMPARE(engine.passes().value("softCopy").toBool(), false);
    QCOMPARE(engine.passes().value("change").toBool(), false);
    QVERIFY(engine.passes().value("bloomLevels").toInt() >= 1);
    QVERIFY(engine.bufferBytes() > 64 * 64 * 3 * (engine.wideBuffers() ? 8 : 4));
    QCOMPARE(live.value("pixelCode").toBool(), false);

    engine.setPreset(presets::compile(fixture("{ 'name': 'Still', 'pixel': 'dx = 0.01' }")), 0);
    engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY(engine.liveSettings().value("driven").toList().isEmpty());
    QCOMPARE(engine.liveSettings().value("pixelCode").toBool(), true);
    QVERIFY(own(engine.liveSettings()).isEmpty());

    // The passes that only some presets ask for.
    engine.setPreset(presets::compile(fixture("{ 'name': 'Costly', 'feedback': { 'sharpen': 0.5, 'rippleFlow': 1 },"
                                              " 'layers': [ { 'type': 'wave' } ] }")), 1);
    for (int i = 0; i < 4; ++i)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QCOMPARE(engine.passes().value("softCopy").toBool(), true);
    QCOMPARE(engine.passes().value("ripples").toBool(), engine.wideBuffers());
    QCOMPARE(engine.passes().value("change").toBool(), true);
}

// Every motion box reads the table as the last frame left it, so a box
// reading another's setting gets the same value in any order the boxes
// run, and the editor may order its rows by use (ADR 18, ADR 20).
void TranceTests::motionBoxesReadTheLastFrame()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    // Each box reads the other's setting, so no order of the two gives
    // both this frame's value.
    engine.setPreset(presets::compile(fixture("{ 'name': 'Snapshot',"
                                              " 'feedback': { 'zoom': '1 + 0.01*frame + rot', 'rot': 'zoom - 1' } }")),
                     0);
    const auto value = [&](const QString &name) {
        for (const QVariant &item : engine.liveSettings().value("driven").toList())
            if (item.toMap().value("name").toString() == name)
                return item.toMap().value("value").toDouble();
        return -1.0;
    };
    double zoom = 1, rot = 0;
    for (int frame = 1; frame <= 3; ++frame) {
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        const double nextZoom = 1 + 0.01 * frame + rot, nextRot = zoom - 1;
        zoom = nextZoom;
        rot = nextRot;
        QCOMPARE(value("zoom"), zoom);
        QCOMPARE(value("rot"), rot);
    }
}

// A count far past its top, typed or worked out by a formula, draws as
// Code reads the palette's colors as a color box does, wherever it runs: at a
// point, in a frame, and on the card, in shade and in pixel.
void TranceTests::codeReadsThePalette()
{
    QSurfaceFormat format;
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject target(64, 64);
    const auto middle = [&](const QString &code, const QString &layer) {
        const QString preset =
            QString("{ 'name': 'Colors', 'palette': ['#102030', '#e08020', '#3060c0'], 'feedback': { 'decay': 0 }, "
                    "'post': { 'bloom': 0, 'vignette': 0, 'grain': 0 }, %1 'layers': [ %2 ] }").arg(code, layer);
        const CompiledPreset compiled = presets::compile(fixture(qPrintable(preset)));
        Engine engine;
        engine.setPreset(compiled, 0);
        for (int frame = 0; frame < 3; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        return compiled.ok() && engine.error().isEmpty() ? target.toImage().pixelColor(32, 32) : QColor();
    };
    const QString square = "{ 'type': 'shape', 'sides': 4, 'radius': 2, 'blend': 'over', 'alpha': 1, 'alpha2': 1, %1 }";
    for (const QString at : {"0", "0.2", "0.45", "1.9", "-0.3"}) {
        const auto each = [&at](const QString &lines) { return QString(lines).replace("?", at); };
        const QColor wanted = middle("", square.arg(each("'color': 'palette(?)', 'color2': 'palette(?)'")));
        QVERIFY(wanted.isValid());
        const QString copy = "'code': 'r = palette_r(?); g = palette_g(?); b = palette_b(?); r2 = r; g2 = g; b2 = b'";
        const QString frame = "'frame': 'pr = palette_r(?); pg = palette_g(?); pb = palette_b(?)',";
        const QString shade = "'shade': 'r = palette_r(?); g = palette_g(?); b = palette_b(?)',";
        QCOMPARE(middle("", square.arg(each(copy))), wanted);
        QCOMPARE(middle(each(frame), square.arg("'color': 'rgb(pr, pg, pb)', 'color2': 'rgb(pr, pg, pb)'")), wanted);
        // The card has the colors in 8 bits.
        const QColor seen = middle(each(shade), "");
        QVERIFY2(std::abs(seen.red() - wanted.red()) <= 2 && std::abs(seen.green() - wanted.green()) <= 2 &&
                     std::abs(seen.blue() - wanted.blue()) <= 2, qPrintable(at + ": " + seen.name() + ", not " + wanted.name()));
    }
    // In pixel it decides where the picture goes: the shader has to build.
    QVERIFY(middle("'pixel': 'zoom = 1 + 0.1*palette_r(rad)',", square.arg("'color': 'red'")).isValid());
}

// What has no opacity takes no triangles, in every layer made of lines, dots or
// faces; one end that shows is enough for a line.
void TranceTests::whatShowsNothingIsNotDrawn()
{
    QSurfaceFormat format;
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject target(64, 64);
    const auto vertices = [&](const QString &layer) {
        Engine engine;
        engine.setPreset(presets::compile(fixture(qPrintable("{ 'layers': [ " + layer + " ] }"))), 0);
        // What a frame drew is known by the next.
        for (int frame = 0; frame < 2; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        return engine.vertexCount();
    };
    const int none = vertices("");
    for (const char *layer : {"'type': 'wave'", "'type': 'wave', 'dots': 1", "'type': 'wireframe'",
                              "'type': 'wireframe', 'style': 'dots'", "'type': 'wireframe', 'solid': true, 'fill': 1",
                              "'type': 'mesh'", "'type': 'mesh', 'solid': true, 'fill': 1", "'type': 'terrain'"}) {
        const QString shown = "{ " + QString(layer) + " }", clear = "{ " + QString(layer) + ", 'alpha': 0 }";
        QVERIFY2(vertices(shown) > none, layer);
        QVERIFY2(vertices(clear) == none, layer);
    }
    // Every other point of a line of 100: each piece has an end that shows.
    const QString wave = "{ 'type': 'wave', 'shape': 'line', 'samples': 100, 'point': '%1' }";
    QCOMPARE(vertices(wave.arg("a = mod(i, 2)")), vertices(wave.arg("a = 1")));
    QCOMPARE(vertices(wave.arg("a = i < 50")) - none, 50 * 6);
}

// the most there can be, never as the fewest.
void TranceTests::countsFarPastTheTopDrawTheMost()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject target(64, 64);
    const auto vertices = [&](const QString &instances, const QString &count) {
        Engine engine;
        const QString preset = QString("{ 'name': 'Many', 'layers': [ { 'type': 'shape', 'sides': 8, "
                                       "'instances': %1, 'radius': 0.01 }, { 'type': 'bars', 'count': %2 } ] }")
                                   .arg(instances, count);
        engine.setPreset(presets::compile(fixture(qPrintable(preset))), 0);
        // What a frame drew is known by the next.
        for (int frame = 0; frame < 2; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        return engine.vertexCount();
    };
    const int most = vertices("512", "128");
    QVERIFY(most > 0);
    QCOMPARE(vertices("1e10", "1e10"), most);
    QCOMPARE(vertices("'512 + 1e12*(1 + bass)'", "'-1e12*bass + 1e12'"), most);
    QVERIFY(vertices("-1e10", "-1e10") < most / 100);
}

// The picture fades by the second and the layers are drawn every frame,
// so a layer lays down the same light a second at any frame rate: at
// 120 Hz each frame adds and covers less, and the picture settles where
// it does at 60, however long its trail, and under a layer that covers too.
void TranceTests::layersLayDownTheSameLightAtAnyFrameRate_data()
{
    QTest::addColumn<double>("decay");
    QTest::addColumn<QString>("layers"); // color, opacity and blend of each
    QTest::addColumn<int>("settles");    // at 60, or -1 where it is only compared
    QTest::addColumn<int>("within");
    // Added light settles at color/(1 - decay): 0.063/0.1, about 160.
    QTest::newRow("added") << 0.9 << "#101010 1 add" << 160 << 5;
    // White covering a fifth a frame settles at 0.2/(1 - decay*0.8).
    QTest::newRow("covering, no trail") << 0.0 << "#ffffff 0.2 over" << 51 << 3;
    QTest::newRow("covering, short trail") << 0.5 << "#ffffff 0.2 over" << 85 << 3;
    QTest::newRow("covering, long trail") << 0.9 << "#ffffff 0.2 over" << 182 << 3;
    QTest::newRow("covering half, long trail") << 0.97 << "#808080 0.5 over" << -1 << 3;
    // Near, not exact: a cover hides the trail and the light laid down under
    // it this frame by one share, and each would want its own.
    QTest::newRow("black covering added light") << 0.9 << "#202020 1 add;#000000 0.3 over" << -1 << 8;
    QTest::newRow("a cover on a cover, no trail") << 0.0 << "#ffffff 0.5 over;#000000 0.4 over" << 77 << 3;
}

void TranceTests::layersLayDownTheSameLightAtAnyFrameRate()
{
    QFETCH(double, decay);
    QFETCH(QString, layers);
    QFETCH(int, settles);
    QFETCH(int, within);
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    QStringList drawn;
    for (const QString &layer : layers.split(';')) {
        const QStringList is = layer.split(' ');
        drawn << QString("{ 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '%1', 'alpha': %2, 'blend': '%3' }")
                     .arg(is[0], is[1], is[2]);
    }
    const CompiledPreset preset = presets::compile(fixture(
        QString("{ 'name': 'Rate', 'feedback': { 'decay': %1 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [%2] }")
            .arg(decay).arg(drawn.join(',')).toUtf8().constData()));
    const auto middle = [&](int fps) {
        QOpenGLFramebufferObject target(64, 64);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 3 * fps; ++frame)
            engine.render(AudioFrame(), 1.0 / fps, target.handle(), 64, 64);
        return qGray(target.toImage().pixel(32, 32));
    };
    const int at60 = middle(60);
    if (settles >= 0)
        QVERIFY2(std::abs(at60 - settles) <= 8, qPrintable(QString("%1 at 60, not %2").arg(at60).arg(settles)));
    for (const int fps : {30, 120, 240}) {
        const int seen = middle(fps);
        QVERIFY2(std::abs(seen - at60) <= within, qPrintable(QString("%1 at 60, %2 at %3").arg(at60).arg(seen).arg(fps)));
    }
}

// While presets change over, the leaving one's sparks and strokes ride its
// own flow to the end, not the arriving one's.
void TranceTests::leavingSparksKeepTheirFlow()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    // Sparks that stay in the middle, as nothing carries them, then a preset
    // that draws nothing and slides to the right.
    const CompiledPreset still = presets::compile(fixture(
        "{ 'name': 'Still', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
        "{ 'type': 'particles', 'emit': 'point', 'area': 0, 'speed': 0, 'gravity': 0, 'flow': 1, 'life': 30,"
        " 'rate': 600, 'count': 16, 'size': 60, 'color': '#ffffff' } ] }"));
    const CompiledPreset slides = presets::compile(
        fixture("{ 'name': 'Slides', 'feedback': { 'decay': 0, 'dx': 0.02 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [] }"));
    QVERIFY(still.ok() && slides.ok());
    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setPreset(still, 0);
    for (int frame = 0; frame < 10; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY(qGray(target.toImage().pixel(32, 32)) > 100);
    engine.setPreset(slides, 4);
    // The arriving one is built while the leaving one runs on.
    for (int frame = 0; frame < 400 && engine.vertexCount() > 0; ++frame) {
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        QImage image = target.toImage();
        int brightest = 0, at = 32;
        for (int x = 0; x < 64; ++x)
            if (const int gray = qGray(image.pixel(x, 32)); gray > brightest) {
                brightest = gray;
                at = x;
            }
        QVERIFY2(brightest < 20 || std::abs(at - 32) <= 6,
                 qPrintable(QString("frame %1: the sparks are at %2 of 64, %3 bright").arg(frame).arg(at).arg(brightest)));
    }
}

// Vectors show where the picture is being carried, so they must work from
// what the feedback pass worked from: the variables as frame left them, not
// as a layer's code has changed them since, and rad as pixel sets it.
void TranceTests::vectorsFollowThePicturesFlow()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    const auto draw = [](const QString &pixel, const QString &wave) {
        QJsonObject json = fixture(
            "{ 'name': 'Flow', 'frame': 'total = 0', 'feedback': { 'decay': 0, 'zoom': 1.05, 'zoomexp': 3 },"
            " 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
            "{ 'type': 'wave', 'samples': 64, 'alpha': 0 }, { 'type': 'vectors', 'color': '#ffffff' } ] }");
        json["pixel"] = pixel;
        QJsonArray layers = json["layers"].toArray();
        QJsonObject first = layers[0].toObject();
        first["point"] = wave;
        layers[0] = first;
        json["layers"] = layers;
        const CompiledPreset preset = presets::compile(json);
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 4; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        return preset.ok() ? target.toImage() : QImage();
    };
    const QImage plain = draw("dx = 0.01*total", "x = x");
    QVERIFY(!plain.isNull());
    QVERIFY(plain == draw("dx = 0.01*total", "total = total + 1"));
    // rad at 0.5 everywhere takes the zoom curve away: any curve draws alike.
    QVERIFY(draw("rad = 0.5", "x = x") == draw("zoomexp = 1", "x = x"));
    QVERIFY(plain != draw("zoomexp = 1", "x = x"));
    // Each arrow starts from the frame's values, as each pixel does: a name
    // the pixel code adds to counts from there, not from the arrow before.
    QVERIFY(draw("total = total + 1; dx = 0.01*total", "x = x") == draw("dx = 0.01", "x = x"));
    QVERIFY(draw("total = total + x; dx = 0.01*total", "x = x") == draw("dx = 0.01*x", "x = x"));
}

// A copy's color is worked out before its opacity, which may read it: the
// center's its own color, the rim's both colors and the center's opacity.
void TranceTests::shapesOpacityReadsItsColor()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    const auto draw = [](const QString &alpha, const QString &alpha2, const QString &code) {
        const CompiledPreset preset = presets::compile(fixture(
            QString("{ 'name': 'Clear', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'shape', 'instances': 100,"
                    " 'radius': 0.1, 'x': '3*t - 1.5', 'y': '0.8*sin(n)', 'color': 'hsv(t, 1, 1)',"
                    " 'color2': 'hsv(1 - t, 1, 1)', 'alpha': '%1', 'alpha2': '%2', 'code': '%3' } ] }")
                .arg(alpha, alpha2, code).toUtf8().constData()));
        QOpenGLFramebufferObject target(256, 144);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 2; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 256, 144);
        return preset.ok() ? target.toImage() : QImage();
    };
    const QImage inCode = draw("1", "1", "a = 0.8*r\\na2 = 0.5*g2 + 0.5*a");
    QVERIFY(!inCode.isNull());
    QVERIFY(inCode != draw("1", "1", "x = x"));
    QCOMPARE(draw("0.8*r", "0.5*g2 + 0.5*a", "x = x"), inCode);
}

// A layer's number past what the engine draws is told by check, and draws
// as the end it is held to.
void TranceTests::layerLimitsAreToldAndHeld()
{
    const std::pair<const char *, const char *> held[] = {
        {"shape", "texZoom"}, {"terrain", "depth"}, {"wireframe", "distance"}, {"mesh", "distance"}, {"particles", "life"}};
    for (const auto &[type, key] : held) {
        const auto problems = [type = type, key = key](double value) {
            const QJsonObject layer{{"type", type}, {key, value}};
            return presets::compile(QJsonObject{{"name", "Held"}, {"layers", QJsonArray{layer}}}).problems;
        };
        const QString path = QString("layers.0.%1").arg(key);
        const auto told = [&](double value) {
            const auto list = problems(value);
            return std::any_of(list.begin(), list.end(), [&](const auto &problem) { return problem.path == path; });
        };
        QVERIFY2(told(0.01), qPrintable(QString("%1.%2 is held without a word").arg(type, key)));
        QVERIFY2(!told(0.2), qPrintable(QString("%1.%2 is told where it isn't held").arg(type, key)));
    }
}

// Light that piles up keeps its hue: held by its brightest channel, an
// orange added over and over on a picture that never fades stays
// orange at full strength. Held channel by channel it turned white.
void TranceTests::lightThatPilesUpKeepsItsHue()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    const CompiledPreset preset = presets::compile(fixture(
        "{ 'name': 'Hue', 'feedback': { 'decay': 1 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
        "{ 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '#c06030', 'blend': 'add' } ] }"));
    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setPreset(preset, 0);
    for (int frame = 0; frame < 60; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    const QColor seen = target.toImage().pixelColor(32, 32);
    // Red at the top, green and blue in the same proportion as drawn
    // (0x60/0xc0 and 0x30/0xc0 of it), through the soft shoulder.
    QVERIFY2(seen.red() >= 240 && std::abs(seen.green() - seen.red() / 2) <= 12 &&
                 std::abs(seen.blue() - seen.red() / 4) <= 12,
             qPrintable(seen.name()));
}

// Bars are worked out many at a time, and each still has its own place, height
// and color, whichever lot it falls into.
void TranceTests::barsKeepTheirOwnValues()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    AudioFrame sound;
    for (int k = 0; k < AudioFrame::SpectrumSize; ++k)
        sound.spectrum[k] = float(k % 100) / 100;
    // More than are worked out at once, so that they go on into the next lot.
    const auto bars = [&](const QString &color, const QString &code) {
        const CompiledPreset preset = presets::compile(fixture(
            QString("{ 'name': 'Own', 'frame': 'sum = 0', 'feedback': { 'decay': 0 }, 'layers': ["
                    "{ 'type': 'bars', 'count': 100, 'color': '%1', 'point': '%2' } ] }")
                .arg(color, code).toUtf8().constData()));
        QOpenGLFramebufferObject target(256, 144);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 2; ++frame)
            engine.render(sound, 1.0 / 60, target.handle(), 256, 144);
        return preset.ok() ? target.toImage() : QImage();
    };
    const QString shorter = "v = 0.2 + 0.5*v";
    // The color goes by the height the bar was given, whatever its code makes of that.
    const QImage wanted = bars("hsv(v, 1, 1)", shorter);
    QVERIFY(!wanted.isNull());
    QCOMPARE(bars("hsv(v2, 1, 1)", shorter), wanted);
    QVERIFY(bars("hsv(0.2 + 0.5*v, 1, 1)", shorter) != wanted);
    // Its number goes on counting past the first lot.
    const QImage halves = bars("hsv(0.5*above(t, 63.5/99), 1, 1)", shorter);
    QCOMPARE(bars("hsv(0.5*above(i, 63.5), 1, 1)", shorter), halves);
    QVERIFY(bars("hsv(0, 1, 1)", shorter) != halves);
    // A sum from bar to bar has them worked out one after the other: the same bars.
    const QString adding = shorter + "\\nsum = sum + 1\\n";
    QCOMPARE(bars("hsv(0.5*above(t, 63.5/99), 1, 1)", adding + "a = 1 - 0.5*above(sum, 64.5)"),
             bars("hsv(0.5*above(t, 63.5/99), 1, 1)", shorter + "\\na = 1 - 0.5*above(i, 63.5)"));
}

// Before blend, a layer said additive, true or false. Such a preset
// still opens, and edits as if it said blend.
void TranceTests::additiveBecomesBlend()
{
    const QJsonObject old = fixture("{ 'name': 'Old', 'layers': [ { 'type': 'wave', 'additive': false },"
                                    "{ 'type': 'bars', 'additive': true },"
                                    "{ 'type': 'shape', 'additive': true, 'blend': 'max' } ] }");
    const QJsonArray layers = presets::upgrade(old).value("layers").toArray();
    QCOMPARE(layers[0].toObject().value("blend").toString(), QString("over"));
    QCOMPARE(layers[1].toObject().value("blend").toString(), QString("add"));
    QCOMPARE(layers[2].toObject().value("blend").toString(), QString("max"));
    for (const auto &layer : layers)
        QVERIFY(!layer.toObject().contains("additive"));
    // Compiling does the same, without a word.
    QVERIFY(presets::compile(old).problems.isEmpty());
    // blend takes no formula, so additive by formula is pointed at it.
    const CompiledPreset formula = presets::compile(
        fixture("{ 'name': 'Old', 'layers': [ { 'type': 'wave', 'additive': 'above(beat, 0.5)' } ] }"));
    QVERIFY(formula.ok());
    QCOMPARE(formula.problems.size(), qsizetype(1));
    QCOMPARE(formula.problems.first().path, QString("layers.0.additive"));
    // None of the built-in presets or visitors says additive any more.
    const QStringList folders{":/presets", ":/visitors"};
    for (const QString &folder : folders)
        for (const QString &file : QDir(folder).entryList({"*.json"})) {
            QFile in(folder + "/" + file);
            QVERIFY(in.open(QIODevice::ReadOnly));
            QVERIFY2(!in.readAll().contains("\"additive\""), qPrintable(file));
        }
}

void TranceTests::engineRunsThePresetsOwnCode()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");

    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setPreset(presets::compile(fixture(
        "{ 'name': 'Counter', 'init': 'count_frames = 100', 'frame': 'count_frames = count_frames "
        "+ 1', 'layers': [ { 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '#ff0000', "
        "'color2': '#ff0000', 'alpha2': 1 } ], 'post': { 'bloom': 0, 'vignette': 0 }, 'shade': 'g "
        "= r; r = 0' } ")), 0);
    for (int frame = 0; frame < 5; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    QCOMPARE(engine.variable("count_frames"), 105.0);
    // A red square covers the screen, and the shade code turns it green.
    const QColor middle = target.toImage().pixelColor(32, 32);
    QVERIFY2(middle.green() > 200 && middle.red() < 30, qPrintable(middle.name()));

    // A preset that can't be compiled leaves the last one running.
    CompiledPreset broken = presets::compile(QJsonObject{{"name", "Broken"}});
    broken.warpShader = "this is not GLSL";
    engine.setPreset(broken, 0);
    engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY(!engine.error().isEmpty());
    QCOMPARE(engine.variable("count_frames"), 106.0);
}
