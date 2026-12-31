#include "brush.h"

#include <climits>
#include <cmath>
#include <numeric>

// A line of even width with mitred corners, as triangles. Mitres mean no
// segment overlaps its neighbour, so see-through and additive lines don't
// get bright knots at every joint.
void Brush::polyline(const std::vector<Point> &points, bool closed, float halfWidth, const std::vector<float> *widths) {
    const int n = int(points.size());
    if (n < 2 || (halfWidth <= 0 && !widths))
        return;
    halfWidth = lineHalf(halfWidth);
    static thread_local std::vector<float> offsets;
    offsets.resize(size_t(n) * 2);
    for (int i = 0; i < n; ++i)
        mitre(points[i > 0 ? i - 1 : (closed ? n - 1 : 0)], points[i], points[i < n - 1 ? i + 1 : (closed ? 0 : n - 1)],
              widths ? lineHalf((*widths)[size_t(i)]) : halfWidth, &offsets[size_t(i) * 2]);
    const int segments = closed ? n : n - 1;
    for (int i = 0; i < segments; ++i) {
        const int j = (i + 1) % n;
        segment(points[i], points[j], &offsets[size_t(i) * 2], &offsets[size_t(j) * 2]);
    }
}

// A line's half width as drawn: never under a pixel, plus the soft edge. One
// of 0 isn't drawn at all, which its callers see to.
float Brush::lineHalf(float halfWidth) const {
    return std::max(halfWidth, 1.f / float(height)) + 2.f / float(height);
}

// Where the two sides of a line pass a point, from the points either side
// of it (the point itself at an end).
void Brush::mitre(const Point &before, const Point &here, const Point &after, float halfWidth, float out[2]) {
    float ax = here.x - before.x, ay = here.y - before.y;
    float bx = after.x - here.x, by = after.y - here.y;
    const float al = std::sqrt(ax * ax + ay * ay), bl = std::sqrt(bx * bx + by * by);
    if (al > 1e-7f) { ax /= al; ay /= al; } else { ax = ay = 0; }
    if (bl > 1e-7f) { bx /= bl; by /= bl; } else { bx = ax; by = ay; }
    if (al <= 1e-7f) { ax = bx; ay = by; }
    float tx = ax + bx, ty = ay + by;
    const float tl = std::sqrt(tx * tx + ty * ty);
    if (tl > 1e-5f) { tx /= tl; ty /= tl; } else { tx = -ay; ty = ax; }
    // How far the corner has to reach out to keep the line's width.
    const float cosine = tx * ax + ty * ay;
    const float reach = halfWidth / std::max(cosine, 0.4f);
    out[0] = -ty * reach;
    out[1] = tx * reach;
}

// Between two points that show nothing there is nothing to see, as where code
// lifts the pen from one part of a line to the next.
void Brush::segment(const Point &a, const Point &b, const float aOffset[2], const float bOffset[2]) {
    if (a.a <= 0 && b.a <= 0)
        return;
    const float aox = aOffset[0], aoy = aOffset[1], box = bOffset[0], boy = bOffset[1];
    vertex(a.x + aox, a.y + aoy, &a.r, 1, 0);
    vertex(a.x - aox, a.y - aoy, &a.r, -1, 0);
    vertex(b.x + box, b.y + boy, &b.r, 1, 0);
    vertex(a.x - aox, a.y - aoy, &a.r, -1, 0);
    vertex(b.x - box, b.y - boy, &b.r, -1, 0);
    vertex(b.x + box, b.y + boy, &b.r, 1, 0);
}

