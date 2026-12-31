// What a change of preset turns into what: lines, sparks and gathering.
#include "tests.h"

#include "morph.h"

#include <numeric>

namespace {

morph::Lines ring(int sides, float x, float y, float radius) {
    morph::Lines lines;
    lines.begin(true, false);
    for (int k = 0; k < sides; ++k) {
        const float a = float(k) / float(sides) * 6.2831853f;
        lines.add({x + radius * std::cos(a), y + radius * std::sin(a), 1, 0, 0, 1}, 0.01f);
    }
    return lines;
}

void join(morph::Lines &into, const morph::Lines &more) {
    for (const auto &line : more.lines) {
        into.begin(line.closed, line.dots);
        for (int k = 0; k < line.count; ++k)
            into.add(more.points[size_t(line.first + k)], more.halves[size_t(line.first + k)]);
    }
}

morph::Lines waveLine(int points) {
    morph::Lines lines;
    lines.begin(false, false);
    for (int k = 0; k < points; ++k) {
        const float t = float(k) / float(points - 1);
        lines.add({t * 2 - 1, 0.3f * std::sin(t * 9), 0, 0, 1, 1}, 0.01f);
    }
    return lines;
}

float toSegment(const morph::Point &p, const morph::Point &a, const morph::Point &b) {
    const float dx = b.x - a.x, dy = b.y - a.y, all = dx * dx + dy * dy;
    const float t = all > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / all, 0.f, 1.f) : 0.f;
    return std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
}

// How far the points of some lines lie from other lines, at the most.
float apart(const std::vector<morph::Stroke> &points, const std::vector<morph::Stroke> &lines) {
    float most = 0;
    for (const auto &stroke : points)
        for (const morph::Point &p : stroke.points) {
            float least = 1e9f;
            for (const auto &line : lines)
                for (size_t k = 0; k + (line.closed ? 0 : 1) < line.points.size(); ++k)
                    least = std::min(least, toSegment(p, line.points[k], line.points[(k + 1) % line.points.size()]));
            most = std::max(most, least);
        }
    return most;
}

std::vector<morph::Stroke> asStrokes(const morph::Lines &lines) {
    std::vector<morph::Stroke> strokes;
    for (const auto &line : lines.lines) {
        morph::Stroke stroke;
        stroke.closed = line.closed;
        stroke.points.assign(lines.points.begin() + line.first, lines.points.begin() + line.first + line.count);
        strokes.push_back(stroke);
    }
    return strokes;
}

// Draws frames of a change and hands each picture over.
class Film {
public:
    explicit Film(int width = 160, int height = 90) : m_width(width), m_height(height) {
        QSurfaceFormat format;
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        m_context.setFormat(format);
        if (!m_context.create())
            return;
        m_surface.setFormat(m_context.format());
        m_surface.create();
        if (!m_context.makeCurrent(&m_surface))
            return;
        m_target = std::make_unique<QOpenGLFramebufferObject>(width, height);
        engine = std::make_unique<Engine>();
    }
    bool ready() const { return bool(engine); }
    QImage play(int frames, double dt = 1.0 / 60) {
        for (int k = 0; k < frames; ++k)
            engine->render(AudioFrame(), dt, m_target->handle(), m_width, m_height);
        return m_target->toImage();
    }
    void style(const char *name) { engine->setTransitionStyle(int(presets::transitionStyles().indexOf(name))); }

private:
    QOpenGLContext m_context;
    QOffscreenSurface m_surface;
    std::unique_ptr<QOpenGLFramebufferObject> m_target;
    int m_width, m_height;

public:
    std::unique_ptr<Engine> engine; // after the context, so gone before it
};

// How many pixels are lit between two shares of the picture's width.
int lit(const QImage &image, double from, double to, int level = 24) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = int(from * image.width()); x < int(to * image.width()); ++x)
            count += qMax(qRed(image.pixel(x, y)), qMax(qGreen(image.pixel(x, y)), qBlue(image.pixel(x, y)))) > level;
    return count;
}

} // namespace

// Whatever the two sides are, a change sets off from the old lines and
// arrives at the new ones, every corner of them, and nothing else is drawn at
// either end: that is what keeps it from jumping there.
void TranceTests::linesSetOffAndArriveAsTheyAre()
{
    morph::Lines triangles, rings;
    for (int k = 0; k < 12; ++k)
        join(triangles, ring(3, float(k % 4) * 0.4f - 0.6f, float(k / 4) * 0.5f - 0.5f, 0.15f));
    for (int k = 0; k < 5; ++k)
        join(rings, ring(6, float(k) * 0.4f - 0.8f, 0, 0.18f));
    const morph::Lines wave = waveLine(100), triangle = ring(3, 0, 0, 0.5f), pentagon = ring(5, 0.4f, 0.2f, 0.3f);
    const std::pair<const morph::Lines *, const morph::Lines *> pairs[] = {
        {&triangle, &pentagon}, {&wave, &triangles}, {&triangles, &wave}, {&triangles, &rings},
        {&rings, &triangles},   {&wave, &pentagon},  {&pentagon, &rings}};
    for (const auto &[a, b] : pairs) {
        morph::Lines from = *a, into = *b;
        from.whole = into.whole = true;
        morph::Plan plan;
        plan.fit(from, into);
        QCOMPARE(plan.count(), std::max(from.count(), into.count()));
        for (const float mix : {0.f, 1.f}) {
            std::vector<morph::Stroke> strokes(size_t(plan.count()));
            for (int k = 0; k < plan.count(); ++k)
                plan.stroke(k, mix, from, into, strokes[size_t(k)]);
            const std::vector<morph::Stroke> end = asStrokes(mix < 0.5f ? from : into);
            QVERIFY2(apart(strokes, end) < 1e-3f, "it draws what is not there");
            QVERIFY2(apart(end, strokes) < 1e-3f, "it leaves some of it out");
        }
    }
}

