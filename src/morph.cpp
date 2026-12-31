#include "morph.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace morph {

namespace {

constexpr float Tau = 6.28318530718f;

// When the lines that are not all there is to their layer set off, and when
// they are there: the layer steps back before and in after.
constexpr float Off = 0.1f, There = 0.9f;
// By when the lines of such a layer show in full.
constexpr float Shown = 0.2f;
// How much of the way the last line leaves after the first.
constexpr float Spread = 0.4f;
// How far a line swings out to the side on its way, in lengths of the way.
constexpr float Swing = 0.16f;

float clamped(float x) { return std::min(std::max(x, 0.f), 1.f); }
float smooth(float x) {
    x = clamped(x);
    return x * x * (3 - 2 * x);
}
float ramp(float from, float to, float x) { return smooth((x - from) / (to - from)); }

float lerp(float a, float b, float w) { return a + (b - a) * w; }
Point lerp(const Point &a, const Point &b, float w) {
    return {lerp(a.x, b.x, w), lerp(a.y, b.y, w), lerp(a.r, b.r, w),
            lerp(a.g, b.g, w), lerp(a.b, b.b, w), lerp(a.a, b.a, w)};
}

// A number from 0 to 1 that looks random and is the same every time.
float chance(int k, int which, float seed) {
    const float x = std::sin(float(k) * 12.9898f + float(which) * 78.233f + seed * 37.719f) * 43758.5453f;
    return x - std::floor(x);
}

// How many steps there are along a line: from point to point, and back to
// the first on a closed one.
int steps(const Lines::Line &line) { return line.closed ? line.count : std::max(line.count - 1, 1); }

struct Place {
    Point point;
    float half;
};

// The place a share t of the way along a line; past the end of a closed one it
// goes round again.
Place along(const Lines &lines, const Lines::Line &line, float t) {
    const int all = steps(line);
    float at = t * float(all);
    if (line.closed)
        at -= std::floor(at / float(all)) * float(all);
    at = std::min(std::max(at, 0.f), float(all));
    const int below = std::min(int(at), all - 1);
    const size_t a = size_t(line.first + below % line.count), b = size_t(line.first + (below + 1) % line.count);
    const float f = line.count > 1 ? at - float(below) : 0.f;
    return {lerp(lines.points[a], lines.points[b], f), lerp(lines.halves[a], lines.halves[b], f)};
}

struct Middle {
    float x = 0, y = 0;
};
Middle middle(const Lines &lines, const Lines::Line &line) {
    Middle m;
    for (int k = 0; k < line.count; ++k) {
        m.x += lines.points[size_t(line.first + k)].x;
        m.y += lines.points[size_t(line.first + k)].y;
    }
    m.x /= float(std::max(line.count, 1));
    m.y /= float(std::max(line.count, 1));
    return m;
}

// The lines in the order they lie: along the way they are spread the widest,
// or, when the other side is a single line, along that one, so that it breaks
// up into what lies nearest and nothing crosses.
std::vector<int> inOrder(const Lines &lines, const Lines &other) {
    const int count = lines.count();
    std::vector<int> order(static_cast<size_t>(count));
    std::iota(order.begin(), order.end(), 0);
    if (count < 2)
        return order;
    std::vector<Middle> at;
    Middle least{1e9f, 1e9f}, most{-1e9f, -1e9f};
    for (const Lines::Line &line : lines.lines) {
        at.push_back(middle(lines, line));
        least = {std::min(least.x, at.back().x), std::min(least.y, at.back().y)};
        most = {std::max(most.x, at.back().x), std::max(most.y, at.back().y)};
    }
    std::vector<float> key(static_cast<size_t>(count));
    const bool one = other.count() == 1 && other.lines[0].count > 1;
    if (one && other.lines[0].closed) {
        const Lines::Line &ring = other.lines[0];
        const Middle c = middle(other, ring);
        const Point &start = other.points[size_t(ring.first)], &next = other.points[size_t(ring.first + ring.count / 4)];
        const float from = std::atan2(start.y - c.y, start.x - c.x);
        const float way = (start.x - c.x) * (next.y - c.y) - (start.y - c.y) * (next.x - c.x) < 0 ? -1.f : 1.f;
        for (size_t k = 0; k < key.size(); ++k) {
            const float turn = (std::atan2(at[k].y - c.y, at[k].x - c.x) - from) * way / Tau;
            key[k] = turn - std::floor(turn);
        }
    } else {
        float dx = most.x - least.x >= most.y - least.y ? 1.f : 0.f, dy = 1 - dx;
        if (one) {
            const Lines::Line &line = other.lines[0];
            const Point &a = other.points[size_t(line.first)], &b = other.points[size_t(line.first + line.count - 1)];
            dx = b.x - a.x;
            dy = b.y - a.y;
        }
        for (size_t k = 0; k < key.size(); ++k)
            key[k] = at[k].x * dx + at[k].y * dy;
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return key[size_t(a)] < key[size_t(b)]; });
    return order;
}

