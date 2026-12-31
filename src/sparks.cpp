#include "sparks.h"

#include <cmath>

namespace {

constexpr float Tau = 6.28318530718f;

} // namespace

// ------------------------------------------------------------------ the room

// How far away a spark born anywhere in sight is: in front of the lens.
float Sparks::someDepth(float random) const {
    const float front = std::max(-depth, 0.1f - view.distance);
    return front + random * (depth - front);
}

// From a place in the room to what the camera sees.
void Sparks::see(const Spark &p, float out[3]) const {
    const float from[3] = {p.x - x, p.y - y, p.z};
    turn.apply(from, out);
}

// To the place in the room seen at sx, sy on the screen, z away.
void Sparks::put(Spark &p, float sx, float sy, float z) const {
    const float k = (view.distance + z) / view.distance;
    const float seen[3] = {(sx - x) * k, (sy - y) * k, z};
    float at[3];
    turn.undo(seen, at);
    p.x = x + at[0];
    p.y = y + at[1];
    p.z = at[2];
}

// ------------------------------------------------------- a change of preset

// They go a few at a time, and the old layer sheds fewer and fewer meanwhile:
// many a preset's sparks are off the screen within a second, and it would be
// empty if no more came.
void Sparks::handOver(std::vector<Spark> &left, std::vector<Spark> &came, float share, Dice &dice) {
    // Changes that come one on another would pile up all their sparks.
    auto room = Most - std::count_if(came.begin(), came.end(), [](const Spark &p) { return p.guest; });
    size_t kept = 0;
    for (Spark &p : left) {
        if (dice.roll() >= share || room <= 0) {
            left[kept++] = p;
            continue;
        }
        p.guest = p.landing = p.turning = true;
        came.push_back(p);
        --room;
    }
    left.resize(kept);
}

void Sparks::land(std::vector<Spark> &sparks, float changeLeft, Dice &dice) const {
    for (Spark &p : sparks) {
        if (!p.landing)
            continue;
        p.landing = false;
        p.x = p.look.x;
        p.y = p.look.y;
        p.vx = p.look.vx;
        p.vy = p.look.vy;
        p.z = p.vz = 0;
        if (deep()) {
            const float z = std::clamp(p.look.z, std::max(-depth, 0.1f - view.distance), depth);
            put(p, p.x, p.y, z);
            // The camera shows what is farther away as slower.
            const float k = (view.distance + z) / view.distance, seen[3] = {p.look.vx * k, p.look.vy * k, p.look.vz};
            float to[3];
            turn.undo(seen, to);
            p.vx = to[0];
            p.vy = to[1];
            p.vz = to[2];
        }
        const float spent = std::min(p.age / p.life, 0.999f), left = (0.6f + 0.6f * dice.roll()) * changeLeft;
        p.life = std::max(life * (0.6f + 0.8f * p.seed), left / (1 - spent));
        p.age = spent * p.life;
    }
}

// --------------------------------------------------------------- their flight

Spark Sparks::born(const std::vector<Spot> &spots, Dice &dice) const {
    Spark p{};
    p.r = p.g = p.b = 1; // born where nothing is drawn: white
    float toward = angle, lean = (dice.roll() - 0.5f) * spread, rise = 0;
    const auto place = [&](float sx, float sy, float z) {
        p.x = sx;
        p.y = sy;
        if (deep())
            put(p, sx, sy, z);
    };
    const auto anyDepth = [&] { return deep() ? someDepth(dice.roll()) : 0.f; };
    if (origin == "wave" || origin == "bars" || origin == "shape") {
        // The louder of two random places, so sparks gather on the peaks
        // without leaving the quiet stretches bare.
        const Spot &a = spots[size_t(dice.roll() * float(spots.size())) % spots.size()];
        const Spot &b = spots[size_t(dice.roll() * float(spots.size())) % spots.size()];
        const Spot &spot = a.level >= b.level ? a : b;
        place(spot.x, spot.y, std::max(spot.z, 0.1f - view.distance));
        p.r = spot.r;
        p.g = spot.g;
        p.b = spot.b;
    } else if (origin == "edges") {
        const float along = dice.roll() * 2 - 1;
        const int side = int(dice.roll() * 4) % 4;
        const float sx = side == 0 ? -aspect : side == 1 ? aspect : along * aspect;
        const float sy = side == 2 ? -1.f : side == 3 ? 1.f : along;
        place(sx, sy, anyDepth());
        toward = std::atan2(y - p.y, x - p.x);
        rise = std::atan2(-p.z, std::hypot(x - p.x, y - p.y));
        lean = (dice.roll() - 0.5f) * spread;
    } else if (origin == "screen") {
        const float sx = (dice.roll() * 2 - 1) * aspect;
        const float sy = dice.roll() * 2 - 1;
        place(sx, sy, anyDepth());
    } else {
        // Evenly over a disc, or all through a ball.
        const float share = dice.roll(), around = dice.roll() * Tau;
        const float up = deep() ? dice.roll() * 2 - 1 : 0, ring = std::sqrt(1 - up * up);
        const float offset = area * (deep() ? std::cbrt(share) * ring : std::sqrt(share));
        p.x = x + offset * std::cos(around);
        p.y = y + offset * std::sin(around);
        p.z = area * (deep() ? std::cbrt(share) : 0) * up;
    }
    send(p, toward, lean, rise, dice);
    p.life = life * (0.6f + 0.8f * dice.roll());
    p.seed = dice.roll();
    return p;
}

