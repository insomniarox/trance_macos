// What must not change with the frame rate, the size or the processor, or
// through a change: travel, noise, blur, sharpen, bloom, fade, glass.
#include "tests.h"

// A wireframe row keeps one travel from the moment its sample is taken
// until it leaves the far end, however the speed changes, so scenery
// drawn from it moves with the rows instead of sliding over them. The
// third sample taken is always at 3/rows; the point code reports the age
// of whichever point is there.
void TranceTests::wireframeRowsKeepTheirTravel()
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
        "{ 'name': 'Travel', 'init': 'goal = 3/8', 'frame': 'found = -1', 'layers': [ { 'type': "
        "'wireframe', 'rows': 8, 'bins': 8, 'speed': '3 + 25*step(0.5, fract(time*1.7))', 'point': "
        "'found = if(below(abs(travel - goal), 0.000001), i, found)' } ] }")), 0);
    QList<double> ages;
    bool gone = false;
    for (int frame = 0; frame < 240; ++frame) {
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        const double age = engine.variable("found");
        if (age >= 0) {
            QVERIFY2(!gone, qPrintable(QString("Back at frame %1").arg(frame)));
            const double before = ages.isEmpty() ? -1 : ages.last();
            QVERIFY2(age > before, qPrintable(QString("Age %1 after %2 at frame %3").arg(age).arg(before).arg(frame)));
            ages << age;
        } else if (!ages.isEmpty()) {
            gone = true;
        }
    }
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    // Seen all the way back, then gone off the far end.
    QVERIFY2(ages.size() > 10, qPrintable(QString::number(ages.size())));
    QVERIFY2(ages.last() > 0.85, qPrintable(QString::number(ages.last())));
    QVERIFY(gone);
}

// Ground on a sheet moves at speed/count lengths of the sheet a second,
// so a speed of count*drive keeps its pace whatever the samples kept,
// and travel carries on where it was when that number changes, rather
// than every hill drawn from it jumping somewhere else.
void TranceTests::wireframeGroundKeepsItsPaceAcrossRows()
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
        "{ 'name': 'Pace', 'frame': 'front = -1', 'layers': [ { 'type': 'wireframe', 'bins': 8, "
        "'rows': 'if(below(time, 1), 16, 48)', 'speed': 'count*0.5', 'point': 'front = max(front, travel)' } ] }")),
        0);
    const double step = 0.5 / 60;
    double before = -1;
    for (int frame = 0; frame < 150; ++frame) {
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        const double front = engine.variable("front");
        if (before >= 0)
            QVERIFY2(std::abs(front - before - step) < 1e-6,
                     qPrintable(QString("Moved %1 at frame %2, not %3").arg(front - before).arg(frame).arg(step)));
        before = front;
    }
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
}

// noise() is the same field on the CPU as in a shader, so particles and
// motion vectors, which work the flow out on the CPU, follow the picture
// when pixel code uses it.
void TranceTests::noiseIsTheSameOnTheCpuAndTheGpu()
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
        "{ 'name': 'Noise', 'feedback': { 'decay': 0 }, 'shade': 'r = 0.6*noise(x*7 + 3.3, y*7 - 11.7); g = 0; b = 0', "
        "'post': { 'bloom': 0, 'vignette': 0 } }")), 0);
    engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    const QImage image = target.toImage();
    double worst = 0;
    for (int row = 2; row < 64; row += 7) {
        for (int col = 3; col < 64; col += 7) {
            // The image's first row is the top of the picture.
            const double x = (col + 0.5) / 64 * 2 - 1, y = 1 - (row + 0.5) / 64 * 2;
            const double expected = 0.6 * expr::noise(x * 7 + 3.3, y * 7 - 11.7);
            worst = std::max(worst, std::abs(image.pixelColor(col, row).redF() - expected));
        }
    }
    QVERIFY2(worst < 3.0 / 255, qPrintable(QString::number(worst * 255) + " levels apart"));
}

// A motion vector's stroke is as long at 240 frames a second as at 60:
// the flow it draws is one frame's, so it is drawn for a fixed time.
void TranceTests::vectorsAreTheSameLengthAtAnyRate()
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

    // A steady slide sideways, drawn afresh each frame with nothing kept.
    const CompiledPreset slide = presets::compile(fixture(
        "{ 'name': 'Slide', 'feedback': { 'decay': 0, 'dx': 0.004 }, 'layers': [ { 'type': 'vectors', 'cols': 4, "
        "'rows': 4, 'length': 2, 'thickness': 12, 'color': '#ffffff', 'alpha': 1 } ], "
        "'post': { 'bloom': 0, 'vignette': 0 } }"));
    auto lit = [&](int rate) {
        QOpenGLFramebufferObject target(256, 256);
        Engine engine;
        engine.setPreset(slide, 0);
        for (int frame = 0; frame < rate / 10; ++frame)
            engine.render(AudioFrame(), 1.0 / rate, target.handle(), 256, 256);
        const QImage image = target.toImage();
        // The strokes' light, which grows with their length.
        double light = 0;
        for (int row = 0; row < image.height(); ++row)
            for (int col = 0; col < image.width(); ++col)
                light += image.pixelColor(col, row).redF();
        return light;
    };
    const double base = lit(60);
    QVERIFY2(base > 100, qPrintable(QString::number(base) + " of light at 60"));
    const double fast = lit(240);
    QVERIFY2(std::abs(fast / base - 1) < 0.1,
             qPrintable(QString::number(fast / base) + " times as long at 240 frames a second"));
}