// How far round `into` to start, so that a closed line turns into another
// without twisting: the start at which the two lie closest, both about their
// middles.
float twist(const Lines &from, const Lines::Line &a, const Lines &into, const Lines::Line &b) {
    const Middle ca = middle(from, a), cb = middle(into, b);
    constexpr int Looks = 12;
    float best = 1e9f, found = 0;
    const int tries = std::min(b.count, 64);
    for (int k = 0; k < tries; ++k) {
        const float start = float(k) / float(tries);
        float apart = 0;
        for (int n = 0; n < Looks; ++n) {
            const float t = float(n) / Looks;
            const Point p = along(from, a, t).point, q = along(into, b, t + start).point;
            const float dx = (p.x - ca.x) - (q.x - cb.x), dy = (p.y - ca.y) - (q.y - cb.y);
            apart += dx * dx + dy * dy;
        }
        if (apart < best - 1e-6f) {
            best = apart;
            found = start;
        }
    }
    return found;
}

// Follows a number of lines that changed: the ones still there keep their
// places and new ones come last.
void refit(std::vector<int> &order, int count) {
    if (int(order.size()) == count)
        return;
    std::erase_if(order, [&](int line) { return line >= count; });
    for (int line = int(order.size()); line < count; ++line)
        order.push_back(line);
}

} // namespace

void Lines::clear() {
    lines.clear();
    points.clear();
    halves.clear();
    whole = false;
    blend = 0;
}

float leaving(float mix, Light light) {
    switch (light) {
    case Light::Adds: return 1 - ramp(0, Shown, mix);
    case Light::Brightest: return 1 - ramp(Shown / 2, Shown * 1.5f, mix);
    case Light::Covers: break;
    }
    return 1 - ramp(0, Shown * 1.5f, mix);
}
float arriving(float mix, Light light) { return leaving(1 - mix, light); }

std::vector<int> pairUp(const QStringList &from, const QStringList &into) {
    std::vector<int> partner(size_t(into.size()), -1);
    std::vector<char> taken(size_t(from.size()), 0);
    for (const bool alike : {true, false})
        for (qsizetype i = 0; i < into.size(); ++i)
            for (qsizetype j = 0; j < from.size() && partner[size_t(i)] < 0 && !into[i].isEmpty(); ++j)
                if (!taken[size_t(j)] && !from[j].isEmpty() && (!alike || from[j] == into[i])) {
                    partner[size_t(i)] = int(j);
                    taken[size_t(j)] = 1;
                }
    return partner;
}

void Plan::fit(const Lines &from, const Lines &into) {
    m_count = from.count() && into.count() ? std::max(from.count(), into.count()) : 0;
    if (m_count == 0)
        return;
    const bool first = !m_settled;
    if (first) {
        m_from = inOrder(from, into);
        m_into = inOrder(into, from);
        m_settled = true;
    }
    refit(m_from, from.count());
    refit(m_into, into.count());
    m_twist.resize(size_t(m_count), 0.f);
    for (int k = 0; first && k < m_count; ++k) {
        const Piece a = piece(k, m_count, m_from), b = piece(k, m_count, m_into);
        const Lines::Line &la = from.lines[size_t(a.line)], &lb = into.lines[size_t(b.line)];
        if (a.whole() && b.whole() && la.closed && lb.closed)
            m_twist[size_t(k)] = twist(from, la, into, lb);
    }
}

Plan::Piece Plan::piece(int k, int count, const std::vector<int> &order) {
    const int lines = int(order.size());
    const int line = int(qint64(k) * lines / count);
    // The first of the count that falls to this line, and the first after.
    const auto start = [&](int n) { return int((qint64(n) * count + lines - 1) / lines); };
    const int first = start(line), pieces = std::max(1, start(line + 1) - first);
    return {order[size_t(line)], float(k - first) / float(pieces), float(k - first + 1) / float(pieces)};
}

