#include "preset.h"

#include "audio.h"
#include "mesh.h"
#include "shadertext.h"

#include <QColor>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QSet>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <functional>

namespace {

// Names a layer sets for every point, copy or bar before its code runs:
// they belong to the engine, which writes them many times a frame.
const char *const PointNames[] = {"t",     "i",      "v",     "v2",   "n",  "count", "x",  "y",  "z",  "r", "g",
                                  "b",     "a",      "radius", "angle", "size", "r2",  "g2", "b2", "a2", "travel"};

// Which of them each kind of layer works from: what holds a value of its own
// when a color is worked out, and what its point, bar or copy code may set
// and have drawn. Any other holds what some other point left, and set, goes
// nowhere.
struct PointUse {
    QStringList known, drawn;
};
const PointUse &pointUse(const QString &type) {
    static const QHash<QString, PointUse> uses{
        {"wave", {{"t", "i", "v", "v2"}, {"x", "y", "r", "g", "b", "a", "size"}}},
        {"bars", {{"t", "i", "v", "v2"}, {"v", "r", "g", "b", "a"}}},
        {"shape",
         {{"t", "i", "v", "v2", "n", "count", "x", "y", "radius", "angle"},
          {"v", "x", "y", "radius", "angle", "r", "g", "b", "a", "r2", "g2", "b2", "a2"}}},
        {"terrain", {{"t", "i", "v"}, {}}},
        {"wireframe", {{"t", "i", "v", "count", "travel"}, {"x", "y", "z", "r", "g", "b", "a"}}},
        {"mesh", {{"t", "i", "v", "n", "count"}, {"x", "y", "z", "r", "g", "b", "a"}}},
        {"particles", {{"t", "i", "v", "r", "g", "b"}, {}}},
        {"vectors", {{"t", "i", "v", "x", "y"}, {}}},
    };
    static const PointUse none;
    const auto found = uses.constFind(type);
    return found == uses.constEnd() ? none : *found;
}

Field number(const char *key, double def, double min, double max) {
    return Field{key, Field::Number, def, min, max, {}, {}};
}
Field integer(const char *key, double def, double min, double max) {
    return Field{key, Field::Integer, def, min, max, {}, {}};
}
Field toggle(const char *key, bool def) { return Field{key, Field::Toggle, def ? 1.0 : 0.0, 0, 1, {}, {}}; }
// A line's width and a dot's size are held to twice the editor's top:
// past it each stroke covers more of the screen, and a preset's cost has no
// ceiling. Where a shape is or how large needs no hold, as the screen clips
// what goes past its edge for nothing.
Field held(Field field, double low, double high = std::numeric_limits<double>::infinity()) {
    field.heldLow = low;
    field.heldHigh = high;
    return field;
}
// How a layer's light meets what is under it. Each kind of layer has its
// own default; the choices are listed in the same order everywhere.
Field blend(const char *def) { return Field{"blend", Field::Choice, 0, 0, 0, def, {"over", "add", "max"}}; }
Field choice(const char *key, const QStringList &options) {
    return Field{key, Field::Choice, 0, 0, 0, options.first(), options};
}
Field color(const char *key, const char *def) { return Field{key, Field::Color, 0, 0, 0, def, {}}; }
Field code(const char *key) { return Field{key, Field::Code, 0, 0, 0, {}, {}}; }
// Settings the editor shows under one heading.
QList<Field> grouped(const char *group, QList<Field> fields) {
    for (Field &field : fields)
        field.group = group;
    return fields;
}

const QHash<QString, QList<Field>> &allFields() {
    static const QHash<QString, QList<Field>> sections = {
        // How last frame's picture is bent before this frame is drawn on it.
        // Values are per frame at 60 fps; the engine scales them to the real
        // frame time, so a preset looks the same at 60 and 144 Hz.
        //
        // Feedback and post come in groups, the editor's headings, listed in
        // the order the engine applies them; sectionsRunInOrder (tests) holds
        // them to it, and EditorPanel.qml names them. Within a group the
        // order is free: what presets change most comes first, and a setting
        // that only tunes another follows it.
        {"feedback",
         // Where each pixel's light is taken from.
         grouped("flow", {
             held(number("zoom", 1, 0.8, 1.2), 0.01), held(number("zoomexp", 1, 0.25, 4), 0.01),
             number("rot", 0, -0.2, 0.2), number("cx", 0, -1, 1), number("cy", 0, -1, 1),
             number("dx", 0, -0.05, 0.05), number("dy", 0, -0.05, 0.05),
             number("warp", 0, 0, 5), held(number("warpScale", 1, 0.1, 5), 0.01), number("warpSpeed", 1, 0, 5),
             held(number("sx", 1, 0.8, 1.2), 0.01), held(number("sy", 1, 0.8, 1.2), 0.01),
             // Read from a soft copy of the picture, which is made only for a
             // preset that uses it or sharpen (uses).
             number("lightFlow", 0, -0.01, 0.01),
             number("rippleFlow", 0, -0.02, 0.02), // from the wake, which likewise is only made for a preset that uses it
             choice("edge", {"wrap", "mirror", "clamp", "black"}),
         }) +
         // How that light looks when it gets there.
         grouped("trail", {
             held(number("decay", 0.96, 0.5, 1), 0, 1), held(number("blur", 0, 0, 1), 0, 1),
             held(number("drain", 0.0012, 0, 0.01), 0, 0.05),
             held(number("sharpen", 0, 0, 0.2), 0, 0.5), // from the soft copy too
             number("hueshift", 0, -0.2, 0.2), held(number("colorFade", 0, 0, 0.2), 0, 1),
             toggle("darkenCenter", false),
         })},
        // What happens between the feedback buffer and the screen. The shade
        // code and the background come between color and screen.
        {"post",
         grouped("fold", {
             integer("kaleido", 0, 0, 16), number("kaleidoAngle", 0, -3.1416, 3.1416),
             choice("mirror", {"none", "x", "y", "quad"}), held(number("rippleBend", 0, 0, 1), -2, 2),
             number("chroma", 0, 0, 3),
             held(number("echoAlpha", 0, 0, 1), 0, 1), held(number("echoZoom", 1, 0.25, 4), 0.05),
             choice("echoFlip", {"none", "x", "y", "xy"}),
         }) +
         grouped("light", {
             held(number("bloom", 0.5, 0, 3), 0), number("bloomThreshold", 0.55, 0, 1.2),
             held(number("relief", 0, 0, 1), 0, 1), number("reliefAngle", 2.36, -3.1416, 3.1416),
             held(number("edges", 0, -1, 1), -1, 1),
         }) +
         grouped("color", {
             held(number("colorize", 0, 0, 1), 0, 1), number("colorShift", 0, -1, 1),
             held(number("colorCurve", 1, 0.2, 4), 0.05),
             number("saturation", 1, 0, 2), number("contrast", 1, 0, 2), number("brightness", 1, 0, 3),
             held(number("gamma", 1, 0.3, 3), 0.05), number("hue", 0, -3.1416, 3.1416),
             held(number("solarize", 0, 0, 1), 0, 1), held(number("invert", 0, 0, 1), 0, 1),
         }) +
         grouped("screen", {
             held(number("vignette", 0.3, 0, 1.5), 0, 2), held(number("grain", 0, 0, 0.5), 0, 1),
             held(number("scanlines", 0, 0, 1), 0, 1),
         })},
        // What shows where the picture is dark. It is drawn fresh every
        // frame behind the feedback picture, so it never smears.
        {"background", {
            choice("style", {"none", "gradient", "nebula", "stars", "grid", "rays", "plasma"}),
            number("intensity", 0.4, 0, 2), number("tint", 0, 0, 1), number("spread", 0.3, 0, 1),
            held(number("scale", 1, 0.2, 5), 0.01), number("speed", 1, 0, 5),
        }},
        {"wave", {
            toggle("enabled", true), choice("source", {"mix", "left", "right", "spectrum"}),
            choice("shape", {"line", "circle", "xy", "custom"}), held(integer("samples", 256, 8, 512), 8, 512),
            number("scale", 0.4, 0, 2), held(number("smooth", 0.3, 0, 1), 0, 0.98), number("x", 0, -2, 2),
            number("y", 0, -1, 1),
            number("width", 1, 0, 2), number("radius", 0.5, 0, 1.5), number("angle", 0, -3.1416, 3.1416),
            held(number("thickness", 2.5, 0.5, 40), 0, 80), color("color", "accent"), held(number("alpha", 1, 0, 1), 0, 1),
            blend("add"), toggle("dots", false), choice("mirror", {"none", "x", "y", "quad"}),
            code("point"),
        }},
        {"bars", {
            toggle("enabled", true), choice("layout", {"bottom", "top", "center", "radial"}),
            held(integer("count", 48, 4, 128), 4, 128), number("x", 0, -2, 2), number("y", 0, -1, 1),
            number("width", 0.9, 0.1, 1),
            number("height", 0.8, 0, 2), held(number("gap", 0.25, 0, 0.9), 0, 0.95), number("radius", 0.35, 0, 1),
            number("angle", 0, -3.1416, 3.1416), color("color", "palette(t)"), held(number("alpha", 0.9, 0, 1), 0, 1),
            held(number("fade", 0.6, 0, 1), 0, 1), toggle("peaks", true), toggle("symmetric", false), blend("over"),
            code("point"),
        }},
        {"shape", {
            toggle("enabled", true), held(integer("sides", 4, 3, 64), 3, 64),
            held(integer("instances", 1, 1, 512), 1, 512),
            number("x", 0, -2, 2), number("y", 0, -1, 1), number("radius", 0.3, 0, 2),
            number("angle", 0, -3.1416, 3.1416), held(number("stretch", 0, 0, 1), 0, 1), color("color", "accent"),
            held(number("alpha", 1, 0, 1), 0, 1), color("color2", "black"), held(number("alpha2", 0, 0, 1), 0, 1), color("border", "foreground"),
            held(number("borderAlpha", 0, 0, 1), 0, 1), held(number("borderWidth", 2, 0.5, 20), 0, 40), blend("over"),
            toggle("textured", false), held(number("texZoom", 1, 0.2, 5), 0.05), number("texAngle", 0, -3.1416, 3.1416),
            code("code"),
        }},
        {"terrain", {
            toggle("enabled", true), choice("style", {"mesh", "lines", "dots"}),
            held(integer("rows", 36, 8, 64), 8, 64),
            held(integer("cols", 64, 16, 128), 16, 128), held(number("speed", 18, 1, 60), 0), number("height", 0.55, 0, 2),
            number("width", 1.7, 0.2, 4), number("y", -0.75, -1.5, 1), number("horizon", 0.25, -1, 1),
            held(number("depth", 3, 0.2, 10), 0.05), held(number("thickness", 1.6, 0.5, 10), 0, 20), color("color", "palette(t)"),
            held(number("alpha", 0.9, 0, 1), 0, 1), blend("add"),
        }},
        // The last few seconds of the spectrum as a sheet of lines hung in
        // space. It reads the spectrum its own way (bins, low to fade), a
        // form says where in space each point of the sheet goes, and a
        // camera looks at the result.
        {"wireframe", {
            toggle("enabled", true), choice("form", {"sheet", "tube", "ring", "sphere"}),
            choice("form2", {"sheet", "tube", "ring", "sphere"}), held(number("morph", 0, 0, 1), 0, 1),
            held(integer("bins", 48, 8, 128), 8, 128), held(integer("rows", 32, 4, 64), 4, 64),
            held(number("speed", 20, 1, 60), 0),
            number("low", 40, 0, 4000), number("high", 5000, 200, 16000), number("tilt", 10, 0, 30),
            number("smooth", 0.35, 0, 0.95), number("fade", 0.35, 0.02, 3), number("height", 0.5, -2, 2),
            number("width", 1.2, 0.1, 4), number("depth", 1.2, 0.1, 4), number("radius", 0.6, 0.05, 3),
            number("yaw", 0, -3.1416, 3.1416), number("pitch", 0.5, -1.5708, 1.5708),
            number("roll", 0, -3.1416, 3.1416), held(number("distance", 3, 0.5, 20), 0.2), number("size", 1, 0.1, 4),
            number("x", 0, -2, 2), number("y", 0, -1, 1), choice("style", {"mesh", "lines", "strands", "dots"}),
            held(number("thickness", 1.4, 0.5, 10), 0, 20), color("color", "palette(t)"), held(number("alpha", 0.9, 0, 1), 0, 1),
            held(number("fog", 0.6, 0, 1), 0, 1), toggle("solid", false),
            held(number("fill", 0, 0, 1), 0, 1), number("lightX", -5, -10, 10), number("lightY", 5, -10, 10),
            number("lightZ", -7, -10, 10), blend("add"), code("point"),
        }},
        // A solid, or a torus, pushed out where it reads the spectrum: the
        // sound now, all over it at once, where a wireframe shows the last
        // few seconds. It reads the spectrum as a wireframe does and has
        // its camera.
        {"mesh", {
            toggle("enabled", true), choice("shape", mesh::shapeNames()), held(integer("instances", 1, 1, 64), 1, 64),
            held(integer("detail", 2, 1, 3), 1, 3),
            choice("map", {"height", "around"}), held(integer("bins", 32, 8, 128), 8, 128),
            number("low", 40, 0, 4000), number("high", 5000, 200, 16000), number("tilt", 10, 0, 30),
            number("smooth", 0.35, 0, 0.95), number("fade", 0.35, 0.02, 3), number("radius", 0.6, 0.05, 3),
            number("height", 0.4, -2, 2), number("yaw", 0, -3.1416, 3.1416), number("pitch", 0.4, -1.5708, 1.5708),
            number("roll", 0, -3.1416, 3.1416), held(number("distance", 3, 0.5, 20), 0.2), number("size", 1, 0.1, 4),
            number("x", 0, -2, 2), number("y", 0, -1, 1), choice("style", {"edges", "dots"}),
            held(number("thickness", 1.4, 0.5, 10), 0, 20), color("color", "palette(t)"), held(number("alpha", 0.9, 0, 1), 0, 1),
            held(number("fog", 0.5, 0, 1), 0, 1), toggle("solid", false),
            held(number("fill", 0, 0, 1), 0, 1), number("lightX", -5, -10, 10), number("lightY", 5, -10, 10),
            number("lightZ", -7, -10, 10), blend("add"), code("point"),
        }},
        // Motion vectors: a grid of short strokes showing which way the
        // picture is flowing at each place.
        {"vectors", {
            toggle("enabled", true), held(integer("cols", 28, 2, 64), 2, 64), held(integer("rows", 16, 2, 48), 2, 48),
            number("length", 1, 0, 8), held(number("thickness", 1.5, 0.5, 12), 0, 24), color("color", "palette(t + i)"),
            held(number("alpha", 0.5, 0, 1), 0, 1), toggle("dots", false), blend("add"),
        }},
        {"particles", {
            toggle("enabled", true), held(integer("count", 600, 16, 4000), 16, 4000), number("rate", 120, 0, 2000),
            choice("emit", {"point", "wave", "bars", "shape", "edges", "screen"}),
            number("x", 0, -2, 2), number("y", 0, -1, 1), number("area", 0, 0, 2), number("speed", 0.6, 0, 4),
            number("angle", 0, -3.1416, 3.1416), number("spread", 6.2832, 0, 6.2832),
            number("gravity", 0, -3, 3), number("drag", 0.4, -3, 6), number("flow", 0, 0, 2),
            number("field", 0, 0, 4), number("fieldScale", 1.5, 0.2, 8), number("fieldSpeed", 0.2, 0, 3),
            number("pull", 0, -6, 6), number("swirl", 0, -6, 6), choice("edge", {"none", "wrap", "bounce"}),
            held(number("life", 2, 0.1, 10), 0.05), held(number("size", 3, 0.5, 30), 0, 60), number("streak", 0, 0, 0.5),
            held(number("depth", 0, 0, 4), 0), number("yaw", 0, -3.1416, 3.1416), number("pitch", 0, -1.5708, 1.5708),
            number("roll", 0, -3.1416, 3.1416), held(number("distance", 3, 0.5, 20), 0.2), held(number("fog", 0.5, 0, 1), 0, 1),
            color("color", "palette(i)"), held(number("alpha", 1, 0, 1), 0, 1), blend("add"),
        }},
    };
    return sections;
}

const QHash<QString, QStringList> &palettes() {
    static const QHash<QString, QStringList> all = {
        // The first two follow the desktop theme live.
        {"theme", {"accent", "magenta", "red", "orange", "yellow", "green", "cyan", "blue"}},
        {"accent", {"darker_background", "muted", "accent", "bright_foreground"}},
        {"fire", {"#000000", "#5a0a00", "#d43a00", "#ff9a00", "#ffe66d", "#ffffff"}},
        {"ocean", {"#000814", "#001d3d", "#003566", "#0077b6", "#00b4d8", "#90e0ef", "#caf0f8"}},
        {"neon", {"#ff00a8", "#7a00ff", "#00c8ff", "#00ffa3", "#fff200", "#ff5e00"}},
        {"sunset", {"#0d0221", "#3d1a78", "#b5179e", "#f72585", "#ff8500", "#ffd60a"}},
        {"aurora", {"#001219", "#005f73", "#0a9396", "#94d2bd", "#e9d8a6", "#ee9b00", "#ca6702"}},
        {"vapor", {"#2b1055", "#7597de", "#ff71ce", "#01cdfe", "#05ffa1", "#b967ff", "#fffb96"}},
        {"acid", {"#0b0f00", "#3bff00", "#d0ff00", "#00ffc8", "#ff00e6"}},
        {"ice", {"#000000", "#0b132b", "#1c2541", "#3a506b", "#5bc0be", "#c9f9ff", "#ffffff"}},
        {"gold", {"#000000", "#3d2b00", "#b8860b", "#ffd60a", "#fff7cc"}},
        {"rainbow", {"#ff0040", "#ff8a00", "#ffe600", "#3dff00", "#00e5ff", "#2a5cff", "#b400ff"}},
        // Two from the plotting world, where a color map has to read
        // evenly from dark to bright: they suit colorize.
        {"magma", {"#000004", "#3b0f70", "#8c2981", "#de4968", "#fe9f6d", "#fcfdbf"}},
        {"viridis", {"#440154", "#3b528b", "#21918c", "#5ec962", "#fde725"}},
        {"lagoon", {"#00141a", "#004e64", "#00a5cf", "#25a18e", "#7ae582", "#eafff5"}},
        {"forest", {"#06140a", "#1b4332", "#2d6a4f", "#52b788", "#b7e4c7", "#ffd166"}},
        {"dusk", {"#0b0c2a", "#2a1b5e", "#6b2d8a", "#c0478f", "#ff8e72", "#ffd9a0"}},
        {"arctic", {"#01060f", "#0a2540", "#1f6f8b", "#99d5c9", "#e8f7ff", "#b39ddb"}},
        {"amethyst", {"#0d0221", "#2e1065", "#6d28d9", "#a78bfa", "#f0abfc", "#fdf4ff"}},
        {"copper", {"#0a0503", "#4a1f0e", "#b5651d", "#e8a35c", "#ffe2b8", "#7fd1c7"}},
        {"cyber", {"#020a0a", "#003b46", "#07575b", "#00ff9c", "#f5d300", "#ff2a6d"}},
        {"phosphor", {"#000000", "#003b00", "#008f11", "#00ff41", "#d8ffd8"}},
        {"candy", {"#ff5d8f", "#ffb3c6", "#fff0a5", "#b8f2e6", "#aed9e0", "#c8a2ff"}},
        // Four more that rise evenly from black, in tones the rest leave
        // out: old film, cold metal, a blush, and the deep sea with a flare
        // of pink where it is brightest.
        {"sepia", {"#0b0704", "#2e1c10", "#5e3f25", "#93683f", "#c79f6e", "#eed9b0", "#fff8e7"}},
        {"steel", {"#030508", "#121a24", "#2c3c4e", "#55697f", "#8ea2b5", "#cdd9e3", "#ffffff"}},
        {"rose", {"#050003", "#2a0718", "#661537", "#b02d5c", "#e86d8e", "#ffb3c4", "#fff0f3"}},
        {"abyss", {"#000206", "#03122b", "#073d5c", "#00808a", "#1fc9b0", "#9effd8", "#ff7ad9"}},
        {"tropic", {"#ff5e5b", "#ff9f43", "#ffd166", "#06d6a0", "#00b4d8", "#3a86ff", "#c86bfa"}},
        // Two more: a plasma that starts in deep indigo rather than black,
        // and jade from black.
        {"nova", {"#0d0887", "#4c02a1", "#7e03a8", "#a92395", "#cc4778", "#e66c5c", "#f89540", "#fdc527",
                  "#f0f921"}},
        {"jade", {"#000503", "#01261a", "#045c3d", "#0f9465", "#4cc994", "#a8f0cc", "#f2fff8"}},
        // Two bright cycles: seventies earth and teal, and a carnival.
        {"retro", {"#e76f51", "#f4a261", "#e9c46a", "#8ab17d", "#2a9d8f", "#3d6f8e", "#b5557a"}},
        {"carnival", {"#7b2cbf", "#c77dff", "#ffd60a", "#f77f00", "#2dc653", "#00b4d8"}},
        // Every hue at about the same brightness, so a palette that keeps
        // turning changes color without flickering lighter and darker.
        {"phase", {"#b8860b", "#d2603f", "#d0477c", "#9c5ac8", "#4f83d1", "#24a3a0", "#62a83a"}},
        // Three more from black, each a single hue the rest pass through
        // on the way to another: blood red, sulfur, and cobalt blue.
        {"crimson", {"#050000", "#2c0204", "#6e060c", "#b10e16", "#e5281f", "#ff7a5c", "#ffe0d0"}},
        {"sulfur", {"#030400", "#1a2003", "#3e4d08", "#73860f", "#b4c41a", "#e6f04a", "#fbffcc"}},
        {"cobalt", {"#000105", "#020b2e", "#06216e", "#0a3fc2", "#2f74ff", "#8fb8ff", "#eef4ff"}},
        // Two bright ones: the Bauhaus's red, yellow, paper and blue, which
        // palette(0), (0.25), (0.5) and (0.75) give exactly, and citrus.
        {"bauhaus", {"#e63946", "#f4b400", "#f1ebe0", "#1d4ed8"}},
        {"citrus", {"#2fbf71", "#a7e22e", "#ffe83d", "#ffb627", "#ff7b1c"}},
        // Pale all the way round, pink to peach, mint, sky and lavender and
        // back to pink: the play of color in an opal, without a seam.
        {"opal", {"#f9c6d8", "#fde2b8", "#d4f1c5", "#b9e3f0", "#d3c4f5"}},
        // Pale, down through night and back up through dusk: its two ends
        // meet, so palette(t + time*0.1) turns without a seam anywhere.
        {"twilight", {"#e2d9e2", "#a8b8d2", "#6f7fc0", "#5a4aa4", "#3b1a5e", "#2a0f2c", "#6e2347", "#b0545a",
                      "#d99a86"}},
        // Three more from black. Cividis is the plotting world's map that
        // reads the same to eyes that confuse red and green; noir is black
        // and white film with a red flare where it is brightest; storm is
        // slate and gunmetal up to the violet white of lightning.
        {"cividis", {"#00224e", "#123570", "#3b496c", "#575d6d", "#707173", "#8a8678", "#a59c74", "#c3b369",
                     "#e1cc55", "#fee838"}},
        {"noir", {"#000000", "#141414", "#383838", "#6b6b6b", "#a6a6a6", "#e6e6e6", "#ff2b2b"}},
        {"storm", {"#020308", "#0e1424", "#23304d", "#3f4f7a", "#6b6fb8", "#b79cff", "#f4f0ff"}},
        // Two bright ones: the plotting world's spectral, softer than the
        // rainbow, and a coral reef's coral, sun, turquoise and violet.
        {"spectral", {"#9e0142", "#d53e4f", "#f46d43", "#fdae61", "#fee08b", "#e6f598", "#abdda4", "#66c2a5",
                      "#3288bd", "#5e4fa2"}},
        {"reef", {"#ff6f61", "#ffb347", "#ffe066", "#3ddbd9", "#0091ad", "#7b5cd6", "#e85d9f"}},
        // Bright and light all the way round, as a hologram's foil turns:
        // cyan, periwinkle, violet, pink, peach, lemon and mint, whose ends
        // meet, so a palette that keeps turning has no seam.
        {"hologram", {"#7ff3ff", "#8fa8ff", "#c77dff", "#ff7ad9", "#ffb38a", "#f5f08a", "#a6ffcf"}},
        // Two more from black: ultraviolet up to the green of a
        // highlighter under it, and the bark of a cherry tree up through blossom to petal white,
        // with the green of young leaves where it is brightest.
        {"blacklight", {"#000000", "#0c0221", "#2a0a5e", "#5b14b8", "#8f2cff", "#c86bff", "#39ff14", "#eaffd0"}},
        {"sakura", {"#0a0507", "#2b1420", "#6b2f48", "#c25d82", "#f29bb8", "#ffd9e5", "#fff6f8", "#b9e08f"}},
        // Two bright ones: autumn leaves, from burgundy through rust,
        // pumpkin and mustard to moss and chestnut; and a risograph's
        // inks, fluorescent pink, orange, yellow, green, teal, blue and
        // purple.
        {"autumn", {"#8c1c13", "#bf4e1d", "#e8871e", "#edb92e", "#a3a83b", "#5f7a36", "#7a3b2e"}},
        {"riso", {"#ff48b0", "#ff6c2f", "#ffe800", "#00a95c", "#00838a", "#3255a4", "#765ba7"}},
        // The plotting world's better rainbow: dark blue up through cyan,
        // green and yellow, and down through orange to dark red, evenly
        // brighter toward the middle.
        {"turbo", {"#30123b", "#4145ab", "#4675ed", "#39a2fc", "#1bcfd4", "#24eca6", "#61fc6c", "#a4fc3b",
                   "#d1e834", "#f3c63a", "#fe9b2d", "#f36315", "#d93806", "#b11901", "#7a0402"}},
        // Two banded ones, dark and light in turn and bright at the end,
        // for colorize: a fading trail passes through every band, so the
        // whole screen is drawn in contours. A contour map's night blues to
        // gold and cream; ink and paper with teal between.
        {"contour", {"#03040b", "#16306b", "#8fc9ff", "#0a1633", "#2f7fd0", "#f4fbff", "#1a2a55", "#ffd27a",
                     "#fffaf0"}},
        {"inkwell", {"#010205", "#0b2238", "#5fb3b3", "#071521", "#d9efe8", "#0e2a2f", "#f7f1df"}},
        // Banded too, in violet: an agate's slice, plum and lilac in turn,
        // with a rose band and milk white at the end.
        {"agate", {"#05020a", "#3a1460", "#c9a2f0", "#12051f", "#8a4fd0", "#f6ecff", "#2a0d3a", "#e58fc4",
                   "#fff6fb"}},
        // And in rose: black lacquer, magenta and silver in turn with a band
        // of teal, as a lacquered or chromed surface catches the light; with
        // relief it shines like one.
        {"lacquer", {"#05030a", "#3a1030", "#d23c8c", "#f2eaf6", "#0d2a2e", "#3fb8b0", "#2a0d22", "#ff7ac0",
                     "#fff4fa"}},
        // And chrome, the eighties' sky over a mirror: night up through blue
        // to a white horizon, then dark plum below it rising through magenta
        // and pink to orange. Under relief it shines like chrome lettering;
        // on a landscape, palette(0..0.5) is the sky and (0.5..1) the ground.
        {"chrome", {"#04020f", "#14205e", "#3f7fd8", "#bfe6ff", "#ffffff", "#2a0b30", "#a3206e", "#ff4f8b",
                    "#ffb347"}},
        // Three more from black: washi paper over indigo ink with a
        // vermilion seal where it is brightest; the deep sea up to the cyan
        // and green of things that glow in it; and candlelight, from the
        // dark of a nave through wine and amber to the flame.
        {"washi", {"#05070f", "#111c38", "#24407a", "#5a78b0", "#c9c0aa", "#f4ecdc", "#d4412b"}},
        {"biolume", {"#000308", "#001a2c", "#00395a", "#006f8e", "#00b3b8", "#3dffd0", "#d4fff4"}},
        {"vesper", {"#070302", "#2a0d0a", "#5c1a17", "#9c3b1a", "#d9782a", "#ffc05c", "#fff0c9"}},
        // Two bright ones: a peacock's teal, emerald, sapphire, violet and
        // gold, and a desert mesa's terracotta, sand, sage and dusk.
        {"peacock", {"#0b7a75", "#14a05a", "#1e5bb8", "#4a2f9a", "#8a2e8e", "#c9a227"}},
        {"mesa", {"#c1502e", "#e08a4c", "#efc78a", "#a7b48a", "#6d8c8a", "#7a5c86"}},
        // Banded, like contour, for colorize: a survey map's greens and
        // browns, dark and light in turn, cream at the top.
        {"topo", {"#030502", "#1d3b1a", "#a8d08d", "#0e1f0c", "#6b8f3a", "#f2e8c4", "#2a1e10", "#d9a55a",
                  "#fffbea"}},
        // Two colors only, as mono is, but a night violet into coral.
        {"duotone", {"#12062e", "#ff7a59"}},
        // Violet, which the rest pass through but seldom stay in: two from
        // black, heather into orchid and indigo into the glow of a black
        // light, and wisteria's lilacs bright all the way, with a leaf.
        {"orchid", {"#060208", "#22082a", "#4a1456", "#7d2a8c", "#b45cc4", "#e0a6ea", "#fbeefd"}},
        {"ultraviolet", {"#020008", "#0e0330", "#2a0a6e", "#5418b8", "#8a3cff", "#c79bff", "#f4ecff"}},
        {"wisteria", {"#7d6bc9", "#a48fe0", "#c9a7ec", "#e2c6f2", "#b58fd6", "#8fb573"}},
        // Two more from black: pencil lead up to warm paper, nearly without
        // color, and the green of absinthe up to its pale yellow when water
        // clouds it.
        {"graphite", {"#050505", "#17171a", "#2e2d30", "#4a4846", "#75716b", "#aaa59c", "#e8e3d8"}},
        {"absinthe", {"#020502", "#0b2410", "#1b5a22", "#3f9a2e", "#8cd13f", "#d4f07a", "#fafde0"}},
        {"mono", {"#000000", "#ffffff"}},
    };
    return all;
}

QString codeText(const QJsonValue &value) {
    if (value.isArray()) {
        QStringList lines;
        for (const auto &line : value.toArray())
            lines << line.toString();
        return lines.join('\n');
    }
    return value.toString();
}

// Splits "a, f(b, c), d" at the commas outside parentheses.
QStringList splitArguments(const QString &text) {
    QStringList parts;
    int depth = 0, start = 0;
    for (int i = 0; i < text.size(); ++i) {
        if (text[i] == '(')
            ++depth;
        else if (text[i] == ')')
            --depth;
        else if (text[i] == ',' && depth == 0) {
            parts << text.mid(start, i - start).trimmed();
            start = i + 1;
        }
    }
    parts << text.mid(start).trimmed();
    return parts;
}

class Compiler {
public:
    explicit Compiler(CompiledPreset &preset) : p(preset) {}

