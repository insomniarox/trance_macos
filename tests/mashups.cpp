// Changes of preset, mash-ups, exposure and the shader worker.
#include "tests.h"

// A change of preset runs both for its length: halfway through, the
// picture holds some of each, and at the end only the new one is left.
void TranceTests::engineChangesPresetsWithoutACut()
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

    const auto flood = [](const char *name, const char *color) {
        return presets::compile(fixture(QByteArray("{ 'name': '") + name +
            "', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'shape', 'sides': 4, 'radius': 3, 'color': '" +
            color + "', 'color2': '" + color + "', 'alpha2': 1 }, { 'type': 'wave', 'shape': 'circle' }, "
            "{ 'type': 'particles', 'emit': 'wave', 'flow': 1, 'field': 1, 'streak': 0.05 }, "
            "{ 'type': 'vectors' } ], 'background': { 'style': 'nebula' }, 'post': { 'bloom': 0, "
            "'vignette': 0 } }"));
    };
    const CompiledPreset red = flood("Red", "#ff0000"), blue = flood("Blue", "#0000ff");
    QVERIFY2(red.ok(), qPrintable(red.firstError()));

    QOpenGLFramebufferObject target(64, 64);
    Engine engine;
    engine.setTransitionStyle(1); // an even dissolve, so every pixel is partway
    engine.setPreset(red, 0);
    for (int frame = 0; frame < 5; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    QVERIFY(!engine.changing());
    QColor corner = target.toImage().pixelColor(4, 4);
    QVERIFY2(corner.red() > 200 && corner.blue() < 30, qPrintable(corner.name()));

    engine.setPreset(blue, 1.0);
    for (int frame = 0; frame < 30; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY(engine.changing());
    corner = target.toImage().pixelColor(4, 4);
    QVERIFY2(corner.red() > 30 && corner.blue() > 30, qPrintable(corner.name()));
    for (int frame = 0; frame < 40; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QVERIFY(!engine.changing());
    corner = target.toImage().pixelColor(4, 4);
    QVERIFY2(corner.blue() > 200 && corner.red() < 30, qPrintable(corner.name()));

    // Visitors drop in over it, and a title is written into it.
    QList<CompiledPreset> pool;
    for (const QJsonObject &visitor : Library::visitors()) {
        const CompiledPreset compiled = presets::compile(visitor);
        QVERIFY2(compiled.ok(), qPrintable(compiled.name + ": " + compiled.firstError()));
        pool.append(compiled);
    }
    QVERIFY(pool.size() >= 5);
    engine.setVisitors(pool, 1000);
    QImage title(200, 40, QImage::Format_ARGB32_Premultiplied);
    title.fill(Qt::white);
    engine.showText(title);
    int most = 0;
    for (int frame = 0; frame < 400; ++frame) {
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
        most = qMax(most, engine.visitorCount());
    }
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    QVERIFY(most >= 1);
    engine.setVisitors(pool, 0);
    engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
    QCOMPARE(engine.visitorCount(), 0);
}

// A change reshapes the waves of one preset into the other's, in order. A
// wave with an opacity of 0 is only a place for sparks to be born at, so it
// is no partner: here the seen wave lies low and the unseen one high, and
// halfway through a change either way the seen one has not left its place.
void TranceTests::changesLeaveUnseenWavesAlone()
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

    const auto line = [](const char *y, const char *alpha) {
        return presets::compile(fixture(
            QString("{ 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, 'layers': [ "
                    "{ 'type': 'wave', 'color': '#ffffff', 'thickness': 8, 'y': %1, 'alpha': %2 } ] }")
                .arg(QLatin1String(y), QLatin1String(alpha)).toUtf8().constData()));
    };
    const CompiledPreset seen = line("-0.5", "1"), unseen = line("0.5", "0");
    // The lit pixels near the seen wave's height, and everywhere else.
    const auto lit = [](const CompiledPreset &from, const CompiledPreset &to) {
        QOpenGLFramebufferObject target(128, 128);
        Engine engine;
        engine.setTransitionStyle(1);
        engine.setPreset(from, 0);
        for (int frame = 0; frame < 5; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        engine.setPreset(to, 1.0);
        for (int frame = 0; frame < 30; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 128, 128);
        const QImage image = target.toImage();
        std::pair<int, int> count{0, 0};
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qGreen(image.pixel(x, y)) > 24)
                    ++(std::abs(y - 96) < 6 ? count.first : count.second);
        return count;
    };
    for (const auto &[near, away] : {lit(seen, unseen), lit(unseen, seen)}) {
        QVERIFY2(near > 100, qPrintable(QString::number(near)));
        QCOMPARE(away, 0);
    }
}

// Ink and light keep how far each place has come in the picture's alpha, so
// nothing drawn onto the picture may change it. Here the picture stays
// black under layers of every kind drawn black, and each preset's shade
// paints the screen its own color: red going, blue coming. Light changes a
// black picture over only late, so halfway through any blue is something
// drawn that wrote into the alpha.
void TranceTests::changesThatRememberKeepTheirPlace()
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

    const auto black = [](const char *name, const char *shade) {
        QByteArray layers;
        for (const char *layer :
             {"'type': 'wave', 'shape': 'circle'", "'type': 'bars'", "'type': 'shape', 'radius': 0.5",
              "'type': 'shape', 'radius': 0.4, 'textured': true", "'type': 'terrain'",
              "'type': 'wireframe', 'solid': true", "'type': 'mesh', 'solid': true",
              "'type': 'particles', 'rate': 600, 'size': 6", "'type': 'vectors', 'thickness': 4"})
            layers += QByteArray(layers.isEmpty() ? "" : ", ") + "{ " + layer +
                      ", 'color': '#000000', 'alpha': 1, 'blend': 'over' }";
        return presets::compile(fixture(QByteArray("{ 'name': '") + name +
                                        "', 'feedback': { 'decay': 0, 'darkenCenter': true }, 'layers': [ " + layers +
                                        " ], 'post': { 'bloom': 0, 'vignette': 0 }, 'shade': '" + shade + "' }"));
    };
    const CompiledPreset going = black("Going", "r = 1"), coming = black("Coming", "b = 1");
    QVERIFY2(going.ok(), qPrintable(going.firstError()));
    QVERIFY2(coming.ok(), qPrintable(coming.firstError()));

    QOpenGLFramebufferObject target(160, 90);
    Engine engine;
    engine.setTransitionStyle(int(presets::transitionStyles().indexOf("light")));
    engine.setPreset(going, 0);
    for (int frame = 0; frame < 5; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 160, 90);
    engine.setPreset(coming, 2.0);
    const auto count = [&](bool blue) {
        const QImage image = target.toImage();
        int found = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const QColor c = image.pixelColor(x, y);
                found += blue ? c.blue() > 128 && c.red() < 128 : c.red() > 128 && c.blue() < 128;
            }
        return found;
    };
    for (int frame = 0; frame < 45; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 160, 90);
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    QVERIFY(engine.changing());
    QCOMPARE(count(false), 160 * 90);
    for (int frame = 0; frame < 90; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 160, 90);
    QVERIFY(!engine.changing());
    QCOMPARE(count(true), 160 * 90);
}