// Formulas in frame code run once a frame, so one that steps or decays a
// value of its own by a fixed amount runs faster at 144 frames a second
// than at 60. A built-in does it by dt, or by a value it worked out from
// dt earlier in the frame. Holding a value, as if(hit, new, old) does,
// is the same at any rate.
void TranceTests::frameCodeKeepsTimeInBuiltins()
{
    static const QRegularExpression assignment(R"(^\s*([A-Za-z_]\w*)\s*=(?!=)(.*)$)");
    static const QRegularExpression word("[A-Za-z_][A-Za-z0-9_]*");
    QStringList found;
    for (const QString &dir : {QString(":/presets"), QString(":/visitors"), QString(":/secret")}) {
        for (const QFileInfo &file : QDir(dir).entryInfoList({"*.json"}, QDir::Files)) {
            QFile in(file.filePath());
            QVERIFY(in.open(QIODevice::ReadOnly));
            const QJsonValue frame = QJsonDocument::fromJson(in.readAll()).object().value("frame");
            QString code = frame.toString();
            for (const auto &line : frame.toArray())
                code += line.toString() + "\n";
            QSet<QString> timed{"dt"};
            for (const QString &statement : code.split(QRegularExpression("[\n;]"))) {
                const auto match = assignment.match(statement);
                if (!match.hasMatch())
                    continue;
                const QString name = match.captured(1), right = match.captured(2);
                bool keepsTime = false;
                for (auto it = word.globalMatch(right); it.hasNext() && !keepsTime;)
                    keepsTime = timed.contains(it.next().captured());
                if (keepsTime) {
                    timed << name;
                    continue;
                }
                const QString n = QRegularExpression::escape(name);
                if (QRegularExpression("\\b" + n + "\\s*[-+*/]|[-+*/]\\s*" + n + "\\b").match(right).hasMatch())
                    found << file.fileName() + ": " + statement.trimmed();
            }
        }
    }
    QVERIFY2(found.isEmpty(), qPrintable("frame code that runs faster at a higher frame rate:\n" + found.join("\n")));
}

// pow(0, y) is the same on the CPU as in a shader, where the card's own
// pow leaves it undefined for y of 0 or less: 1 for 0, and 0 below it,
// as for any division by zero.
void TranceTests::powerOfZeroIsTheSameOnTheCpuAndTheGpu()
{
    QCOMPARE(evaluate("pow(0, 0)"), 1.0);
    QCOMPARE(evaluate("pow(0, -1) + 1"), 1.0);
    QCOMPARE(evaluate("0 ^ -2"), 0.0);
    QCOMPARE(evaluate("pow(0, 2)"), 0.0);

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

    // The exponent comes from the preset's code, so the shader compiler
    // can't work it out for itself.
    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setPreset(presets::compile(fixture(
        "{ 'name': 'Zero', 'init': 'nothing = 0', 'feedback': { 'decay': 0 },"
        " 'shade': 'r = 0.5*pow(0, nothing); g = 0.5 + pow(0, nothing - 1); b = 0',"
        " 'post': { 'bloom': 0, 'vignette': 0 } }")), 0);
    engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    const QColor middle = target.toImage().pixelColor(32, 32);
    QVERIFY2(std::abs(middle.redF() - 0.5) < 3.0 / 255 && std::abs(middle.greenF() - 0.5) < 3.0 / 255,
             qPrintable(middle.name()));
}

// A number the CPU holds but a float can't, as a formula that keeps
// adding can reach, comes to the shaders as one they can still work
// with, not as infinity. And whatever such a number does to the picture
// while it lasts, the picture comes back once it is gone.
void TranceTests::hugeNumbersNeverSpoilThePicture()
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
    {
        Engine engine;
        engine.setPreset(presets::compile(fixture(
            "{ 'name': 'Huge', 'frame': 'huge = 1e39', 'feedback': { 'decay': 0 },"
            " 'shade': 'r = 0.5e-30*huge; g = 0; b = 0', 'post': { 'bloom': 0, 'vignette': 0 } }")), 0);
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
        QCOMPARE(engine.variable("huge"), 1e39);
        const QColor middle = target.toImage().pixelColor(32, 32);
        QVERIFY2(std::abs(middle.redF() - 0.5) < 3.0 / 255, qPrintable(middle.name()));
    }

    // A layer as bright as that for half a second, then as before.
    const auto picture = [&](const char *red) {
        Engine engine;
        engine.setPreset(presets::compile(fixture(qPrintable(QString(
            "{ 'name': 'Flash', 'frame': 'big = if(above(time, 0.5)*below(time, 1), 1e39, 0)',"
            " 'feedback': { 'decay': 0.9 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
            " { 'type': 'shape', 'sides': 4, 'radius': 0.3, 'color': 'rgb(%1, 0.3, 0.3)', 'alpha': 0.5,"
            " 'blend': 'add' } ] }").arg(red)))), 0);
        for (int frame = 0; frame < 150; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        return target.toImage();
    };
    const QImage plain = picture("0.3"), flashed = picture("0.3 + big");
    int worst = 0;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            worst = std::max(worst, std::abs(qGray(plain.pixel(x, y)) - qGray(flashed.pixel(x, y))));
    QVERIFY2(qGray(plain.pixel(32, 32)) > 100, qPrintable(QString::number(qGray(plain.pixel(32, 32)))));
    QVERIFY2(worst <= 3, qPrintable(QString::number(worst) + " levels apart"));
}