void Brush::dot(const Point &p, float halfSize) {
    if (halfSize <= 0 || p.a <= 0)
        return;
    halfSize = lineHalf(halfSize);
    const float corners[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
    for (const auto &corner : corners)
        vertex(p.x + corner[0] * halfSize, p.y + corner[1] * halfSize, &p.r, corner[0], corner[1]);
}

// Onto the screen. What is nearer than the lens can see is cut off there,
// and the far side of the form is dimmed by the fog.
Brush::Point Brush::SheetView::project(const SheetPoint &p) const {
    const float k = size * distance / (distance + p.z);
    const float dim = 1 - fog * (p.z - nearest) / span;
    return Point{x + p.x * k, y + p.y * k, p.r * dim, p.g * dim, p.b * dim, p.a};
}

// Where the line from a to b passes the lens.
Brush::SheetPoint Brush::SheetView::cut(const SheetPoint &a, const SheetPoint &b) const {
    const float f = (lens - distance - a.z) / (b.z - a.z);
    return SheetPoint{a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, lens - distance,       a.r + (b.r - a.r) * f,
                      a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, a.a + (b.a - a.a) * f};
}

// The sheet as lines, see-through: each row (one sample), each strand (one
// bin, back through time), or each point as a dot, as the style says.
void Brush::drawSheetLines(const std::vector<SheetPoint> &grid, int rows, int across, const SheetView &view,
                            const QString &style, float halfWidth) {
    if (style == "dots") {
        for (const SheetPoint &p : grid)
            if (view.shows(p))
                dot(view.project(p), view.dotHalf(halfWidth, p.z));
    }
    if (style == "mesh" || style == "lines")
        for (int row = 0; row <= rows; ++row)
            sheetLine(grid, view, row * across, 1, across, halfWidth);
    if (style == "mesh" || style == "strands")
        for (int col = 0; col < across; ++col)
            sheetLine(grid, view, col, across, rows + 1, style == "mesh" ? halfWidth * 0.7f : halfWidth);
}

// One line through `count` points of the sheet, `step` apart from `first`,
// broken where it passes behind the lens.
void Brush::sheetLine(const std::vector<SheetPoint> &grid, const SheetView &view, int first, int step, int count,
                       float half) {
    m_points.clear();
    for (int k = 0; k < count; ++k) {
        const SheetPoint &here = grid[size_t(first + k * step)];
        const bool shown = view.shows(here);
        if (k > 0) {
            const SheetPoint &before = grid[size_t(first + (k - 1) * step)];
            if (shown != view.shows(before))
                m_points.push_back(view.project(shown ? view.cut(before, here) : view.cut(here, before)));
        }
        if (shown) {
            m_points.push_back(view.project(here));
        } else {
            polyline(m_points, false, half);
            m_points.clear();
        }
    }
    polyline(m_points, false, half);
}

// What drawing a solid sheet keeps from one step to the next: the sheet,
// where each point lands on screen, which cell is drawn when, and the
// mitres of its rows and strands.
struct Brush::SolidSheet {
    const std::vector<SheetPoint> &grid;
    const SheetView &view;
    const std::vector<Point> &seen;
    const std::vector<char> &shown;
    const std::vector<int> &rank;
    const std::vector<float> &rowMitres, &strandMitres;
    int rows, across;
    float rowHalf, strandHalf, dotHalf;
    bool drawRows, drawStrands, dots;

    // When cell c of row r (1 to rows) is drawn, -1 if never. It lies
    // between points (r, c) and (r - 1, c + 1).
    int rankAt(int r, int c) const {
        const bool inside = r >= 1 && r <= rows && c >= 0 && c < across - 1;
        return inside ? rank[size_t((r - 1) * (across - 1) + c)] : -1;
    }
    // The cell a row piece from (r, c), a strand piece from (r, c) back to
    // (r + 1, c), or the point (r, c) goes on with: the last drawn of those
    // it borders, -1 for none.
    int rowAfter(int r, int c) const { return std::max(rankAt(r, c), rankAt(r + 1, c)); }
    int strandAfter(int r, int c) const { return std::max(rankAt(r + 1, c - 1), rankAt(r + 1, c)); }
    int dotAfter(int r, int c) const {
        return std::max(std::max(rankAt(r, c - 1), rankAt(r, c)), std::max(rankAt(r + 1, c - 1), rankAt(r + 1, c)));
    }
};

// How brightly the light falls on the face through three of its corners.
// Whichever side of the face is seen is the lit one, so a sheet can be looked
// at from below. The side away from the light keeps a little, or it would be a
// hole in the picture.
static float lightOn(const Brush::SheetPoint &a, const Brush::SheetPoint &b, const Brush::SheetPoint &c,
                     float distance, const Brush::Fill &fill) {
    const float u[3] = {b.x - a.x, b.y - a.y, b.z - a.z}, v[3] = {c.x - a.x, c.y - a.y, c.z - a.z};
    float n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (length < 1e-9f)
        return 0;
    // From the face to the camera, which stands that far this side of z = 0,
    // to the light, and halfway between the two, where a gloss is seen.
    float eye[3] = {-a.x, -a.y, -a.z - distance}, light[3] = {fill.x - a.x, fill.y - a.y, fill.z - a.z}, half[3];
    const auto unit = [](float *w) {
        const float l = std::max(std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]), 1e-6f);
        for (int k = 0; k < 3; ++k)
            w[k] /= l;
    };
    unit(eye);
    unit(light);
    for (int k = 0; k < 3; ++k)
        half[k] = eye[k] + light[k];
    unit(half);
    const auto facing = [&n](const float *w) { return n[0] * w[0] + n[1] * w[1] + n[2] * w[2]; };
    const float scale = (facing(eye) < 0 ? -1.f : 1.f) / length;
    const float lit = std::max(scale * facing(light), 0.f), gloss = std::max(scale * facing(half), 0.f);
    return fill.amount * (0.1f + 0.9f * lit + 0.5f * std::pow(gloss, 40.f));
}