// A textured shape shows last frame's picture, whose alpha during ink and
// light is how far the change has come, not how solid the picture is. Here
// both presets cover the whole picture evenly, the coming one with red and
// then with a textured shape, a copy of the picture before. Done right, the
// screen stays one even color through an ink change, red taking over from
// blue everywhere at once. A shape that took the alpha as its own would let
// more red through where the change has come less far: the patches an ink
// change would leave on a textured preset (7 levels apart when tried). Light
// can't show it here, as an even picture changes over everywhere at once.
void TranceTests::texturedShapesStaySolidDuringInk()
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

    const auto cover = [](const char *color, bool textured) {
        return QByteArray("{ 'type': 'shape', 'sides': 64, 'radius': 2, 'stretch': 1, 'color': '") + color +
               "', 'alpha': 1, 'color2': '" + color + "', 'alpha2': 1, 'blend': 'over', 'textured': " +
               (textured ? "true" : "false") + " }";
    };
    const auto preset = [](const char *name, const QByteArray &layers) {
        return presets::compile(fixture(QByteArray("{ 'name': '") + name +
                                        "', 'feedback': { 'decay': 0 }, 'layers': [ " + layers +
                                        " ], 'post': { 'bloom': 0, 'vignette': 0 } }"));
    };
    const CompiledPreset going = preset("Going", cover("#0000ff", false));
    const CompiledPreset coming = preset("Coming", cover("#ff0000", false) + ", " + cover("#ffffff", true));
    QVERIFY2(going.ok(), qPrintable(going.firstError()));
    QVERIFY2(coming.ok(), qPrintable(coming.firstError()));

    QOpenGLFramebufferObject target(160, 90);
    Engine engine;
    engine.setTransitionStyle(int(presets::transitionStyles().indexOf("ink")));
    engine.setPreset(going, 0);
    for (int frame = 0; frame < 5; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 160, 90);
    engine.setPreset(coming, 2.0);
    // The widest spread of red across the screen in any frame of the change.
    int spread = 0, worstFrame = 0;
    for (int frame = 0; frame < 120; ++frame) {
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 160, 90);
        const QImage image = target.toImage();
        int least = 255, most = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const int red = image.pixelColor(x, y).red();
                least = std::min(least, red);
                most = std::max(most, red);
            }
        if (most - least > spread) {
            spread = most - least;
            worstFrame = frame;
        }
    }
    QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
    QVERIFY2(spread <= 2,
             qPrintable(QString("red spreads %1 levels across the screen at frame %2").arg(spread).arg(worstFrame)));
}

// The shaders tell the patterns apart by names made from the transition
// list, not by their places in it. Each pattern must draw a picture of its
// own halfway through a change: one that fell into another's branch, or into
// the dissolve a pattern with no branch gets, would draw the same as that
// one. The shades paint the screen red going and blue coming, so the
// picture is the pattern itself.
void TranceTests::transitionsDrawTheirOwnPatterns()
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

    const auto preset = [](const char *name, const char *shade) {
        return presets::compile(fixture(QByteArray("{ 'name': '") + name +
                                        "', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'shape', 'color': "
                                        "'#000000' } ], 'post': { 'bloom': 0, 'vignette': 0 }, 'shade': '" +
                                        shade + "' }"));
    };
    const CompiledPreset going = preset("Going", "r = 1"), coming = preset("Coming", "b = 1");
    QVERIFY2(going.ok(), qPrintable(going.firstError()));
    QVERIFY2(coming.ok(), qPrintable(coming.firstError()));

    const QStringList styles = presets::transitionStyles().mid(1); // all but "mixed"
    QList<QImage> pictures;
    for (const QString &style : styles) {
        QOpenGLFramebufferObject target(64, 36);
        Engine engine;
        engine.setTransitionStyle(int(presets::transitionStyles().indexOf(style)));
        engine.setPreset(going, 0);
        for (int frame = 0; frame < 3; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 36);
        engine.setPreset(coming, 1.0);
        for (int frame = 0; frame < 30; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 36);
        QVERIFY2(engine.error().isEmpty(), qPrintable(style + ": " + engine.error()));
        QCOMPARE(engine.changePattern(), style);
        pictures << target.toImage();
        for (qsizetype other = 0; other + 1 < pictures.size(); ++other)
            QVERIFY2(pictures[other] != pictures.last(),
                     qPrintable(style + " draws the same as " + styles[other]));
    }
}

// The ripples transition bends the picture as it goes, and no other does:
// with the same two presets a wipe draws its plain edge. Once the waves have
// eased out, the picture is the one a change without them ends on, to the
// last bit, though another change cut it short.
void TranceTests::ripplesComeAndGoWithAChange()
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

    const auto stripes = [](const char *name, const char *color) {
        return presets::compile(fixture(QByteArray("{ 'name': '") + name +
                                        "', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'bars', 'color': '" +
                                        color + "' }, { 'type': 'shape', 'radius': 0.6, 'color': '" + color +
                                        "' } ], 'post': { 'bloom': 0 } }"));
    };
    const CompiledPreset going = stripes("Going", "#cc4422"), coming = stripes("Coming", "#2244cc");
    QVERIFY2(going.ok(), qPrintable(going.firstError()));
    QVERIFY2(coming.ok(), qPrintable(coming.firstError()));

    QOpenGLFramebufferObject target(320, 180);
    Engine plain, rippling;
    plain.setTransitionStyle(int(presets::transitionStyles().indexOf("wipe")));
    rippling.setTransitionStyle(int(presets::transitionStyles().indexOf("ripples")));
    plain.setPreset(going, 0);
    rippling.setPreset(going, 0);
    // How far apart the two are after a frame each, in levels, at the most.
    const auto apart = [&] {
        QImage pictures[2];
        Engine *const engines[2] = {&plain, &rippling};
        for (int i = 0; i < 2; ++i) {
            engines[i]->render(AudioFrame(), 1.0 / 60, target.handle(), 320, 180);
            pictures[i] = target.toImage();
        }
        int most = 0;
        for (int y = 0; y < 180; ++y)
            for (int x = 0; x < 320; ++x) {
                const QRgb a = pictures[0].pixel(x, y), b = pictures[1].pixel(x, y);
                most = std::max({most, std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)),
                                 std::abs(qBlue(a) - qBlue(b))});
            }
        return most;
    };
    for (int frame = 0; frame < 10; ++frame)
        QCOMPARE(apart(), 0);
    plain.setPreset(coming, 1.0);
    rippling.setPreset(coming, 1.0);
    int most = 0;
    for (int frame = 0; frame < 40; ++frame)
        most = std::max(most, apart());
    QVERIFY2(most > 40, qPrintable(QString("only %1 levels apart").arg(most)));
    QVERIFY(rippling.changing());
    rippling.setTransitionStyle(int(presets::transitionStyles().indexOf("wipe")));
    rippling.setPreset(going, 1.0);
    plain.setPreset(going, 1.0);
    for (int frame = 0; frame < 60 + 37; ++frame)
        apart();
    QVERIFY2(rippling.error().isEmpty(), qPrintable(rippling.error()));
    QVERIFY(!rippling.changing());
    for (int frame = 0; frame < 10; ++frame)
        QCOMPARE(apart(), 0);
}