// In glass mode the desktop is the background, during a change of preset
// too: the old preset's background is no more drawn while it hands over
// than while it showed alone.
void TranceTests::glassKeepsTheDesktopThroughAChange()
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
    engine.setGlass(true);
    engine.setTransitionStyle(1); // a dissolve: the old preset holds the same share everywhere
    const auto clear = [&] {
        const QImage image = target.toImage();
        int most = 0;
        for (int y = 0; y < 64; y += 3)
            for (int x = 0; x < 64; x += 3)
                most = std::max(most, qAlpha(image.pixel(x, y)));
        return most;
    };
    engine.setPreset(presets::compile(fixture(
        "{ 'name': 'Backdrop', 'palette': ['#ffffff'], 'background': { 'style': 'gradient', 'intensity': 1 },"
        " 'post': { 'bloom': 0, 'vignette': 0 } }")), 0);
    for (int frame = 0; frame < 10; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QCOMPARE(clear(), 0);
    engine.setPreset(presets::compile(fixture("{ 'name': 'Bare', 'post': { 'bloom': 0, 'vignette': 0 } }")), 4);
    for (int frame = 0; frame < 30; ++frame) {
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        QVERIFY(engine.changing());
        QVERIFY2(clear() == 0, qPrintable(QString("frame %1: alpha %2").arg(frame).arg(clear())));
    }
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
}

// A gradient too dark for the screen's 256 levels to draw smoothly comes out
// right on average, mixed from the two levels either side, rather than in
// steps. Black stays black.
void TranceTests::darkGradientsShowNoSteps()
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

    const int size = 256;
    QOpenGLFramebufferObject target(size, size);
    Engine engine;
    // From black at the left to level 8 of 255 at the right.
    engine.setPreset(presets::compile(fixture(
        "{ 'name': 'Dusk', 'post': { 'bloom': 0, 'vignette': 0 },"
        " 'shade': 'r = max(x/aspect, 0)*8/255; g = r; b = r' }")), 0);
    engine.render(AudioFrame(), 1.0 / 60, target.handle(), size, size);
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    const QImage image = target.toImage();
    for (int x = 0; x < size; ++x) {
        const double wanted = std::max((x + 0.5) / size * 2 - 1, 0.0) * 8;
        double sum = 0;
        for (int y = 0; y < size; ++y) {
            const int level = qRed(image.pixel(x, y));
            QVERIFY2(std::abs(level - wanted) < 1.01,
                     qPrintable(QString("column %1: %2 for %3").arg(x).arg(level).arg(wanted)));
            sum += level;
        }
        const double mean = sum / size;
        QVERIFY2(std::abs(mean - wanted) < 0.2,
                 qPrintable(QString("column %1: %2 on average for %3").arg(x).arg(mean).arg(wanted)));
        QVERIFY(wanted > 0 || mean == 0);
    }
}

// A palette picked in the editor fades in over its two and a half
// seconds even while a slider is dragged straight after, which sends
// the same preset with a number changed every frame.
void TranceTests::aPaletteFadesOnWhileASliderIsDragged()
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
    // A version of one document, as the editor sends it: the screen is
    // covered in the palette's color.
    const auto edit = [](const char *color, double zoom) {
        CompiledPreset compiled = presets::compile(fixture(qPrintable(QString(
            "{ 'name': 'Swatch', 'palette': ['%1'], 'feedback': { 'decay': 0, 'zoom': %2 },"
            " 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ { 'type': 'shape', 'sides': 4,"
            " 'radius': 3, 'color': 'palette(0)', 'alpha': 1, 'blend': 'over' } ] }").arg(color).arg(zoom))));
        compiled.document = 7;
        return compiled;
    };
    const auto grey = [&] { return qGray(target.toImage().pixel(32, 32)); };
    engine.setPreset(edit("#000000", 1), 0);
    for (int frame = 0; frame < 5; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY(grey() < 4);
    // White is picked, then a slider is dragged: halfway through the
    // fade the color is halfway to white, and at the end it is as white
    // as the picture's soft shoulder lets it be.
    for (int frame = 0; frame < 150; ++frame) {
        engine.setPreset(edit("#ffffff", 1 + frame * 1e-4), 0);
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        if (frame == 74)
            QVERIFY2(std::abs(grey() - 128) < 24, qPrintable(QString::number(grey())));
    }
    QVERIFY2(grey() > 230, qPrintable(QString::number(grey())));
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
}