// Hidden lines. The sheet is cut into cells, one between each two samples
// and two bins, and drawn far to near: each cell painted, then the
// lines or dots on its edges, so a near cell covers whatever is behind it.
// A line or dot goes on with the nearer of the cells it borders; one with no
// cell in sight (cut by the lens) goes on last. Painting needs blend over:
// added or maxed, black is no paint at all.
void Brush::drawSolidSheet(const std::vector<SheetPoint> &grid, int rows, int across, const SheetView &view,
                            const QString &style, float halfWidth, const Fill &fill) {
    const int points = int(grid.size());
    static thread_local std::vector<Point> seen;
    static thread_local std::vector<char> shown;
    seen.resize(size_t(points));
    shown.resize(size_t(points));
    for (int k = 0; k < points; ++k)
        if ((shown[size_t(k)] = view.shows(grid[size_t(k)])))
            seen[size_t(k)] = view.project(grid[size_t(k)]);
    static thread_local std::vector<int> order, rank;
    orderCells(grid, shown, rows, across, order, rank);

    const bool drawn = halfWidth > 0; // at 0 the faces go without lines
    const float strandHalf = style == "mesh" ? halfWidth * 0.7f : halfWidth;
    static thread_local std::vector<float> rowMitres, strandMitres;
    const SolidSheet sheet{grid, view, seen, shown, rank, rowMitres, strandMitres, rows, across, halfWidth, strandHalf,
                           halfWidth * 1.5f, drawn && (style == "mesh" || style == "lines"),
                           drawn && (style == "mesh" || style == "strands"), drawn && style == "dots"};
    if (sheet.drawRows)
        sheetMitres(seen, shown, rows, across, 1, lineHalf(halfWidth), rowMitres);
    if (sheet.drawStrands)
        sheetMitres(seen, shown, rows, across, across, lineHalf(strandHalf), strandMitres);

    for (int n = 0; n < int(order.size()); ++n) {
        const int cell = order[size_t(n)], r = cell / (across - 1) + 1, c = cell % (across - 1);
        const int near = (r - 1) * across + c, far = r * across + c;
        const int corners[4] = {far, far + 1, near, near + 1};
        const float lit = fill.amount > 0 ? lightOn(grid[size_t(near)], grid[size_t(near + 1)], grid[size_t(far)],
                                                    view.distance, fill) : 0;
        const auto put = [&](int k) {
            const Point &on = seen[size_t(corners[k])];
            const float paint[4] = {on.r * lit, on.g * lit, on.b * lit, std::min(1.f, grid[size_t(corners[k])].a * 6)};
            vertex(on.x, on.y, paint, 0, 0);
        };
        // The seams between separate things on one sheet show nothing.
        if (std::max({grid[size_t(far)].a, grid[size_t(far + 1)].a, grid[size_t(near)].a, grid[size_t(near + 1)].a}) > 0) {
            put(0); put(2); put(1);
            put(2); put(3); put(1);
        }
        drawCellEdges(sheet, n, r, c);
    }
    // What no cell in sight borders goes on last.
    for (int r = 0; r <= rows; ++r)
        for (int c = 0; c < across; ++c) {
            if (sheet.drawRows && c + 1 < across && sheet.rowAfter(r, c) < 0)
                solidPiece(sheet, r * across + c, 1);
            if (sheet.drawStrands && r < rows && sheet.strandAfter(r, c) < 0)
                solidPiece(sheet, r * across + c, across);
            if (sheet.dots && sheet.shown[size_t(r * across + c)] && sheet.dotAfter(r, c) < 0)
                solidDot(sheet, r * across + c);
        }
}