// The water moves the same at any frame rate, and stays water. The same
// front crosses it at four rates; halfway over, the water slopes the same in
// the same places, and the slope is what bends the picture. Then it settles
// smooth. Were the neighbours' drag set too strong, the step would overshoot
// and neighbouring cells swing apart in a checkerboard, but only once the
// front has passed: until then the water stands at its highest and is held.
void TranceTests::ripplesAreTheSameAtAnyRate()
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

    QOpenGLExtraFunctions *gl = context.extraFunctions();
    QString error;
    Wake wake;
    const auto build = [&](const char *shader) {
        return Engine::buildProgram(gl, context.isOpenGLES(), Engine::screenVertexShader(), shader, &error);
    };
    wake.create(gl, {build(Wake::followShader()), build(Wake::stepShader())});
    QVERIFY2(error.isEmpty(), qPrintable(error));
    GLuint vao = 0, picture = 0, reader = 0;
    gl->glGenVertexArrays(1, &vao);
    gl->glBindVertexArray(vao);
    gl->glGenTextures(1, &picture);
    gl->glGenFramebuffers(1, &reader);
    // A round front spreads from off the middle, reaching 1.2 in a second.
    const auto front = [&](double time) {
        std::vector<float> pixels(160 * 90 * 4);
        for (int y = 0; y < 90; ++y)
            for (int x = 0; x < 160; ++x)
                pixels[size_t((y * 160 + x) * 4 + 3)] = float(
                    std::clamp((time * 1.2 - std::hypot((x - 60) / 90.0, (y - 50) / 90.0)) * 8, 0.0, 1.0));
        gl->glBindTexture(GL_TEXTURE_2D, picture);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 160, 90, 0, GL_RGBA, GL_FLOAT, pixels.data());
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    };
    std::vector<float> water;
    const auto read = [&] {
        water.resize(size_t(wake.width() * Wake::Lines * 4));
        gl->glBindFramebuffer(GL_FRAMEBUFFER, reader);
        gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, wake.water(), 0);
        gl->glReadPixels(0, 0, wake.width(), Wake::Lines, GL_RGBA, GL_FLOAT, water.data());
    };
    const auto height = [&](int x, int y) { return double(water[size_t((y * wake.width() + x) * 4)]); };
    // Cut short, the waves ease out where they are: the bend doesn't jump.
    wake.fit(16.0 / 9);
    for (int frame = 1; frame <= 30; ++frame) {
        front(frame / 60.0);
        wake.advance(1.0 / 60, picture, true);
    }
    QCOMPARE(wake.strength(), 1.f);
    wake.advance(1.0 / 60, picture, false);
    QVERIFY2(wake.strength() > 0.98f, qPrintable(QString::number(wake.strength())));
    read();
    double highest = 0;
    for (int x = 0; x < wake.width(); ++x)
        highest = std::max(highest, height(x, Wake::Lines / 2));
    QVERIFY2(highest > 1, "the water was stilled");
    QHash<int, std::vector<float>> slopes;
    for (const int rate : {60, 30, 144, 240}) {
        wake.fit(16.0 / 9);
        for (int idle = 0; idle < 2; ++idle) // eased out, then at rest: the last rate leaves nothing
            wake.advance(10, picture, false);
        for (int frame = 1; frame <= rate / 2; ++frame) {
            front(double(frame) / rate);
            wake.advance(1.0 / rate, picture, true);
        }
        read();
        double size = 0, off = 0;
        for (int y = 0; y < Wake::Lines; ++y)
            for (int x = 1; x + 1 < wake.width(); ++x) {
                const double slope = (height(x + 1, y) - height(x - 1, y)) / 2;
                slopes[rate].push_back(float(slope));
                size += slope * slope;
                off += std::pow(slope - double(slopes[60][slopes[rate].size() - 1]), 2);
            }
        const QString found = QString("at %1: slope %2, off by %3 of it").arg(rate)
                                  .arg(std::sqrt(size / double(slopes[rate].size()))).arg(std::sqrt(off / size));
        QVERIFY2(size / double(slopes[rate].size()) > 1e-3, qPrintable(found));
        // At 144 the steps fall unevenly among the frames, up to a cell's
        // worth of the front either way.
        QVERIFY2(std::sqrt(off / size) < 0.4, qPrintable(found));

        for (int frame = rate / 2 + 1; frame <= 2 * rate; ++frame) {
            front(double(frame) / rate);
            wake.advance(1.0 / rate, picture, true);
        }
        read();
        double worst = 0;
        for (int y = 1; y + 1 < Wake::Lines; ++y)
            for (int x = 1; x + 1 < wake.width(); ++x)
                worst = std::max(worst, std::abs(height(x, y) - (height(x - 1, y) + height(x + 1, y) +
                                                                 height(x, y - 1) + height(x, y + 1)) / 4));
        QVERIFY2(worst < 0.05, qPrintable(QString("at %1: a cell stands %2 off its neighbours").arg(rate).arg(worst)));
    }
    wake.destroy();
    gl->glDeleteFramebuffers(1, &reader);
    gl->glDeleteTextures(1, &picture);
    gl->glDeleteVertexArrays(1, &vao);
}

// What the layers draw makes the same waves at any frame rate: a disc goes
// across the picture, and the water a second in is compared. A disc standing
// still makes none, once it has been there a while.
void TranceTests::drawingLeavesTheSameWakeAtAnyRate()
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

    QOpenGLExtraFunctions *gl = context.extraFunctions();
    QString error;
    Wake wake;
    const auto build = [&](const char *shader) {
        return Engine::buildProgram(gl, context.isOpenGLES(), Engine::screenVertexShader(), shader, &error);
    };
    wake.create(gl, {build(Wake::followShader()), build(Wake::stepShader())});
    QVERIFY2(error.isEmpty(), qPrintable(error));
    GLuint vao = 0, pictures[2] = {}, reader = 0;
    gl->glGenVertexArrays(1, &vao);
    gl->glBindVertexArray(vao);
    gl->glGenTextures(2, pictures);
    gl->glGenFramebuffers(1, &reader);
    // The disc at this place across, with this light drawn this frame.
    const auto disc = [&](GLuint picture, double across, double light) {
        std::vector<float> pixels(size_t(320 * 180 * 4));
        for (int y = 0; y < 180; ++y)
            for (int x = 0; x < 320; ++x) {
                const double in = std::clamp((0.2 - std::hypot(x / 180.0 - across, y / 180.0 - 0.5)) * 30, 0.0, 1.0);
                for (int c = 0; c < 3; ++c)
                    pixels[size_t((y * 320 + x) * 4 + c)] = float(light * in);
                pixels[size_t((y * 320 + x) * 4 + 3)] = 1;
            }
        gl->glBindTexture(GL_TEXTURE_2D, picture);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 320, 180, 0, GL_RGBA, GL_FLOAT, pixels.data());
        for (const GLenum filter : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
            gl->glTexParameteri(GL_TEXTURE_2D, filter, GL_LINEAR);
    };
    const auto read = [&](unsigned texture, int channel) {
        std::vector<float> sheet(size_t(wake.width() * Wake::Lines * 4)), one;
        gl->glBindFramebuffer(GL_FRAMEBUFFER, reader);
        gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        gl->glReadPixels(0, 0, wake.width(), Wake::Lines, GL_RGBA, GL_FLOAT, sheet.data());
        for (size_t i = size_t(channel); i < sheet.size(); i += 4)
            one.push_back(sheet[i]);
        return one;
    };
    const auto size = [](const std::vector<float> &a, const std::vector<float> &b) {
        double sum = 0;
        for (size_t i = 0; i < a.size(); ++i)
            sum += std::pow(a[i] - (b.empty() ? 0 : b[i]), 2);
        return std::sqrt(sum / double(a.size()));
    };
    wake.fit(16.0 / 9);
    disc(pictures[1], 0.5, 0);
    std::vector<float> waves60;
    for (const int rate : {60, 30, 144, 240}) {
        for (const bool moving : {true, false}) {
            wake.advance(1.0 / rate, pictures[1], false); // at rest, then started anew
            for (int frame = 1; frame <= (moving ? rate : 3 * rate); ++frame) {
                // As much light a second at any rate, as the engine draws it.
                disc(pictures[0], moving ? 0.4 + double(frame) / rate : 0.9, 0.1 * 60 / rate);
                gl->glBindFramebuffer(GL_FRAMEBUFFER, wake.before());
                gl->glClearColor(0, 0, 0, 1);
                gl->glClear(GL_COLOR_BUFFER_BIT);
                wake.advance(1.0 / rate, pictures[0], false);
            }
            const std::vector<float> waves = read(wake.water(), 0);
            const QString found = QString("at %1, %2: waves %3").arg(rate)
                                      .arg(moving ? "moving" : "standing").arg(size(waves, {}));
            if (!moving) {
                QVERIFY2(size(waves, {}) < 0.05 * size(waves60, {}), qPrintable(found));
                continue;
            }
            if (rate == 60)
                waves60 = waves;
            const QString off = found + QString(", off by %1").arg(size(waves, waves60) / size(waves60, {}));
            qInfo() << qPrintable(off);
            QVERIFY2(size(waves, {}) > 0.01, qPrintable(off));
            QVERIFY2(size(waves, waves60) < 0.2 * size(waves60, {}), qPrintable(off));
        }
    }
    wake.destroy();
    gl->glDeleteFramebuffers(1, &reader);
    gl->glDeleteTextures(2, pictures);
    gl->glDeleteVertexArrays(1, &vao);
}