// A window wider than the card's largest texture, as one across several
// screens can be, is worked out smaller and still has a picture, where
// buffers its own size could not be made and drew black.
void TranceTests::aWindowWiderThanTheCardStillHasAPicture()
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

    GLint largest = 0;
    context.functions()->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &largest);
    // Only the window's left end is kept: a square near it, drawn into
    // the picture.
    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setPreset(presets::compile(fixture(
        "{ 'name': 'Wide', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': ["
        " { 'type': 'shape', 'sides': 4, 'radius': 0.5, 'x': '0.2 - aspect', 'color': '#ffffff', 'alpha': 1,"
        " 'blend': 'over' } ] }")), 0);
    for (int frame = 0; frame < 3; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), largest + 4000, 64);
    QVERIFY(engine.pictureWidth() <= largest);
    const int lit = qGray(target.toImage().pixel(6, 32));
    QVERIFY2(lit > 100, qPrintable(QString::number(lit)));
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
}

// Blur softens an edge as much in three seconds at 144 frames a second
// as at 60, and by as much of the screen in a small picture as in a large
// one.
void TranceTests::blurSpreadsTheSameAtAnyRateAndSize()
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

    // A wide disc drawn on the first frame only, then left to the blur.
    const CompiledPreset disc = presets::compile(fixture(
        "{ 'name': 'Disc', 'feedback': { 'decay': 1, 'blur': 1 }, 'layers': [ { 'type': 'shape', 'sides': 64, "
        "'radius': 0.3, 'color': '#ffffff', 'color2': '#ffffff', 'alpha': 'below(frame, 1.5)', "
        "'alpha2': 'below(frame, 1.5)' } ], 'post': { 'bloom': 0, 'vignette': 0 } }"));
    // How wide the disc's rim has grown: the distance along the middle
    // row from where it is three quarters as bright as inside to where it
    // is a quarter. Where the rim sits, which a small picture draws a
    // fraction of a pixel off, and what the fade has taken from the whole
    // picture don't change it.
    auto rim = [&](int size, int rate) {
        QOpenGLFramebufferObject target(size, size);
        Engine engine;
        engine.setMaxLines(2160);
        engine.setPreset(disc, 0);
        for (int frame = 0; frame < 3 * rate; ++frame)
            engine.render(AudioFrame(), 1.0 / rate, target.handle(), size, size);
        const QImage image = target.toImage();
        // Read between pixels, so that pictures of any size are read at
        // the same places.
        auto at = [&](double x) {
            const double col = (x * 0.5 + 0.5) * size - 0.5, row = size * 0.5 - 0.5;
            const int c = int(col), r = int(row);
            const double fc = col - c, fr = row - r;
            auto pixel = [&](int cc, int rr) { return image.pixelColor(cc, rr).redF(); };
            return (pixel(c, r) * (1 - fc) + pixel(c + 1, r) * fc) * (1 - fr) +
                   (pixel(c, r + 1) * (1 - fc) + pixel(c + 1, r + 1) * fc) * fr;
        };
        const double inside = at(0.1);
        double high = 0, low = 0;
        for (double x = 0.15; x < 0.5 && !low; x += 0.0005) {
            if (!high && at(x) < 0.75 * inside)
                high = x;
            if (at(x) < 0.25 * inside)
                low = x;
        }
        return low - high;
    };

    // Before blur kept to the second and to the screen, the rim grew
    // half as wide again at 144 frames a second and nearly twice as wide
    // at 270 lines.
    const double base = rim(540, 60);
    QVERIFY2(base > 0.02, qPrintable("the rim is only " + QString::number(base) + " wide"));
    const double fast = rim(540, 144), halved = rim(270, 60);
    QVERIFY2(std::abs(fast / base - 1) < 0.1,
             qPrintable(QString::number(fast / base) + " times as wide at 144 frames a second"));
    QVERIFY2(std::abs(halved / base - 1) < 0.1, qPrintable(QString::number(halved / base) + " times as wide at 270 lines"));
    // Above 1080 lines the blur reaches past 1.5 pixels (the shader's
    // reach), so the large picture tries that branch; 1440 lines does it at
    // under half the pixels of 2160, which cost a minute and a half on the
    // Windows runner.
    const double large = rim(1440, 60);
    QVERIFY2(std::abs(large / base - 1) < 0.1, qPrintable(QString::number(large / base) + " times as wide at 1440 lines"));
}

