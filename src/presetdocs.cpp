// What every setting of a preset is called and what it does, in plain
// words. The editor shows the names and puts the explanations in its
// tooltips; docs/manual.md says the same at more length. The keys on the
// left are the names in the file, which never change.

#include "preset.h"

#include <QHash>

namespace {

struct Entry {
    const char *label;
    const char *help;
};

// Keyed "section.key". A layer setting that means the same in every kind
// of layer is under "layer.key" and found when the kind has none of its own.
const QHash<QString, Entry> &entries() {
    static const QHash<QString, Entry> all = {
        // ------------------------------------------------------- feedback
        {"feedback.decay", {"Decay", "How much of the last frame is still there in the next. 1 never fades; 0.9 is gone "
                                     "in under a second. Long trails want it high, a crisp picture wants it low."}},
        {"feedback.drain", {"Drain", "Takes the same small amount of light from every pixel every frame, so trails "
                                     "end at black instead of fading for ever. With a decay near 1 it keeps a full "
                                     "picture from turning to haze. 0.0012 is the usual amount."}},
        {"feedback.zoom", {"Zoom", "Grows the last frame a little every frame (above 1) or shrinks it (below 1). Above "
                                   "1 everything streams outward like a tunnel; below 1 it falls into the middle."}},
        {"feedback.zoomexp", {"Zoom curve", "Bends the zoom across the screen. Above 1 the edges zoom more than the "
                                            "middle; below 1 the middle more than the edges."}},
        {"feedback.rot", {"Rotation", "Turns the last frame by this many radians every frame. A little of it with a "
                                      "zoom makes a spiral."}},
        {"feedback.warp", {"Warp", "A slow liquid wobble laid over the whole picture. 0 is none, 1 is easy to see."}},
        {"feedback.warpScale", {"Warp size", "How broad the wobble's swells are. Higher is broader and gentler."}},
        {"feedback.warpSpeed", {"Warp speed", "How fast the wobble moves."}},
        {"feedback.cx", {"Center X", "The point the zoom and the rotation work around, left to right. 0 is the middle "
                                     "of the screen."}},
        {"feedback.cy", {"Center Y", "The point the zoom and the rotation work around, bottom to top. 0 is the middle "
                                     "of the screen."}},
        {"feedback.dx", {"Slide X", "Slides the last frame sideways every frame. Positive drifts right."}},
        {"feedback.dy", {"Slide Y", "Slides the last frame up or down every frame. Positive drifts up."}},
        {"feedback.sx", {"Stretch X", "Stretches the last frame wider every frame (above 1) or squeezes it (below 1)."}},
        {"feedback.sy", {"Stretch Y", "Stretches the last frame taller every frame (above 1) or squeezes it (below 1)."}},
        {"feedback.blur", {"Blur", "Softens the last frame a little every frame, so trails turn to smoke instead of "
                                   "staying sharp."}},
        {"feedback.hueshift", {"Hue drift", "Turns the trail's colors a little every frame, so the older a part of the "
                                            "picture is, the further round the color wheel it has gone."}},
        {"feedback.colorFade", {"Color fade", "Takes a little of the trail's color every frame and leaves its "
                                              "brightness, so new light is in color and old light grey. 0.05 is "
                                              "a gentle fade. 0 is off."}},
        {"feedback.edge", {"Edge", "What the flow finds when it reaches past the screen: wrap (the opposite side), "
                                   "mirror (a reflection), clamp (the edge's own color, stretched) or black (nothing)."}},
        {"feedback.sharpen", {"Sharpen", "Brings out lines and edges in the trail every frame, where blur softens "
                                         "them. A little keeps trails crisp; more grows them into stripes and "
                                         "ridges. 0 is off."}},
        {"feedback.lightFlow", {"Light flow", "Stirs the trail along the contours of its own light, fastest where the "
                                              "light changes most, so bright shapes curl and marble at their edges. "
                                              "Negative turns the other way. Particles and vectors don't follow it."}},
        {"feedback.rippleFlow", {"Ripple flow", "What the layers draw makes waves, and the trail is carried along them, "
                                                "so it curls and eddies round whatever moves or flares. Negative turns "
                                                "the other way. 0.006 is a good start."}},
        {"feedback.darkenCenter", {"Darken center", "Paints a soft dark spot in the middle every frame. A zoom keeps "
                                                    "feeding the middle into itself, and this stops it burning out."}},

        // ----------------------------------------------------------- post
        {"post.rippleBend", {"Ripple bend", "What the layers draw makes waves, and the picture is seen through them, as "
                                            "through water. Best on broad shapes: it breaks up thin lines."}},
        {"post.relief", {"Relief", "Lights the picture as if its brightness were the height of a surface, so trails "
                                   "look embossed, metallic or wet. Highlights take the color under them. 0 is off."}},
        {"post.reliefAngle", {"Light angle", "Where the relief's light comes from, as an angle: 2.36 is the top left, 0 "
                                             "the right. A formula such as time*0.5 moves the light round."}},
        {"post.edges", {"Edges", "Lines where the picture's light changes fastest. Above 0 they glow in the color under "
                                 "them; below 0 they are drawn dark, like veins or ink. 0 is off."}},
        {"post.solarize", {"Solarize", "The middle tones brightest and both the light and the dark turned down, each "
                                       "color on its own, so colors swing to their opposites. Best as a flash on the "
                                       "beat."}},
        {"post.colorize", {"Colorize", "Replaces the picture's colors with the palette, by brightness: dark parts take "
                                       "the palette's first colors, bright parts its last. 0 leaves the colors alone. "
                                       "Draw in white and let this do the coloring."}},
        {"post.colorShift", {"Palette shift", "Slides that coloring along the palette. The palette is a loop, so a value "
                                              "that keeps growing keeps the colors moving."}},
        {"post.colorCurve", {"Palette curve", "Bends the coloring. Above 1 holds on to the dark colors for longer; below "
                                              "1 reaches the bright ones sooner."}},
        {"post.bloom", {"Bloom", "Glow around the bright parts. 0 is none."}},
        {"post.bloomThreshold", {"Bloom threshold", "How bright something must be before it glows. Lower makes more of "
                                                    "the picture glow."}},
        {"post.brightness", {"Brightness", "Multiplies the whole picture. 1 leaves it alone."}},
        {"post.contrast", {"Contrast", "Pushes darks and lights apart (above 1) or together (below 1)."}},
        {"post.saturation", {"Saturation", "0 is black and white, 1 is as drawn, 2 is vivid."}},
        {"post.gamma", {"Gamma", "Lifts the middle tones (above 1) or sinks them (below 1) without moving black or "
                                 "white."}},
        {"post.hue", {"Hue", "Turns every color round the color wheel, in radians. 3.14 is the opposite color."}},
        {"post.invert", {"Invert", "Mixes in the negative of the picture. 1 is fully inverted."}},
        {"post.mirror", {"Mirror", "Reflects the finished picture: x copies the left half onto the right, y the "
                                   "bottom half onto the top, quad the bottom-left quarter into all four."}},
        {"post.kaleido", {"Kaleidoscope", "Folds the picture into this many mirrored wedges around the middle. 0 is off."}},
        {"post.kaleidoAngle", {"Kaleidoscope angle", "Turns the wedges, in radians."}},
        {"post.echoAlpha", {"Echo", "Lays a second copy of the picture over the first. This is how strong the copy is."}},
        {"post.echoZoom", {"Echo zoom", "The size of the copy. Above 1 is larger than the picture."}},
        {"post.echoFlip", {"Echo flip", "Flips the copy: x, y, or xy for both."}},
        {"post.chroma", {"Color fringe", "Pulls red and blue apart toward the edges of the screen, like a cheap lens."}},
        {"post.vignette", {"Vignette", "Darkens the corners."}},
        {"post.grain", {"Grain", "Film grain."}},
        {"post.scanlines", {"Scanlines", "Dark horizontal lines, like an old screen."}},

        // ----------------------------------------------------- background
        {"background.style", {"Style", "What fills the dark: gradient (a soft wash), nebula (drifting clouds), stars, "
                                       "grid (a floor running to the horizon), rays (beams from the middle) or plasma "
                                       "(slow colored swells)."}},
        {"background.intensity", {"Brightness", "How bright the background is. It only shows where the picture is dark."}},
        {"background.tint", {"Palette start", "Where on the palette the background's colors begin, from 0 to 1."}},
        {"background.spread", {"Palette span", "How much of the palette it uses from there. Small keeps it to one color."}},
        {"background.scale", {"Detail", "How fine its features are. Higher packs more of them in."}},
        {"background.speed", {"Speed", "How fast it moves. 0 holds it still."}},

        // ----------------------------------------------- every kind of layer
        {"layer.enabled", {"Shown", "Turns the layer off without removing it."}},
        {"layer.blend", {"Blend", "How its light meets what is under it. over covers it; add adds to it, right for "
                                  "glow but too much burns out into flat color; max keeps the brighter of the "
                                  "two, so it glows but never grows past its own color."}},
        {"layer.alpha", {"Opacity", "How solid it is drawn. 0 is invisible."}},
        {"layer.color", {"Color", "#rrggbb, a theme color such as accent, or palette(formula) for a point on the "
                                  "palette. hsv(h, s, v) and rgb(r, g, b) take formulas too."}},
        {"layer.thickness", {"Thickness", "Line width, in pixels on a 1080-line screen. 0 draws no lines."}},
        {"layer.lightX", {"Light X", "Where the light that Fill is lit by stands, from the middle of the layer: right "
                                     "of it, or left below 0, in the same measure as the picture."}},
        {"layer.lightY", {"Light Y", "How far above the middle of the layer the light stands, or below it under 0."}},
        {"layer.lightZ", {"Light Z", "How far behind the middle of the layer the light stands, or in front of it "
                                     "below 0, toward you."}},
        {"layer.x", {"X", "Left to right. 0 is the middle; the screen's edges are at about 1.78 on a wide screen."}},
        {"layer.y", {"Y", "Bottom to top. -1 is the bottom of the screen, 1 the top."}},
        {"layer.angle", {"Angle", "Turns it, in radians, counter-clockwise. 3.14 is half a turn."}},

        // ----------------------------------------------------------- wave
        {"wave.source", {"Source", "What the line shows: mix (both channels), left, right, or spectrum (loudness by "
                                   "pitch, bass to treble, instead of the waveform)."}},
        {"wave.shape", {"Shape", "line (across the screen), circle (wrapped into a ring), xy (left channel against "
                                 "right, a tangle that opens up with stereo) or custom (nothing until the point code "
                                 "places it)."}},
        {"wave.samples", {"Points", "How many points the line has. More is finer; few give a jagged line."}},
        {"wave.scale", {"Height", "How far the sound pushes the line away from where it rests."}},
        {"wave.smooth", {"Smoothing", "Rounds the line off. 0 is the raw sound."}},
        {"wave.width", {"Width", "How much of the screen's width a line spans. 1 is all of it."}},
        {"wave.radius", {"Radius", "The size of the ring when the shape is a circle."}},
        {"wave.dots", {"Dots", "Draws the points alone instead of joining them."}},
        {"wave.mirror", {"Mirror", "Draws reflected copies: x adds one left to right, y one top to bottom, quad all "
                                   "four."}},
        {"wave.color", {"Color", "A color, worked out for every point: t runs 0 to 1 along the line and v is the "
                                 "sound there, so palette(t) spreads the palette along it."}},
        {"wave.point", {"Point code", "Runs for every point. Reads t (0 to 1 along the line), i (the point's "
                                      "number), v (the sound there) and v2 (the other channel), and may change x, y, "
                                      "r, g, b, a and size (the thickness there in pixels, which starts at Thickness). "
                                      "Your own variables from init and frame can be read; a name it makes is for "
                                      "this point only."}},

        // ----------------------------------------------------------- bars
        {"bars.layout", {"Layout", "Where the bars stand: bottom, top (hanging down), center (growing both ways from "
                                   "the middle) or radial (around a circle)."}},
        {"bars.count", {"Bars", "How many bars the spectrum is split into."}},
        {"bars.width", {"Width", "How much of the screen's width the row takes."}},
        {"bars.height", {"Height", "How tall a bar at full strength is."}},
        {"bars.gap", {"Gap", "The space between bars, as a share of each bar's slot."}},
        {"bars.radius", {"Radius", "For the radial layout: the size of the circle the bars stand on."}},
        {"bars.fade", {"Foot fade", "How dark the foot of each bar is beside its tip."}},
        {"bars.peaks", {"Peak marks", "A small mark that stays at each bar's recent high and sinks slowly."}},
        {"bars.symmetric", {"Symmetric", "Bass in the middle and treble out to both sides, instead of bass on the left."}},
        {"bars.color", {"Color", "A color, worked out for every bar: t runs 0 to 1 across them and v is the bar's "
                                 "height."}},
        {"bars.point", {"Bar code", "Runs for every bar. Reads t (0 to 1 across), i (the bar's number) and v (its "
                                    "height, 0 to 1), and may change v, r, g, b and a. Your own variables from init "
                                    "and frame can be read; a name it makes is for this bar only."}},

        // ---------------------------------------------------------- shape
        {"shape.sides", {"Sides", "3 is a triangle, 4 a square; from about 32 it reads as a circle."}},
        {"shape.instances", {"Copies", "How many to draw. Every setting is worked out again for each copy, with n (0, "
                                       "1, 2 and so on), count, t (0 to 1 across the copies), v (the spectrum at t) "
                                       "and v2 (the waveform at t)."}},
        {"shape.radius", {"Size", "From the middle of the shape to its corners. 1 reaches the top of the screen."}},
        {"shape.stretch", {"Stretch", "Widens it toward the screen's own shape: at 1 a square of size 1.414 lies on "
                                      "the screen's edges, and an outline there is a frame that the zoom pulls in."}},
        {"shape.color", {"Center color", "The fill at the middle of the shape."}},
        {"shape.alpha", {"Center opacity", "How solid the middle is."}},
        {"shape.color2", {"Rim color", "The fill at the corners. The fill runs smoothly from the center color to this."}},
        {"shape.alpha2", {"Rim opacity", "How solid the rim is. 0 with a solid center gives a soft glowing ball."}},
        {"shape.border", {"Outline color", "The color of the line round the shape."}},
        {"shape.borderAlpha", {"Outline opacity", "0 draws no outline. With both fills at 0 the shape is an outline "
                                                  "alone."}},
        {"shape.borderWidth", {"Outline width", "In pixels on a 1080-line screen."}},
        {"shape.textured", {"Show the picture", "Fills the shape with last frame's picture instead of a color, which "
                                                "makes it a window onto the feedback."}},
        {"shape.texZoom", {"Picture zoom", "How far into the picture that window looks. Above 1 is closer."}},
        {"shape.texAngle", {"Picture angle", "Turns the picture inside the shape."}},
        {"shape.code", {"Copy code", "Runs for every copy after its settings are worked out. May change x, y, "
                                     "radius, angle, the center's r g b a and the rim's r2 g2 b2 a2, and v: "
                                     "sparks born at the shape leave mostly where it is high. Your own "
                                     "variables from init and frame can be read; a name it makes is for this copy "
                                     "only."}},

        // -------------------------------------------------------- terrain
        {"terrain.style", {"Style", "mesh (lines both ways), lines (rows only) or dots."}},
        {"terrain.rows", {"Rows", "How many rows of the past it keeps, from the front edge to the horizon."}},
        {"terrain.cols", {"Columns", "How many points across each row."}},
        {"terrain.speed", {"Speed", "Rows a second: how fast the landscape scrolls away."}},
        {"terrain.height", {"Height", "How tall the loudest peaks stand."}},
        {"terrain.width", {"Width", "Half the width of the front edge. 1.78 reaches both sides of a wide screen."}},
        {"terrain.y", {"Front edge", "Where the nearest row sits. -1 is the bottom of the screen."}},
        {"terrain.horizon", {"Horizon", "The height everything recedes toward."}},
        {"terrain.depth", {"Depth", "How strongly distance shrinks things. Higher puts the horizon further away."}},
        {"terrain.color", {"Color", "A color, worked out for every point: t runs 0 to 1 across, v is the height there "
                                    "and i the distance, 0 at the front to 1 at the horizon."}},

        // ------------------------------------------------------ wireframe
        {"wireframe.form", {"Form", "Where in space the sheet of samples is put: sheet (laid flat), tube (rolled up, "
                                    "time running down its length), ring (a disc, the newest sample at the hole in "
                                    "the middle) or sphere (wrapped round a ball, pole to pole)."}},
        {"wireframe.form2", {"Second form", "The form it turns into as Morph goes from 0 to 1."}},
        {"wireframe.morph", {"Morph", "How far it is from the form to the second form: 0 is all the first, 1 all the "
                                      "second. A slow formula here folds one into the other and back."}},
        {"wireframe.bins", {"Bins", "How many lines wide the sheet is. Its stretch of the sound is cut into that many "
                                    "bins of equal width, each the average of everything that falls in it."}},
        {"wireframe.rows", {"Samples kept", "How many moments of the past the sheet holds, newest first."}},
        {"wireframe.speed", {"Samples a second", "How often a new sample is taken, and so how fast the sheet moves "
                                                 "along: speed divided by the samples kept is lengths of the sheet "
                                                 "a second. count*0.3 keeps one pace whatever is kept."}},
        {"wireframe.low", {"Lowest pitch", "Where its stretch of the sound begins, in Hz. Raise it to leave the kick "
                                           "out."}},
        {"wireframe.high", {"Highest pitch", "Where its stretch of the sound ends, in Hz. A short stretch spreads a "
                                             "few notes across the whole sheet."}},
        {"wireframe.tilt", {"Treble weight", "How much more the top of the stretch counts than the bottom. Music is "
                                             "far louder low down, so at 0 the bass stands alone on a flat sheet."}},
        {"wireframe.smooth", {"Smoothing", "Rounds neighbouring bins into each other. 0 leaves every bin on its own."}},
        {"wireframe.fade", {"Fall time", "Seconds a bin takes to sink back after something sounds in it. It rises at "
                                         "once; a long fall lets held notes pile up into ridges."}},
        {"wireframe.height", {"Height", "How far the loudest bin stands out from the form. Negative pushes inward."}},
        {"wireframe.width", {"Width", "Half the width of the flat sheet."}},
        {"wireframe.depth", {"Length", "Half the length of the flat sheet or the tube, newest sample to oldest."}},
        {"wireframe.radius", {"Radius", "The size of the tube, the ring or the sphere."}},
        {"wireframe.yaw", {"Turn", "Turns it about its upright axis, in radians. time*0.2 keeps it turning."}},
        {"wireframe.pitch", {"Tip", "Tips it toward you, in radians. 0 looks at it from the side, 1.57 from "
                                    "straight above."}},
        {"wireframe.roll", {"Roll", "Turns the view itself, in radians, like tilting your head."}},
        {"wireframe.distance", {"Distance", "How far away the camera stands. Close makes the near side loom and the "
                                            "far side shrink; far away flattens it. Closer than the form's own "
                                            "size puts the camera inside it."}},
        {"wireframe.size", {"Size", "Scales the whole of it on screen."}},
        {"wireframe.style", {"Style", "mesh (lines both ways), lines (one for each sample), strands (one for each "
                                      "bin, running back through time) or dots."}},
        {"wireframe.fog", {"Fog", "How much the far side is dimmed, so near and far can be told apart. 0 draws all "
                                  "of it alike."}},
        {"wireframe.solid", {"Solid", "Hides what is behind the sheet, as if it were a surface: its own far side "
                                      "and the layers drawn before it. It paints black, so it needs blend over, "
                                      "which turning it on sets."}},
        {"wireframe.fill", {"Fill", "Colors the faces of a solid layer instead of painting them black: how much of its "
                          "color each takes, brighter turned to the light and darker turned away. 0 is black."}},
        {"wireframe.color", {"Color", "A color, worked out for every point: t runs 0 to 1 from the lowest pitch to "
                                      "the highest, i 0 to 1 from the newest sample to the oldest, v is the "
                                      "height there, and travel is where the sample lies on the ground."}},
        {"wireframe.point", {"Point code", "Runs for every point, after the form has placed it. Reads t, i, v and "
                                           "travel, and may change x, y and z (right, up and away, before the "
                                           "camera) and r, g, b and a. travel is how far along the ground the sample "
                                           "lies, in lengths of the sheet: it stays the same while the sample moves "
                                           "back, so hills drawn from it move with the rows. Your own variables from "
                                           "init and frame can be read; a name it makes is for this point only."}},

        // ----------------------------------------------------------- mesh
        {"mesh.shape", {"Shape", "What is drawn: cube, octahedron, icosahedron (twenty triangles), sphere (a ball "
                                 "of triangles) or torus (a ring, lying flat)."}},
        {"mesh.instances", {"Copies", "How many to draw. Every setting but Shape and Detail is worked out again for each "
                                      "copy, with n (0, 1, 2 and so on), and each hears the sound for itself. A later "
                                      "copy goes on over an earlier one."}},
        {"mesh.detail", {"Detail", "How finely the sphere and the torus are cut, 1 to 3. The solids have none."}},
        {"mesh.map", {"Pitch runs", "How the spectrum is spread over it: height (bass at the bottom, treble at "
                                    "the top) or around (bass at the back, treble at the front, the same on "
                                    "either side)."}},
        {"mesh.bins", {"Bins", "Into how many bins of equal width its stretch of the sound is cut, each the average "
                               "of everything that falls in it."}},
        {"mesh.low", {"Lowest pitch", "Where its stretch of the sound begins, in Hz. Raise it to leave the kick out."}},
        {"mesh.high", {"Highest pitch", "Where its stretch of the sound ends, in Hz."}},
        {"mesh.tilt", {"Treble weight", "How much more the top of the stretch counts than the bottom. Music is far "
                                        "louder low down, so at 0 only the bass moves it."}},
        {"mesh.smooth", {"Smoothing", "Rounds neighbouring bins into each other. 0 leaves every bin on its own."}},
        {"mesh.fade", {"Fall time", "Seconds a bin takes to sink back after something sounds in it. It rises at "
                                    "once."}},
        {"mesh.radius", {"Radius", "Its size at rest."}},
        {"mesh.height", {"Height", "How far the loudest bin pushes its corners out. Negative pulls them in."}},
        {"mesh.yaw", {"Turn", "Turns it about its upright axis, in radians. time*0.3 keeps it turning."}},
        {"mesh.pitch", {"Tip", "Tips it toward you, in radians. 0 looks at it from the side, 1.57 from straight "
                               "above."}},
        {"mesh.roll", {"Roll", "Turns the view itself, in radians, like tilting your head."}},
        {"mesh.distance", {"Distance", "How far away the camera stands. Close makes the near side loom; closer than "
                                       "its own size puts the camera inside it."}},
        {"mesh.size", {"Size", "Scales the whole of it on screen."}},
        {"mesh.style", {"Style", "edges (lines along its edges) or dots (one at each corner)."}},
        {"mesh.fog", {"Fog", "How much the far side is dimmed, so near and far can be told apart. 0 draws all of it "
                             "alike."}},
        {"mesh.solid", {"Solid", "Hides what is behind its faces: its own far side and the layers drawn before it. It "
                                 "paints black, so it needs blend over, which turning it on sets."}},
        {"mesh.fill", {"Fill", "Colors the faces of a solid layer instead of painting them black: how much of its "
                          "color each takes, brighter turned to the light and darker turned away. 0 is black."}},
        {"mesh.color", {"Color", "A color, worked out for every corner: t runs 0 to 1 from the lowest pitch to the "
                                 "highest as Pitch runs says, i 0 to 1 through the corners, and v is the level of "
                                 "the sound it reads."}},
        {"mesh.point", {"Point code", "Runs for every corner, after the sound has pushed it out. Reads t, i, v, n "
                                      "(the copy's number) and count (its corners), and may change x, y and z (right, up and away, before "
                                      "the camera) and r, g, b and a. Your own variables from init and frame can be "
                                      "read; a name it makes is for this corner only."}},

        // -------------------------------------------------------- vectors
        {"vectors.cols", {"Columns", "How many strokes across the screen."}},
        {"vectors.rows", {"Rows", "How many strokes up the screen."}},
        {"vectors.length", {"Length", "How long a stroke is for a given speed of flow."}},
        {"vectors.dots", {"Dots only", "Marks each place with a dot instead of a stroke."}},
        {"vectors.color", {"Color", "A color, worked out for every stroke: t runs 0 to 1 across, i 0 to 1 up, and v "
                                    "is how fast the picture is moving there."}},

        // ------------------------------------------------------ particles
        {"particles.count", {"Most alive", "The most sparks alive at once. No more are born until some die."}},
        {"particles.rate", {"Birth rate", "Sparks born every second. 50 + 2000*beat bursts on the beat."}},
        {"particles.emit", {"Born at", "point (at X, Y), wave (along the waves drawn before this layer, mostly where "
                                       "they are loud, along a wireframe's newest sample, or at a mesh's corners), "
                                       "bars (on the tips of the bars), shape (at the corners of the shapes drawn "
                                       "before this layer), edges (the screen's border, heading for X, Y) or screen "
                                       "(anywhere). Only a wave sheds sparks at opacity 0."}},
        {"particles.x", {"X", "The birth point, and the point that pull and swirl work around."}},
        {"particles.y", {"Y", "The birth point, and the point that pull and swirl work around."}},
        {"particles.area", {"Birth area", "How far from the point a spark may be born."}},
        {"particles.speed", {"Speed", "How fast they set off, in screen-heights a second. Each gets a little more or "
                                      "less."}},
        {"particles.angle", {"Direction", "Which way they set off, in radians: 0 is right, 1.57 up, -1.57 down."}},
        {"particles.spread", {"Spread", "How wide a fan of directions around that. 6.28 is every way."}},
        {"particles.gravity", {"Gravity", "Pulls them down. Negative lets them rise."}},
        {"particles.drag", {"Drag", "Slows them as they go. Negative speeds them up."}},
        {"particles.flow", {"Ride the flow", "1 carries them exactly as the feedback carries the picture, so they follow "
                                             "its currents. 0 leaves them to themselves."}},
        {"particles.field", {"Currents", "The strength of a slowly changing field of currents of their own, which "
                                         "neighbouring sparks follow together."}},
        {"particles.fieldScale", {"Current detail", "How tight those currents' swirls are. Higher makes them smaller."}},
        {"particles.fieldSpeed", {"Current change", "How fast the currents shift."}},
        {"particles.pull", {"Pull", "Draws them toward X, Y. Negative pushes them away; -3*beat scatters them on the "
                                    "beat."}},
        {"particles.swirl", {"Swirl", "Swings them around X, Y. The sign sets which way. With Depth it goes round an "
                                      "upright axis there, like a carousel."}},
        {"particles.edge", {"At the border", "none (they fly off), wrap (they come back on the other side) or bounce."}},
        {"particles.life", {"Lifetime", "Seconds a spark lives. Each gets a little more or less, and fades as it ages."}},
        {"particles.size", {"Size", "In pixels on a 1080-line screen."}},
        {"particles.streak", {"Streak", "Draws each as a line this many seconds long, back the way it came. 0 draws "
                                        "dots."}},
        {"particles.depth", {"Depth", "Lets them fly in space: how far their room goes behind the picture and in front "
                                      "of it. 0 is flat. A solid layer drawn before this one hides the sparks "
                                      "behind it."}},
        {"particles.yaw", {"Turn", "Turns their room about its upright axis, in radians. time*0.2 keeps it turning. "
                                   "Needs Depth."}},
        {"particles.pitch", {"Tip", "Tips their room toward you, in radians. 0 looks at it from the side, 1.57 from "
                                    "straight above. Needs Depth."}},
        {"particles.roll", {"Roll", "Turns the view itself, in radians, like tilting your head. Needs Depth."}},
        {"particles.distance", {"Distance", "How far away the camera stands. Close makes near sparks loom and rush "
                                            "past; far away flattens the room. Give it what the mesh they circle "
                                            "has. Needs Depth."}},
        {"particles.fog", {"Fog", "How much the far sparks are dimmed. 0 draws them all alike. Needs Depth."}},
        {"particles.color", {"Color", "A color, worked out for every spark: t is its age from 0 to 1, i a random number "
                                      "it keeps for life, v its speed, and r, g, b the color where it was born: "
                                      "rgb(r, g, b) gives sparks the color of the wave they come from."}},

        // ------------------------------------------------- the four blocks
        {"code.init", {"init", "Runs once, when the preset starts. Give your own variables their starting values here; "
                               "every formula and code block can read them. Roll them with rand() and the preset "
                               "is a little different every time."}},
        {"code.frame", {"frame", "Runs every frame, after the Motion boxes and before anything is drawn. Work out "
                                 "your own variables here: they keep their value from frame to frame, and every "
                                 "formula and code block can read them, the Motion boxes as the last frame left "
                                 "them. It may also change Motion settings, starting from their boxes: "
                                 "zoom = zoom + 0.02*bass_att."}},
        {"code.pixel", {"pixel", "Runs for every pixel of the feedback step. Reads x, y, rad (distance from the middle) "
                                 "and ang (angle), and may change zoom, zoomexp, rot, cx, cy, dx, dy, warp, warpScale, "
                                 "sx, sy, lightFlow, rippleFlow, decay, blur, drain, sharpen, hueshift and colorFade "
                                 "there, so the flow is different in different places. Your own variables from init "
                                 "and frame can be read; a name it makes is for this pixel only."}},
        {"code.shade", {"shade", "Runs for every pixel on the way to the screen. Reads x, y, rad, ang and lum "
                                 "(brightness), and may change r, g and b. Your own variables from init and frame "
                                 "can be read; a name it makes is for this pixel only."}},

        // --------------------------------------------------- kinds of layer
        {"type.wave", {"Wave", "The sound as a line: across the screen, round a ring, or wherever point code puts it."}},
        {"type.bars", {"Bars", "The spectrum as bars, bass to treble."}},
        {"type.shape", {"Shape", "A polygon or many copies of one, each of which can follow its own slice of the sound."}},
        {"type.terrain", {"Terrain", "The spectrum as a landscape scrolling away to a horizon."}},
        {"type.wireframe", {"Wireframe", "The spectrum's last few seconds as a sheet of lines in space, flat or rolled "
                                         "into a form, with a camera turning round it."}},
        {"type.vectors", {"Vectors", "A grid of strokes showing which way the picture is flowing."}},
        {"type.mesh", {"Mesh", "A solid or a torus, its corners pushed out by the sound as it turns, see-through or "
                               "solid."}},
        {"type.particles", {"Particles", "Sparks that can be born on a wave, the bars or a shape and ride the flow."}},
    };
    return all;
}

} // namespace