// A point of a line partway, as a share of its length, and whose it is: the old
// line's, the new one's or both's.
struct Share {
    float at;
    bool a, b;
};

// Adds the points a line has of its own from one share of its length to
// another. Where two pieces of it meet, the point is the second one's.
static void addPoints(std::vector<Share> &shares, const Lines::Line &line, float start, float end, bool Share::*whose) {
    const float all = float(steps(line)), over = !line.closed && end >= 1 ? 1e-3f : -1e-3f;
    for (float n = std::ceil(start * all - 1e-3f); n < end * all + over; ++n) {
        Share share{clamped((n / all - start) / (end - start)), false, false};
        share.*whose = true;
        shares.push_back(share);
    }
}

// In order, and those in the same place made one.
static void merge(std::vector<Share> &shares) {
    std::sort(shares.begin(), shares.end(), [](const Share &x, const Share &y) { return x.at < y.at; });
    const auto same = [](Share &x, const Share &y) {
        if (y.at - x.at >= 1e-4f)
            return false;
        x.a = x.a || y.a;
        x.b = x.b || y.b;
        return true;
    };
    shares.erase(std::unique(shares.begin(), shares.end(), same), shares.end());
}

namespace {

// How much light a line lays down, added up point by point: as a stroke, by its
// length and width, and as dots, by their area.
struct LightSum {
    double stroke = 0, dots = 0;
    Point last{};
    float lastHalf = 0;
    bool begun = false;

    void add(const Point &p, float half, float strokeShare, float dotShare) {
        const auto bright = [](const Point &at) { return at.a * (at.r + at.g + at.b); };
        if (begun)
            stroke += strokeShare * std::hypot(p.x - last.x, p.y - last.y) * (half + lastHalf) * (bright(p) + bright(last)) / 2;
        dots += dotShare * Tau / 2 * half * half * bright(p);
        last = p;
        lastHalf = half;
        begun = true;
    }
    double all() const { return stroke + dots; }
};

} // namespace

void Plan::stroke(int k, float mix, const Lines &from, const Lines &into, Stroke &out) const {
    const Piece a = piece(k, m_count, m_from), b = piece(k, m_count, m_into);
    const Lines::Line &la = from.lines[size_t(a.line)], &lb = into.lines[size_t(b.line)];

    // Where on its way this line is. The first sets off before the last, so
    // that many read as a movement across the picture, not as a jump cut.
    const float off = from.whole ? 0.f : Off, there = into.whole ? 1.f : There;
    float w = clamped((mix - off) / (there - off));
    if (m_count > 1) {
        const float place = (float(k) + 0.5f) / float(m_count);
        w = smooth(w * (1 + Spread) - place * Spread);
    }

    // A ring and a ring stay closed. A ring and a line meet as two open lines,
    // so the ring unrolls instead of snapping open halfway.
    out.closed = a.whole() && b.whole() && la.closed && lb.closed;
    const float turned = out.closed ? m_twist[size_t(k)] : 0.f;
    const auto shareA = [&](float s) { return lerp(a.start, a.end, s); };
    const auto shareB = [&](float s) { return lerp(b.start, b.end, s) + turned; };
    // Every point of either line is a point of this one, so that both ends of
    // the way are the lines themselves, corners and all.
    static thread_local std::vector<Share> shares;
    shares.assign({{0, false, false}, {1, false, false}});
    addPoints(shares, la, a.start, a.end, &Share::a);
    addPoints(shares, lb, b.start + turned, b.end + turned, &Share::b);
    merge(shares);
    if (out.closed)
        shares.pop_back(); // it is the first one again

    // Out to one side and back, as things thrown move: straight across, many
    // lines at once look like a slide being pushed.
    float outX = 0, outY = 0;
    if (m_count > 1) {
        const Point p = along(from, la, shareA(0.5f)).point, q = along(into, lb, shareB(0.5f)).point;
        const float swing = Swing * std::sin(w * Tau / 2);
        outX = -(q.y - p.y) * swing;
        outY = (q.x - p.x) * swing;
    }
    // Lines that stand in for a layer drawn as itself come as it steps back.
    const float shown = (from.whole ? 1.f : ramp(0, Shown, mix)) * (into.whole ? 1.f : ramp(0, Shown, 1 - mix));
    out.points.clear();
    out.halves.clear();
    out.dots.clear();
    const float strokeA = la.dots ? 0.f : 1.f, strokeB = lb.dots ? 0.f : 1.f;
    out.line = lerp(strokeA, strokeB, w);
    LightSum lightA, lightB, light;
    for (const auto &[s, ofA, ofB] : shares) {
        const Place p = along(from, la, shareA(s)), q = along(into, lb, shareB(s));
        Point here = lerp(p.point, q.point, w);
        here.x += outX;
        here.y += outY;
        here.a *= shown;
        out.points.push_back(here);
        out.halves.push_back(lerp(p.half, q.half, w));
        const float dotA = ofA ? 1 - strokeA : 0.f, dotB = ofB ? 1 - strokeB : 0.f;
        out.dots.push_back(lerp(dotA, dotB, w));
        lightA.add(p.point, p.half, strokeA, dotA);
        lightB.add(q.point, q.half, strokeB, dotB);
        light.add(here, out.halves.back(), out.line, out.dots.back());
    }
    // On the way a line can be longer than at either end, and the gaps of a
    // dotted one fill in. So the stroke gets no more light than the dots leave
    // it of what the two lines have that it goes between.
    const double room = shown * (lightA.all() + (lightB.all() - lightA.all()) * w) - light.dots;
    if (light.stroke > room)
        out.line *= float(std::max(0.0, room / light.stroke));
    out.over = ramp(0.2f, 0.8f, w);
}