// A dotted line has its own dots at its own end of the change, however many
// points the other side brings: with a dot at each of those it would be a solid
// line at once.
void TranceTests::dottedLinesKeepTheirDots()
{
    morph::Lines triangles;
    for (int k = 0; k < 12; ++k)
        join(triangles, ring(3, float(k % 4) * 0.4f - 0.6f, float(k / 4) * 0.5f - 0.5f, 0.15f));
    for (const morph::Lines &lines : {waveLine(100), ring(32, 0, 0, 0.5f)}) {
        morph::Lines dotted = lines;
        dotted.lines[0].dots = true;
        for (const morph::Lines &other : {triangles, waveLine(777), ring(200, 0.4f, 0, 0.3f)}) {
            morph::Plan going, coming;
            going.fit(dotted, other);
            coming.fit(other, dotted);
            const auto dots = [](const morph::Plan &plan, float mix, const morph::Lines &from, const morph::Lines &into) {
                double sum = 0;
                morph::Stroke stroke;
                for (int k = 0; k < plan.count(); ++k) {
                    plan.stroke(k, mix, from, into, stroke);
                    sum += std::accumulate(stroke.dots.begin(), stroke.dots.end(), 0.0);
                }
                return int(std::lround(sum));
            };
            QCOMPARE(dots(going, 0, dotted, other), dotted.lines[0].count);
            QCOMPARE(dots(going, 1, dotted, other), 0);
            QCOMPARE(dots(coming, 0, other, dotted), 0);
            QCOMPARE(dots(coming, 1, other, dotted), dotted.lines[0].count);
        }
    }
}

// The pairs are settled as a change begins. Copies that move past each other
// afterwards keep their partners, and one more or fewer moves none of the
// others.
void TranceTests::linesKeepTheirPartners()
{
    morph::Lines from, into;
    for (int k = 0; k < 6; ++k) {
        join(from, ring(3, float(k) * 0.3f - 0.75f, -0.5f, 0.1f));
        join(into, ring(4, float(k) * 0.3f - 0.75f, 0.5f, 0.1f));
    }
    morph::Plan plan;
    plan.fit(from, into);
    const auto middles = [&] {
        std::vector<float> x;
        morph::Stroke stroke;
        for (int k = 0; k < plan.count(); ++k) {
            plan.stroke(k, 0.5f, from, into, stroke);
            float sum = 0;
            for (const auto &p : stroke.points)
                sum += p.x;
            x.push_back(sum / float(stroke.points.size()));
        }
        return x;
    };
    // The old ones now run the other way round, so each line's middle moves by
    // half of what its old end did; with new partners none would.
    const std::vector<float> before = middles();
    for (auto &p : from.points)
        p.x = -p.x;
    plan.fit(from, into);
    const std::vector<float> after = middles();
    QVERIFY(std::abs(after.front() - before.front()) > 0.2f);
    join(into, ring(4, 0, 0.9f, 0.1f));
    plan.fit(from, into);
    QCOMPARE(plan.count(), 7);
}

void TranceTests::likeLayersPairUpFirst()
{
    using List = std::vector<int>;
    QCOMPARE(morph::pairUp({"wave", "shape"}, {"shape", "wave"}), (List{1, 0}));
    QCOMPARE(morph::pairUp({"wave", "wave"}, {"wave", "wave", "wave"}), (List{0, 1, -1}));
    QCOMPARE(morph::pairUp({"bars"}, {"", "terrain"}), (List{-1, 0}));
    QCOMPARE(morph::pairUp({"", "mesh", "wave"}, {"wave", "bars"}), (List{2, 1}));
    QCOMPARE(morph::pairUp({}, {"wave"}), (List{-1}));
}