// A shape's stretch widens it to the screen's own shape: a square of
// radius 1.414 stretched all the way lies on the screen's edges, and
// unstretched it leaves the sides of a wide screen dark.
void TranceTests::stretchedSquareSitsOnTheScreensEdge()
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

    auto drawn = [&](double stretch) {
        const CompiledPreset square = presets::compile(fixture(qPrintable(
            QString("{ 'name': 'Square', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'shape', 'sides': 4, "
                    "'radius': 1.41, 'stretch': %1, 'color': '#ffffff', 'color2': '#ffffff', 'alpha': 1, "
                    "'alpha2': 1 } ], 'post': { 'bloom': 0, 'vignette': 0 } }")
                .arg(stretch))));
        QOpenGLFramebufferObject target(320, 180);
        Engine engine;
        engine.setPreset(square, 0);
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 320, 180);
        return target.toImage();
    };
    const QImage stretched = drawn(1), square = drawn(0);
    for (const QPoint &spot : {QPoint(3, 90), QPoint(316, 90), QPoint(160, 2), QPoint(160, 177), QPoint(4, 4)})
        QVERIFY2(stretched.pixelColor(spot).redF() > 0.9,
                 qPrintable(QString("stretched, dark at %1, %2").arg(spot.x()).arg(spot.y())));
    QVERIFY(square.pixelColor(160, 90).redF() > 0.9);
    QVERIFY2(square.pixelColor(3, 90).redF() < 0.1, "unstretched, the square reaches the side of a wide screen");
}

// Sharpen brings edges out, and leaves the same picture after a second
// at 240 frames a second as at 60: the two differ far less than either
// differs from the picture without it.
void TranceTests::sharpenIsTheSameAtAnyRate()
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

    // A grey disc, drawn for the first sixtieth of a second, which lays
    // it down the same at any rate, its soft rim included: one frame at
    // 60, four at 240, each covering what a quarter of a frame does.
    // Sharpen lights a ring inside its edge.
    auto after = [&](double sharpen, int rate) {
        const CompiledPreset disc = presets::compile(fixture(qPrintable(
            QString("{ 'name': 'Disc', 'feedback': { 'decay': 1, 'sharpen': %1 }, 'layers': [ { 'type': 'shape', "
                    "'sides': 64, 'radius': 0.3, 'color': '#808080', 'color2': '#808080', "
                    "'alpha': 'below(frame*dt, 0.017)', 'alpha2': 'below(frame*dt, 0.017)' } ], "
                    "'post': { 'bloom': 0, 'vignette': 0 } }")
                .arg(sharpen))));
        QOpenGLFramebufferObject target(270, 270);
        Engine engine;
        engine.setPreset(disc, 0);
        for (int frame = 0; frame < rate; ++frame)
            engine.render(AudioFrame(), 1.0 / rate, target.handle(), 270, 270);
        return target.toImage();
    };
    // The light at each distance from the middle, averaged round the
    // circle, so that the grain the buffer's rounding leaves, which
    // sharpen brings out too and which differs from run to run, counts
    // for nothing and the ring counts in full.
    auto profile = [](const QImage &image) {
        std::vector<double> sum(136, 0), count(136, 0);
        for (int row = 0; row < image.height(); ++row)
            for (int col = 0; col < image.width(); ++col) {
                const int r = int(std::hypot(col - 134.5, row - 134.5));
                if (r < 136) {
                    sum[size_t(r)] += image.pixelColor(col, row).redF();
                    count[size_t(r)] += 1;
                }
            }
        for (size_t r = 0; r < sum.size(); ++r)
            sum[r] /= std::max(1.0, count[r]);
        return sum;
    };
    auto apart = [](const std::vector<double> &a, const std::vector<double> &b) {
        double most = 0;
        for (size_t r = 0; r < a.size(); ++r)
            most = std::max(most, std::abs(a[r] - b[r]));
        return most;
    };
    const auto plain = profile(after(0, 60)), base = profile(after(0.02, 60)), fast = profile(after(0.02, 240));
    const double changed = apart(base, plain), drift = apart(base, fast);
    QVERIFY2(changed > 0.05, qPrintable(QString("sharpen changed the picture by only %1").arg(changed)));
    QVERIFY2(drift < 0.15 * changed,
             qPrintable(QString("60 and 240 frames a second differ by %1, sharpen by %2").arg(drift).arg(changed)));
}