// Sets a spark off in the picture's plane, `lean` away from `toward`. In a room
// it leaves anywhere in a cone as wide as the fan (every way at 6.28) around
// `toward`, `rise` out of that plane.
void Sparks::send(Spark &p, float toward, float lean, float rise, Dice &dice) const {
    const float pace = speed * (0.55f + 0.9f * dice.roll());
    if (!deep()) {
        p.vx = pace * std::cos(toward + lean);
        p.vy = pace * std::sin(toward + lean);
        return;
    }
    const float widest = std::cos(std::clamp(spread, 0.f, Tau) / 2);
    const float ahead = 1 - dice.roll() * (1 - widest), around = dice.roll() * Tau;
    const float aside = std::sqrt(std::max(0.f, 1 - ahead * ahead));
    const float left = aside * std::cos(around), over = aside * std::sin(around);
    const float level = ahead * std::cos(rise) - over * std::sin(rise);
    p.vx = pace * (level * std::cos(toward) - left * std::sin(toward));
    p.vy = pace * (level * std::sin(toward) + left * std::cos(toward));
    p.vz = pace * (ahead * std::sin(rise) + over * std::cos(rise));
}

void Sparks::move(std::vector<Spark> &sparks, float dt, double time) const {
    const float slow = std::exp(-drag * dt);
    const double fieldTime = time * fieldSpeed;
    size_t kept = 0;
    for (Spark &p : sparks) {
        p.age += dt;
        if (p.age >= p.life)
            continue;
        if (field != 0) {
            // Two layers of smooth noise read as a heading: neighbours head
            // the same way, so the sparks trace out currents.
            const double nx = p.x * fieldScale, ny = p.y * fieldScale, nz = p.z * fieldScale;
            const double heading = (expr::noise(nx + 31.7 + nz, ny + fieldTime) +
                                    0.5 * expr::noise(nx * 2.1 - fieldTime, ny * 2.1 + 5.3 + nz)) * double(Tau) * 1.6;
            const double rise = deep() ? (expr::noise(nz + 11.3, nx - ny + fieldTime) - 0.5) * double(Tau) : 0;
            const double along = std::cos(rise);
            p.vx += float(std::cos(heading) * along) * field * dt;
            p.vy += float(std::sin(heading) * along) * field * dt;
            p.vz += float(std::sin(rise)) * field * dt;
        }
        if (pull != 0 || swirl != 0) {
            // Around the middle of a flat picture, and around an upright
            // axis in a room.
            const float tx = x - p.x, ty = y - p.y, tz = 0 - p.z;
            const float distance = std::sqrt(tx * tx + ty * ty + tz * tz) + 0.05f;
            const float across = deep() ? tz : ty, up = deep() ? 0 : tx, away = deep() ? tx : 0;
            p.vx += (tx * pull - across * swirl) / distance * dt;
            p.vy += (ty * pull + up * swirl) / distance * dt;
            p.vz += (tz * pull + away * swirl) / distance * dt;
        }
        p.vx *= slow;
        p.vy = p.vy * slow - gravity * dt;
        p.vz *= slow;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.z += p.vz * dt;
        sparks[kept++] = p;
    }
    sparks.resize(kept);
}

void Sparks::carry(Spark *some, int count, const Flow &flows) const {
    if (flow != 0) {
        float toX[Run], toY[Run], fromX[Run], fromY[Run], away[Run];
        for (int k = 0; k < count; ++k) {
            fromX[k] = some[k].x;
            fromY[k] = some[k].y;
            if (deep()) {
                float at[3];
                see(some[k], at);
                const float scale = view.distance / std::max(view.distance + at[2], Brush::SheetView::lens);
                fromX[k] = x + at[0] * scale;
                fromY[k] = y + at[1] * scale;
                away[k] = at[2];
            }
        }
        std::copy_n(fromX, count, toX);
        std::copy_n(fromY, count, toY);
        flows(toX, toY, count);
        for (int k = 0; k < count; ++k) {
            const float sx = fromX[k] + (toX[k] - fromX[k]) * flow, sy = fromY[k] + (toY[k] - fromY[k]) * flow;
            if (!deep()) {
                some[k].x = sx;
                some[k].y = sy;
            } else if (view.distance + away[k] >= Brush::SheetView::lens) {
                put(some[k], sx, sy, away[k]);
            }
        }
    }
    const float edgeX = aspect + 0.05f, edgeY = 1.05f;
    for (int k = 0; k < count; ++k) {
        Spark &p = some[k];
        if (edge == "wrap") {
            if (p.x > edgeX) p.x -= 2 * edgeX; else if (p.x < -edgeX) p.x += 2 * edgeX;
            if (p.y > edgeY) p.y -= 2 * edgeY; else if (p.y < -edgeY) p.y += 2 * edgeY;
            if (p.z > depth) p.z -= 2 * depth; else if (p.z < -depth) p.z += 2 * depth;
        } else if (edge == "bounce") {
            if (std::abs(p.x) > aspect) { p.x = std::clamp(p.x, -aspect, aspect); p.vx = -p.vx; }
            if (std::abs(p.y) > 1) { p.y = std::clamp(p.y, -1.f, 1.f); p.vy = -p.vy; }
            if (std::abs(p.z) > depth) { p.z = std::clamp(p.z, -depth, depth); p.vz = -p.vz; }
        }
    }
}

