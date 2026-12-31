#pragma once

#include <QString>
#include <QStringList>
#include <vector>

#include "brush.h"

// Turns what one preset draws into what the next one does. Every layer can
// say what it draws as lines: a wave is one, a shape's outline is a closed
// one, a grid is its rows. So any layer can become any other by way of a
// single thing, lines that turn into lines, and nothing here knows which
// layers they came from. Like Brush it knows nothing of OpenGL, presets or
// sound.
namespace morph {

using Point = Brush::Point;

// The lines a layer lends for the length of a change, end to end.
struct Lines {
    struct Line {
        int first = 0, count = 0;
        bool closed = false, dots = false;
    };
    std::vector<Line> lines;
    std::vector<Point> points;
    std::vector<float> halves; // each point's half width
    // They look just as the layer draws them, as a wave's do. So they take their
    // own place in it at once, and only what is left of it, if anything, fades.
    bool whole = false;
    int blend = 0; // the caller's number for how their light is laid down

    int count() const { return int(lines.size()); }
    void clear();
    void begin(bool closed, bool dots) { lines.push_back({int(points.size()), 0, closed, dots}); }
    void add(const Point &point, float half) {
        points.push_back(point);
        halves.push_back(half);
        ++lines.back().count;
    }
};

// How much a layer that lends its lines still shows as itself, as the change
// goes from 0 to 1: it steps back early and the new one steps in late, and in
// between there are only the lines. The two show at once for a while, so how
// it goes depends on how they are laid down, or the picture would brighten or
// dim before anything in it moved: added light goes as the lines' comes, and
// where the brighter of two is kept the lines are there first.
enum class Light { Covers, Adds, Brightest };
float leaving(float mix, Light light);
float arriving(float mix, Light light);

// Which layer of the old preset each layer of the new one is made from, -1 for
// none: like from like in the order they are drawn, then whatever is left in
// that order too. An empty name is a layer with no lines to lend.
std::vector<int> pairUp(const QStringList &from, const QStringList &into);

// A line partway, ready to draw.
struct Stroke {
    std::vector<Point> points;
    std::vector<float> halves;
    bool closed = false;
    // How much of it shows as a line, and how much each point as a dot: only
    // those a dotted side has of its own, as the other side's fall between.
    float line = 1;
    std::vector<float> dots;
    // How much of its light is laid down the new side's way, the rest being
    // laid down the old one's: the two can differ much in brightness, so it
    // goes over bit by bit.
    float over = 0;
};

// Which line goes where in one pair of layers. Settled as the change begins,
// or copies that move would swap partners on the way. Where one side has
// fewer lines, its lines are cut into as many pieces as it takes: a wave
// breaks into the sides of twelve triangles and twelve triangles join into a
// wave, and since the pieces lie end to end nothing is brighter for it.
class Plan {
public:
    // Call every frame before stroke(). Only the first call, or one after
    // reset(), chooses; the rest just follow a number of lines that changes.
    void fit(const Lines &from, const Lines &into);
    void reset() { *this = Plan(); }
    int count() const { return m_count; }
    // The k-th of count() lines at this point of the change.
    void stroke(int k, float mix, const Lines &from, const Lines &into, Stroke &out) const;

private:
    // A stretch of a line, from a share of its length to another.
    struct Piece {
        int line = 0;
        float start = 0, end = 1;
        bool whole() const { return start <= 0 && end >= 1; }
    };
    static Piece piece(int k, int count, const std::vector<int> &order);

    std::vector<int> m_from, m_into; // the lines of each side, in the order they pair up
    std::vector<float> m_twist;      // how far round a closed line the other one's start is
    int m_count = 0;
    bool m_settled = false;
};

// The other way to get there: everything the old preset draws breaks up into
// sparks, which fly off and gather where the new one draws. Works out spark k
// of `count` at this point of the change: head is where it is and its tail where
// it was a moment before.
struct Spark {
    Point head, tail;
    float half = 0;
};
Spark gather(int k, int count, float mix, float seed, float aspect, const Lines &from, const Lines &into);

} // namespace morph