// One preset's shape is on the left and the other's bars, grid or strokes are on
// the right: halfway there, something is lit between them, where neither ever
// draws. The even fade the layers had before leaves the middle black.
void TranceTests::layersTurnIntoOneAnother()
{
    const auto preset = [](const QByteArray &layer) {
        return presets::compile(fixture("{ 'name': 'Test', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, "
                                        "'layers': [ { 'alpha': 1, " +
                                        QByteArray(layer.contains("'color'") ? "" : "'color': '#ffffff', ") + layer +
                                        " } ] }"));
    };
    const CompiledPreset left = preset("'type': 'shape', 'x': -1.5, 'radius': 0.15, 'sides': 6, 'alpha2': 1");
    const QList<CompiledPreset> rights{
        preset("'type': 'shape', 'x': 1.5, 'radius': 0.15, 'sides': 3, 'instances': 4, 'y': 'n*0.2-0.3', 'alpha2': 1"),
        preset("'type': 'wave', 'shape': 'circle', 'x': 1.5, 'radius': 0.15, 'thickness': 6"),
        preset("'type': 'bars', 'layout': 'radial', 'x': 1.5, 'radius': 0.15"),
        preset("'type': 'mesh', 'x': 1.5, 'size': 0.15"),
        preset("'type': 'wireframe', 'x': 1.5, 'size': 0.12"),
        // These two have no place of their own, so only their right end is lit.
        preset("'type': 'terrain', 'width': 1.6, 'depth': 0.05, 'color': 'hsv(0, 0, t > 0.9 ? 1 : 0)'"),
        preset("'type': 'vectors', 'cols': 8, 'rows': 6, 'thickness': 6, 'color': 'hsv(0, 0, t > 0.8 ? 1 : 0)'")};
    // Every kind of layer that is made of lines: one that didn't lend them
    // would only fade, and nobody would notice.
    QStringList kinds = presets::layerTypes(), tried;
    kinds.removeOne("particles");
    for (const CompiledPreset &right : rights)
        tried << right.layers.first().type;
    kinds.sort();
    tried.sort();
    QCOMPARE(tried, kinds);
    Film film;
    if (!film.ready())
        QSKIP("No OpenGL context here");
    film.style("dissolve");
    QVERIFY2(left.ok(), qPrintable(left.firstError()));
    for (const CompiledPreset &right : rights) {
        QVERIFY2(right.ok(), qPrintable(right.firstError()));
        for (const auto &[from, into] : {std::pair{&left, &right}, std::pair{&right, &left}}) {
            film.engine->setPreset(*from, 0);
            QCOMPARE(lit(film.play(5), 0.3, 0.7), 0);
            film.engine->setPreset(*into, 1.0);
            const int between = lit(film.play(30), 0.3, 0.7);
            QVERIFY2(between > 5, qPrintable(from->layers.first().type + " to " + into->layers.first().type +
                                              QString(": %1 lit").arg(between)));
            QCOMPARE(lit(film.play(40), 0.3, 0.7), 0);
        }
    }
    // The debug overlay's count: the wave from the wave and the sparks from the
    // sparks, while the shape and the bars have nothing left to come from. When
    // all breaks up into sparks, only those that were sparks are paired.
    const auto kindsOf = [](const QByteArray &layers) {
        return presets::compile(fixture("{ 'name': 'Test', 'layers': [ " + layers + " ] }"));
    };
    const CompiledPreset two = kindsOf("{ 'type': 'wave' }, { 'type': 'particles' }");
    const CompiledPreset four = kindsOf("{ 'type': 'shape' }, { 'type': 'wave' }, { 'type': 'particles' }, { 'type': 'bars' }");
    QVERIFY(two.ok() && four.ok());
    for (const auto &[style, paired] : {std::pair{"dissolve", 2}, std::pair{"gather", 1}}) {
        film.style(style);
        film.engine->setPreset(two, 0);
        film.play(5);
        QCOMPARE(film.engine->pairedLayers(), std::pair(0, 0));
        film.engine->setPreset(four, 1.0);
        film.play(5);
        QCOMPARE(film.engine->pairedLayers(), std::pair(paired, 4));
        film.play(70);
        QCOMPARE(film.engine->pairedLayers(), std::pair(0, 0));
    }
    film.style("dissolve");
    // A layer that turns into one switched off fades where it is.
    const CompiledPreset line = preset("'type': 'wave', 'shape': 'circle', 'x': -1.5, 'radius': 0.15, 'thickness': 6");
    const CompiledPreset off = preset("'type': 'wave', 'shape': 'circle', 'x': 1.5, 'radius': 0.15, 'enabled': 0");
    QVERIFY(line.ok() && off.ok());
    film.engine->setPreset(line, 0);
    const int whole = lit(film.play(5), 0, 0.3);
    film.engine->setPreset(off, 1.0);
    QVERIFY(whole > 5 && lit(film.play(20), 0, 0.3) > 5);
    QCOMPARE(lit(film.play(50), 0, 1), 0);
    QVERIFY2(film.engine->error().isEmpty(), qPrintable(film.engine->error()));
}

// A row for each kind of layer: Qt Test stops a row after five minutes, and
// Windows draws these in software.
void TranceTests::changesStartAsThePresetWas_data()
{
    QTest::addColumn<QByteArray>("layer");
    for (const char *layer : {
             "'type': 'wireframe', 'style': 'dots', 'pitch': 0.4, 'distance': 1.5", "'type': 'wireframe', 'style': 'strands', 'pitch': 0.4",
             "'type': 'wireframe', 'style': 'mesh', 'pitch': 0.4", "'type': 'terrain', 'style': 'lines'",
             "'type': 'terrain', 'style': 'dots'", "'type': 'mesh', 'style': 'dots', 'shape': 'sphere', 'thickness': 3", "'type': 'mesh', 'style': 'edges'",
             "'type': 'vectors', 'dots': true, 'thickness': 6", "'type': 'shape', 'radius': 0.5, 'alpha2': 0.3",
             "'type': 'bars'"})
        QTest::newRow(layer) << QByteArray(layer);
}