// Each of the two settings that read the wake changes the picture, and
// only a preset that uses one has the wake made.
void TranceTests::wakeSettingsDrawOnlyWhenUsed()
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

    const auto preset = [](const char *feedback, const char *post) {
        return presets::compile(fixture(QByteArray("{ 'name': 'Disc', 'feedback': { 'decay': 0.97") + feedback +
                                        " }, 'layers': [ { 'type': 'shape', 'sides': 5, 'radius': 0.3, 'x': "
                                        "'0.7*sin(time*5)', 'color': '#ffffff' } ], 'post': { 'bloom': 0.5" + post +
                                        " } }"));
    };
    const auto picture = [](const CompiledPreset &preset) {
        QOpenGLFramebufferObject target(320, 180);
        Engine engine;
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 60; ++frame)
            engine.render(AudioFrame(), 1.0 / 60, target.handle(), 320, 180);
        return engine.error().isEmpty() ? target.toImage() : QImage();
    };
    const CompiledPreset plain = preset("", "");
    QVERIFY(!plain.readsWake);
    QVERIFY(!preset(", 'rippleFlow': 0", ", 'rippleBend': 0").readsWake);
    const QImage without = picture(plain);
    QVERIFY(!without.isNull());
    for (const auto &[feedback, post] : {std::pair{", 'rippleFlow': 0.012", ""}, {"", ", 'rippleBend': 0.5"}}) {
        const CompiledPreset used = preset(feedback, post);
        QVERIFY2(used.problems.isEmpty(), qPrintable(used.firstError()));
        QVERIFY(used.readsWake);
        const QImage with = picture(used);
        QVERIFY2(!with.isNull(), "an engine error");
        int changed = 0;
        for (int y = 0; y < 180; ++y)
            for (int x = 0; x < 320; ++x)
                changed += std::abs(qGray(with.pixel(x, y)) - qGray(without.pixel(x, y))) > 8;
        QVERIFY2(changed > 300, qPrintable(QString("%1%2 changed %3 pixels").arg(feedback, post).arg(changed)));
    }
}

// The water hears what the layers draw and nothing else: not a trail sliding
// by after the layer that drew it has gone, and not a window being widened,
// when the small copy it is measured against is made anew: that moves the
// edges of things a little, but must not strike as if all of it had just come. A preset
// that bends by the water then looks as one that doesn't. A setting made in
// frame code counts as used, and a color past all bounds leaves no mark.
void TranceTests::onlyDrawingMovesTheWater()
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

    const auto preset = [](const char *feedback, const char *shape, const char *post, const char *frame = "") {
        return presets::compile(fixture(QByteArray("{ 'name': 'Disc', 'frame': '") + frame + "', 'feedback': { " +
                                        feedback + " }, 'layers': [ { 'type': 'shape', 'sides': 5, 'radius': 0.3, " +
                                        shape + " } ], 'post': { 'bloom': 0" + post + " } }"));
    };
    // The most pixels by which the two look different over these frames.
    const auto apart = [](const CompiledPreset &a, const CompiledPreset &b, int from, int to,
                          const std::function<int(int)> &width) {
        QOpenGLFramebufferObject target(400, 180);
        Engine engines[2];
        engines[0].setPreset(a, 0);
        engines[1].setPreset(b, 0);
        int most = 0;
        for (int frame = 0; frame < to; ++frame) {
            QImage pictures[2];
            for (int i = 0; i < 2; ++i) {
                engines[i].render(AudioFrame(), 1.0 / 60, target.handle(), width(frame), 180);
                pictures[i] = target.toImage();
            }
            int changed = 0;
            for (int y = 0; frame >= from && y < 180; ++y)
                for (int x = 0; x < width(frame); ++x)
                    changed += std::abs(qGray(pictures[0].pixel(x, y)) - qGray(pictures[1].pixel(x, y))) > 24;
            most = std::max(most, changed);
        }
        return most;
    };
    const auto steady = [](int) { return 320; };
    const char *const slide = "'decay': 1, 'drain': 0, 'dx': 0.006, 'edge': 'wrap'";
    const char *const briefly = "'color': '#ffffff', 'alpha': 'below(time, 0.2)', 'alpha2': 'below(time, 0.2)'";
    int most = apart(preset(slide, briefly, ""), preset(slide, briefly, ", 'rippleBend': 1"), 150, 240, steady);
    QVERIFY2(most < 20, qPrintable(QString("a trail sliding by bent %1 pixels").arg(most)));

    const char *const still = "'decay': 0.9";
    const char *const white = "'color': '#ffffff', 'alpha2': 1, 'color2': '#ffffff'";
    most = apart(preset(still, white, ""), preset(still, white, ", 'rippleBend': 1"), 45, 330,
                 [](int frame) { return 320 + 7 * (frame / 30); });
    QVERIFY2(most < 200, qPrintable(QString("a change of size bent %1 pixels").arg(most)));

    // Far too bright for a few frames, then white and still. A little stays
    // bent, some 40 pixels here: an average coming down from so high may stop
    // a rounding short of where it belongs.
    const char *const wild = "'color': 'rgb(if(below(time, 0.3), 10^60, 1), 1, 1)', 'alpha2': 1, 'color2': '#ffffff'";
    most = apart(preset(still, wild, ""), preset(still, wild, ", 'rippleBend': 1"), 480, 500, steady);
    QVERIFY2(most < 200, qPrintable(QString("a color past all bounds left %1 pixels bent").arg(most)));

    QVERIFY(preset("'decay': 0.97", white, "", "rippleFlow = 0.01").readsWake);
    QVERIFY(preset("'decay': 0.97", white, "", "lightFlow = 0.005").readsLight);
    QVERIFY(!preset("'decay': 0.97", white, "", "spin = 0.01").readsWake);
}