// Light flow turns the picture along the contours of its own light: a
// mark on the side of a glow goes round it, as far at 240 frames a
// second as at 60, and the glow keeps its light.
void TranceTests::lightFlowRunsAlongTheLight()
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

    struct Seen {
        double angle, green;
    };
    auto after = [&](double flow, int rate) {
        const CompiledPreset glow = presets::compile(fixture(qPrintable(
            QString("{ 'name': 'Glow', 'feedback': { 'decay': 1, 'lightFlow': %1 }, 'layers': [ "
                    "{ 'type': 'shape', 'sides': 64, 'radius': 0.6, 'color': '#00ff00', 'color2': '#000000', "
                    "'alpha': 'below(frame, 1.5)', 'alpha2': 'below(frame, 1.5)' }, "
                    "{ 'type': 'shape', 'sides': 16, 'radius': 0.04, 'x': 0.25, 'color': '#ff0000', "
                    "'alpha': 'below(frame, 1.5)', 'alpha2': 'below(frame, 1.5)', 'color2': '#ff0000' } ], "
                    "'post': { 'bloom': 0, 'vignette': 0 } }")
                .arg(flow))));
        QOpenGLFramebufferObject target(270, 270);
        Engine engine;
        engine.setPreset(glow, 0);
        for (int frame = 0; frame < rate; ++frame)
            engine.render(AudioFrame(), 1.0 / rate, target.handle(), 270, 270);
        const QImage image = target.toImage();
        double x = 0, y = 0, red = 0, green = 0;
        for (int row = 0; row < 270; ++row)
            for (int col = 0; col < 270; ++col) {
                const QColor c = image.pixelColor(col, row);
                x += c.redF() * (col - 134.5);
                y += c.redF() * (134.5 - row);
                red += c.redF();
                green += c.greenF();
            }
        return Seen{std::atan2(y / red, x / red), green};
    };
    const Seen still = after(0, 60), base = after(0.002, 60), fast = after(0.002, 240);
    QVERIFY2(std::abs(base.angle) > 0.2, qPrintable(QString("the mark only went %1 round").arg(base.angle)));
    QVERIFY2(std::abs(fast.angle / base.angle - 1) < 0.15,
             qPrintable(QString::number(fast.angle / base.angle) + " times as far round at 240 frames a second"));
    QVERIFY2(std::abs(base.green / still.green - 1) < 0.1,
             qPrintable(QString::number(base.green / still.green) + " times the glow's light"));
}

// Relief, edges and solarize change the picture on its way to the
// screen and never the trail: with them on for the first half second
// and off after, the picture a second in is the one drawn without them.
void TranceTests::postLooksStayOutOfTheTrail()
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

    // A soft disc that moves and leaves a long trail, which a look that
    // got into the feedback would carry on past the half second.
    auto after = [&](const QString &post, double seconds) {
        const CompiledPreset trail = presets::compile(fixture(qPrintable(
            QString("{ 'name': 'Trail', 'feedback': { 'decay': 0.99 }, 'layers': [ { 'type': 'shape', "
                    "'sides': 32, 'radius': 0.25, 'x': '0.5*sin(time*3)', 'color': '#ff8040', "
                    "'color2': '#000000', 'alpha': 1, 'alpha2': 1 } ], "
                    "'post': { 'bloom': 0, 'vignette': 0%1 } }")
                .arg(post))));
        QOpenGLFramebufferObject target(160, 90);
        Engine engine;
        engine.setPreset(trail, 0);
        for (int frame = 0; frame < int(seconds * 60); ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 160, 90);
        return target.toImage();
    };
    auto apart = [](const QImage &a, const QImage &b) {
        double most = 0;
        for (int row = 0; row < a.height(); ++row)
            for (int col = 0; col < a.width(); ++col) {
                const QColor x = a.pixelColor(col, row), y = b.pixelColor(col, row);
                most = std::max<double>({most, std::abs(x.redF() - y.redF()), std::abs(x.greenF() - y.greenF()),
                                 std::abs(x.blueF() - y.blueF())});
            }
        return most;
    };
    const QString looks = ", 'relief': 'below(time, 0.5)', 'edges': '-below(time, 0.5)', "
                          "'solarize': 'below(time, 0.5)'";
    QVERIFY2(apart(after(looks, 0.4), after("", 0.4)) > 0.2, "the looks didn't change the picture while on");
    const double left = apart(after(looks, 1), after("", 1));
    QVERIFY2(left <= 1.0 / 255, qPrintable(QString("the trail differs by %1 after the looks went off").arg(left)));
}

// Relief's highlights and edges' lines take the color under them: a red
// glow lit and outlined stays red, with no white shine.
void TranceTests::reliefKeepsTheHue()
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

    auto drawn = [&](double relief) {
        const CompiledPreset glow = presets::compile(fixture(qPrintable(
            QString("{ 'name': 'Glow', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'shape', 'sides': 64, "
                    "'radius': 0.6, 'color': '#ff0000', 'color2': '#400000', 'alpha': 1, 'alpha2': 1 } ], "
                    "'post': { 'bloom': 0, 'vignette': 0, 'relief': %1, 'edges': %1 } }")
                .arg(relief))));
        QOpenGLFramebufferObject target(320, 180);
        Engine engine;
        engine.setPreset(glow, 0);
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 320, 180);
        return target.toImage();
    };
    const QImage lit = drawn(1), plain = drawn(0);
    double changed = 0, other = 0;
    for (int row = 0; row < 180; ++row)
        for (int col = 0; col < 320; ++col) {
            const QColor a = lit.pixelColor(col, row);
            changed = std::max<double>(changed, std::abs(a.redF() - plain.pixelColor(col, row).redF()));
            other = std::max<double>({other, a.greenF(), a.blueF()});
        }
    QVERIFY2(changed > 0.1, qPrintable(QString("relief changed the red by only %1").arg(changed)));
    QVERIFY2(other < 0.02, qPrintable(QString("green or blue reached %1 in a red glow").arg(other)));
}

