#pragma once

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <limits>
#include <utility>

#include "expr.h"

// A preset is a JSON document. Every number in it may instead be a formula
// in the expression language, so anything can follow the music. Compiling
// one needs no display: it yields the programs, the generated shaders, and a
// list of everything that's wrong with it.

using ThemeColors = QHash<QString, QColor>;

struct Problem {
    QString path;    // "feedback.zoom", "layers.2.color", or empty for the preset as a whole
    QString message;
    bool error = true;
};

struct Field {
    enum Type { Number, Integer, Toggle, Choice, Color, Code };
    QByteArray key;
    Type type = Number;
    double def = 0, min = 0, max = 1; // min and max are the editor's range
    QString text;        // default for Choice and Color
    QStringList options; // Choice
    // What the engine holds the value to, where it does: a value outside
    // draws as the nearest end, so check warns about it.
    double heldLow = -std::numeric_limits<double>::infinity();
    double heldHigh = std::numeric_limits<double>::infinity();
    // The heading the editor shows it under, for feedback and post.
    QByteArray group = {};
};

struct ColorSpec {
    enum Kind { Constant, Theme, Palette, Hsv, Rgb } kind = Constant;
    float rgb[3] = {1, 1, 1};
    QString theme;
    expr::Program a, b, c;
};

// One compiled section: the feedback settings, the post settings, or a layer.
struct Block {
    QString type;
    QHash<QByteArray, expr::Program> numbers;
    QHash<QByteArray, QString> choices;
    QHash<QByteArray, ColorSpec> colors;
    QHash<QByteArray, expr::Program> code;

    double num(const char *key, std::vector<double> &values) const;
    bool flag(const char *key, std::vector<double> &values) const { return num(key, values) != 0; }
    QString choice(const char *key) const;
    const ColorSpec *color(const char *key) const;
    const expr::Program *program(const char *key) const;
};

struct CompiledPreset {
    QString name;
    // Which document it was compiled from, given by the editor: the same
    // number through a preset's edits and renames, a new one for another
    // preset. 0 is none (a preset compiled for a render, or a test), which
    // is never the same as anything.
    quint64 document = 0;
    // Whether this and that are versions of one document, whose state
    // (particles, the values formulas built up, colors) carries over.
    bool sameDocument(const CompiledPreset &other) const { return document != 0 && document == other.document; }
    expr::Vars vars;
    expr::Program init, frame;
    expr::Program pixel;       // the per-pixel code again, to ask on the CPU where the picture is flowing
    QString initText;          // to tell whether an edit changed the starting values
    // The preset's own variables that frame code assigns, so what it has
    // worked out can be shown: slots of vars, in the order they come up.
    QList<int> frameVariables;
    Block feedback, post, background;
    QList<Block> layers;
    QStringList palette;       // color stops: #rrggbb or theme color names
    bool readsLight = false;   // the feedback step needs the soft copy (sharpen, lightFlow)
    bool readsWake = false;    // a pass needs the wake (rippleFlow, rippleBend)
    QString warpShader;        // fragment shaders, without the #version line
    QString compositeShader;
    QList<Problem> problems;

    bool ok() const;
    QString firstError() const;
};

// What a setting is called in the editor, and what it does.
struct FieldDoc {
    QString label, help;
};

// What a filter of the preset list is called, and its icon: an SVG path on
// a 24-unit grid, drawn as a line.
struct FeatureDoc {
    QString label, icon;
};

namespace presets {

// How many variables of its own a preset may have, across all its code.
// The engine's names (settings, t, x, pi...) don't count, so adding a
// setting never takes room from a preset.
constexpr int OwnVariables = 384;

CompiledPreset compile(const QJsonObject &json);

// The feedback step's shader ("warp") or the screen's ("composite") with its
// pieces in place and every setting still a %name%, so the order the engine
// applies them in can be read off. For the tests.
QString shaderTemplate(const QString &which);

// The name and explanation of a setting. The section is feedback, post,
// background or a kind of layer; "code" has the four code blocks and "type"
// the kinds of layer themselves.
FieldDoc fieldDoc(const QString &section, const QString &key);

// The format, for validation, defaults, and the editor.
const QList<Field> &fields(const QString &section); // feedback, post, or a layer type
QStringList layerTypes();
QStringList transitionStyles(); // "mixed" first, then the patterns in the engine's order
QStringList paletteNames();
QStringList paletteStops(const QString &name);
// Where colors drifting on their own go next from the palette they are on:
// any palette but mono and that one, or "" for each preset's own. Given a
// family of colors, only that family's palettes.
QString driftPalette(const QString &current, const QString &family = QString());
QStringList themeColorNames();
QStringList variableNames();
QVariantMap schema();
QJsonObject starterLayer(const QString &type);
// Whether the preset's feedback carries the picture anywhere: a zoom, a
// turn, a slide, a stretch, a warp, or pixel code. Without any of these
// whatever is drawn stays where it was put and only fades.
bool moves(const QJsonObject &json);
// Whether the preset has a layer that may draw: one not switched off for
// good. A layer switched on and off by formula counts.
bool draws(const QJsonObject &json);
// Rewrites the settings older presets used in today's terms, so a preset
// written before them opens and edits as if written now: a layer's
// additive true or false is its blend, add or over.
QJsonObject upgrade(QJsonObject json);
QJsonObject upgradeLayer(QJsonObject layer);
// The settings that decide how much light builds up, how bright it comes
// out and whether it is colored by brightness, as section and key. Each
// preset sets them against its own layers (some draw in white for
// colorize to color), so a mash-up takes them along with the layers.
const QList<std::pair<QString, QString>> &lightSettings();
// Every key a preset file may have at its top.
const QStringList &topLevelKeys();
// What a mash-up takes from each preset it draws: the motion from one, what
// is drawn from another, the colors and finish from a third, the
// background from a fourth. A shade of the layers' own preset stands before
// the third's. Every top-level key but the name, author and
// description is in exactly one part, or a mash-up would drop it.
struct MashupParts {
    QStringList motion, drawn, look, back;
};
const MashupParts &mashupParts();
// How much of the picture's light is left a frame later, at a normal level
// of music: what the fade leaves, times the area the zoom spreads it over.
// Over 1 the trails gather light until the picture is one bright wash. An
// estimate: a zoom set in pixel code isn't in it.
double trailGain(const CompiledPreset &preset);
QJsonObject blank(const QString &name);

// What the browser sorts presets by. Both come from the preset itself, so
// a new palette or a new preset is sorted as soon as it is there.
// The family of colors stops lean to: "theme" when they follow the desktop,
// "gray" when there is hardly any color, "many" when no one hue leads, and
// otherwise the hue that does: red (pinks too), orange (and yellow), green,
// blue (and teal) or violet. Empty for no stops.
QString colorFamily(const QStringList &stops);
QStringList colorFamilies();
// A preset's palette as stops; the theme's when it names none.
QStringList presetPalette(const QJsonObject &json);
// Each kind of layer the preset has, in layerTypes() order, then "ranges"
// when any of its formulas or code reads one of the six narrow ranges, and
// "stages" when its frame code is a state machine (expr's keepsStages).
QStringList features(const QJsonObject &json);
QStringList featureNames();
FeatureDoc featureDoc(const QString &feature);

// Colors Omarchy themes define, with stand-ins for when there is no theme.
ThemeColors defaultThemeColors();
QColor resolveColor(const QString &stop, const ThemeColors &theme);

} // namespace presets