namespace presets {

FieldDoc fieldDoc(const QString &section, const QString &key) {
    const auto &all = entries();
    auto found = all.constFind(section + "." + key);
    if (found == all.constEnd())
        found = all.constFind("layer." + key);
    if (found == all.constEnd())
        return FieldDoc{key, QString()};
    return FieldDoc{QString::fromUtf8(found->label), QString::fromUtf8(found->help)};
}

// The website draws its filters with these too, from docs/info.json.
FeatureDoc featureDoc(const QString &feature) {
    static const QHash<QString, QString> traits{{"ranges", "Six ranges"}, {"stages", "State machine"}};
    static const QHash<QString, QString> icons{
        {"wave", "M2 12c1.7-4.7 3.3-4.7 5 0s3.3 4.7 5 0 3.3-4.7 5 0 3.3 4.7 5 0"},
        {"bars", "M4 20v-5 M9 20V8 M14 20v-8 M19 20V4"},
        {"shape", "M3 11h10v10H3z M11 8a5 5 0 1 0 10 0a5 5 0 1 0-10 0"},
        {"terrain", "M2 20l6.5-11 4 6.5 2.5-4 7 8.5z"},
        {"wireframe", "M8 4.5h8 M5.3 11.5h13.4 M2 20h20 M8 4.5 2 20 M12 4.5V20 M16 4.5l6 15.5"},
        {"mesh", "M12 2.5l8.5 4.75v9.5L12 21.5l-8.5-4.75v-9.5z M3.5 7.25 12 12l8.5-4.75 M12 12v9.5"},
        {"particles", "M3.3 6.5a2.2 2.2 0 1 0 4.4 0a2.2 2.2 0 1 0 -4.4 0 M13.7 4.5a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0 -2.6 0 M17.5 11.5a2 2 0 1 0 4 0a2 2 0 1 0 -4 0 M9 13a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0 -3 0 M3.2 18.5a1.3 1.3 0 1 0 2.6 0a1.3 1.3 0 1 0 -2.6 0 M12.3 19a2.2 2.2 0 1 0 4.4 0a2.2 2.2 0 1 0 -4.4 0"},
        {"vectors", "M3 6h10 M10 3l3 3-3 3 M8 12h13 M18 9l3 3-3 3 M3 18h10 M10 15l3 3-3 3"},
        {"ranges", "M3 10v4 M6.6 7v10 M10.2 3.5v17 M13.8 6v12 M17.4 8.5v7 M21 10.5v3"},
        {"stages", "M2 12a3 3 0 1 0 6 0a3 3 0 1 0-6 0 M16 12a3 3 0 1 0 6 0a3 3 0 1 0-6 0 M6.5 6.5c3-3 8-3 11 0 M17.5 2.5v4h-4 M17.5 17.5c-3 3-8 3-11 0 M6.5 21.5v-4h4"},
    };
    return {traits.value(feature, fieldDoc("type", feature).label), icons.value(feature)};
}

} // namespace presets