// Before anything moves, a layer hands its place over to its lines: at the first
// frame the picture is as it was, and while they trade places it neither
// brightens nor dims much, however the layer is laid down. The measure is the
// preset left alone at the same moment, as some flicker by a quarter themselves.
// Nothing else changes here, as the next preset's one line has next to no light.
void TranceTests::changesStartAsThePresetWas()
{
    const auto preset = [](const QByteArray &layer) {
        return presets::compile(fixture("{ 'name': 'Test', 'feedback': { 'decay': 0.6 }, 'post': { 'bloom': 0, "
                                        "'vignette': 0, 'grain': 0 }, 'layers': [ { " + layer + " } ] }"));
    };
    const CompiledPreset faint = preset("'type': 'wave', 'color': '#ffffff', 'alpha': 0.001");
    const auto light = [](const QImage &image) {
        double sum = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                sum += qGray(image.pixel(x, y));
        return sum;
    };
    QFETCH(QByteArray, layer);
    for (const QByteArray blend : {"over", "add", "max"}) {
        const CompiledPreset one = preset(layer + ", 'color': '#ffffff', 'alpha': 0.3, 'blend': '" + blend + "'");
        QVERIFY2(one.ok(), qPrintable(one.firstError()));
        // What is filled turns into its outline, so its light does change.
        const bool filled = layer.contains("shape") || layer.contains("bars");
        // The light just after a change begins and six times over its first fifth.
        const auto lights = [&](bool change) {
            QList<double> seen;
            Film film(480, 270);
            if (!film.ready())
                return seen;
            film.style("dissolve");
            film.engine->setPreset(one, 0);
            film.play(30);
            if (change)
                film.engine->setPreset(faint, 6.0);
            seen << light(film.play(6));
            for (int k = 0; k < 6; ++k)
                seen << light(film.play(11));
            return seen;
        };
        const QList<double> alone = lights(false), changing = lights(true);
        if (alone.isEmpty() || changing.isEmpty())
            QSKIP("No OpenGL context here");
        for (int k = 0; k < alone.size(); ++k) {
            const double part = changing.at(k) / alone.at(k);
            const QString told = QString("%1, %2, reading %3: %4 of %5").arg(layer, blend).arg(k).arg(part).arg(alone.at(k));
            QVERIFY2(alone.at(k) > 500, qPrintable(told));
            QVERIFY2(k > 0 || std::abs(part - 1) < 0.05, qPrintable(told));
            QVERIFY2(filled || (part < 1.2 && part > 0.8), qPrintable(told));
        }
    }
}

// A dotted line fills its gaps as it turns into a drawn one, and many lines that
// close in on a few are longer on the way than at either end. The picture must
// not light up for it, as neither preset is as bright as that.
void TranceTests::changesOutshineNeitherPreset()
{
    const auto preset = [](const QByteArray &decay, const QByteArray &layer) {
        return presets::compile(fixture("{ 'name': 'Test', 'feedback': { 'decay': " + decay + " }, 'post': { 'bloom': 0, "
                                        "'vignette': 0, 'grain': 0 }, 'layers': [ { " + layer + ", 'color': '#ffffff' } ] }"));
    };
    const auto light = [](const QImage &image) {
        double sum = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                sum += qGray(image.pixel(x, y));
        return sum;
    };
    const CompiledPreset dots = preset("0.6", "'type': 'wireframe', 'style': 'dots', 'rows': 48, 'pitch': 0.3, 'width': 2, "
                                              "'depth': 1.8, 'distance': 2.8, 'thickness': 2.2");
    for (const QByteArray layer : {"'type': 'wave', 'thickness': 3", "'type': 'mesh', 'size': 0.6"}) {
        const CompiledPreset into = preset("0.9", layer);
        QVERIFY2(dots.ok() && into.ok(), qPrintable(dots.firstError() + into.firstError()));
        Film film(480, 270);
        if (!film.ready())
            QSKIP("No OpenGL context here");
        film.style("dissolve");
        film.engine->setPreset(dots, 0);
        const double before = light(film.play(60));
        film.engine->setPreset(into, 2.0);
        double most = 0;
        for (int k = 0; k < 11; ++k)
            most = std::max(most, light(film.play(10)));
        const double after = light(film.play(70));
        // Above 1, as the trails go over to the new one's length. It was 6 to 8.
        QVERIFY2(most < 3 * std::max(before, after),
                 qPrintable(QString("%1: %2 before, %3 at most, %4 after").arg(layer).arg(before).arg(most).arg(after)));
    }
}