// The lines or dots on the edges of cell c of row r, the n-th drawn, that no
// later cell borders: the near row, its two strands, the far row; or its
// corners, near ones first.
void Brush::drawCellEdges(const SolidSheet &sheet, int n, int r, int c) {
    const int near = (r - 1) * sheet.across + c, far = r * sheet.across + c;
    if (sheet.drawRows && sheet.rowAfter(r - 1, c) == n)
        solidPiece(sheet, near, 1);
    if (sheet.drawStrands && sheet.strandAfter(r - 1, c) == n)
        solidPiece(sheet, near, sheet.across);
    if (sheet.drawStrands && sheet.strandAfter(r - 1, c + 1) == n)
        solidPiece(sheet, near + 1, sheet.across);
    if (sheet.drawRows && sheet.rowAfter(r, c) == n)
        solidPiece(sheet, far, 1);
    if (!sheet.dots)
        return;
    for (const int k : {near, near + 1, far, far + 1})
        if (sheet.dotAfter(k / sheet.across, k % sheet.across) == n)
            solidDot(sheet, k);
}

// One piece of a row (step 1) or a strand (step across), from point a, with
// the mitres the whole line has; cut where it passes behind the lens.
void Brush::solidPiece(const SolidSheet &sheet, int a, int step) {
    const int b = a + step;
    const bool row = step == 1;
    if (sheet.shown[size_t(a)] && sheet.shown[size_t(b)]) {
        const std::vector<float> &mitres = row ? sheet.rowMitres : sheet.strandMitres;
        segment(sheet.seen[size_t(a)], sheet.seen[size_t(b)], &mitres[size_t(a) * 2], &mitres[size_t(b) * 2]);
    } else if (sheet.shown[size_t(a)] || sheet.shown[size_t(b)]) {
        const SheetPoint &in = sheet.grid[size_t(sheet.shown[size_t(a)] ? a : b)];
        const SheetPoint &out = sheet.grid[size_t(sheet.shown[size_t(a)] ? b : a)];
        m_points.assign({sheet.view.project(in), sheet.view.project(sheet.view.cut(out, in))});
        polyline(m_points, false, row ? sheet.rowHalf : sheet.strandHalf);
    }
}

void Brush::solidDot(const SolidSheet &sheet, int k) {
    const float z = sheet.grid[size_t(k)].z, distance = sheet.view.distance;
    dot(sheet.seen[size_t(k)], sheet.dotHalf * std::min(4.f, distance / (distance + z)));
}

