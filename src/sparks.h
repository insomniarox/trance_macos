#pragma once

#include <QString>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <vector>

#include "brush.h"
#include "cover.h"
#include "expr.h"

// The sparks of a particle layer: where they are born, how they fly, how they
// go over to the next preset, and how they look on the way. Like Brush it
// knows nothing of OpenGL, presets or sound; the engine reads the settings,
// says how the picture flows and works out the colors.

// Rolls numbers from 0 up to 1, the same ones every time from the same start.
struct Dice {
    uint32_t state = 0x2545F491u;
    float roll() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float(state & 0xFFFFFF) / float(0x1000000);
    }
};

// Where something loud is on screen, for sparks to be born at.
struct Spot {
    float x, y, level;
    float r, g, b; // the color drawn there, for the sparks born at it
    float z = 0;   // how far behind the picture's plane it is
};

struct Spark {
    float x, y, vx, vy, age, life, seed;
    float r, g, b; // the color where it was born: its color code reads it as r, g, b
    float z = 0, vz = 0; // away from the viewer, in a layer with depth
    // It was the last preset's and flies on in this one, which is yet to
    // take it into its own room.
    bool guest = false, landing = false;
    // It was there as the change began, so it goes from how it looked then
    // to how its layer draws it, bit by bit.
    bool turning = false;
    // How it was last drawn, where on the screen, z away, and which way it was
    // seen to fly. That is all a change of preset needs to know to have it fly
    // on.
    struct Look {
        float x, y, z, vx, vy, vz, r, g, b, alpha, half, streak;
    } look = {};
};

// What a particle layer's settings come to this frame, and what they do with
// its sparks. With no depth those fly in the picture's own plane. With some
// they fly in a room that deep on either side of it, which turns about X, Y
// and is seen through the camera a wireframe has; x, y and z are then places
// in that room.
struct Sparks {
    float x, y, area, speed, angle, spread, gravity, drag, life, flow, field, fieldScale, fieldSpeed, pull, swirl,
        streak, halfSize, alpha, depth, fog;
    QString origin, edge;
    Brush::Turn turn;
    Brush::SheetView view;
    float aspect; // of the picture, whose borders are at -aspect and aspect

    // The most a layer sheds, and the most it takes over besides.
    static constexpr int Most = 4000;
    // The most that carry() takes at a time.
    static constexpr int Run = expr::Plan::Most;

    // Moves places on the screen to where the picture there is carried.
    using Flow = std::function<void(float *x, float *y, int count)>;
    // One in a room as the camera sees it: its head, and where its streak ends.
    struct Seen {
        Brush::SheetPoint head, tail;
        float half;
    };

    // Through a change the new preset takes over the old one's, this share of
    // those left each frame. They are where they were and go on as they went,
    // and its own forces take hold of them there.
    static void handOver(std::vector<Spark> &left, std::vector<Spark> &came, float share, Dice &dice);
    // Brings those just taken over into this layer's room, each seen where it
    // was and to fly the way it did, as bright as it is now. They live on as the layer's own do, but at
    // least for most of what is left of the change, in seconds: few of its own
    // show before that.
    void land(std::vector<Spark> &sparks, float changeLeft, Dice &dice) const;
    // A new one; born at a spot, there has to be one.
    Spark born(const std::vector<Spot> &spots, Dice &dice) const;
    // Ages them, lets the forces work on them and drops the dead. `time` is
    // the preset's clock, which the currents follow.
    void move(std::vector<Spark> &sparks, float dt, double time) const;
    // Moves them as the feedback moves the picture under them, then holds them
    // to the borders. In a room a spark rides what is under it on the screen,
    // and stays as far away as it is.
    void carry(Spark *some, int count, const Flow &flows) const;
    // Draws one in its layer's color; `shown` is how much of the layer shows.
    // One that was there before the change goes only a step of the way there
    // from how it looked before; a step of 1 is all of it. In a room it is
    // only added to `seen`, for paint() to draw.
    void draw(Spark &p, const float rgb[3], float shown, float step, Brush &brush, std::vector<Seen> &seen) const;
    // Draws those in a room, unless something solid is in front of them: from
    // the farthest to the nearest where they cover one another.
    void paint(std::vector<Seen> &seen, bool covering, Brush &brush, const Cover &cover) const;

private:
    bool deep() const { return depth > 0; }
    float someDepth(float random) const;
    void see(const Spark &p, float out[3]) const;
    void put(Spark &p, float sx, float sy, float z) const;
    void send(Spark &p, float toward, float lean, float rise, Dice &dice) const;
    Brush::SheetPoint lookOf(Spark &p, const float rgb[3], float shown, float step) const;
};