// A frame that comes late, as one does while a graphics driver is busy with a
// change of preset, passes unseen: nothing is laid down all at once for it.
void TranceTests::lateFramesDoNotFlash()
{
    const CompiledPreset dots = presets::compile(fixture(
        "{ 'name': 'Test', 'feedback': { 'decay': 0.6 }, 'post': { 'bloom': 0, 'vignette': 0, 'grain': 0 }, 'layers': [ "
        "{ 'type': 'wireframe', 'style': 'dots', 'rows': 48, 'speed': 9, 'pitch': 0.3, 'width': 2, 'depth': 1.8, "
        "'distance': 2.8, 'thickness': 2.2, 'color': '#ffffff', 'alpha': 0.6 } ] }"));
    QVERIFY2(dots.ok(), qPrintable(dots.firstError()));
    // The most pixels brightly lit in the frames from the late ones on.
    const auto most = [&](const QList<double> &steps) {
        Film film(480, 270);
        if (!film.ready())
            return -1;
        film.engine->setPreset(dots, 0);
        film.play(120, 1.0 / 120);
        int count = 0;
        for (const double step : steps)
            count = std::max(count, lit(film.play(1, step), 0, 1, 140));
        return count;
    };
    const double even = 1.0 / 120, late = 0.024;
    const int steady = most(QList<double>(8, even));
    if (steady < 0)
        QSKIP("No OpenGL context here");
    QVERIFY2(steady > 100, qPrintable(QString::number(steady)));
    for (const QList<double> &steps : {QList<double>{late, even, even}, {late, late, even, even}, {late, 0.001, even, even}}) {
        const int seen = most(steps);
        QVERIFY2(seen < 1.3 * steady, qPrintable(QString("%1 lit after a late frame, %2 without").arg(seen).arg(steady)));
    }
}

// Lines go on over all of the old preset. Those behind something filled come in
// bit by bit, or they would jump in front of it as the change begins.
void TranceTests::hiddenLinesDoNotJumpInFront()
{
    const auto preset = [](const QByteArray &layers) {
        return presets::compile(fixture("{ 'name': 'Test', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0, "
                                        "'grain': 0 }, 'layers': [ " + layers + " ] }"));
    };
    const CompiledPreset faint = preset("{ 'type': 'wave', 'color': '#ffffff', 'alpha': 0.001 }");
    for (const QByteArray cover : {"'type': 'shape', 'sides': 4, 'radius': 3, 'color2': '#000000', 'alpha2': 1",
                                   "'type': 'mesh', 'shape': 'cube', 'solid': true, 'size': 4, 'thickness': 0"})
        for (const QByteArray lines :
             {"'type': 'mesh', 'size': 0.2", "'type': 'wireframe', 'size': 0.15",
              "'type': 'terrain', 'width': 0.2, 'y': -0.1, 'horizon': 0.1, 'height': 0", "'type': 'vectors', 'dots': true"}) {
            const CompiledPreset one = preset("{ " + lines + ", 'color': '#ffffff', 'alpha': 1, 'blend': 'over' }, { " + cover +
                                              ", 'color': '#000000', 'alpha': 1, 'blend': 'over' }");
            QVERIFY2(one.ok(), qPrintable(one.firstError()));
            Film film(160, 90);
            if (!film.ready())
                QSKIP("No OpenGL context here");
            film.style("dissolve");
            film.engine->setPreset(one, 0);
            const auto told = [&](const char *when, int many) {
                return QString("%1 under %2, %3: %4 lit").arg(lines, cover, when).arg(many);
            };
            // The middle, which the cover hides altogether.
            const int before = lit(film.play(30), 0.42, 0.58);
            QVERIFY2(before == 0, qPrintable(told("alone", before)));
            film.engine->setPreset(faint, 20.0);
            const int first = lit(film.play(6), 0.42, 0.58);
            QVERIFY2(first == 0, qPrintable(told("as the change begins", first)));
            const int later = lit(film.play(260), 0.42, 0.58);
            QVERIFY2(later > 0, qPrintable(told("later", later)));
        }
}

// The next preset's particles are none of its own here, so every spark it
// shows was the last one's. They are there on the change's first frame as they
// were, and fall by its gravity until long after the change.
void TranceTests::sparksFlyOnInTheNextPreset()
{
    const auto preset = [](const QByteArray &sparks) {
        return presets::compile(fixture("{ 'name': 'Test', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, "
                                        "'layers': [ { 'type': 'particles', 'color': '#ffffff', 'alpha': 1, "
                                        "'size': 6, 'speed': 0, 'drag': 0, 'life': 6, " + sparks + " } ] }"));
    };
    const CompiledPreset still = preset("'rate': 200, 'emit': 'point', 'area': 0.2, 'y': 0.4, 'gravity': 0");
    for (const QByteArray room : {"", ", 'depth': 0.5"}) {
        const CompiledPreset falling = preset("'rate': 0, 'gravity': 0.4" + room);
        QVERIFY2(still.ok(), qPrintable(still.firstError()));
        QVERIFY2(falling.ok(), qPrintable(falling.firstError()));
        Film film;
        if (!film.ready())
            QSKIP("No OpenGL context here");
        film.style("dissolve");
        film.engine->setPreset(still, 0);
        const QImage before = film.play(60);
        const int many = lit(before, 0, 1);
        QVERIFY(many > 100);
        film.engine->setPreset(falling, 1.0);
        const QImage first = film.play(1);
        QVERIFY2(std::abs(lit(first, 0, 1) - many) < many / 5, qPrintable(QString::number(lit(first, 0, 1))));
        const auto height = [](const QImage &image) {
            double sum = 0, count = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    if (qRed(image.pixel(x, y)) > 24)
                        sum += y, ++count;
            return count ? sum / count : -1;
        };
        const QImage after = film.play(120);
        QVERIFY(!film.engine->changing());
        QVERIFY2(height(after) > height(before) + 10,
                 qPrintable(QString("%1 to %2").arg(height(before)).arg(height(after))));
    }
}

