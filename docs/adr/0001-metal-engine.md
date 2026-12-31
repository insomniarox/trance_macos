# 1. Draw with Metal, behind the OpenGL the engine already speaks

Decided 2026-12-31.

## Context

Trance's engine speaks OpenGL 3.3. Apple has called its own OpenGL deprecated
since 2018 and may take it out. Trance's updates have to keep coming in here,
so the engine had better stay as it is there.

Two ways were built and measured: ANGLE, Google's OpenGL on top of Metal, as
Chrome has it (pull request 2), and a translation of our own (pull request 3).
On a MacBook Air M4, macOS 27, milliseconds a frame:

| | ANGLE | Metal |
|---|---|---|
| 1080p | 4.13 | 2.36 |
| 1440p | 7.19 | 3.56 |
| 4K | 8.77 | 5.50 |
| stop at a preset's first showing, median | 294 | 24 |

## Decision

`src/metal/` implements the 58 OpenGL functions the engine calls, and turns its
shaders into Metal's language. `engine.cpp` is the same as in Trance.

## What follows

- A new OpenGL function or a new shader construct in an update of Trance has to
  be added in `src/metal/`. The tests that draw every preset are what notices.
- Nothing to download or ship besides, where ANGLE is a library of its own.
- The virtual card of GitHub's Macs hangs now and then, in one run of thirty to
  sixty of the tests around the worst one. A real M4 never did in 230. Fewer
  passes at once (8, 16 or 32 instead of 64) or one frame at a time did not
  stop it; only both together did, which would hold a real card back for
  nothing. So CI gives a test that hung a second try, and the engine stays.
- Going back means the branch `angle-engine`.