// The sheet's cells that are wholly in front of the lens, farthest first,
// and each cell's place in that order (-1 for one not drawn).
void Brush::orderCells(const std::vector<SheetPoint> &grid, const std::vector<char> &shown, int rows, int across,
                        std::vector<int> &order, std::vector<int> &rank) {
    const int cellsAcross = across - 1;
    static thread_local std::vector<float> depth;
    order.clear();
    depth.resize(size_t(rows * cellsAcross));
    rank.assign(size_t(rows * cellsAcross), -1);
    for (int r = 1; r <= rows; ++r)
        for (int c = 0; c < cellsAcross; ++c) {
            const int k = r * across + c, f = k - across;
            if (!shown[size_t(k)] || !shown[size_t(k + 1)] || !shown[size_t(f)] || !shown[size_t(f + 1)])
                continue;
            const int cell = (r - 1) * cellsAcross + c;
            depth[size_t(cell)] = grid[size_t(k)].z + grid[size_t(k + 1)].z + grid[size_t(f)].z + grid[size_t(f + 1)].z;
            order.push_back(cell);
        }
    std::sort(order.begin(), order.end(), [&](int a, int b) { return depth[size_t(a)] > depth[size_t(b)]; });
    for (int n = 0; n < int(order.size()); ++n)
        rank[size_t(order[size_t(n)])] = n;
}

// The mitre at every point in front of the lens, from its neighbours `step`
// apart (1 along a row, `across` along a strand), so a line drawn a piece at
// a time still meets itself as one.
void Brush::sheetMitres(const std::vector<Point> &seen, const std::vector<char> &shown, int rows, int across,
                         int step, float half, std::vector<float> &mitres) {
    const int points = int(seen.size());
    mitres.resize(size_t(points) * 2);
    for (int k = 0; k < points; ++k) {
        if (!shown[size_t(k)])
            continue;
        // Along a row, the ends of the row are ends of the line.
        const bool first = step == 1 ? k % across == 0 : k < across;
        const bool last = step == 1 ? k % across == across - 1 : k >= rows * across;
        const int before = !first && shown[size_t(k - step)] ? k - step : k;
        const int after = !last && shown[size_t(k + step)] ? k + step : k;
        mitre(seen[size_t(before)], seen[size_t(k)], seen[size_t(after)], half, &mitres[size_t(k) * 2]);
    }
}

// One edge, cut where it passes behind the lens.
void Brush::meshEdge(const SheetPoint &a, const SheetPoint &b, const SheetView &view, float half) {
    const bool showsA = view.shows(a), showsB = view.shows(b);
    if (!showsA && !showsB)
        return;
    m_points.clear();
    m_points.push_back(view.project(showsA ? a : view.cut(a, b)));
    m_points.push_back(view.project(showsB ? b : view.cut(a, b)));
    polyline(m_points, false, half);
}

// One corner as a dot, as a wireframe's are.
void Brush::meshDot(const SheetPoint &p, const SheetView &view, float halfWidth) {
    if (view.shows(p))
        dot(view.project(p), view.dotHalf(halfWidth, p.z));
}

// See-through: every edge, or every corner.
void Brush::drawMeshLines(const mesh::Geometry &shape, const std::vector<SheetPoint> &points,
                           const SheetView &view, bool dots, float halfWidth) {
    if (dots) {
        for (const SheetPoint &p : points)
            meshDot(p, view, halfWidth);
        return;
    }
    for (size_t e = 0; e + 1 < shape.edges.size(); e += 2)
        meshEdge(points[size_t(shape.edges[e])], points[size_t(shape.edges[e + 1])], view, halfWidth);
}

// A solid mesh's faces in sight, farthest first, and each one's place in
// that order (-1 for a face the lens cuts, which is not painted).
void Brush::orderFaces(const mesh::Geometry &shape, const std::vector<SheetPoint> &points, const SheetView &view,
                        std::vector<int> &order, std::vector<int> &rank) {
    static thread_local std::vector<float> depth;
    const int faces = shape.faces();
    depth.assign(size_t(faces), 0.f);
    order.clear();
    for (int f = 0; f < faces; ++f) {
        bool inSight = true;
        for (int k = shape.first[size_t(f)]; k < shape.first[size_t(f + 1)]; ++k) {
            const SheetPoint &p = points[size_t(shape.corners[size_t(k)])];
            inSight = inSight && view.shows(p);
            depth[size_t(f)] += p.z;
        }
        if (inSight)
            order.push_back(f);
        depth[size_t(f)] /= float(shape.first[size_t(f + 1)] - shape.first[size_t(f)]);
    }
    std::stable_sort(order.begin(), order.end(), [](int a, int b) { return depth[size_t(a)] > depth[size_t(b)]; });
    rank.assign(size_t(faces), -1);
    for (int n = 0; n < int(order.size()); ++n)
        rank[size_t(order[size_t(n)])] = n;
}