// Gather leaves both presets' own layers out halfway: what is lit there is
// sparks, all over the way between the two, and none are left at the end.
void TranceTests::gatherBreaksUpAndSettles()
{
    const auto preset = [](const char *x) {
        return presets::compile(fixture(QByteArray("{ 'name': 'Test', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, "
                                                   "'layers': [ { 'type': 'shape', 'color': '#ffffff', 'alpha': 1, "
                                                   "'alpha2': 1, 'radius': 0.2, 'x': ") + x + " } ] }"));
    };
    Film film;
    if (!film.ready())
        QSKIP("No OpenGL context here");
    film.style("gather");
    film.engine->setPreset(preset("-1.4"), 0);
    film.play(5);
    film.engine->setPreset(preset("1.4"), 1.0);
    const QImage half = film.play(30);
    QVERIFY2(lit(half, 0.3, 0.7) > 100, qPrintable(QString::number(lit(half, 0.3, 0.7))));
    const QImage after = film.play(40);
    QCOMPARE(lit(after, 0, 0.7), 0);
    QVERIFY(lit(after, 0.7, 1) > 50);
}

// Changes cut short by others, in windows changing size, at uneven rates, in
// every transition, between presets of every kind of layer, some switched off
// and on or changing how many copies they have as they go. The picture must
// come out of it as the last preset's, whatever went before.
void TranceTests::changesCutShortLeaveNothingBehind()
{
    const char *const layers[] = {
        "'type': 'wave', 'mirror': 'quad'", "'type': 'wave', 'shape': 'circle', 'enabled': 'sin(time*40)'",
        "'type': 'shape', 'instances': '3+frame%7', 'sides': '3+frame%5'", "'type': 'bars', 'layout': 'radial'",
        "'type': 'bars', 'count': '8+frame%9'", "'type': 'terrain', 'rows': '8+frame%3'",
        "'type': 'wireframe', 'style': 'strands', 'solid': true", "'type': 'wireframe', 'distance': 0.3, 'pitch': 1.4",
        "'type': 'mesh', 'solid': true, 'instances': '1+frame%2'", "'type': 'particles', 'depth': 1, 'rate': 300",
        "'type': 'particles', 'emit': 'wave', 'rate': 300", "'type': 'vectors', 'enabled': 'cos(time*30)'"};
    constexpr int Count = int(std::size(layers));
    QList<CompiledPreset> all;
    for (int k = 0; k < Count; ++k) {
        all << presets::compile(fixture(QByteArray("{ 'name': 'Test', 'layers': [ { ") + layers[k] + " }, { " +
                                        layers[(k * 5 + 3) % Count] + " } ] }"));
        QVERIFY2(all.last().ok(), qPrintable(all.last().firstError()));
    }
    const CompiledPreset last = presets::compile(
        fixture("{ 'name': 'Test', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0, 'grain': 0 }, 'layers': [ { "
                "'type': 'shape', 'color': '#00ff00', 'color2': '#00ff00', 'alpha': 1, 'alpha2': 1 } ] }"));
    Film film(96, 54);
    if (!film.ready())
        QSKIP("No OpenGL context here");
    QOpenGLFramebufferObject small(64, 64);
    for (const QString &style : presets::transitionStyles()) {
        film.style(style.toLatin1().constData());
        for (int k = 0; k < Count; ++k) {
            film.engine->setPreset(all[(k * 7 + 1) % Count], 0.3);
            film.play(5 + k, k % 2 ? 1.0 / 144 : 1.0 / 24);
            if (k % 4 == 0)
                film.engine->render(AudioFrame(), 0.01, small.handle(), 64, 64);
        }
    }
    film.engine->setPreset(last, 0.3);
    const QImage image = film.play(60);
    QVERIFY2(film.engine->error().isEmpty(), qPrintable(film.engine->error()));
    QCOMPARE(lit(image, 0, 0.2), 0);
    const QRgb middle = image.pixel(48, 27);
    QVERIFY2(qGreen(middle) > 200 && qRed(middle) < 20 && qBlue(middle) < 20, qPrintable(QColor(middle).name()));
}