// The wireframe layer: every form and style draws, a camera inside the
// form is no trouble, and its code moves points in three dimensions.
void TranceTests::engineDrawsWireframes()
{
    const CompiledPreset starter = presets::compile(QJsonObject{
        {"name", "Starter"}, {"layers", QJsonArray{presets::starterLayer("wireframe")}}});
    QVERIFY2(starter.problems.isEmpty(), qPrintable(starter.firstError()));
    const CompiledPreset bad = presets::compile(fixture(
        "{ 'name': 'Bad', 'layers': [ { 'type': 'wireframe', 'form': 'cube', 'point': 'z = z + depthh' } ] }"));
    QStringList paths;
    for (const auto &problem : bad.problems)
        paths << problem.path;
    QVERIFY2(paths.contains("layers.0.form") && paths.contains("layers.0.point"), qPrintable(paths.join(' ')));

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

    QOpenGLFramebufferObject target(320, 200);
    const auto lit = [&] {
        const QImage image = target.toImage();
        int count = 0;
        for (int y = 0; y < image.height(); y += 2)
            for (int x = 0; x < image.width(); x += 2)
                count += qGray(image.pixel(x, y)) > 24;
        return count;
    };
    const QStringList layers = {
        "{ 'type': 'wireframe', 'form': 'sheet', 'style': 'mesh', 'yaw': 'time' }",
        "{ 'type': 'wireframe', 'form': 'tube', 'style': 'lines', 'bins': 128, 'rows': 64 }",
        "{ 'type': 'wireframe', 'form': 'ring', 'style': 'strands', 'bins': 8, 'rows': 4 }",
        "{ 'type': 'wireframe', 'form': 'sphere', 'style': 'dots', 'thickness': 4 }",
        "{ 'type': 'wireframe', 'form': 'sheet', 'form2': 'sphere', 'morph': '0.5 + 0.5*sin(time*9)' }",
        // From inside: most of the tube is behind the camera.
        "{ 'type': 'wireframe', 'form': 'tube', 'depth': 4, 'radius': 1, 'pitch': 0, 'distance': 0.5 }",
        "{ 'type': 'wireframe', 'low': 9000, 'high': 100, 'speed': 60, 'point': 'z = z + 0.3*sin(x*4); a = a*(1 - i)' }",
    };
    Engine engine;
    engine.setTheme(presets::defaultThemeColors());
    for (const QString &layer : layers) {
        const CompiledPreset preset = presets::compile(fixture(
            ("{ 'name': 'Wire', 'feedback': { 'decay': 0 }, 'layers': [ " + layer +
             ", { 'type': 'particles', 'emit': 'wave' } ], 'post': { 'bloom': 0 } }").toUtf8()));
        QVERIFY2(preset.problems.isEmpty(), qPrintable(layer + ": " + preset.firstError()));
        Analyzer analyzer;
        std::vector<float> chunk(800 * 2);
        engine.setPreset(preset, 0);
        for (int frame = 0; frame < 60; ++frame) {
            synthesize(chunk.data(), 800, qint64(frame) * 800, 48000);
            analyzer.push(chunk.data(), 800);
            engine.render(analyzer.analyze(1.0 / 60), 1.0 / 60, target.handle(), 320, 200);
        }
        QVERIFY2(engine.error().isEmpty(), qPrintable(engine.error()));
        QVERIFY2(lit() > 40, qPrintable(layer + " is black"));
    }

    // The form is there in silence too, lying flat, and its code can
    // lift it off the screen's plane: a sheet seen edge-on is one line
    // until z is turned into height.
    const auto edgeOn = [](const char *code) {
        return presets::compile(fixture(QByteArray(
            "{ 'name': 'Edge', 'feedback': { 'decay': 0 }, 'layers': [ { 'type': 'wireframe', 'pitch': 0, "
            "'fog': 0, 'color': 'white', 'point': '") + code + "' } ], 'post': { 'bloom': 0, 'vignette': 0 } }"));
    };
    engine.setPreset(edgeOn(""), 0);
    for (int frame = 0; frame < 3; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 320, 200);
    const int flat = lit();
    QVERIFY2(flat > 20 && flat < 600, qPrintable(QString::number(flat)));
    engine.setPreset(edgeOn("y = z*0.5"), 0);
    for (int frame = 0; frame < 3; ++frame)
        engine.render(AudioFrame(), 1.0 / 60, target.handle(), 320, 200);
    QVERIFY2(lit() > flat * 3, qPrintable(QString("%1 then %2").arg(flat).arg(lit())));
}

void TranceTests::presetsTakeBackgroundsAndInteractingLayers()
{
    const CompiledPreset good = presets::compile(fixture(
        "{ 'name': 'Both', 'background': { 'style': 'stars', 'intensity': '0.3 + bass_att' }, 'feedback': { "
        "'darkenCenter': true }, 'layers': [ { 'type': 'bars' }, { 'type': 'particles', 'emit': 'bars', 'pull': "
        "'-2*beat', 'edge': 'wrap' }, { 'type': 'vectors', 'cols': 12 } ], 'post': { 'colorShift': 'time*0.1', "
        "'colorCurve': 2 } }"));
    QVERIFY2(good.ok(), qPrintable(good.firstError()));
    QVERIFY(good.compositeShader.contains("f_hash(cell"));
    QVERIFY(!good.compositeShader.contains("%bg_"));
    const CompiledPreset bad = presets::compile(fixture(
        "{ 'name': 'Bad', 'background': { 'style': 'lava' }, 'layers': [ { 'type': 'particles', 'emit': "
        "'nowhere' } ] }"));
    QStringList paths;
    for (const auto &problem : bad.problems)
        paths << problem.path;
    QVERIFY2(paths.contains("background.style") && paths.contains("layers.0.emit"), qPrintable(paths.join(' ')));
}

void TranceTests::mashupsHoldTogether()
{
    QTemporaryDir directory;
    App app(directory.path(), false);
    QVERIFY(app.show().visitorPool().size() >= 5);
    for (int round = 0; round < 12; ++round) {
        QVERIFY(app.show().mashup());
        QVERIFY(app.editor().name().contains(" × "));
        QVERIFY2(app.editor().problems().isEmpty() || !app.editor().problems().first().toMap().value("error").toBool(),
                 qPrintable(app.editor().name()));
        QVERIFY(!app.editor().dirty());
    }
    // Next goes on from its first part, the row the list lights for it, not
    // from the top of the list; so does previous with nothing to go back to.
    const QString first = app.show().mashupParts().first();
    const auto &presets = app.catalog().library().presets();
    app.show().next();
    QCOMPARE(app.editor().name(), presets[app.catalog().rotation().step(first, 1)].name);
    QVERIFY(app.show().mashupParts().isEmpty());
    QVERIFY(app.show().mashup());
    app.show().previous();
    QCOMPARE(app.editor().name(), presets[app.catalog().rotation().step(first, 1)].name);
    QVERIFY(app.show().mashup());
    // A mash-up is nobody's until it is saved; saved, it is a preset of
    // its own, with its own row and no parts.
    QVERIFY(!app.editor().yours());
    QVERIFY(app.editor().save());
    QVERIFY(app.editor().yours());
    QVERIFY(app.show().mashupParts().isEmpty());
}