    void problem(const QString &path, const QString &message, bool error = true) {
        p.problems.append(Problem{path, message, error});
    }

    // A formula's value is its last statement's; code is run for what it
    // assigns, and keeps no value.
    expr::Program program(const QString &source, const QString &path, bool isCode = false) {
        expr::Program result;
        QString error;
        const QStringList before = p.vars.undefined();
        if (!result.parse(source, p.vars, &error)) {
            problem(path, error);
            m_unparsed = true;
            m_codeUnparsed = m_codeUnparsed || isCode;
        }
        // A box gives its setting one value and sets nothing else, so no
        // box can change what another reads (ADR 20). It holds one formula:
        // a statement before the last could only set something or be lost.
        else if (!isCode && result.firstAssigned() >= 0)
            problem(path, QString("A box works out one value and sets nothing. Set '%1' in frame and read it here")
                              .arg(p.vars.name(result.firstAssigned())));
        else if (!isCode && result.statementCount() > 1)
            problem(path, "A box holds one formula. Work other values out in frame and read them here");
        else if (result.discards(!isCode))
            problem(path, "A statement here works out a value and drops it. A line that goes on from the one "
                          "before needs that line to end in an operator, as in \"a = 1 +\"",
                    false);
        // Remember where each not-yet-assigned name first shows up, to point
        // at the right field if nothing ever assigns it.
        for (const auto &name : p.vars.undefined())
            if (!before.contains(name) && !m_firstUse.contains(name))
                m_firstUse.insert(name, path);
        return result;
    }