// A picture left to fade loses as much in three seconds at 144 or 240
// frames a second as at 60, whatever the card does with the digits its
// buffers can't keep. With no decay only the small subtraction that
// takes trails to black works on it, drain: 0.0012 every sixtieth of a
// second unless the preset says otherwise.
void TranceTests::fadeIsTheSameAtAnyRate()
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

    // White everywhere on the first frame only, then left to fade.
    for (const double drain : {0.0012, 0.004})
    for (const int rate : {60, 144, 240}) {
        const CompiledPreset white = presets::compile(fixture(qPrintable(
            QString("{ 'name': 'White', 'feedback': { 'decay': 1, 'drain': %1 }, 'layers': [ { 'type': 'shape', "
                    "'sides': 4, 'radius': 3, 'color': '#ffffff', 'color2': '#ffffff', 'alpha': 'below(frame, 1.5)', "
                    "'alpha2': 'below(frame, 1.5)' } ], 'post': { 'bloom': 0, 'vignette': 0 } }")
                .arg(drain))));
        QOpenGLFramebufferObject target(64, 64);
        Engine engine;
        engine.setPreset(white, 0);
        for (int frame = 0; frame < 3 * rate; ++frame)
            engine.render(AudioFrame(), 1.0 / rate, target.handle(), 64, 64);
        // The first frame is drawn after its own subtraction.
        const double expected = 1 - drain * 60 * (3 - 1.0 / rate);
        double mean = 0;
        const QImage image = target.toImage();
        for (int row = 0; row < 64; ++row)
            for (int col = 0; col < 64; ++col)
                mean += image.pixelColor(col, row).redF() / (64 * 64);
        QVERIFY2(std::abs(mean - expected) < 0.01, qPrintable(QString::number(mean) + " left at " +
                                                              QString::number(rate) + " frames a second, not " +
                                                              QString::number(expected)));
    }
}

// Color fade turns old light to the grey of its own brightness, as far in a
// second at any frame rate, and takes none of the light itself.
void TranceTests::colorFadeTakesOnlyTheColor()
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

    // Red everywhere on the first frame only, with nothing else to fade it.
    const CompiledPreset red = presets::compile(fixture(
        "{ 'name': 'Red', 'feedback': { 'decay': 1, 'drain': 0, 'colorFade': 0.03 }, 'layers': [ { 'type': 'shape', "
        "'sides': 4, 'radius': 3, 'color': '#990000', 'color2': '#990000', 'alpha': 'below(frame, 1.5)', "
        "'alpha2': 'below(frame, 1.5)' } ], 'post': { 'bloom': 0, 'vignette': 0 } }"));
    QVERIFY2(red.problems.isEmpty(), qPrintable(red.firstError()));
    for (const int rate : {30, 60, 144, 240}) {
        QOpenGLFramebufferObject target(64, 64);
        Engine engine;
        engine.setPreset(red, 0);
        for (int frame = 0; frame < rate; ++frame)
            engine.render(AudioFrame(), 1.0 / rate, target.handle(), 64, 64);
        QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
        double r = 0, g = 0, b = 0;
        const QImage image = target.toImage();
        for (int row = 0; row < 64; ++row)
            for (int col = 0; col < 64; ++col) {
                const QColor c = image.pixelColor(col, row);
                r += c.redF() / (64 * 64), g += c.greenF() / (64 * 64), b += c.blueF() / (64 * 64);
            }
        // The first frame is drawn after its own fade.
        const double left = std::pow(1 - 0.03, 60 * (1 - 1.0 / rate)), grey = 0.299 * 0.6;
        const QString found = QString("%1 %2 %3 at %4 frames a second").arg(r).arg(g).arg(b).arg(rate);
        QVERIFY2(std::abs(r - (grey + (0.6 - grey) * left)) < 0.01, qPrintable(found));
        QVERIFY2(std::abs(g - grey * (1 - left)) < 0.01 && std::abs(b - g) < 0.005, qPrintable(found));
        QVERIFY2(std::abs(0.299 * r + 0.587 * g + 0.114 * b - grey) < 0.005, qPrintable(found));
    }
}