// A mash-up takes its motion from one preset and its layers from
// another. A preset that only moves through its layers has no motion to
// lend, and is never asked for it.
void TranceTests::mashupsBorrowMotionOnlyFromPresetsThatMove()
{
    QVERIFY(presets::moves(fixture("{ 'feedback': { 'zoom': 1.02 } }")));
    QVERIFY(presets::moves(fixture("{ 'feedback': { 'rot': '0.01*sin(time)' } }")));
    QVERIFY(presets::moves(fixture("{ 'feedback': { 'decay': 0.9 }, 'pixel': 'dx = 0.01' }")));
    QVERIFY(!presets::moves(fixture("{ 'feedback': { 'decay': 0.9, 'blur': 0.3, 'zoom': 1 } }")));
    QVERIFY(!presets::moves(fixture("{ 'layers': [] }")));

    QTemporaryDir dir;
    App app(dir.path(), false);
    QStringList still;
    for (int i = 0; i < app.library().presets().size(); ++i)
        if (!presets::moves(app.library().load(i)))
            still << app.library().presets()[i].name;
    QVERIFY(still.contains("Pendulum"));
    QVERIFY(still.contains("Clockwork"));
    for (int i = 0; i < 60; ++i) {
        if (!app.show().mashup())
            continue;
        const QString lender = app.editor().name().section(" × ", 0, 0);
        QVERIFY2(!still.contains(lender), qPrintable(app.editor().name()));
    }
}

// The decay, the glow, the brightness and the gamma are set against the
// layers, so they come with them, not with the motion or the look:
// Loom's dense threads under Deep Field's slow fade burned the screen
// white.
void TranceTests::mashupsTakeTheLightWithTheLayers()
{
    QVERIFY(presets::lightSettings().contains(std::pair<QString, QString>("feedback", "decay")));
    QVERIFY(presets::lightSettings().contains(std::pair<QString, QString>("post", "bloom")));
    // Spillway draws in white for its colorize to color; under a look
    // without colorize its lines filled the screen white.
    QVERIFY(presets::lightSettings().contains(std::pair<QString, QString>("post", "colorize")));
    QTemporaryDir dir;
    App app(dir.path(), false);
    int checked = 0;
    for (int i = 0; i < 60; ++i) {
        if (!app.show().mashup())
            continue;
        const QString drawn = app.editor().name().section(" × ", 1);
        const int index = app.library().indexOf(drawn);
        QVERIFY2(index >= 0, qPrintable(drawn));
        const QJsonObject from = app.library().load(index);
        for (const auto &[section, key] : presets::lightSettings()) {
            const QJsonValue want = from.value(section).toObject().value(key);
            const QJsonValue got = app.editor().json().value(section).toObject().value(key);
            QVERIFY2(got == want, qPrintable(app.editor().name() + ": " + section + "." + key));
        }
        ++checked;
    }
    QVERIFY(checked > 0);
}

// Umbra's layers are a plain plate its shade paints on; under another
// preset's shade the screen was blank.
void TranceTests::mashupsKeepAShadeWithItsLayers()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    int kept = 0;
    for (int i = 0; i < 40 || (kept == 0 && i < 400); ++i) {
        if (!app.show().mashup())
            continue;
        const QStringList parts = app.show().mashupParts();
        const auto shadeOf = [&](const QString &name) {
            return app.library().load(app.library().indexOf(name)).value("shade");
        };
        const QJsonValue own = shadeOf(parts[1]);
        QCOMPARE(app.editor().json().value("shade"), own.isUndefined() ? shadeOf(parts[2]) : own);
        kept += !own.isUndefined();
    }
    QVERIFY(kept > 0);
}

// Neon Tunnel's zoom under Accretion's slow fade burned the screen white:
// each frame spread the light wider than the fade took it away.
void TranceTests::mashupsThrowBackTrailsThatGatherLight()
{
    const auto gain = [](const QJsonObject &json) { return presets::trailGain(presets::compile(json)); };
    QCOMPARE(gain(fixture("{ 'feedback': { 'decay': 0.5, 'zoom': 1 } }")), 0.5);
    QVERIFY(std::abs(gain(fixture("{ 'feedback': { 'decay': 0.5, 'zoom': '1 + 0.1*bass_att' } }")) - 0.605) < 1e-9);

    QTemporaryDir dir;
    QVERIFY(QDir().mkpath(dir.path() + "/presets"));
    for (int i = 0; i < 50; ++i) {
        QFile file(dir.path() + QString("/presets/rush-%1.json").arg(i));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QString(R"({ "name": "Rush %1", "feedback": { "zoom": 1.1, "decay": 0.99 },)"
                           R"( "layers": [ { "type": "wave" } ] })")
                       .arg(i)
                       .toUtf8());
    }
    App app(dir.path(), false);
    QJsonObject burning = app.library().load(app.library().indexOf("Neon Tunnel"));
    QJsonObject feedback = burning.value("feedback").toObject();
    const int accretion = app.library().indexOf("Accretion");
    feedback["decay"] = app.library().load(accretion).value("feedback").toObject().value("decay");
    burning["feedback"] = feedback;
    QVERIFY(gain(burning) > 1.1);
    int lent = 0;
    for (int i = 0; i < 60 || (lent == 0 && i < 400); ++i) {
        if (!app.show().mashup())
            continue;
        const QString name = app.editor().name();
        QVERIFY2(gain(app.editor().json()) <= 1.02, qPrintable(name));
        lent += name.startsWith("Rush");
    }
    // Over layers with a quick fade their zoom is still taken.
    QVERIFY(lent > 0);
}

// The debug overlay names a mash-up's four sources, and each kind of
// layer with its blend.
void TranceTests::overlayNamesTheMashupsPartsAndBlends()
{
    QTemporaryDir dir;
    App app(dir.path(), false);
    QVERIFY(app.show().select("Loom"));
    QVERIFY(app.show().stats().value("parts").toStringList().isEmpty());
    QCOMPARE(app.show().stats().value("layerSummary").toString(), QString("wave ×6 add, particles add"));
    QVERIFY(app.show().mashup());
    const QStringList parts = app.show().stats().value("parts").toStringList();
    QCOMPARE(parts.size(), qsizetype(4));
    QCOMPARE(parts[0] + " × " + parts[1], app.editor().name());
    QVERIFY(app.show().select("Loom"));
    QVERIFY(app.show().stats().value("parts").toStringList().isEmpty());
}

// A preset that draws nothing would leave a mash-up of its layers
// black, so it lends its motion but never its layers.
void TranceTests::mashupsBorrowLayersOnlyFromPresetsThatDraw()
{
    QVERIFY(presets::draws(fixture("{ 'layers': [ { 'type': 'wave' } ] }")));
    QVERIFY(presets::draws(fixture("{ 'layers': [ { 'type': 'wave', 'enabled': 'above(beat, 0.5)' } ] }")));
    QVERIFY(!presets::draws(fixture("{ 'layers': [] }")));
    QVERIFY(!presets::draws(fixture("{ 'feedback': { 'zoom': 1.02 } }")));
    QVERIFY(!presets::draws(fixture("{ 'layers': [ { 'type': 'wave', 'enabled': false }, "
                                    "{ 'type': 'bars', 'enabled': 0 } ] }")));

    QTemporaryDir dir;
    QVERIFY(QDir().mkpath(dir.path() + "/presets"));
    for (int i = 0; i < 50; ++i) {
        QFile file(dir.path() + QString("/presets/bare-%1.json").arg(i));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QString(R"({ "name": "Bare %1", "feedback": { "zoom": 1.02 }, "layers": [] })").arg(i).toUtf8());
    }
    App app(dir.path(), false);
    int lent = 0;
    // At least 40 draws, and on until one has lent: chance alone can keep
    // them all out of 40.
    for (int i = 0; i < 40 || (lent == 0 && i < 400); ++i) {
        if (!app.show().mashup())
            continue;
        const QString name = app.editor().name();
        QVERIFY2(!name.section(" × ", 1).startsWith("Bare"), qPrintable(name));
        lent += name.startsWith("Bare");
    }
    // Their motion is still taken.
    QVERIFY(lent > 0);
}