    expr::Program numberValue(const QJsonValue &value, const Field &field, const QString &path) {
        if (value.isUndefined() || value.isNull())
            return expr::Program::constant(field.def);
        if (value.isDouble()) {
            // Past what the engine holds it to, a number draws as the end it
            // passed. Formulas are free to swing past it.
            const double number = value.toDouble();
            if (number < field.heldLow || number > field.heldHigh) {
                const double end = number < field.heldLow ? field.heldLow : field.heldHigh;
                problem(path, std::isinf(field.heldHigh)
                                  ? QString("Held to at least %1, so %2 draws as %1").arg(field.heldLow).arg(number)
                                  : QString("Held to %1 to %2, so %3 draws as %4")
                                        .arg(field.heldLow).arg(field.heldHigh).arg(number).arg(end),
                        false);
            }
            return expr::Program::constant(number);
        }
        if (value.isBool())
            return expr::Program::constant(value.toBool() ? 1 : 0);
        if (value.isString()) {
            if (value.toString().trimmed().isEmpty())
                return expr::Program::constant(field.def);
            expr::Program result = program(value.toString(), path);
            if (result.isEmpty())
                result = expr::Program::constant(field.def);
            return result;
        }
        problem(path, "Expected a number or a formula");
        return expr::Program::constant(field.def);
    }