// All a spark takes along is how it was last drawn. So it looks no different
// in the first frame of a change, or of one that cuts another short, and like
// the new layer's own by the end.
void TranceTests::sparksKeepTheirLooks()
{
    const auto preset = [](const QByteArray &sparks) {
        return presets::compile(fixture("{ 'name': 'Test', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, "
                                        "'layers': [ { 'type': 'particles', 'speed': 0, 'drag': 0, 'life': 10, "
                                        "'gravity': 0, 'blend': 'max', " + sparks + " } ] }"));
    };
    const CompiledPreset red = preset("'rate': 200, 'emit': 'screen', 'color': '#ff0000', 'size': 8, 'alpha': 1"),
                         green = preset("'rate': 0, 'color': '#00ff00', 'size': 4, 'alpha': 0.8, 'depth': 0.5"),
                         blue = preset("'rate': 0, 'color': '#0000ff', 'size': 6, 'alpha': 1");
    for (const CompiledPreset *one : {&red, &green, &blue})
        QVERIFY2(one->ok(), qPrintable(one->firstError()));
    Film film;
    if (!film.ready())
        QSKIP("No OpenGL context here");
    film.style("dissolve");
    // The light of each color in the picture.
    const auto light = [](const QImage &image) {
        std::array<double, 3> sum{};
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const QRgb c = image.pixel(x, y);
                sum[0] += qRed(c);
                sum[1] += qGreen(c);
                sum[2] += qBlue(c);
            }
        return sum;
    };
    const auto same = [](const std::array<double, 3> &a, const std::array<double, 3> &b) {
        const double all = a[0] + a[1] + a[2];
        return std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) < 0.1 * all;
    };
    const auto told = [](const std::array<double, 3> &a, const std::array<double, 3> &b) {
        return QString("%1 %2 %3, then %4 %5 %6").arg(a[0]).arg(a[1]).arg(a[2]).arg(b[0]).arg(b[1]).arg(b[2]);
    };
    film.engine->setPreset(red, 0);
    const auto before = light(film.play(60));
    QVERIFY(before[0] > 1000 && before[1] == 0);
    film.engine->setPreset(green, 1.0);
    const auto first = light(film.play(1));
    QVERIFY2(same(before, first), qPrintable(told(before, first)));
    const auto halfway = light(film.play(29));
    QVERIFY2(halfway[0] > 0 && halfway[1] > 0, qPrintable(told(first, halfway)));
    film.engine->setPreset(blue, 1.0);
    const auto cut = light(film.play(1));
    QVERIFY2(same(halfway, cut), qPrintable(told(halfway, cut)));
    const auto last = light(film.play(80));
    QVERIFY(!film.engine->changing());
    QVERIFY2(last[2] > 1000 && last[0] == 0 && last[1] == 0, qPrintable(told(cut, last)));
}

// Sparks taken over last until the change is well on, however short-lived the
// new layer's own are, and don't keep those from being born. Where they are off
// the screen in no time, more have to come, or it would be empty at once.
void TranceTests::sparksLastThroughAChange()
{
    const auto preset = [](const QByteArray &sparks) {
        return presets::compile(fixture("{ 'name': 'Test', 'feedback': { 'decay': 0 }, 'post': { 'bloom': 0, 'vignette': 0 }, "
                                        "'layers': [ { 'type': 'particles', 'color': '#ffffff', 'alpha': 1, 'size': 6, "
                                        "'drag': 0, 'gravity': 0, 'emit': 'point', 'area': 0.3, " +
                                        QByteArray(sparks.contains("'speed'") ? "" : "'speed': 0, ") + sparks + " } ] }"));
    };
    const CompiledPreset many = preset("'rate': 400, 'x': -1, 'life': 8"),
                         brief = preset("'rate': 400, 'x': 1, 'life': 0.2, 'count': 100");
    QVERIFY2(many.ok(), qPrintable(many.firstError()));
    QVERIFY2(brief.ok(), qPrintable(brief.firstError()));
    Film film;
    if (!film.ready())
        QSKIP("No OpenGL context here");
    film.style("dissolve");
    film.engine->setPreset(many, 0);
    const int before = lit(film.play(60), 0, 0.5);
    QVERIFY(before > 200);
    film.engine->setPreset(brief, 2.0);
    const QImage halfway = film.play(60);
    const int left = lit(halfway, 0, 0.5), born = lit(halfway, 0.5, 1);
    QVERIFY2(left > before / 2, qPrintable(QString("%1 of %2 left").arg(left).arg(before)));
    QVERIFY2(born > 50, qPrintable(QString("%1 born").arg(born)));
    const int last = lit(film.play(90), 0, 0.5);
    QVERIFY2(last == 0, qPrintable(QString("%1 stay").arg(last)));

    const CompiledPreset fast = preset("'rate': 400, 'x': 0, 'life': 8, 'speed': 4"),
                         none = preset("'rate': 0, 'x': 0, 'life': 8");
    QVERIFY2(fast.ok(), qPrintable(fast.firstError()));
    QVERIFY2(none.ok(), qPrintable(none.firstError()));
    film.engine->setPreset(fast, 0);
    const int flying = lit(film.play(90), 0, 1);
    film.engine->setPreset(none, 3.0);
    const int still = lit(film.play(80), 0, 1);
    QVERIFY2(still > flying / 3, qPrintable(QString("%1 of %2 fly").arg(still).arg(flying)));
}