// Pixel code that sets the decay would bring the lender's fade back, so
// such a preset lends its layers but never its motion.
void TranceTests::mashupsBorrowNoMotionThatSetsItsOwnDecay()
{
    QTemporaryDir dir;
    QVERIFY(QDir().mkpath(dir.path() + "/presets"));
    for (int i = 0; i < 50; ++i) {
        QFile file(dir.path() + QString("/presets/self-fade-%1.json").arg(i));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QString(R"({ "name": "Self Fade %1", "pixel": "rot = 0.01\ndecay = 0.99",)"
                           R"( "layers": [ { "type": "wave" } ] })")
                       .arg(i)
                       .toUtf8());
    }
    App app(dir.path(), false);
    QVERIFY(app.library().indexOf("Self Fade 0") >= 0);
    int lent = 0;
    // At least 40 draws, and on until one has lent: chance alone can keep
    // them all out of 40.
    for (int i = 0; i < 40 || (lent == 0 && i < 400); ++i) {
        if (!app.show().mashup())
            continue;
        const QString name = app.editor().name();
        QVERIFY2(!name.startsWith("Self Fade"), qPrintable(name));
        lent += name.section(" × ", 1).startsWith("Self Fade");
    }
    // Their layers are still taken.
    QVERIFY(lent > 0);
}

// How a picture comes out lit, as render --json reports it.
void TranceTests::exposureIsMeasured()
{
    QImage image(10, 10, QImage::Format_RGB32);
    image.fill(Qt::white);
    QCOMPARE(measureExposure(image).clipped, 1.0);
    QCOMPARE(measureExposure(image).mean, 1.0);
    image.fill(Qt::black);
    QCOMPARE(measureExposure(image).clipped, 0.0);
    QCOMPARE(measureExposure(image).mean, 0.0);
    // One channel at the top is enough to count.
    image.fill(QColor(255, 0, 0));
    QCOMPARE(measureExposure(image).clipped, 1.0);
    QVERIFY(std::abs(measureExposure(image).mean - 0.299) < 1e-9);
    image.fill(QColor(249, 249, 249));
    QCOMPARE(measureExposure(image).clipped, 0.0);
}

// Not a check but a tool, run when asked: TRANCE_AUDIT=N renders every
// built-in preset and N mash-ups made the way the window makes them, to
// the demo track, and lists those that come out burnt or dark. It reads
// the picture at five moments, a second apart from the fourth second on,
// so the trails have built up. Burnt is more than 15% of the picture at
// the top, dark a mean under 3%. It never fails: the numbers depend on
// the graphics card and on the draw.
void TranceTests::mashupExposureAudit()
{
    const int count = qEnvironmentVariableIntValue("TRANCE_AUDIT");
    if (count <= 0)
        QSKIP("A tool: set TRANCE_AUDIT to how many mash-ups to render");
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

    const QByteArray track = AudioCapture::demoTrack();
    std::vector<float> demo(size_t(track.size() / 2));
    for (size_t i = 0; i < demo.size(); ++i)
        demo[i] = float(qFromLittleEndian<qint16>(track.constData() + i * 2)) / 32768.f;
    const auto measure = [&](const CompiledPreset &preset) {
        QOpenGLFramebufferObject target(640, 360);
        Engine engine;
        engine.setPreset(preset, 0);
        Analyzer analyzer;
        const int perFrame = analyzer.sampleRate() / 60;
        std::vector<float> chunk(size_t(perFrame) * 2);
        Exposure seen;
        for (int frame = 0; frame < 480; ++frame) {
            for (size_t i = 0; i < chunk.size(); ++i)
                chunk[i] = demo[(size_t(frame) * chunk.size() + i) % demo.size()];
            analyzer.push(chunk.data(), perFrame);
            engine.render(analyzer.analyze(1.0 / 60), 1.0 / 60, target.handle(), 640, 360);
            if (frame >= 240 && (frame + 1) % 60 == 0) {
                const Exposure now = measureExposure(target.toImage());
                seen.clipped += now.clipped / 5;
                seen.mean += now.mean / 5;
            }
        }
        return seen;
    };

    struct Seen {
        QString name;
        bool mashup;
        Exposure exposure;
    };
    QList<Seen> all;
    QTemporaryDir dir;
    App app(dir.path(), false);
    for (int i = 0; i < app.library().presets().size(); ++i) {
        const CompiledPreset preset = presets::compile(app.library().load(i));
        if (preset.ok())
            all.append({app.library().presets()[i].name, false, measure(preset)});
    }
    for (int i = 0; i < count; ++i) {
        if (!app.show().mashup())
            continue;
        const CompiledPreset preset = presets::compile(app.editor().json());
        if (preset.ok())
            all.append({app.editor().name(), true, measure(preset)});
    }
    std::sort(all.begin(), all.end(), [](const Seen &a, const Seen &b) {
        return a.exposure.clipped > b.exposure.clipped;
    });
    for (const bool mashups : {false, true}) {
        int seen = 0, burnt = 0, dark = 0;
        double clipped = 0;
        for (const Seen &one : all) {
            if (one.mashup != mashups)
                continue;
            ++seen;
            clipped += one.exposure.clipped;
            const bool isBurnt = one.exposure.clipped > 0.15, isDark = one.exposure.mean < 0.03;
            burnt += isBurnt;
            dark += isDark;
            if (isBurnt || isDark)
                qInfo("%-6s %5.1f%% at the top, mean %.3f  %s", isBurnt ? "burnt" : "dark",
                      one.exposure.clipped * 100, one.exposure.mean, qPrintable(one.name));
        }
        qInfo("%s: %d, %d burnt, %d dark, %.1f%% at the top on average", mashups ? "Mash-ups" : "Presets",
              seen, burnt, dark, seen ? clipped / seen * 100 : 0.0);
    }
}

