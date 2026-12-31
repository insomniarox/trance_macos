#include "cover.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
// How far behind a face a place still counts as on it.
constexpr float Slack = 0.05f;
} // namespace

void Cover::add(const Corner &a, const Corner &b, const Corner &c, float distance) {
    // In cells, with what a straight line on the screen keeps in proportion:
    // one over the distance from the eye.
    struct Seen {
        float x, y, w;
    };
    const auto see = [distance](const Corner &p) {
        return Seen{(p.x + 1) * Across / 2, (p.y + 1) * Down / 2, 1 / (distance + p.z)};
    };
    const Seen o = see(a), p = see(b), q = see(c);
    const float area = (p.x - o.x) * (q.y - o.y) - (q.x - o.x) * (p.y - o.y);
    // Edge on, or with a corner a formula threw past what a float holds.
    if (!(std::abs(area) > 1e-6f && std::isfinite(area)))
        return;
    if (m_far.empty())
        m_far.assign(size_t(Across) * Down, std::numeric_limits<float>::infinity());
    const auto cell = [](float at, int cells) { return int(std::clamp(at, 0.f, float(cells))); };
    const auto [west, east] = std::minmax({o.x, p.x, q.x});
    const auto [low, high] = std::minmax({o.y, p.y, q.y});
    const int x0 = cell(west, Across), x1 = cell(east + 1, Across);
    const int y0 = cell(low, Down), y1 = cell(high + 1, Down);
    // How much of p and of q is in a cell's middle, 0 to 1 inside the face, and
    // how that changes a cell to the right and a row up. A hair outside counts
    // too, so that no cell falls between two faces.
    constexpr float Hair = 1e-3f;
    const float pRight = (q.y - o.y) / area, pUp = (o.x - q.x) / area;
    const float qRight = (o.y - p.y) / area, qUp = (p.x - o.x) / area;
    const float right = pRight * (p.w - o.w) + qRight * (q.w - o.w);
    for (int y = y0; y < y1; ++y) {
        const float dy = float(y) + 0.5f - o.y, atP = pUp * dy, atQ = qUp * dy;
        // The row's cells inside all three edges, counted from o.
        float from = float(x0) + 0.5f - o.x, to = float(x1) - 0.5f - o.x;
        const auto cut = [&from, &to](float at, float step) {
            if (step > 0)
                from = std::max(from, (-Hair - at) / step);
            else if (step < 0)
                to = std::min(to, (-Hair - at) / step);
            else if (at < -Hair) // a level edge, and the row is past it
                to = from - 1;
        };
        cut(atP, pRight);
        cut(atQ, qRight);
        cut(1 - atP - atQ, -pRight - qRight);
        if (from > to)
            continue;
        const float w = o.w + atP * (p.w - o.w) + atQ * (q.w - o.w);
        float *const row = &m_far[size_t(y) * Across];
        // The first and the last cell with its middle in there. Neither is under
        // 0, so rounding down will do, a hair short of the next one.
        const int first = int(from + o.x + 0.5f - Hair), last = int(to + o.x - 0.5f + Hair);
        for (int x = first; x <= std::min(last, x1 - 1); ++x)
            row[x] = std::min(row[x], 1 / (w + right * (float(x) + 0.5f - o.x)) - distance);
    }
}

bool Cover::hides(float x, float y, float z) const {
    if (m_far.empty() || !(std::abs(x) < 1 && std::abs(y) < 1))
        return false;
    const int col = int((x + 1) * Across / 2), row = int((y + 1) * Down / 2);
    return z > m_far[size_t(std::min(row, Down - 1)) * Across + size_t(std::min(col, Across - 1))] + Slack;
}