    ColorSpec colorValue(const QString &source, const QString &path) {
        ColorSpec spec;
        const QString text = source.trimmed();
        static const QRegularExpression call("^(palette|hsv|rgb)\\s*\\((.*)\\)$",
                                             QRegularExpression::DotMatchesEverythingOption);
        const auto match = call.match(text);
        if (text.startsWith('#') || text == "white" || text == "black") {
            const QColor parsed(text);
            if (!parsed.isValid()) {
                problem(path, QString("'%1' is not a color; write #rrggbb").arg(text));
                return spec;
            }
            spec.rgb[0] = parsed.redF();
            spec.rgb[1] = parsed.greenF();
            spec.rgb[2] = parsed.blueF();
        } else if (match.hasMatch()) {
            const QString kind = match.captured(1);
            const QStringList arguments = splitArguments(match.captured(2));
            const int wanted = kind == "palette" ? 1 : 3;
            if (arguments.size() != wanted || arguments.contains(QString())) {
                problem(path, QString("%1() takes %2 value(s)").arg(kind).arg(wanted));
                return spec;
            }
            spec.kind = kind == "palette" ? ColorSpec::Palette : kind == "hsv" ? ColorSpec::Hsv : ColorSpec::Rgb;
            spec.a = program(arguments[0], path);
            if (wanted == 3) {
                spec.b = program(arguments[1], path);
                spec.c = program(arguments[2], path);
            }
            if (spec.a.isEmpty() || (wanted == 3 && (spec.b.isEmpty() || spec.c.isEmpty())))
                spec.kind = ColorSpec::Constant;
        } else if (presets::themeColorNames().contains(text)) {
            spec.kind = ColorSpec::Theme;
            spec.theme = text;
        } else {
            problem(path, QString("Unknown color '%1'. Use #rrggbb, a theme color such as accent, "
                                  "palette(t), hsv(h, s, v) or rgb(r, g, b)").arg(text));
        }
        return spec;
    }

    Block block(const QJsonObject &object, const QString &section, const QString &path,
                const QStringList &alsoAllowed = {}) {
        Block result;
        const auto &fields = presets::fields(section);
        QStringList known = alsoAllowed;
        for (const Field &field : fields) {
            const QString key = QString::fromLatin1(field.key);
            known << key;
            const QJsonValue value = object.value(key);
            const QString fieldPath = path + "." + key;
            switch (field.type) {
            case Field::Number:
            case Field::Integer:
            case Field::Toggle:
                result.numbers.insert(field.key, numberValue(value, field, fieldPath));
                break;
            case Field::Choice: {
                QString picked = value.isUndefined() ? field.text : value.toString();
                if (!field.options.contains(picked)) {
                    problem(fieldPath, QString("'%1' is not one of: %2").arg(picked, field.options.join(", ")));
                    picked = field.text;
                }
                result.choices.insert(field.key, picked);
                break;
            }
            case Field::Color:
                if (!value.isUndefined() && !value.isString())
                    problem(fieldPath, "Expected a color as text");
                result.colors.insert(field.key, colorValue(value.isString() ? value.toString() : field.text, fieldPath));
                break;
            case Field::Code: {
                const QString source = code(value, fieldPath);
                if (!source.trimmed().isEmpty())
                    result.code.insert(field.key, program(source, fieldPath, true));
                break;
            }
            }
        }
        for (auto it = object.begin(); it != object.end(); ++it)
            if (!known.contains(it.key()))
                problem(path + "." + it.key(), QString("Unknown setting '%1'").arg(it.key()), false);
        return result;
    }

    // The pixel code and the shade code run in shaders of their own, where
    // what one assigns stays its own: the other reads the frame's value of
    // that name, which is 0 unless the CPU's code sets it. Only the preset's
    // own names count, from firstOwn on: the engine's have values of their
    // own, and rad, ang and lum are each shader's own.
    void reportShaderOnly(const expr::Program &pixel, const expr::Program &shade, int firstOwn) {
        const auto cpuAssigns = [&](int slot) {
            if (p.init.assigns(slot) || p.frame.assigns(slot))
                return true;
            for (const Block *block : {&p.feedback, &p.post, &p.background})
                for (const auto &number : block->numbers)
                    if (number.assigns(slot))
                        return true;
            for (const Block &layer : p.layers) {
                for (const auto &number : layer.numbers)
                    if (number.assigns(slot))
                        return true;
                for (const auto &program : layer.code)
                    if (program.assigns(slot))
                        return true;
            }
            return false;
        };
        const auto report = [&](const expr::Program &from, const char *fromName, const expr::Program &to,
                                const char *toName) {
            static const QStringList perPixel{"rad", "ang", "lum"};
            for (int slot = firstOwn; slot < p.vars.size(); ++slot)
                if (from.assigns(slot) && to.reads(slot) && !perPixel.contains(p.vars.name(slot)) &&
                    !cpuAssigns(slot))
                    problem(toName, QString("'%1' is set in %2, which %3 can't see: here it is 0. Set it in frame "
                                            "to read it in both")
                                        .arg(p.vars.name(slot), fromName, toName),
                            false);
        };
        report(pixel, "pixel", shade, "shade");
        report(shade, "shade", pixel, "pixel");
    }