// Presets skipped one after another hand all their sparks on. No layer takes
// over more than one can shed, or they pile up until the frames stutter.
void TranceTests::changesInARowKeepTheirSparksInBounds()
{
    const CompiledPreset busy = presets::compile(
        fixture("{ 'name': 'Test', 'layers': [ { 'type': 'particles', 'rate': 2000, 'count': 4000, 'life': 10 } ] }"));
    QVERIFY2(busy.ok(), qPrintable(busy.firstError()));
    Film film;
    if (!film.ready())
        QSKIP("No OpenGL context here");
    film.engine->setPreset(busy, 0);
    film.play(180);
    int most = 0;
    for (int skip = 0; skip < 80; ++skip) {
        film.engine->setPreset(busy, 1.2);
        film.play(6);
        most = std::max(most, film.engine->particleCount());
    }
    // It has to come near the limit, or this says nothing: one layer's own and
    // as many guests, in each of the two presets of a change.
    QVERIFY2(most > 4000 && most <= 16000, qPrintable(QString::number(most)));
    QVERIFY2(film.engine->particleCount() < 9000, qPrintable(QString::number(film.engine->particleCount())));
}

// Sparks that a runaway force or flow throws past what a float holds are gone,
// not kept without a place until they die.
void TranceTests::sparksThrownTooFarAreGone()
{
    for (const QByteArray thrown : {"'drag': -3000", "'drag': -3000, 'depth': 1, 'blend': 'over'", "'flow': 1e30"}) {
        const CompiledPreset preset = presets::compile(
            fixture("{ 'name': 'Test', 'feedback': { 'zoom': 1.05 }, 'layers': [ { 'type': 'particles', 'emit': 'screen', "
                    "'rate': 600, 'count': 4000, 'life': 60, 'speed': 1, " + thrown + " } ] }"));
        QVERIFY2(preset.ok(), qPrintable(preset.firstError()));
        Film film;
        if (!film.ready())
            QSKIP("No OpenGL context here");
        film.engine->setPreset(preset, 0);
        film.play(180); // 1800 are born
        QVERIFY2(film.engine->particleCount() < 200, qPrintable(QString("%1: %2").arg(QString(thrown)).arg(film.engine->particleCount())));
    }
}

// Through a change the picture fades partly the old preset's way and partly the
// new one's, and the layers make up for the frame's length by both. By the new
// one's alone, a change out of a preset without trails went dark at 144.
void TranceTests::changesAreAsBrightAtAnyFrameRate()
{
    // The same light on the whole screen, laid down at once or built up in trails.
    const auto preset = [](const char *decay, const char *alpha) {
        return presets::compile(fixture(QString("{ 'name': 'Test', 'feedback': { 'decay': %1 }, 'post': { 'bloom': 0, 'vignette': 0 }, "
                                                "'layers': [ { 'type': 'shape', 'sides': 4, 'radius': 6, 'color': '#ffffff', "
                                                "'color2': '#ffffff', 'alpha': %2, 'alpha2': %2, 'borderAlpha': 0, 'blend': 'add' } ] }")
                                            .arg(QLatin1String(decay), QLatin1String(alpha)).toUtf8().constData()));
    };
    const CompiledPreset bare = preset("0", "0.4"), trails = preset("0.95", "0.02");
    QVERIFY2(bare.ok(), qPrintable(bare.firstError()));
    QVERIFY2(trails.ok(), qPrintable(trails.firstError()));
    Film film(32, 32);
    if (!film.ready())
        QSKIP("No OpenGL context here");
    film.style("dissolve");
    // Every tenth of a second of a change that takes one.
    const auto through = [&](const CompiledPreset &from, const CompiledPreset &into, int fps) {
        film.engine->setPreset(from, 0);
        film.play(3 * fps, 1.0 / fps);
        film.engine->setPreset(into, 1.0);
        QList<int> seen;
        for (int tenth = 0; tenth < 10; ++tenth)
            seen << qGray(film.play(fps / 10, 1.0 / fps).pixel(16, 16));
        return seen;
    };
    for (const auto &[from, into] : {std::pair(&bare, &trails), std::pair(&trails, &bare)}) {
        const QList<int> at60 = through(*from, *into, 60);
        for (const int fps : {30, 150, 240}) {
            const QList<int> seen = through(*from, *into, fps);
            for (int tenth = 0; tenth < 10; ++tenth)
                // Near, not exact: the more frames, the sooner the light follows,
                // by 21 at 240. By the new one's fading alone it was 74 off.
                QVERIFY2(std::abs(seen[tenth] - at60[tenth]) <= 25,
                         qPrintable(QString("%1 tenths in: %2 at 60, %3 at %4")
                                        .arg(tenth + 1).arg(at60[tenth]).arg(seen[tenth]).arg(fps)));
        }
    }
}