namespace {

// The place a share t of the way through all the lines of a side, or one
// anywhere on the screen, with no light, when it has none.
Place anywhere(const Lines &lines, float t, int k, float seed, float aspect) {
    if (lines.points.empty())
        return {Point{(chance(k, 5, seed) * 2 - 1) * aspect, chance(k, 6, seed) * 2 - 1, 0, 0, 0, 0}, 0};
    const float at = t * float(lines.points.size());
    const int point = std::min(int(at), int(lines.points.size()) - 1);
    const auto after = std::upper_bound(lines.lines.begin(), lines.lines.end(), point,
                                        [](int p, const Lines::Line &line) { return p < line.first; });
    const Lines::Line &line = *std::prev(after);
    return along(lines, line, (at - float(line.first)) / float(steps(line)));
}

} // namespace

Spark gather(int k, int count, float mix, float seed, float aspect, const Lines &from, const Lines &into) {
    // Neighbours on the old lines go to neighbours on the new ones, so the
    // sparks fly in streams and not as noise.
    const float t = (float(k) + chance(k, 1, seed)) / float(count);
    const Place a = anywhere(from, t, k, seed, aspect), b = anywhere(into, t, k + count, seed, aspect);
    const float late = 0.25f * chance(k, 2, seed) + 0.1f * std::sin(t * Tau) * std::sin(t * Tau);
    const float angle = chance(k, 3, seed) * Tau, far = 0.08f + 0.42f * chance(k, 4, seed);
    const float dx = b.point.x - a.point.x, dy = b.point.y - a.point.y;
    const auto at = [&](float when) {
        // Out in a burst, then round in a bow to where it settles.
        const float w = clamped((when - 0.06f - late) / 0.56f);
        const float way = smooth(w), out = far * std::sin(std::sqrt(w) * Tau / 2);
        const float bow = 0.3f * std::sin(way * Tau / 2);
        return Middle{a.point.x + dx * way - dy * bow + std::cos(angle) * out,
                      a.point.y + dy * way + dx * bow + std::sin(angle) * out};
    };
    const Middle now = at(mix), before = at(mix - 0.018f);
    const float way = smooth((mix - 0.06f - late) / 0.56f);
    Spark spark;
    spark.head = lerp(a.point, b.point, way);
    // A side with no lines has no light to give, so the other's is kept.
    const Point lit = from.points.empty() ? b.point : into.points.empty() ? a.point : spark.head;
    // All of them on the few lines of one side would outshine it.
    const float gone = from.points.empty() ? way * 0.4f : into.points.empty() ? (1 - way) * 0.4f : 1.f;
    spark.head = {now.x, now.y, lit.r, lit.g, lit.b, 0};
    spark.head.a = std::min(1.f, lit.a * 1.5f) * gone * ramp(0, 0.12f, mix) * (1 - ramp(0.8f, 1, mix));
    spark.tail = spark.head;
    spark.tail.x = before.x;
    spark.tail.y = before.y;
    spark.tail.a = 0;
    spark.half = (0.8f + 1.4f * chance(k, 7, seed)) / 1080.f;
    return spark;
}

} // namespace morph