    // A name that only a layer's per-point code makes (point, bar or copy
    // code) is scratch for that point. The code runs on the preset's own
    // table, so whatever else reads the name gets what some other point left
    // there: the last one of that frame, or for the layer's own color, which
    // is worked out before its code, the point before. A name init or frame
    // also sets is the preset's own, and point code may carry it from point
    // to point on purpose.
    void reportPointScratch(const expr::Program &pixel, const expr::Program &shade, int firstOwn) {
        for (int slot = firstOwn; slot < p.vars.size(); ++slot) {
            const QString maker = pointCodeSetting(slot);
            if (maker.isEmpty() || setOutsidePointCode(slot))
                continue;
            const QString name = p.vars.name(slot);
            for (const QString &path : readersOf(slot, pixel, shade))
                problem(path, QString("'%1' is made point by point in %2, so here it holds what some other point "
                                      "left. Work it out here, or in frame if every point shares it")
                                  .arg(name, maker),
                        false);
            for (const QString &path : readBeforeSetting(slot))
                problem(path, QString("'%1' is read before this code sets it, so it holds what the point before "
                                      "left. Set it first, or give it a value in frame to carry it from point to "
                                      "point")
                                  .arg(name),
                        false);
        }
    }
    // The point names are worked out only while a layer draws, point by
    // point (a layer's own settings are told so by lintPointNames). The
    // feedback, look and background settings, frame, pixel and shade read
    // whatever the last point drawn left: for a wave t is 1 there, so a sway
    // that reads it never moves. lum is the shade code's alone.
    void reportPointNamesOutside(const expr::Program &pixel, const expr::Program &shade) {
        // The pixel and shade code have an x and y of their own, and shade
        // the color.
        static const QStringList inPixel{"x", "y"}, inShade{"x", "y", "r", "g", "b"};
        for (const char *name : PointNames) {
            const int slot = p.vars.find(name);
            // Set in init, frame or a box, that is what is wrong, and it is
            // said there.
            if (slot < 0 || setOutsidePointCode(slot))
                continue;
            for (const QString &path : readersOf(slot, pixel, shade))
                if (path != "init" && !path.startsWith("layers.") && !(path == "pixel" && inPixel.contains(name)) &&
                    !(path == "shade" && inShade.contains(name)))
                    problem(path, QString("'%1' is worked out only while a layer draws, point by point, so here "
                                          "it holds what the last point drawn left")
                                      .arg(name),
                            false);
        }
        const int lum = p.vars.find("lum");
        if (lum >= 0 && pixel.readsBeforeSetting(lum))
            problem("pixel", "'lum' is known only to the shade code: here it is always 0", false);
    }
    // Whether anything reads the name to work out something else. Updating
    // it alone (bloom = bloom*0.9 + 0.1*bass) doesn't count: the value still
    // goes nowhere.
    bool readAnywhere(int slot, const expr::Program &pixel, const expr::Program &shade) const {
        const expr::Program *const code[] = {&p.init, &p.frame, &pixel, &shade};
        for (const expr::Program *program : code)
            if (program->readsForAnother(slot))
                return true;
        QList<const Block *> blocks{&p.feedback, &p.post, &p.background};
        for (const Block &layer : p.layers)
            blocks << &layer;
        for (const Block *block : blocks) {
            for (const auto &number : block->numbers)
                if (number.reads(slot))
                    return true;
            for (const auto &color : block->colors)
                if (color.a.reads(slot) || color.b.reads(slot) || color.c.reads(slot))
                    return true;
            for (const auto &program : block->code)
                if (program.readsForAnother(slot))
                    return true;
        }
        return false;
    }

    // A name of the preset's own that code sets and nothing reads is dead,
    // and most often meant as a setting: bloom set in frame, or alpha in a
    // shape's copy code, makes a variable, not the setting (ADR 20).
    void reportUnread(const expr::Program &pixel, const expr::Program &shade, int firstOwn) {
        static const QStringList perPixel{"rad", "ang", "lum"};
        QStringList settings, sections = presets::layerTypes();
        sections << "feedback" << "post" << "background";
        for (const QString &section : sections)
            for (const Field &field : presets::fields(section))
                settings << QString::fromLatin1(field.key);
        const QList<std::pair<const expr::Program *, QString>> code{
            {&shade, "shade"}, {&pixel, "pixel"}, {&p.frame, "frame"}, {&p.init, "init"}};
        for (int slot = firstOwn; slot < p.vars.size(); ++slot) {
            const QString name = p.vars.name(slot);
            if (perPixel.contains(name) || readAnywhere(slot, pixel, shade))
                continue;
            QString path = pointCodeSetting(slot);
            for (const auto &[program, where] : code)
                if (program->assigns(slot))
                    path = where;
            if (path.isEmpty())
                continue;
            QString message = QString("'%1' is set here, but nothing reads it").arg(name);
            if (settings.contains(name)) {
                message += QString(". It is a variable of your own: the %1 setting is set only in its box").arg(name);
                if (name == "alpha")
                    message += ", and in code each point's or copy's opacity is a";
            }
            problem(path, message, false);
        }
    }

    // Setting a name the engine works from does nothing where it doesn't
    // look: a point name this kind of layer doesn't draw by, or a motion
    // setting once the picture has moved. Kept for a value of the code's own
    // it is read again, and nothing is said.
    void reportSetInVain(const expr::Program &pixel, const expr::Program &shade) {
        const QString feedback("feedback");
        const auto report = [&](const expr::Program &program, const QString &path, const QString &name,
                                const QString &why) {
            const int slot = p.vars.find(name);
            if (slot >= 0 && program.assigns(slot) && !readAnywhere(slot, pixel, shade))
                problem(path, QString("'%1' %2, so setting it here does nothing").arg(name, why), false);
        };
        for (int i = 0; i < p.layers.size(); ++i) {
            const Block &layer = p.layers.at(i);
            for (auto it = layer.code.cbegin(); it != layer.code.cend(); ++it) {
                const QString path = QString("layers.%1.%2").arg(i).arg(QString::fromLatin1(it.key()));
                for (const char *name : PointNames)
                    if (!pointUse(layer.type).drawn.contains(name))
                        report(it.value(), path, name, QString("is not drawn by in a %1 layer").arg(layer.type));
                for (const Field &field : presets::fields(feedback))
                    report(it.value(), path, QString::fromLatin1(field.key),
                           "is a feedback setting, used before the layers draw");
            }
        }
        for (const Field &field : presets::fields(feedback))
            report(shade, "shade", QString::fromLatin1(field.key), "is a feedback setting, used before this code runs");
        for (const char *name : {"warpSpeed", "darkenCenter"})
            report(pixel, "pixel", name, "is one value for the whole picture");
    }

    // frame runs after the motion boxes, so it may start from a box's value
    // (zoom = zoom + 0.02*bass_att). Setting one without reading it throws
    // the box away, which the box's row says, as frame is on another tab.
    // pixel code is left out: it sets a setting for each pixel, while the
    // box still gives the frame's value, which the CPU reads (decay's gain
    // at other frame rates, Live), so the box isn't thrown away.
    void reportFrameOverrides() {
        std::vector<double> scratch(size_t(p.vars.size()), 0.0);
        const QString feedback("feedback");
        for (const Field &field : presets::fields(feedback)) {
            const QString key = QString::fromLatin1(field.key);
            const int slot = p.vars.find(key);
            if (slot < 0 || field.type == Field::Choice || !p.frame.assigns(slot) || p.frame.readsBeforeSetting(slot))
                continue;
            const expr::Program box = p.feedback.numbers.value(field.key);
            if (box.isConstant() && box.run(scratch) == field.def)
                continue;
            problem("feedback." + key,
                    QString("frame sets %1 without reading it, so this box is ignored. Leave the box at its "
                            "default, or read %1 in frame to start from the box")
                        .arg(key),
                    false);
        }
    }

    // The first layer code that sets the name, as its path, or "" if none.
    QString pointCodeSetting(int slot) const {
        for (int i = 0; i < p.layers.size(); ++i)
            for (auto it = p.layers[i].code.cbegin(); it != p.layers[i].code.cend(); ++it)
                if (it.value().assigns(slot))
                    return QString("layers.%1.%2").arg(i).arg(QString::fromLatin1(it.key()));
        return {};
    }
    // Whether init, frame or a formula sets the name, which makes it the
    // preset's own.
    bool setOutsidePointCode(int slot) const {
        if (p.init.assigns(slot) || p.frame.assigns(slot))
            return true;
        QList<const Block *> blocks{&p.feedback, &p.post, &p.background};
        for (const Block &layer : p.layers)
            blocks << &layer;
        for (const Block *block : blocks)
            for (const auto &number : block->numbers)
                if (number.assigns(slot))
                    return true;
        return false;
    }
    // Everything besides layer code that reads the name as the preset's
    // table holds it. The pixel and shade code read it only until they set
    // it themselves.
    QStringList readersOf(int slot, const expr::Program &pixel, const expr::Program &shade) const {
        QStringList paths;
        const QList<std::pair<const expr::Program *, QString>> code{
            {&p.init, "init"}, {&p.frame, "frame"}};
        for (const auto &[program, path] : code)
            if (program->reads(slot))
                paths << path;
        if (pixel.readsBeforeSetting(slot))
            paths << "pixel";
        if (shade.readsBeforeSetting(slot))
            paths << "shade";
        QList<std::pair<const Block *, QString>> blocks{{&p.feedback, "feedback"}, {&p.post, "post"},
                                                        {&p.background, "background"}};
        for (int i = 0; i < p.layers.size(); ++i)
            blocks.append({&p.layers[i], QString("layers.%1").arg(i)});
        for (const auto &[block, path] : blocks) {
            for (auto it = block->numbers.cbegin(); it != block->numbers.cend(); ++it)
                if (it.value().reads(slot))
                    paths << path + "." + QString::fromLatin1(it.key());
            for (auto it = block->colors.cbegin(); it != block->colors.cend(); ++it)
                if (it.value().a.reads(slot) || it.value().b.reads(slot) || it.value().c.reads(slot))
                    paths << path + "." + QString::fromLatin1(it.key());
        }
        return paths;
    }
    // Layer code that reads the name before it sets it.
    QStringList readBeforeSetting(int slot) const {
        QStringList paths;
        for (int i = 0; i < p.layers.size(); ++i)
            for (auto it = p.layers[i].code.cbegin(); it != p.layers[i].code.cend(); ++it)
                if (it.value().readsBeforeSetting(slot))
                    paths << QString("layers.%1.%2").arg(i).arg(QString::fromLatin1(it.key()));
        return paths;
    }

    // init and frame may set any name, but some the engine sets again
    // before anything reads them: a layer writes the point names for every
    // point, and the feedback settings are worked out every frame, after
    // init. What init or frame keeps there is lost, so it is said (ADR 17).
    void reportEngineOwned() {
        const auto lost = [&](const expr::Program &program, const char *block, const QString &name,
                              const QString &why) {
            const int slot = p.vars.find(name);
            if (slot >= 0 && program.assigns(slot))
                problem(block, QString("'%1' %2, so what %3 puts in it is lost. Give it a name of your own")
                                   .arg(name, why, block),
                        false);
        };
        // frame may scale what the engine hands it, bass = 0.5*bass, for the
        // rest of the frame; what it can't do is build on it.
        for (const QString &name : presets::variableNames()) {
            if (name == "pi" || name == "tau")
                continue;
            lost(p.init, "init", name, "is set by the engine every frame");
            const int slot = p.vars.find(name);
            if (p.frame.assigns(slot) && p.frame.readsBeforeSetting(slot))
                problem("frame", QString("'%1' is set by the engine every frame, so it never builds up: what frame "
                                         "makes of it lasts only that frame. To keep a value, give it a name of "
                                         "your own")
                                     .arg(name),
                        false);
        }
        for (const char *name : PointNames) {
            lost(p.init, "init", name, "is set by every layer for each point");
            lost(p.frame, "frame", name, "is set by every layer for each point");
        }
        const QString feedback("feedback");
        for (const Field &field : presets::fields(feedback))
            if (field.type != Field::Choice)
                lost(p.init, "init", QString::fromLatin1(field.key), "is a feedback setting, worked out every frame");
    }

