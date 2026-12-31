#pragma once

#include <vector>

// How far away the solid things drawn so far are, on a coarse map of the
// screen, so that a spark drawn later can tell whether one hides it. There is
// no depth between layers otherwise: a later one goes on over an earlier one.
//
// It costs nothing while nothing is added.
class Cover {
public:
    // A corner of a face: x and y on the screen, -1 to 1 both ways, and how far
    // behind the picture's own plane it is.
    struct Corner {
        float x, y, z;
    };
    void clear() { m_far.clear(); }
    // A face with three corners, either way round, seen from `distance` in
    // front of the picture's plane. All of it is farther than that eye.
    void add(const Corner &a, const Corner &b, const Corner &c, float distance);
    // Whether something added is in front of this place. What lies on a face,
    // or a little behind it, is not hidden: the map is coarse.
    bool hides(float x, float y, float z) const;

    static constexpr int Across = 240, Down = 135;

private:
    std::vector<float> m_far; // how far behind the plane, cell by cell; empty with nothing added
};