// For each edge or corner, the place in the painting order of the nearest
// face it borders: it is drawn right after that face. -1 for none in sight.
void Brush::nearestFaces(const mesh::Geometry &shape, const std::vector<int> &rank, bool dots,
                          std::vector<int> &after) {
    if (dots) {
        after.assign(size_t(shape.count()), -1);
        for (int f = 0; f < shape.faces(); ++f)
            for (int k = shape.first[size_t(f)]; k < shape.first[size_t(f + 1)]; ++k) {
                int &corner = after[size_t(shape.corners[size_t(k)])];
                corner = std::max(corner, rank[size_t(f)]);
            }
        return;
    }
    after.assign(shape.edges.size() / 2, -1);
    for (size_t e = 0; e < after.size(); ++e)
        for (int side = 0; side < 2; ++side) {
            const int f = shape.faceOf[e * 2 + size_t(side)];
            if (f >= 0)
                after[e] = std::max(after[e], rank[size_t(f)]);
        }
}

// Hidden lines, as a solid wireframe has them: the faces in sight painted
// far to near, each followed by the edges or corners it is the
// nearest face of, so a near face covers whatever is behind it. What borders
// no face in sight goes on last. Painting needs blend over.
void Brush::drawSolidMesh(const mesh::Geometry &shape, const std::vector<SheetPoint> &points,
                           const SheetView &view, bool dots, float halfWidth, const Fill &fill) {
    static thread_local std::vector<int> order, rank, after, byFace;
    orderFaces(shape, points, view, order, rank);
    nearestFaces(shape, rank, dots, after);
    // What goes on with each face, in painting order; what goes on last at the end.
    byFace.resize(after.size());
    std::iota(byFace.begin(), byFace.end(), 0);
    std::stable_sort(byFace.begin(), byFace.end(), [](int a, int b) {
        const int x = after[size_t(a)], y = after[size_t(b)];
        return (x < 0 ? INT_MAX : x) < (y < 0 ? INT_MAX : y);
    });
    const auto draw = [&](int item) {
        if (dots)
            meshDot(points[size_t(item)], view, halfWidth);
        else
            meshEdge(points[size_t(shape.edges[size_t(item * 2)])], points[size_t(shape.edges[size_t(item * 2 + 1)])],
                     view, halfWidth);
    };
    size_t next = 0;
    for (int n = 0; n < int(order.size()); ++n) {
        const int f = order[size_t(n)], start = shape.first[size_t(f)], end = shape.first[size_t(f + 1)];
        const auto corner = [&](int k) -> const SheetPoint & { return points[size_t(shape.corners[size_t(k)])]; };
        const float lit =
            fill.amount > 0 ? lightOn(corner(start), corner(start + 1), corner(start + 2), view.distance, fill) : 0;
        const auto put = [&](int k) {
            const Point on = view.project(corner(k));
            const float paint[4] = {on.r * lit, on.g * lit, on.b * lit, std::min(1.f, corner(k).a * 6)};
            vertex(on.x, on.y, paint, 0, 0);
        };
        bool shows = false;
        for (int k = start; k < end; ++k)
            shows = shows || corner(k).a > 0;
        for (int k = start + 1; shows && k + 1 < end; ++k) {
            put(start);
            put(k);
            put(k + 1);
        }
        for (; next < byFace.size() && after[size_t(byFace[next])] == n; ++next)
            draw(byFace[next]);
    }
    for (; next < byFace.size(); ++next)
        draw(byFace[next]);
}