    // Code as text, or as a list of lines; anything else is said and read
    // as nothing.
    QString code(const QJsonValue &value, const QString &path) {
        bool text = value.isString() || value.isUndefined();
        if (value.isArray()) {
            text = true;
            for (const auto &line : value.toArray())
                text = text && line.isString();
        }
        if (!text)
            problem(path, "Expected code as text, or a list of lines of text");
        return codeText(value);
    }

    // Reports names that are read but never assigned, once each.
    // Code that didn't parse sets and reads nothing, so after it a name it
    // would have set is unknown elsewhere and one it would have read seems
    // unread: one mistake in frame turned the Motion and Look rows red too.
    // Those checks wait until it parses; its own error is said. A box sets
    // nothing (ADR 20), so one that didn't parse holds back only the
    // unread check.
    void reportUndefined() {
        for (const auto &name : p.vars.undefined()) {
            if (!m_codeUnparsed)
                problem(m_firstUse.value(name), QString("Unknown variable '%1'").arg(name));
            p.vars.declare(name);
        }
    }
    bool unparsed() const { return m_unparsed; }

    CompiledPreset &p;

private:
    QHash<QString, QString> m_firstUse;
    bool m_unparsed = false, m_codeUnparsed = false;
};

} // namespace

// -------------------------------------------------------------------- block

double Block::num(const char *key, std::vector<double> &values) const {
    const auto it = numbers.constFind(QByteArray::fromRawData(key, qstrlen(key)));
    return it == numbers.constEnd() ? 0.0 : it->run(values);
}

QString Block::choice(const char *key) const { return choices.value(QByteArray::fromRawData(key, qstrlen(key))); }

const ColorSpec *Block::color(const char *key) const {
    const auto it = colors.constFind(QByteArray::fromRawData(key, qstrlen(key)));
    return it == colors.constEnd() ? nullptr : &*it;
}

const expr::Program *Block::program(const char *key) const {
    const auto it = code.constFind(QByteArray::fromRawData(key, qstrlen(key)));
    return it == code.constEnd() || it->isEmpty() ? nullptr : &*it;
}

bool CompiledPreset::ok() const {
    for (const auto &problem : problems)
        if (problem.error)
            return false;
    return true;
}

QString CompiledPreset::firstError() const {
    for (const auto &problem : problems)
        if (problem.error)
            return problem.path.isEmpty() ? problem.message : problem.path + ": " + problem.message;
    return {};
}

// ------------------------------------------------------------------ presets