// --------------------------------------------------------------- their looks

// Notes how a spark looks now, and gives back where the camera sees it.
Brush::SheetPoint Sparks::lookOf(Spark &p, const float rgb[3], float shown, float step) const {
    using Look = Spark::Look;
    float at[3] = {p.x, p.y, 0}, way[3] = {p.vx, p.vy, 0}, sx = p.x, sy = p.y, dim = 1;
    if (deep()) {
        see(p, at);
        const float flying[3] = {p.vx, p.vy, p.vz};
        turn.apply(flying, way);
        const float scale = view.distance / std::max(view.distance + at[2], Brush::SheetView::lens);
        sx = x + at[0] * scale;
        sy = y + at[1] * scale;
        way[0] *= scale;
        way[1] *= scale;
        dim = 1 - fog * std::clamp((at[2] + depth) / (2 * depth), 0.f, 1.f);
    }
    const Look was = p.look;
    const float opacity = alpha * (step < 1 ? 1 : shown);
    p.look = {sx,           sy,           at[2],        way[0],  way[1],   way[2],
              rgb[0] * dim, rgb[1] * dim, rgb[2] * dim, opacity, halfSize, streak};
    if (step < 1)
        for (float Look::*part : {&Look::r, &Look::g, &Look::b, &Look::alpha, &Look::half, &Look::streak})
            p.look.*part = was.*part + (p.look.*part - was.*part) * step;
    return {at[0], at[1], at[2], p.look.r, p.look.g, p.look.b, p.look.alpha};
}

void Sparks::draw(Spark &p, const float rgb[3], float shown, float step, Brush &brush, std::vector<Seen> &seen) const {
    const float t = p.age / p.life;
    const Brush::SheetPoint at = lookOf(p, rgb, shown, step);
    const Spark::Look &look = p.look;
    // Thrown past what a float holds, by the flow or its own forces, it is
    // gone for good.
    if (!std::isfinite(look.x + look.y + look.z)) {
        p.age = p.life;
        return;
    }
    const Brush::Point head{look.x, look.y, look.r, look.g, look.b, look.alpha * (1 - t * t)};
    // A streak is a short line back along the way it came, fading to nothing.
    // Of a spark at rest it has no length, and the spark is a dot, here and in
    // paint().
    Spark tail = p;
    tail.x = p.x - p.vx * look.streak;
    tail.y = p.y - p.vy * look.streak;
    tail.z = p.z - p.vz * look.streak;
    if (deep()) {
        float back[3];
        see(tail, back);
        seen.push_back(Seen{{at.x, at.y, at.z, head.r, head.g, head.b, head.a},
                            {back[0], back[1], back[2], head.r, head.g, head.b, 0}, look.half});
    } else if (tail.x != p.x || tail.y != p.y) {
        static thread_local std::vector<Brush::Point> line;
        line = {Brush::Point{tail.x, tail.y, head.r, head.g, head.b, 0}, head};
        brush.polyline(line, false, look.half);
    } else {
        brush.dot(head, look.half);
    }
}

void Sparks::paint(std::vector<Seen> &seen, bool covering, Brush &brush, const Cover &cover) const {
    // Light adds up in any order. Paint goes on from the farthest to the
    // nearest.
    if (covering)
        std::sort(seen.begin(), seen.end(), [](const Seen &a, const Seen &b) { return a.head.z > b.head.z; });
    const auto wide = [&](const Brush::SheetPoint &p, float half) {
        return half * std::min(4.f, view.distance / std::max(view.distance + p.z, Brush::SheetView::lens));
    };
    const auto hidden = [&](const Brush::SheetPoint &p) {
        if (!view.shows(p))
            return true;
        const Brush::Point on = view.project(p);
        return cover.hides(on.x / aspect, on.y, p.z);
    };
    static thread_local std::vector<Brush::Point> line;
    static thread_local std::vector<float> widths;
    for (const auto &[head, tail, half] : seen) {
        const bool streaked = tail.x != head.x || tail.y != head.y || tail.z != head.z;
        // Where its streak meets the lens it is cut off, as lines are.
        if (hidden(head) || (streaked && view.shows(tail) && hidden(tail)))
            continue;
        if (streaked) {
            const Brush::SheetPoint end = view.shows(tail) ? tail : view.cut(head, tail);
            line = {view.project(end), view.project(head)};
            widths = {wide(end, half), wide(head, half)};
            brush.polyline(line, false, 0, &widths);
        } else {
            brush.dot(view.project(head), wide(head, half));
        }
    }
}