// Bloom reaches as far across the screen in a small picture as in a
// large one, and far: past a bright edge it still shows a tenth of the
// screen's height out, where the quarter-size blur it replaced was gone.
void TranceTests::bloomReachesTheSameShareOfTheScreenAtAnySize()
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

    // A wide white disc on black, glowing everything it has.
    const CompiledPreset disc = presets::compile(fixture(
        "{ 'name': 'Disc', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'shape', 'sides': 64, 'radius': 0.2, "
        "'color': '#ffffff', 'color2': '#ffffff', 'alpha': 1, 'alpha2': 1 } ], "
        "'post': { 'bloom': 1, 'bloomThreshold': 0, 'vignette': 0 } }"));
    // Where the glow along the middle row, going out from the disc's
    // middle, first falls below each level, as a share of the screen's
    // half height.
    auto reach = [&](int size, double level) {
        QOpenGLFramebufferObject target(size, size);
        Engine engine;
        engine.setMaxLines(2160);
        engine.setPreset(disc, 0);
        for (int frame = 0; frame < 3; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), size, size);
        const QImage image = target.toImage();
        // Read between pixels, so that pictures of any size are read at
        // the same places.
        auto at = [&](double x) {
            const double col = (x * 0.5 + 0.5) * size - 0.5, row = size * 0.5 - 0.5;
            const int c = int(col), r = int(row);
            const double fc = col - c, fr = row - r;
            auto pixel = [&](int cc, int rr) { return image.pixelColor(cc, rr).redF(); };
            return (pixel(c, r) * (1 - fc) + pixel(c + 1, r) * fc) * (1 - fr) +
                   (pixel(c, r + 1) * (1 - fc) + pixel(c + 1, r + 1) * fc) * fr;
        };
        for (double x = 0.1; x < 1; x += 0.001)
            if (at(x) < level)
                return x;
        return 1.0;
    };
    // From where the glow is a tenth as bright as the disc to where it is
    // a fiftieth: where the disc's edge falls, which a small picture
    // draws a fraction of a pixel off, doesn't change it.
    auto spread = [&](int size) { return reach(size, 0.02) - reach(size, 0.1); };

    const double base = spread(540);
    QVERIFY2(reach(540, 2.5 / 255) > 0.2 + 0.2,
             qPrintable("the glow is gone " + QString::number(reach(540, 2.5 / 255) - 0.2) + " past the edge"));
    for (const int size : {270, 1080, 2160}) {
        const double other = spread(size);
        QVERIFY2(std::abs(other / base - 1) < 0.1,
                 qPrintable(QString::number(other / base) + " times as far at " + QString::number(size) + " lines"));
    }
}

// At 2160 lines the finest bloom level is a sixth of the picture's
// size, and a spark two pixels wide glows as much wherever it falls
// among the pixels under one of that level's. With the two by two taps
// that do for 1440 lines, the glow below went from 42 to 83 of 255 as
// the sparks moved.
void TranceTests::bloomTakesInEverySparkOfALargePicture()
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

    const int size = 2160;
    QOpenGLFramebufferObject target(size, size);
    QString problem;
    // One spark's glow is too faint to read, so 484 of them, each lighting
    // 2 by 2 pixels, one pixel of that level apart, light the middle of
    // the screen together; they move along by whole pixels. The glow is
    // read halfway between them, where they hardly reach.
    auto glow = [&](int shift) {
        const CompiledPreset sparks = presets::compile(fixture(
            QString("{ 'name': 'Sparks', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'shape', 'sides': 4, "
                    "'instances': 484, 'radius': 0.003, 'x': '%1 + (mod(n, 22) - 11) * %2', "
                    "'y': '(floor(n / 22) - 11) * %2', 'color': '#ffffff', 'color2': '#ffffff', 'alpha': 1, "
                    "'alpha2': 1 } ], 'post': { 'bloom': 1, 'bloomThreshold': 0, 'vignette': 0 } }")
                .arg(2.0 * shift / size)
                .arg(12.0 / size)
                .toUtf8()
                .constData()));
        Engine engine;
        engine.setMaxLines(size);
        engine.setPreset(sparks, 0);
        for (int frame = 0; frame < 3; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), size, size);
        problem += engine.error();
        const QImage image = target.toImage();
        double sum = 0;
        int count = 0;
        for (int row = -5; row < 5; ++row) {
            for (int col = -5; col < 5; ++col) {
                sum += image.pixelColor(size / 2 + shift + col * 6 + 3, size / 2 + row * 6 + 3).redF();
                ++count;
            }
        }
        return sum / count;
    };
    double low = 1e9, high = 0;
    for (int shift = 0; shift < 6; ++shift) {
        const double g = glow(shift);
        low = std::min(low, g);
        high = std::max(high, g);
    }
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    QVERIFY2(high > 0, "the sparks don't glow");
    QVERIFY2(low / high > 0.8, qPrintable("the glow goes from " + QString::number(low) + " to " +
                                          QString::number(high) + " as the sparks move"));
}

// A picture is worked out at the window's size up to the line limit:
// 1440 lines unless 2160 is asked for, and a smaller window at its own
// size either way.
void TranceTests::pictureKeepsToTheLineLimit()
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

    const CompiledPreset plain = presets::compile(fixture("{ 'name': 'Plain' }"));
    auto picture = [&](int width, int height, int lines) {
        QOpenGLFramebufferObject target(width, height);
        Engine engine;
        if (lines)
            engine.setMaxLines(lines);
        engine.setPreset(plain, 0);
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), width, height);
        return QSize(engine.pictureWidth(), engine.pictureHeight());
    };
    QCOMPARE(picture(3840, 2160, 0), QSize(2560, 1440));
    QCOMPARE(picture(3840, 2160, 2160), QSize(3840, 2160));
    QCOMPARE(picture(1280, 720, 2160), QSize(1280, 720));
    QCOMPARE(picture(1280, 720, 0), QSize(1280, 720));
    // Anything else asked for is held to 1440 to 2160.
    QCOMPARE(picture(3840, 2160, 4320), QSize(3840, 2160));
}