// With somewhere else to build shaders, a preset comes on when they are
// ready and the one showing carries on until then; one overtaken before
// it was ready never shows.
void TranceTests::engineWaitsForShadersBuiltElsewhere()
{
    QOffscreenSurface surface;
    surface.create();
    QOpenGLContext context;
    QVERIFY(context.create());
    QVERIFY(context.makeCurrent(&surface));
    struct Slow : ProgramBuilder, QOpenGLExtraFunctions {
        struct Asked { int id; QString warp, composite; };
        QList<Asked> asked;
        QList<int> ready;
        void request(int id, const QString &warp, const QString &composite) override { asked.append({id, warp, composite}); }
        bool take(Result *result) override {
            if (ready.isEmpty())
                return false;
            const int id = ready.takeFirst();
            for (const Asked &job : asked) {
                if (job.id != id)
                    continue;
                result->id = id;
                result->warp = Engine::buildProgram(this, false, Engine::screenVertexShader(), job.warp, &result->error);
                result->composite = Engine::buildProgram(this, false, Engine::screenVertexShader(), job.composite, &result->error);
            }
            return true;
        }
    } builder;
    builder.initializeOpenGLFunctions();
    {
        Engine engine;
        engine.setProgramBuilder(&builder);
        QOpenGLFramebufferObject target(160, 90);
        Analyzer analyzer;
        auto draw = [&] { engine.render(analyzer.analyze(1.0 / 60), 1.0 / 60, target.handle(), 160, 90); };
        // Each compiled as the editor would, as a version of a document:
        // its edits share its number, another preset has its own.
        const auto of = [](quint64 document, CompiledPreset compiled) {
            compiled.document = document;
            return compiled;
        };
        const auto preset = [&](const char *name, const char *init, quint64 document) {
            return of(document, presets::compile(fixture(QByteArray("{ 'name': '") + name + "', 'init': '" + init +
                                                         "', 'layers': [ { 'type': 'wave' } ] }")));
        };
        engine.setPreset(preset("First", "mark = 1", 1), 0);
        draw();
        draw();
        QCOMPARE(builder.asked.size(), 1);
        QCOMPARE(engine.variable("mark"), 0.0); // nothing showing yet
        builder.ready << builder.asked[0].id;
        draw();
        QCOMPARE(engine.variable("mark"), 1.0);

        // The same preset with only a number changed needs no shaders
        // built: it is there on the next frame, and what its code had
        // built up carries over.
        engine.setPreset(of(1, presets::compile(fixture(
            "{ 'name': 'First', 'init': 'mark = 1', 'feedback': { 'zoom': 1.05 }, 'layers': [ { 'type': 'wave' } ] }"))), 0);
        draw();
        QCOMPARE(builder.asked.size(), 1);
        QCOMPARE(engine.variable("zoom"), 1.05);
        QCOMPARE(engine.variable("mark"), 1.0);

        // Two more in quick succession with different shaders: only the
        // later one arrives.
        engine.setPreset(preset("Second", "mark = 2", 2), 0);
        draw();
        engine.setPreset(of(3, presets::compile(fixture(
            "{ 'name': 'Third', 'init': 'mark = 3', 'pixel': 'dx = 0.01', 'layers': [ { 'type': 'wave' } ] }"))), 0);
        draw();
        QCOMPARE(builder.asked.size(), 3);
        QCOMPARE(engine.variable("mark"), 1.0);
        builder.ready << builder.asked[1].id << builder.asked[2].id;
        draw();
        QCOMPARE(engine.variable("mark"), 3.0);
        QVERIFY(engine.error().isEmpty());

        // A slider dragged while a change is being built: each tick
        // joins the build under way instead of starting another, and
        // the change still fades in rather than cutting.
        engine.setPreset(preset("Fourth", "mark = 4", 4), 4);
        draw();
        QCOMPARE(builder.asked.size(), 4);
        for (const char *zoom : {"1.01", "1.02", "1.03"}) {
            engine.setPreset(of(4, presets::compile(fixture(QByteArray("{ 'name': 'Fourth', 'init': 'mark = 4', "
                                                                        "'feedback': { 'zoom': ") + zoom +
                                                             " }, 'layers': [ { 'type': 'wave' } ] }"))), 0);
            draw();
        }
        QCOMPARE(builder.asked.size(), 4);
        QCOMPARE(engine.variable("mark"), 3.0);
        builder.ready << builder.asked[3].id;
        draw();
        QCOMPARE(engine.variable("mark"), 4.0);
        QCOMPARE(engine.variable("zoom"), 1.03);
        QVERIFY(engine.changing());

        // What carries over goes by the document, not the name (A3). A
        // rename is still the same preset, and carries on.
        const auto counting = [&](const char *name, quint64 document) {
            return of(document, presets::compile(fixture(QByteArray("{ 'name': '") + name +
                                                         "', 'init': 'count = 0', 'frame': 'count = count + 1', "
                                                         "'layers': [ { 'type': 'wave' } ] }")));
        };
        engine.setPreset(counting("Twin", 5), 0);
        draw();
        builder.ready << builder.asked.last().id;
        for (int i = 0; i < 10; ++i)
            draw();
        const double counted = engine.variable("count");
        QVERIFY(counted >= 5);
        engine.setPreset(counting("Twin renamed", 5), 0);
        draw();
        QVERIFY(engine.variable("count") > counted);
        // Another preset of the same name starts from nothing, as does
        // one with no document at all, like a render's.
        engine.setPreset(counting("Twin", 6), 0);
        draw();
        builder.ready << builder.asked.last().id;
        for (int i = 0; i < 3; ++i)
            draw();
        QVERIFY2(engine.variable("count") < 5, qPrintable(QString::number(engine.variable("count"))));
        for (int i = 0; i < 10; ++i)
            draw();
        engine.setPreset(counting("Twin", 0), 0);
        draw();
        builder.ready << builder.asked.last().id;
        for (int i = 0; i < 3; ++i)
            draw();
        QVERIFY2(engine.variable("count") < 5, qPrintable(QString::number(engine.variable("count"))));
    }
    context.doneCurrent();
}

// The worker the window uses: its own thread, with a context of its own
// that shares with the one drawing, so what it builds draws here.
void TranceTests::workerBuildsShadersOnItsOwnThread()
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface, buildSurface;
    if (!context.create())
        QSKIP("No OpenGL context here");
    surface.setFormat(context.format());
    surface.create();
    buildSurface.setFormat(context.format());
    buildSurface.create();
    if (!context.makeCurrent(&surface))
        QSKIP("No OpenGL context here");
    {
        ShaderWorker worker(&buildSurface);
        if (!worker.usable())
            QSKIP("No second context to share with here");
        Engine engine;
        engine.setProgramBuilder(&worker);
        QOpenGLFramebufferObject target(160, 90);
        Analyzer analyzer;
        const auto draw = [&] { engine.render(analyzer.analyze(1.0 / 60), 1.0 / 60, target.handle(), 160, 90); };
        // Drawing goes on while the worker builds; what it built comes
        // on at the first frame after.
        const auto drawUntil = [&](double mark) {
            QElapsedTimer waited;
            waited.start();
            while (engine.variable("mark") != mark && waited.elapsed() < 10000) {
                draw();
                QThread::msleep(5);
            }
            return engine.variable("mark") == mark;
        };
        const auto preset = [](const char *name, const char *init, const char *pixel) {
            return presets::compile(fixture(QByteArray("{ 'name': '") + name + "', 'init': '" + init +
                                            "', 'pixel': '" + pixel +
                                            "', 'layers': [ { 'type': 'wave', 'color': 'white' } ] }"));
        };
        engine.setPreset(preset("First", "mark = 1", "dx = 0.001"), 0);
        QVERIFY(drawUntil(1));
        QVERIFY(engine.error().isEmpty());
        // Asked for twice before either is ready, only the later comes on.
        engine.setPreset(preset("Second", "mark = 2", "dx = 0.002"), 0);
        draw();
        engine.setPreset(preset("Third", "mark = 3", "dy = 0.003"), 2);
        QVERIFY(drawUntil(3));
        for (int frame = 0; frame < 10; ++frame)
            draw();
        QVERIFY(engine.error().isEmpty());
        const QImage picture = target.toImage();
        int lit = 0;
        for (int y = 0; y < picture.height(); ++y)
            for (int x = 0; x < picture.width(); ++x)
                lit += qGray(picture.pixel(x, y)) > 40;
        QVERIFY2(lit > 50, "What the worker built draws nothing");
    }
    context.doneCurrent();
}