namespace presets {

const QList<Field> &fields(const QString &section) {
    static const QList<Field> none;
    const auto it = allFields().constFind(section);
    return it == allFields().constEnd() ? none : *it;
}

QStringList layerTypes() {
    return {"wave", "bars", "shape", "terrain", "wireframe", "mesh", "particles", "vectors"};
}

QStringList paletteNames() {
    return {"theme",   "accent", "fire",   "ocean",    "neon",   "sunset", "aurora", "vapor",    "acid",
            "ice",     "gold",   "rainbow", "magma",   "viridis", "lagoon", "forest",   "dusk",
            "arctic",  "amethyst", "copper", "cyber",  "phosphor", "candy",  "sepia",    "steel",  "rose",
            "abyss",   "tropic", "twilight", "nova", "jade",    "retro",  "carnival", "phase",
            "crimson", "sulfur", "cobalt", "bauhaus", "citrus", "opal", "cividis", "noir", "storm",
            "spectral", "reef", "hologram", "blacklight", "sakura", "autumn", "riso", "turbo",
            "contour", "inkwell", "agate", "lacquer", "chrome", "washi", "biolume", "vesper", "peacock", "mesa",
            "topo", "duotone", "orchid", "ultraviolet", "wisteria", "graphite", "absinthe", "mono"};
}

QStringList paletteStops(const QString &name) { return palettes().value(name); }

QStringList themeColorNames() {
    return {"accent", "foreground", "background", "selection", "muted", "red", "orange", "yellow", "green",
            "cyan", "blue", "magenta", "brown", "bright_red", "bright_yellow", "bright_green", "bright_cyan",
            "bright_blue", "bright_magenta", "dark_background", "darker_background", "lighter_background",
            "dark_foreground", "light_foreground", "bright_foreground"};
}

QStringList variableNames() {
    QStringList names{"time", "dt", "frame", "fps", "bass", "mid", "treb", "vol", "bass_att", "mid_att", "treb_att",
                      "vol_att"};
    for (int band = 0; band < AudioFrame::Bands; ++band)
        names << bandInfo(band).name;
    for (int band = 0; band < AudioFrame::Bands; ++band)
        names << QString(bandInfo(band).name) + "_att";
    return names + QStringList{"beat", "beats", "aspect", "progress", "pi", "tau"};
}

ThemeColors defaultThemeColors() {
    // Tokyo Night, Omarchy's default, with the fallback accent.
    static const ThemeColors colors = {
        {"accent", "#FFD60A"}, {"foreground", "#a9b1d6"}, {"background", "#1a1b26"}, {"selection", "#292e42"},
        {"muted", "#414868"}, {"red", "#f7768e"}, {"orange", "#eb927b"}, {"yellow", "#e0af68"},
        {"green", "#9ece6a"}, {"cyan", "#449dab"}, {"blue", "#7aa2f7"}, {"magenta", "#ad8ee6"},
        {"brown", "#75493d"}, {"bright_red", "#ff7a93"}, {"bright_yellow", "#ff9e64"},
        {"bright_green", "#b9f27c"}, {"bright_cyan", "#0db9d7"}, {"bright_blue", "#7da6ff"},
        {"bright_magenta", "#bb9af7"}, {"dark_background", "#13141c"}, {"darker_background", "#0e0e14"},
        {"lighter_background", "#24283b"}, {"dark_foreground", "#565f89"}, {"light_foreground", "#b4bee6"},
        {"bright_foreground", "#c0caf5"},
    };
    return colors;
}

QColor resolveColor(const QString &stop, const ThemeColors &theme) {
    if (stop.startsWith('#') || stop == "white" || stop == "black")
        return QColor(stop);
    const auto it = theme.constFind(stop);
    if (it != theme.constEnd() && it->isValid())
        return *it;
    return defaultThemeColors().value(stop, QColor("#ffffff"));
}

QJsonObject starterLayer(const QString &type) {
    if (type == "wave")
        return {{"type", "wave"}, {"shape", "line"}, {"color", "palette(t)"}, {"thickness", 3}, {"scale", 0.5}};
    if (type == "bars")
        return {{"type", "bars"}, {"layout", "bottom"}, {"color", "palette(t)"}};
    if (type == "shape")
        return {{"type", "shape"}, {"sides", 6}, {"radius", "0.2 + 0.1*bass_att"}, {"angle", "time*0.3"},
                {"color", "palette(time*0.1)"}, {"alpha", 0.6}, {"borderAlpha", 1}};
    if (type == "terrain")
        return {{"type", "terrain"}, {"color", "palette(t)"}};
    if (type == "wireframe")
        return {{"type", "wireframe"}, {"yaw", "time*0.2"}, {"color", "palette(0.15 + 0.6*v + 0.2*i)"}};
    if (type == "mesh")
        return {{"type", "mesh"}, {"shape", "icosahedron"}, {"yaw", "time*0.3"}, {"color", "palette(0.2 + 0.6*v)"}};
    if (type == "particles")
        return {{"type", "particles"}, {"rate", "60 + 600*beat"}, {"color", "palette(i)"}, {"flow", 1}};
    if (type == "vectors")
        return {{"type", "vectors"}, {"color", "palette(t + i)"}};
    return {};
}

QJsonObject blank(const QString &name) {
    return {
        {"name", name},
        {"palette", "theme"},
        {"feedback", QJsonObject{{"decay", 0.95}, {"zoom", "1.01 + 0.02*bass_att"}}},
        {"layers", QJsonArray{starterLayer("wave")}},
        {"post", QJsonObject{{"bloom", 0.6}}},
    };
}

bool moves(const QJsonObject &json) {
    if (!codeText(json.value("pixel")).trimmed().isEmpty())
        return true;
    const QJsonObject feedback = json.value("feedback").toObject();
    static const QString section = "feedback";
    for (const Field &field : fields(section)) {
        static const QList<QByteArray> motion = {"zoom", "rot", "warp", "dx", "dy", "sx", "sy"};
        if (!motion.contains(field.key))
            continue;
        const QJsonValue value = feedback.value(QString::fromLatin1(field.key));
        // A formula counts: nobody writes one to say "stay still".
        if (value.isString() ? !value.toString().trimmed().isEmpty() : value.isDouble() && value.toDouble() != field.def)
            return true;
    }
    return false;
}

QJsonObject upgradeLayer(QJsonObject layer) {
    // Before blend, a layer was additive or not.
    const QJsonValue additive = layer.value("additive");
    if (additive.isBool() || additive.isDouble()) {
        if (!layer.contains("blend"))
            layer["blend"] = (additive.isBool() ? additive.toBool() : additive.toDouble() != 0) ? "add" : "over";
        layer.remove("additive");
    }
    return layer;
}

QJsonObject upgrade(QJsonObject json) {
    if (!json.value("layers").isArray())
        return json;
    QJsonArray layers = json.value("layers").toArray();
    for (auto it = layers.begin(); it != layers.end(); ++it)
        *it = upgradeLayer(it->toObject());
    json["layers"] = layers;
    return json;
}

const QList<std::pair<QString, QString>> &lightSettings() {
    static const QList<std::pair<QString, QString>> settings = {
        {"feedback", "decay"}, {"post", "bloom"}, {"post", "bloomThreshold"},
        {"post", "brightness"}, {"post", "gamma"}, {"post", "colorize"}, {"post", "colorCurve"},
        {"post", "colorShift"},
    };
    return settings;
}

const QStringList &topLevelKeys() {
    static const QStringList keys = {"name",   "author", "description", "palette",    "init",   "frame",
                                     "pixel",  "shade",  "feedback",    "background", "layers", "post"};
    return keys;
}

const MashupParts &mashupParts() {
    static const MashupParts parts = {{"feedback", "pixel"}, {"layers", "init", "frame"}, {"post", "shade", "palette"},
                                      {"background"}};
    return parts;
}

double trailGain(const CompiledPreset &preset) {
    std::vector<double> values = preset.vars.values;
    const auto set = [&](const QString &name, double value) {
        if (const int slot = preset.vars.find(name); slot >= 0)
            values[size_t(slot)] = value;
    };
    // The levels are measured against the music's own average, so 1 is normal.
    QStringList levels{"bass", "mid", "treb", "vol"};
    for (int band = 0; band < AudioFrame::Bands; ++band)
        levels << bandInfo(band).name;
    for (const QString &level : levels) {
        set(level, 1);
        set(level + "_att", 1);
    }
    const double decay = std::clamp(preset.feedback.num("decay", values), 0.0, 1.0);
    const double zoom = preset.feedback.num("zoom", values);
    return decay * zoom * zoom;
}

bool draws(const QJsonObject &json) {
    for (const QJsonValue &layer : json.value("layers").toArray()) {
        const QJsonValue enabled = layer.toObject().value("enabled");
        const bool off = enabled.isBool() ? !enabled.toBool() : enabled.isDouble() && enabled.toDouble() == 0;
        if (!off)
            return true;
    }
    return false;
}

QStringList colorFamilies() { return {"red", "orange", "green", "blue", "violet", "many", "gray", "theme"}; }

// Each stop pulls toward its hue as hard as it is colorful (the gap between
// its brightest and darkest channel), so black and white pull not at all.
// Averaged round the color wheel, the pull says which hue leads, and its
// strength how much it leads: under half, the stops pull different ways.
QString driftPalette(const QString &current, const QString &family) {
    QStringList names = paletteNames();
    names.removeAll("mono");
    if (!family.isEmpty())
        names.removeIf([&](const QString &name) { return colorFamily(paletteStops(name)) != family; });
    names.removeAll(current);
    names << QString(""); // each preset's own
    return names.at(QRandomGenerator::global()->bounded(int(names.size())));
}

QString colorFamily(const QStringList &stops) {
    if (stops.isEmpty())
        return {};
    double x = 0, y = 0, weight = 0;
    for (const QString &stop : stops) {
        // white and black are fixed colors, as in the file; other names are
        // the theme's.
        if (!stop.startsWith('#') && stop != "white" && stop != "black")
            return "theme";
        const QColor color(stop);
        const double chroma = std::max({color.redF(), color.greenF(), color.blueF()}) -
                              std::min({color.redF(), color.greenF(), color.blueF()});
        if (chroma <= 0)
            continue;
        const double angle = color.hsvHueF() * 2 * M_PI;
        x += chroma * std::cos(angle);
        y += chroma * std::sin(angle);
        weight += chroma;
    }
    if (weight / stops.size() < 0.12)
        return "gray";
    if (std::hypot(x, y) / weight < 0.5)
        return "many";
    const double hue = std::fmod(std::atan2(y, x) * 180 / M_PI + 360, 360);
    return hue < 15 ? "red" : hue < 60 ? "orange" : hue < 165 ? "green" : hue < 250 ? "blue" : hue < 315 ? "violet" : "red";
}

// The same reading of `palette` as compile's.
QStringList presetPalette(const QJsonObject &json) {
    const QJsonValue palette = json.value("palette");
    QStringList stops;
    if (palette.isArray()) {
        for (const auto &stop : palette.toArray())
            stops << stop.toString().trimmed();
    } else if (palette.isString() && palette.toString().contains(QRegularExpression("[#,]"))) {
        for (const auto &stop : palette.toString().split(',', Qt::SkipEmptyParts))
            stops << stop.trimmed();
    } else {
        stops = paletteStops(palette.isUndefined() ? QString("theme") : palette.toString().trimmed());
    }
    return stops;
}

QStringList featureNames() { return layerTypes() << "ranges" << "stages"; }

QStringList features(const QJsonObject &json) {
    QStringList found;
    const QJsonArray layers = json.value("layers").toArray();
    for (const QString &type : layerTypes())
        for (const auto &layer : layers)
            if (layer.toObject().value("type").toString() == type) {
                found << type;
                break;
            }

    // Whether any formula or code names one of the six ranges. The words in
    // the name, the description and comments don't count.
    static const QSet<QString> ranges = [] {
        QSet<QString> names;
        for (int band = 0; band < AudioFrame::Bands; ++band)
            names << bandInfo(band).name << QString(bandInfo(band).name) + "_att";
        return names;
    }();
    static const QRegularExpression word("[A-Za-z_][A-Za-z0-9_]*"), comment("//[^\n]*");
    std::function<bool(const QJsonValue &)> reads = [&](const QJsonValue &value) {
        if (value.isString()) {
            const QString text = value.toString().remove(comment);
            for (auto it = word.globalMatch(text); it.hasNext();)
                if (ranges.contains(it.next().captured()))
                    return true;
        } else if (value.isArray()) {
            for (const auto &item : value.toArray())
                if (reads(item))
                    return true;
        } else if (value.isObject()) {
            const QJsonObject object = value.toObject();
            for (auto it = object.begin(); it != object.end(); ++it)
                if (reads(it.value()))
                    return true;
        }
        return false;
    };
    for (auto it = json.begin(); it != json.end(); ++it)
        if (!QStringList{"name", "author", "description"}.contains(it.key()) && reads(it.value())) {
            found << "ranges";
            break;
        }

    expr::Vars vars;
    expr::Program frame;
    QString error;
    const int dt = vars.declare("dt");
    if (frame.parse(codeText(json.value("frame")), vars, &error) && frame.keepsStages(dt))
        found << "stages";
    return found;
}

// Every setting of the format, which never changes: built the first time
// it is asked for and kept, as the editor's cards each ask for it.
QVariantMap schema() {
    static const QVariantMap built = []() -> QVariantMap {
        auto describe = [](const QString &section) {
            QVariantList list;
            static const char *const types[] = {"number", "integer", "toggle", "choice", "color", "code"};
            for (const Field &field : fields(section)) {
                const QString key = QString::fromLatin1(field.key);
                const FieldDoc doc = fieldDoc(section, key);
                QVariantMap entry{{"key", key}, {"type", types[field.type]},
                                  {"def", field.def}, {"min", field.min}, {"max", field.max},
                                  {"text", field.text}, {"options", field.options},
                                  {"label", doc.label}, {"help", doc.help}};
                if (!field.group.isEmpty())
                    entry.insert("group", QString::fromLatin1(field.group));
                list << entry;
            }
            return list;
        };
        auto named = [](const QString &section, const QStringList &keys) {
            QVariantMap map;
            for (const auto &key : keys) {
                const FieldDoc doc = fieldDoc(section, key);
                map.insert(key, QVariantMap{{"label", doc.label}, {"help", doc.help}});
            }
            return map;
        };
        QVariantMap layers;
        for (const auto &type : layerTypes())
            layers.insert(type, describe(type));
        return {{"feedback", describe("feedback")}, {"post", describe("post")},
                {"background", describe("background")}, {"layers", layers},
                {"code", named("code", {"init", "frame", "pixel", "shade"})}, {"types", named("type", layerTypes())},
                {"transitions", transitionStyles()},
                {"layerTypes", layerTypes()}, {"palettes", paletteNames()}, {"themeColors", themeColorNames()},
                {"variables", variableNames()}, {"functions", expr::functionNames()}};
    }();
    return built;
}

namespace {

// What the engine hands every preset's code before any name of its own:
// what it provides each frame, what it gives a layer's code for each point
// or copy, and the settings of feedback, post and background, which code
// may push around. Returns the first slot of the preset's own names.
int declareEngineNames(expr::Vars &vars) {
    for (const auto &name : variableNames())
        vars.declare(name);
    vars.declare("pi", M_PI);
    vars.declare("tau", 2 * M_PI);
    for (const char *name : PointNames)
        vars.declare(name);
    for (const auto &[section, prefix] : {std::pair{"feedback", ""}, {"post", "post."}, {"background", "bg."}}) {
        const QList<Field> settings = fields(section);
        for (const Field &field : settings)
            if (field.type != Field::Choice)
                vars.declare(prefix + QString::fromLatin1(field.key), field.def);
    }
    return vars.size();
}

void checkTopLevel(Compiler &compiler, const QJsonObject &json, const QString &name) {
    const QStringList &topLevel = topLevelKeys();
    for (auto it = json.begin(); it != json.end(); ++it)
        if (!topLevel.contains(it.key()))
            compiler.problem(it.key(), QString("Unknown setting '%1'").arg(it.key()), false);
    if (name.trimmed().isEmpty())
        compiler.problem("name", "A preset needs a name");
}

// A named palette, or a list of stops; the theme's colors if neither works.
QStringList compilePalette(Compiler &compiler, const QJsonValue &palette) {
    QStringList stops = presetPalette(QJsonObject{{"palette", palette}});
    if (stops.isEmpty() && !palette.isArray()) {
        // A warning, not an error: a preset naming a palette that has
        // since been dropped still runs, in the theme's colors.
        compiler.problem("palette",
                         QString("Unknown palette '%1', so the theme's colors are used. Use one of: %2, or a list "
                                 "of colors").arg(palette.toString(), paletteNames().join(", ")),
                         false);
        stops = paletteStops("theme");
    }
    for (const auto &stop : stops) {
        const bool literal = stop.startsWith('#') ? QColor(stop).isValid() : (stop == "white" || stop == "black");
        if (!literal && !themeColorNames().contains(stop)) {
            compiler.problem("palette", QString("'%1' is not a color; write #rrggbb or a theme color").arg(stop));
            stops = paletteStops("theme");
            break;
        }
    }
    if (stops.size() == 1)
        stops << stops.first();
    return stops;
}

// Settings of a layer that are allowed but draw something else than meant.
// A solid wireframe or mesh hides what is behind it by painting black, and
// only blend over paints: added or maxed, black changes nothing.
void lintSolid(Compiler &compiler, const Block &layer, const QJsonObject &object, const QString &path) {
    const QJsonValue solid = object.value("solid");
    if ((layer.type == "wireframe" || layer.type == "mesh") && (solid.toBool() || solid.toDouble() != 0 || solid.isString()) &&
        object.value("blend").toString("add") != "over")
        compiler.problem(path + ".blend", "Solid hides what is behind it only with blend over", false);
    if ((layer.type == "wireframe" || layer.type == "mesh") && object.contains("fill") && !object.contains("solid"))
        compiler.problem(path + ".fill", "Fill colors the faces of a solid layer: turn on Solid", false);
}

// Whether a setting is 0 whatever the music does.
bool stays0(const CompiledPreset &p, const Block &layer, const char *key) {
    const auto setting = layer.numbers.constFind(key);
    std::vector<double> scratch(size_t(p.vars.size()), 0.0);
    return setting != layer.numbers.constEnd() && setting->isConstant() && setting->run(scratch) == 0;
}

// Whether a layer sheds no sparks whatever the music does: it is switched off,
// or its opacity stays 0. A wave sheds them unseen, and a shape has other
// opacities that can show.
bool neverSheds(const CompiledPreset &p, const Block &layer) {
    if (stays0(p, layer, "enabled"))
        return true;
    const expr::Program *code = layer.program("point");
    return layer.type != "wave" && layer.type != "shape" && stays0(p, layer, "alpha") &&
           !(code && code->assigns(p.vars.find("a")));
}

// Particles born at the wave, the bars or a shape take their places from the
// layers drawn before them, which are the ones in p.layers so far.
void lintBirthplace(Compiler &compiler, const CompiledPreset &p, const Block &layer, const QString &path) {
    if (layer.type != "particles")
        return;
    const QString origin = layer.choice("emit");
    const QStringList from = origin == "wave" ? QStringList{"wave", "wireframe", "mesh"}
                             : origin == "bars" || origin == "shape" ? QStringList{origin}
                                                : QStringList{};
    if (from.isEmpty())
        return;
    bool any = false;
    for (const Block &before : p.layers) {
        if (!from.contains(before.type))
            continue;
        if (!neverSheds(p, before))
            return;
        any = true;
    }
    compiler.problem(path + ".emit",
                     any ? QString("Born at the %1, but no layer before this one that it could be born at ever shows: "
                                   "what doesn't show sheds no sparks, unless it is a wave with opacity 0")
                               .arg(origin)
                         : QString("Born at the %1, but no %2 layer comes before this one to be born at")
                               .arg(origin, from.join(" or ")),
                     false);
}

// The camera of a particle layer turns nothing while its sparks fly flat.
void lintDepth(Compiler &compiler, const CompiledPreset &p, const Block &layer, const QJsonObject &object,
               const QString &path) {
    if (layer.type != "particles" || !stays0(p, layer, "depth"))
        return;
    for (const char *key : {"yaw", "pitch", "roll", "distance", "fog"})
        if (object.contains(key))
            compiler.problem(path + "." + key, "Only sparks with Depth are seen through a camera: set Depth", false);
}

// Outside a shape's copies, only the color and the point code are worked
// out point by point; the engine sets these names to 0 for everything
// else, which is never what was meant.
void lintPointNames(Compiler &compiler, const CompiledPreset &p, const Block &layer, const QString &path) {
    for (auto it = layer.colors.cbegin(); it != layer.colors.cend(); ++it) {
        QStringList names;
        for (const char *name : PointNames) {
            const int slot = p.vars.find(name);
            if (!pointUse(layer.type).known.contains(name) &&
                (it->a.reads(slot) || it->b.reads(slot) || it->c.reads(slot)))
                names << name;
        }
        if (!names.isEmpty())
            compiler.problem(path + "." + QString::fromLatin1(it.key()),
                             QString("'%1' %2 not known to a %3 layer's color: here it holds what some other point left")
                                 .arg(names.join("', '"), names.size() > 1 ? "are" : "is", layer.type),
                             false);
    }
    if (layer.type == "shape")
        return;
    const int own[] = {p.vars.find("t"), p.vars.find("i"), p.vars.find("v"), p.vars.find("v2"), p.vars.find("travel")};
    for (const Field &field : fields(layer.type)) {
        const auto found = layer.numbers.constFind(field.key);
        if (found == layer.numbers.constEnd())
            continue;
        QStringList names;
        for (int slot : own)
            if (found->reads(slot))
                names << p.vars.name(slot);
        if (!names.isEmpty())
            compiler.problem(path + "." + QString::fromLatin1(field.key),
                             QString("'%1' %2 always 0 here: only the color and the point code are "
                                     "worked out point by point")
                                 .arg(names.join("', '"), names.size() > 1 ? "are" : "is"),
                             false);
    }
}

void lintLayer(Compiler &compiler, const CompiledPreset &p, const Block &layer, const QJsonObject &object,
               const QString &path) {
    if (object.contains("additive"))
        compiler.problem(path + ".additive", "additive is now blend, which is one of: over, add, max, and takes "
                                             "no formula", false);
    lintSolid(compiler, layer, object, path);
    lintBirthplace(compiler, p, layer, path);
    lintDepth(compiler, p, layer, object, path);
    lintPointNames(compiler, p, layer, path);
}

void compileLayers(Compiler &compiler, CompiledPreset &p, const QJsonValue &layers) {
    if (!layers.isUndefined() && !layers.isArray())
        compiler.problem("layers", "Expected a list of layers");
    const QJsonArray list = layers.toArray();
    for (int i = 0; i < list.size(); ++i) {
        const QString path = QString("layers.%1").arg(i);
        const QJsonObject object = upgradeLayer(list[i].toObject());
        const QString type = object.value("type").toString();
        if (!layerTypes().contains(type)) {
            compiler.problem(path + ".type", QString("'%1' is not a layer type; use one of: %2")
                                                 .arg(type, layerTypes().join(", ")));
            // Kept as an empty layer, so the problems of the ones after it
            // name them as the file numbers them; the error keeps the
            // preset from being drawn.
            p.layers.append(Block{});
            continue;
        }
        Block layer = compiler.block(object, type, path, {"type", "name", "additive"});
        layer.type = type;
        lintLayer(compiler, p, layer, object, path);
        p.layers.append(layer);
    }
    if (p.layers.size() > 24)
        compiler.problem("layers", "A preset can have at most 24 layers");
}

// Whether one of these settings is anything but a plain 0, or the pixel or
// frame code sets it: what it works from is only made for a preset that uses it.
bool uses(const CompiledPreset &p, const Block &section, std::initializer_list<const char *> keys,
          const expr::Program &pixel) {
    for (const char *key : keys) {
        const expr::Program setting = section.numbers.value(key);
        std::vector<double> scratch(size_t(p.vars.size()), 0.0);
        if (!setting.isConstant() || setting.run(scratch) != 0 ||
            (&section == &p.feedback && (pixel.assigns(p.vars.find(key)) || p.frame.assigns(p.vars.find(key)))))
            return true;
    }
    return false;
}

} // namespace

CompiledPreset compile(const QJsonObject &json) {
    CompiledPreset p;
    Compiler compiler(p);
    p.name = json.value("name").toString();
    const int firstOwn = declareEngineNames(p.vars);
    checkTopLevel(compiler, json, p.name);
    p.palette = compilePalette(compiler, json.value("palette"));

    for (const char *section : {"feedback", "post", "background"})
        if (json.contains(section) && !json.value(section).isObject())
            compiler.problem(section, "Expected settings in { }");
    p.feedback = compiler.block(json.value("feedback").toObject(), "feedback", "feedback");
    p.post = compiler.block(json.value("post").toObject(), "post", "post");
    p.background = compiler.block(json.value("background").toObject(), "background", "background");
    p.initText = compiler.code(json.value("init"), "init");
    if (json.contains("init"))
        p.init = compiler.program(p.initText, "init", true);
    if (json.contains("frame"))
        p.frame = compiler.program(compiler.code(json.value("frame"), "frame"), "frame", true);
    compileLayers(compiler, p, json.value("layers"));
    compiler.reportEngineOwned();

    // Everything that runs on the CPU is parsed, so a name still unassigned
    // is a mistake. rad, ang and lum only exist per pixel: they are declared
    // after this check, so a frame formula that reads them is still caught.
    compiler.reportUndefined();
    const int beforePerPixel = p.vars.size();
    for (int slot = firstOwn; slot < beforePerPixel; ++slot)
        if (p.frame.assigns(slot))
            p.frameVariables << slot;
    for (const char *name : {"rad", "ang", "lum"})
        p.vars.declare(name);
    const int engineNames = firstOwn + p.vars.size() - beforePerPixel;

    // Pixel code sees x, y, rad and ang as plain locals; shade code sees
    // those plus the color it may change.
    expr::GlslScope warpScope;
    for (const char *name : {"x", "y", "rad", "ang"})
        warpScope.predeclare(name);
    const expr::Program pixel = json.contains("pixel")
                                    ? compiler.program(compiler.code(json.value("pixel"), "pixel"), "pixel", true)
                                    : expr::Program();
    p.pixel = pixel;
    expr::GlslScope shadeScope;
    for (const char *name : {"x", "y", "rad", "ang", "r", "g", "b", "lum"})
        shadeScope.predeclare(name);
    const expr::Program shade = json.contains("shade")
                                    ? compiler.program(compiler.code(json.value("shade"), "shade"), "shade", true)
                                    : expr::Program();
    compiler.reportUndefined();
    compiler.reportShaderOnly(pixel, shade, firstOwn);
    compiler.reportPointScratch(pixel, shade, firstOwn);
    compiler.reportPointNamesOutside(pixel, shade);
    compiler.reportSetInVain(pixel, shade);
    if (!compiler.unparsed())
        compiler.reportUnread(pixel, shade, firstOwn);
    compiler.reportFrameOverrides();
    p.readsLight = uses(p, p.feedback, {"sharpen", "lightFlow"}, pixel);
    p.readsWake = uses(p, p.feedback, {"rippleFlow"}, pixel) || uses(p, p.post, {"rippleBend"}, pixel);
    // Only the preset's own variables count, so a setting added to the
    // engine never takes room from a preset that fitted before.
    if (p.vars.size() - engineNames > OwnVariables)
        compiler.problem("", QString("Too many variables: %1 of your own, %2 at most")
                                 .arg(p.vars.size() - engineNames).arg(OwnVariables));

    buildShaders(p, pixel, warpScope, shade, shadeScope);
    return p;
}

} // namespace presets
