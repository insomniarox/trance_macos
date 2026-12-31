#include "shadertext.h"

#include <cmath>

namespace {

// The patterns a change of preset can take, in the order the engine numbers
// them; "mixed", which picks one, comes before them in transitionStyles().
// remembers: the pattern keeps how far each place has come in the
// picture's alpha (ADR 15), and f_blendKeep has its branch.
struct Transition {
    const char *name;
    bool remembers;
};
const Transition Transitions[] = {
    {"dissolve", false}, {"center", false}, {"edges", false},  {"sweep", false},  {"clouds", false}, {"wipe", false},
    {"blinds", false},   {"tiles", false},  {"spiral", false}, {"shards", false}, {"ink", true},     {"light", true},
    {"melt", true},      {"ripples", false}, {"gather", false},
};

// While one preset hands over to the next, both are drawn every frame and
// this decides, pixel by pixel, how much of the new one shows. u_blend runs
// 0 to 1 over the change; the pattern says where the new picture arrives
// first. The feedback pass and the screen pass ask the same question, so
// the motion and the look change hands in the same places.
// Each pattern is named by a T_ constant made from the Transitions list (see
// blendFunction()), never by its place in it: one with no branch of its own
// here is a dissolve, which transitionsDrawTheirOwnPatterns catches.
const char *const BlendFunction = R"(
uniform float u_blend;
uniform float u_pattern;
uniform float u_patternSeed;
%TRANSITIONS%
float f_blendAt(vec2 uv) {
  if (u_blend >= 1.0) return 1.0;
  if (u_blend <= 0.0) return 0.0;
  if (f_is(T_DISSOLVE) || f_remembers()) return u_blend; // those that remember are f_blendKeep's
  vec2 p =vec2((uv.x * 2.0 - 1.0) * u_aspect, uv.y * 2.0 - 1.0);
  float reach = length(vec2(u_aspect, 1.0));
  // g, from 0 to 1, is when a place changes over; soft is how much of the
  // change it takes there, so a pattern with edges of its own keeps them.
  float g, soft = 0.5;
  if (f_is(T_CENTER)) {
    g = length(p) / reach;
  } else if (f_is(T_EDGES)) {
    g = 1.0 - length(p) / reach;
  } else if (f_is(T_SWEEP)) {
    g = abs(fract(f_atan2(p.y, p.x) / 6.28318530718 + u_patternSeed) * 2.0 - 1.0);
  } else if (f_is(T_CLOUDS)) {
    vec2 q = p * 1.3 + u_patternSeed * 37.0;
    g = f_noise(q) * 0.6 + f_noise(q * 2.3 + 11.0) * 0.4;
  } else if (f_is(T_WIPE)) {
    float a = u_patternSeed * 6.28318530718;
    g = dot(p, vec2(cos(a), sin(a))) / reach * 0.5 + 0.5;
  } else if (f_is(T_BLINDS)) {
    // Blinds: eight slats at a slant, each opening from one side, the
    // first a little before the last.
    float a = u_patternSeed * 6.28318530718;
    float d = dot(p, vec2(cos(a), sin(a))) / reach * 0.5 + 0.5;
    g = fract(d * 8.0) * 0.8 + d * 0.2;
    soft = 0.2;
  } else if (f_is(T_TILES)) {
    // Tiles: square ones, turning over in no order.
    vec2 cell = floor(p * 4.0 + u_patternSeed * 13.0);
    g = f_hash(cell + vec2(u_patternSeed * 91.0, u_patternSeed * 37.0));
    soft = 0.15;
  } else if (f_is(T_SPIRAL)) {
    // Spiral: two fronts setting off from one arm of a spiral and going
    // round it opposite ways, to meet on the far side.
    float turn = f_atan2(p.y, p.x) / 6.28318530718 + length(p) / reach * 1.5;
    g = abs(fract(turn + u_patternSeed) * 2.0 - 1.0);
    soft = 0.35;
  } else if (f_is(T_SHARDS)) {
    // Shards: the picture breaks into cells of broken glass, which fall
    // away from the middle outward and in no order among neighbours.
    vec2 q = p * 2.5 + u_patternSeed * 17.0;
    vec2 base = floor(q), best = base;
    float nearest = 9.0;
    for (int j = -1; j <= 1; ++j)
      for (int i = -1; i <= 1; ++i) {
        vec2 cell = base + vec2(float(i), float(j));
        vec2 point = cell + vec2(f_hash(cell), f_hash(cell + 17.3));
        float d = dot(point - q, point - q);
        if (d < nearest) {
          nearest = d;
          best = cell;
        }
      }
    vec2 middle = (best + 0.5 - u_patternSeed * 17.0) / 2.5;
    g = clamp(f_hash(best + 5.1) * 0.65 + length(middle) / reach * 0.35, 0.0, 1.0);
    soft = 0.15;
  } else if (f_is(T_RIPPLES)) {
    // Ripples: a drop lands somewhere, and the new picture spreads from it
    // in a ring, which sends waves through both (see wake.h).
    vec2 drop = (vec2(f_hash(vec2(u_patternSeed * 53.0, 3.1)), f_hash(vec2(u_patternSeed * 29.0, 8.7))) * 1.2 - 0.6) *
                vec2(u_aspect, 1.0);
    g = length(p - drop) / (reach + length(drop));
    soft = 0.25;
  } else if (f_is(T_GATHER)) {
    // Gather: everywhere alike but early, so that the sparks the layers
    // break up into (see morph.h) fly by the new preset's motion.
    return smoothstep(0.0, 0.6, u_blend);
  } else {
    return u_blend;
  }
  float w = clamp((u_blend * (1.0 + soft) - g) / soft, 0.0, 1.0);
  return w * w * (3.0 - 2.0 * w);
}
// Ink, light and melt remember how far each place has come. The feedback
// pass works it out and keeps it in the picture's alpha, which nothing drawn
// onto the picture changes, and the screen pass reads it back there. u_fresh
// is 1 on a change's first frame, when what the alpha holds is not this
// change's.
uniform float u_fresh;
bool f_blendKept() { return f_remembers() && u_blend > 0.0 && u_blend < 1.0; }
// Melt's drips: 0 to 1 across the picture, high where a column runs ahead.
float f_meltDrip(vec2 uv) {
  float x = uv.x * u_aspect * 7.0 + u_patternSeed * 37.0;
  return smoothstep(0.35, 0.8, f_noise(vec2(x, u_patternSeed * 11.0)) * 0.7 + f_noise(vec2(x * 2.7, 5.0)) * 0.3);
}
// kept is how far the place had come: for ink, read where the new preset's
// motion brings this place's light from, so the change rides that motion;
// for melt, read a little above, so it runs down; for light, read here, so
// it stays put. light is how bright the old
// picture is here. The schedule says how far the place has come at the
// least, which ends the change on time even where nothing moves, and a
// place never goes back.
float f_blendKeep(vec2 uv, float kept, float light) {
  float g = 0.0, soft = 0.5;
  if (f_is(T_INK)) {
    // Ink: a few soft spots set off early and most of the picture waits,
    // so the new preset's motion has time to carry the spots across it.
    vec2 p = vec2((uv.x * 2.0 - 1.0) * u_aspect, uv.y * 2.0 - 1.0);
    vec2 q = p * 1.1 + u_patternSeed * 37.0;
    float n = f_noise(q) * 0.6 + f_noise(q * 2.3 + 11.0) * 0.4;
    g = mix(0.05, 0.85, smoothstep(0.3, 0.55, n));
    soft = 0.3;
  } else if (f_is(T_LIGHT)) {
    // Light: the old picture's bright places change first, its dark last.
    g = 1.0 - smoothstep(0.0, 0.6, light);
    soft = 0.4;
  } else if (f_is(T_MELT)) {
    // Melt: the top first and the bottom last, a little earlier under a
    // drip; what has come runs down from above faster than this.
    g = clamp(mix(0.05, 0.85, 1.0 - uv.y) - f_meltDrip(uv) * 0.15, 0.0, 1.0);
    soft = 0.25;
  }
  float w = clamp((u_blend * (1.0 + soft) - g) / soft, 0.0, 1.0);
  return max(w * w * (3.0 - 2.0 * w), kept * (1.0 - u_fresh));
}
)";

// BlendFunction with a constant for each pattern, its number to the engine,
// and f_remembers() from the list's remembers flags.
const QString &blendFunction() {
    static const QString text = [] {
        QString constants, remembers;
        int number = 0;
        for (const Transition &transition : Transitions) {
            const QString name = "T_" + QString::fromLatin1(transition.name).toUpper();
            constants += QString("const float %1 = %2.0;\n").arg(name).arg(number++);
            if (transition.remembers)
                remembers += QString(remembers.isEmpty() ? "" : " || ") + "f_is(" + name + ")";
        }
        constants += "bool f_is(float pattern) { return abs(u_pattern - pattern) < 0.5; }\n";
        constants += "bool f_remembers() { return " + (remembers.isEmpty() ? QString("false") : remembers) + "; }";
        return QString::fromLatin1(BlendFunction).replace("%TRANSITIONS%", constants);
    }();
    return text;
}

// The pieces of the feedback step that read the picture's light, from a
// soft copy of last frame the engine makes only for a preset that uses them.
const char *const SoftPieces[3] = {
    R"(uniform sampler2D u_soft;
uniform vec2 u_softTexel;
float f_softLum(vec2 p) { return dot(texture(u_soft, p).rgb, vec3(0.2126, 0.7152, 0.0722)); })",
    // Light flow: the picture runs along the contours of its own light, as
    // fast as the soft copy's light is steep there, per unit of the picture
    // (whose height is 2). Along the contours, never up or down the slope:
    // reading from up the slope copies light outward, which spread bright
    // cells until the picture burnt white, and reading from down it wore
    // the light away to nothing.
    R"(  float flow = %lightFlow%;
  if (flow != 0.0) {
    vec2 e = u_softTexel;
    vec2 slope = vec2((f_softLum(uv + vec2(e.x, 0.0)) - f_softLum(uv - vec2(e.x, 0.0))) / (4.0 * e.x * u_aspect),
                      (f_softLum(uv + vec2(0.0, e.y)) - f_softLum(uv - vec2(0.0, e.y))) / (4.0 * e.y));
    uv += flow * u_k * vec2(-slope.y, slope.x) * vec2(0.5 / u_aspect, 0.5);
  })",
    // Sharpen: light finer than the soft copy grows by 1 + sharpen every
    // 60th of a second, at any frame rate, and what is darker than the soft
    // copy around it sinks: lines and edges stand out, and the warp's
    // ceiling and the decay hold them. It works on the
    // light, not on each channel, so a color keeps its hue: channel by
    // channel, a pale color split into red, green and blue stripes. The
    // soft copy's light is never below 0, so no pixel grows by more than
    // 1 + sharpen, however dark it was.
    R"(  float sharpen = clamp(%sharpen%, 0.0, 0.5);
  if (sharpen > 0.0) {
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float lit = max(l + (pow(1.0 + sharpen, u_k) - 1.0) * (l - f_softLum(uv)), 0.0);
    c *= l > 1e-5 ? lit / l : 0.0;
  })",
};

const char *const WarpTemplate = R"(
uniform sampler2D u_prev;
// The waves of the wake, and whether there are any.
uniform sampler2D u_water;
uniform float u_wake;
uniform sampler2D u_other;
uniform sampler2D u_palette;
uniform float V[%SIZE%];
uniform float u_aspect;
uniform float u_k;
// How far the change of preset comes this frame, 0 to 1 over the whole.
uniform float u_blendStep;
uniform float u_warpTime;
uniform float u_seed;
uniform vec2 u_texel;
uniform float u_wide;
in vec2 v_uv;
out vec4 o_color;
%PRELUDE%
%BLEND%
%SOFT%
vec3 hueRotate(vec3 c, float a) {
  const vec3 k = vec3(0.57735);
  float ca = cos(a), sa = sin(a);
  return c * ca + cross(k, c) * sa + k * dot(k, c) * (1.0 - ca);
}
void main() {
  float l_x = (v_uv.x * 2.0 - 1.0) * u_aspect;
  float l_y = v_uv.y * 2.0 - 1.0;
  float l_rad = length(vec2(l_x, l_y));
  float l_ang = f_atan2(l_y, l_x);
%CODE%
  float zoom = %zoom%, zoomexp = %zoomexp%, rot = %rot%, warp = %warp%;
  vec2 center = vec2(%cx%, %cy%);
  vec2 p = vec2(l_x, l_y);
  // u_k is the frame time in 60ths of a second, so motion per second stays
  // the same at any refresh rate.
  float z = pow(max(zoom, 0.01), pow(max(zoomexp, 0.01), l_rad * 2.0 - 1.0) * u_k);
  vec2 q = (p - center) / z;
  q /= pow(max(vec2(%sx%, %sy%), vec2(0.01)), vec2(u_k));
  float a = -rot * u_k;
  float ca = cos(a), sa = sin(a);
  q = vec2(q.x * ca - q.y * sa, q.x * sa + q.y * ca);
  q += center - vec2(%dx%, %dy%) * u_k;
  if (warp != 0.0) {
    float w = warp * u_k * 0.007;
    float t = u_warpTime;
    vec4 f = vec4(11.68 + 4.0 * cos(t * 1.413 + 10.0), 8.77 + 3.0 * cos(t * 1.113 + 7.0),
                  10.54 + 3.0 * cos(t * 1.233 + 3.0), 11.49 + 4.0 * cos(t * 0.933 + 5.0));
    vec2 m = p * 0.5 / max(%warpScale%, 0.01);
    q.x += w * sin(t * 0.333 + (m.x * f.x - m.y * f.w));
    q.y += w * cos(t * 0.375 - (m.x * f.z + m.y * f.y));
    q.x += w * cos(t * 0.753 - (m.x * f.y - m.y * f.z));
    q.y += w * sin(t * 0.825 + (m.x * f.x + m.y * f.w));
  }
  vec2 uv = vec2(q.x / u_aspect, q.y) * 0.5 + 0.5;
%FLOW%
  // Along the waves' own contours, as light flow goes along the light's.
  float rippleFlow = %rippleFlow% * u_wake;
  if (rippleFlow != 0.0) {
    vec2 slope = texture(u_water, v_uv).ba;
    uv += rippleFlow * u_k * vec2(-slope.y, slope.x) * vec2(0.5 / u_aspect, 0.5);
  }
  vec3 c = texture(u_prev, uv).rgb;
  // Blur spreads the picture the way heat spreads, and what it spreads in a
  // second stays the same at any refresh rate and at any size of picture.
  // Mixing in a share b of neighbours r texels away spreads it by b*r*r,
  // and spreads add up from frame to frame. The measure is what blur
  // always did in a 1080-line picture at 60 frames a second: a share of
  // neighbours 1.5 pixels away. A spread too wide for one mix at 1.5
  // texels reaches further instead.
  float blur = clamp(%blur%, 0.0, 1.0);
  if (blur > 0.0) {
    float pixels = 1.5 / (1080.0 * u_texel.y);
    float spread = blur * u_k * pixels * pixels;
    float reach = max(1.5, sqrt(spread));
    vec2 d = u_texel * reach;
    vec3 around = texture(u_prev, uv + vec2(d.x, 0.0)).rgb + texture(u_prev, uv - vec2(d.x, 0.0)).rgb +
                  texture(u_prev, uv + vec2(0.0, d.y)).rgb + texture(u_prev, uv - vec2(0.0, d.y)).rgb;
    c = mix(c, around * 0.25, spread / (reach * reach));
  }
%SHARPEN%
%EDGE%
  float hs = %hueshift%;
  if (hs != 0.0) c = max(hueRotate(c, hs * u_k), vec3(0.0));
  // The color goes and the brightness stays, so older light is greyer light.
  float colorFade = %colorFade%;
  if (colorFade > 0.0) c = mix(vec3(dot(c, vec3(0.299, 0.587, 0.114))), c, pow(1.0 - colorFade, u_k));
  c *= pow(clamp(%decay%, 0.0, 1.0), u_k);
  // The small subtraction lets trails reach true black instead of leaving a
  // faint permanent stain; drain sets how much, every 60th of a second.
  c = max(c - clamp(%drain%, 0.0, 0.05) * u_k, vec3(0.0));
  // During a change of preset, u_other is the same frame bent the old way.
  float w = f_blendAt(v_uv);
  if (f_blendKept()) {
    vec4 here = texture(u_prev, v_uv);
    float kept = here.a;
    if (f_is(T_INK)) {
      kept = texture(u_prev, uv).a;
    } else if (f_is(T_MELT)) {
      // Melt runs down 1 to 3 picture heights over the change, faster
      // under a drip than the schedule's 1.25, so the drips lead.
      kept = texture(u_prev, v_uv + vec2(0.0, mix(1.0, 3.0, f_meltDrip(v_uv)) * u_blendStep)).a;
    }
    w = f_blendKeep(v_uv, kept, dot(here.rgb, vec3(0.2126, 0.7152, 0.0722)));
  }
  if (w < 1.0) c = mix(texture(u_other, v_uv).rgb, c, w);
  // Light that piles up is held by its brightest channel, so it keeps its
  // hue: held channel by channel, a pink that kept adding up reached the
  // ceiling in red, then blue, then green, and turned white.
  c *= min(1.0, 1.3 / max(max(c.r, max(c.g, c.b)), 1e-6));
  // The buffer keeps fewer digits than this. Some cards drop the rest,
  // which takes a little from every frame: the more frames a second, the
  // faster trails fade and the less blur spreads. Others round to the
  // nearest, which keeps a change smaller than half a step from ever
  // happening, so a slow fade stalls and leaves a stain. So the value is
  // rounded here, up or down at random in proportion to how near it is,
  // which on average keeps all of it. It is written a quarter of a step up,
  // which every card stores as the step itself: 8 bits don't hold the step
  // exactly, and Apple's exp2 comes out a hair under a power of two, so a
  // card that drops the rest dropped a whole step from every frame.
  vec3 quantum = u_wide > 0.5 ? exp2(floor(log2(max(c, vec3(6.103515625e-05)))) - 10.0) : vec3(1.0 / 255.0);
  c = floor(c / quantum + f_hash(gl_FragCoord.xy + u_seed * vec2(113.0, 59.0))) * quantum;
  c += 0.25 * quantum;
  // A value that is not a number would stay in the picture for good, as
  // whatever is drawn onto it stays not a number too, unless the card
  // happens to drop it on the way. Black lets the picture build up again.
  if (any(isnan(c)) || any(isinf(c))) c = vec3(0.0);
  // The alpha is how far the change has come here: 1 when none is under way.
  o_color = vec4(c, w);
}
)";

const char *const CompositeTemplate = R"(
uniform sampler2D u_tex;
uniform sampler2D u_bloom;
// The wake's waves, whether there are any, and how much the
// ripples transition bends the picture by its own.
uniform sampler2D u_water;
uniform float u_wake, u_ripple;
uniform sampler2D u_palette;
uniform sampler2D u_snapshot;
uniform float V[%SIZE%];
uniform float u_aspect;
uniform float u_seed;
uniform float u_glass;
uniform float u_glassFloor;
uniform float u_paletteSpan;
uniform float u_bgTime;
in vec2 v_uv;
out vec4 o_color;
%PRELUDE%
%BLEND%
vec3 f_pal(float t) { return texture(u_palette, vec2(t, 0.5)).rgb; }
vec3 f_background(vec2 p) {
  float S = max(%bg_scale%, 0.01), T = %bg_tint%, W = %bg_spread%;
%BACKGROUND%
}
vec3 hueRotate(vec3 c, float a) {
  const vec3 k = vec3(0.57735);
  float ca = cos(a), sa = sin(a);
  return c * ca + cross(k, c) * sa + k * dot(k, c) * (1.0 - ca);
}
vec2 fold(vec2 uv) { return 1.0 - abs(1.0 - mod(uv, 2.0)); }
vec3 pick(vec2 uv) { return texture(u_tex, fold(uv)).rgb; }
void main() {
  vec2 screen = vec2((v_uv.x * 2.0 - 1.0) * u_aspect, v_uv.y * 2.0 - 1.0);
  vec2 p = screen;
%MIRROR%
  float segments = floor(%kaleido% + 0.5);
  if (segments >= 2.0) {
    float wedge = 6.28318530718 / segments;
    float an = f_atan2(p.y, p.x) + %kaleidoAngle%;
    an = abs(mod(an, wedge) - wedge * 0.5);
    p = length(p) * vec2(cos(an), sin(an));
  }
  vec2 uv = vec2(p.x / u_aspect, p.y) * 0.5 + 0.5;
  // Bent by the slope of the water, by the preset and by the transition.
  float rippleBend = %rippleBend% * u_wake + u_ripple;
  if (rippleBend != 0.0) uv -= 0.06 * rippleBend * texture(u_water, uv).ba * vec2(0.5 / u_aspect, 0.5);
  vec3 c;
  float chroma = %chroma%;
  if (chroma > 0.0) {
    vec2 d = (uv - 0.5) * chroma * 0.012;
    c = vec3(pick(uv + d).r, pick(uv).g, pick(uv - d).b);
  } else {
    c = pick(uv);
  }
  float echoAlpha = clamp(%echoAlpha%, 0.0, 1.0);
  if (echoAlpha > 0.0) {
    vec2 e = (uv - 0.5) / max(%echoZoom%, 0.05);
%ECHO%
    c = mix(c, pick(e + 0.5), echoAlpha);
  }
  // Relief and edges read the picture's light as a surface: its slope,
  // measured in pixels of a 1080-line picture so it looks the same at any
  // size. Relief lights the surface from reliefAngle, and its highlights
  // take the color under them, never white unless that is white. Edges
  // light the steep places (above 0) or draw them dark (below 0).
  float relief = clamp(%relief%, 0.0, 1.0), edges = clamp(%edges%, -1.0, 1.0);
  if (relief > 0.0 || edges != 0.0) {
    // Two pixels either side: one picked up the grain of the trail, four
    // rounded the light off; the slope is the light's change per pixel.
    vec2 e = vec2(1.0 / u_aspect, 1.0) * (2.0 / 1080.0);
    const vec3 lum = vec3(0.2126, 0.7152, 0.0722);
    vec2 slope = vec2(dot(pick(uv + vec2(e.x, 0.0)) - pick(uv - vec2(e.x, 0.0)), lum),
                      dot(pick(uv + vec2(0.0, e.y)) - pick(uv - vec2(0.0, e.y)), lum)) / 4.0;
    float top = max(c.r, max(c.g, c.b));
    vec3 tint = top > 1e-4 ? c / top * smoothstep(0.0, 0.08, top) : vec3(0.0);
    if (relief > 0.0) {
      float a = %reliefAngle%;
      vec3 n = normalize(vec3(-slope * 40.0, 1.0));
      vec3 l = normalize(vec3(cos(a), sin(a), 1.0));
      vec3 h = normalize(l + vec3(0.0, 0.0, 1.0));
      float shade = max(dot(n, l), 0.0) / l.z;
      float shine = max(pow(max(dot(n, h), 0.0), 40.0) - pow(h.z, 40.0), 0.0);
      c = mix(c, c * shade + tint * shine, relief);
    }
    // Only the steepest places, so edges draw lines rather than dim or
    // light whole stretches of a busy picture.
    float steep = smoothstep(0.5, 2.0, length(slope) * 30.0);
    c = edges > 0.0 ? c + tint * steep * edges : c * (1.0 - steep * -edges);
  }
  c += texture(u_bloom, fold(uv)).rgb * max(%bloom%, 0.0);
  float colorize = clamp(%colorize%, 0.0, 1.0);
  if (colorize > 0.0) {
    float level = clamp(max(c.r, max(c.g, c.b)), 0.0, 1.0);
    // The curve bends which brightness lands on which color, and the shift
    // slides the whole palette along (it is a loop, so it can keep going).
    float place = pow(level, max(%colorCurve%, 0.05)) * u_paletteSpan + %colorShift%;
    vec3 mapped = f_pal(place) * smoothstep(0.0, 0.2, level);
    c = mix(c, mapped, colorize);
  }
  c = max((c - 0.5) * %contrast% + 0.5, vec3(0.0)) * %brightness%;
  c = mix(vec3(dot(c, vec3(0.299, 0.587, 0.114))), c, %saturation%);
  float hue = %hue%;
  if (hue != 0.0) c = hueRotate(c, hue);
  c = pow(max(c, vec3(0.0)), vec3(1.0 / max(%gamma%, 0.05)));
  c = mix(c, 1.0 - min(c, vec3(1.0)), clamp(%invert%, 0.0, 1.0));
  // Solarize, x(1 - x)*4: the middle tones brightest, light and dark both
  // turned down.
  vec3 s = min(c, vec3(1.0));
  c = mix(c, s * (1.0 - s) * 4.0, clamp(%solarize%, 0.0, 1.0));
  float l_x = screen.x, l_y = screen.y;
  float l_rad = length(screen);
  float l_ang = f_atan2(screen.y, screen.x);
  float l_r = c.r, l_g = c.g, l_b = c.b;
  float l_lum = dot(c, vec3(0.299, 0.587, 0.114));
%CODE%
  c = max(vec3(l_r, l_g, l_b), vec3(0.0));
  // A soft shoulder instead of a hard clip, on the brightest channel with
  // the others in step, so a bright core keeps its color.
  float top = max(c.r, max(c.g, c.b));
  if (top > 0.75) c *= (0.75 + 0.25 * tanh((top - 0.75) * 4.0)) / top;
  // The background fills what the picture leaves dark. Glass has the
  // desktop for a background instead.
  float behind = %bg_intensity% * (1.0 - u_glass);
  if (behind > 0.0)
    c += max(f_background(screen), vec3(0.0)) * behind * (1.0 - clamp(max(c.r, max(c.g, c.b)) * 1.5, 0.0, 1.0));
  c *= 1.0 - clamp(%vignette%, 0.0, 2.0) * smoothstep(0.55, 1.75, length(screen / vec2(max(u_aspect, 1.0), 1.0)) * 1.4);
  c *= 1.0 - clamp(%scanlines%, 0.0, 1.0) * 0.5 * (0.5 + 0.5 * sin(gl_FragCoord.y * 2.0943951));
  // Without grain, still as much noise as one of the screen's 256 levels:
  // rounded to those alone, a dark gradient shows as steps. Not in glass,
  // where it would speckle the desktop.
  c += (f_hash(gl_FragCoord.xy + vec2(u_seed * 91.0, u_seed * 47.0)) - 0.5) * max(%grain%, (1.0 - u_glass) / 255.0);
  c = clamp(c, 0.0, 1.0);
  // During a change of preset, u_snapshot is this frame as the old one shows it.
  float w = f_blendKept() ? texture(u_tex, v_uv).a : f_blendAt(v_uv);
  if (w < 1.0) c = mix(texture(u_snapshot, v_uv).rgb, c, w);
  float alpha = 1.0;
  if (u_glass > 0.0) {
    // Over the desktop: black is see-through, light is solid, and the
    // floor is how much of the black stays, from none of it to all.
    alpha = clamp(max(c.r, max(c.g, c.b)) * 1.6, 0.0, 1.0);
    c = min(c, vec3(alpha));
    alpha = max(alpha, clamp(u_glassFloor, 0.0, 1.0));
  }
  o_color = vec4(c, alpha);
}
)";

// The body of f_background(p) for each style. p is the place on screen, S
// the scale, T where on the palette it sits and W how much of the palette it
// spans; u_bgTime is the time, already multiplied by the style's speed.
QString backgroundCode(const QString &style) {
    if (style == "gradient")
        return R"(  float g = p.y * 0.5 + 0.5 + 0.12 * sin(p.x * 1.3 * S + u_bgTime * 0.3) + 0.08 * sin(u_bgTime * 0.17);
  return f_pal(T + W * g) * mix(0.25, 1.0, clamp(g, 0.0, 1.0));)";
    if (style == "nebula")
        return R"(  vec2 q = p * S * 0.9;
  float t = u_bgTime * 0.05;
  vec2 w = vec2(f_noise(q + vec2(t, -t) + 3.1), f_noise(q * 1.1 - vec2(t, t) + 7.7));
  float n = f_noise(q * 1.6 + w * 2.2 + t) * 0.6 + f_noise(q * 3.7 - w * 1.5) * 0.3 + f_noise(q * 8.0 + w) * 0.1;
  n = smoothstep(0.3, 0.85, n);
  return f_pal(T + W * (w.x + n * 0.5)) * n;)";
    if (style == "stars")
        return R"(  vec3 sum = vec3(0.0);
  for (int layer = 0; layer < 3; ++layer) {
    float depth = 1.0 + float(layer) * 0.8;
    vec2 q = p * S * 9.0 * depth + vec2(u_bgTime * 0.25 / depth, float(layer) * 17.0);
    vec2 cell = floor(q), f = fract(q) - 0.5;
    float h = f_hash(cell + float(layer) * 31.0);
    vec2 offset = vec2(f_hash(cell + 5.3), f_hash(cell + 9.1)) - 0.5;
    float d = length(f - offset * 0.7);
    // Within one turn: past about 100,000 an Intel card's sin returns nonsense.
    float twinkle = 0.6 + 0.4 * sin(mod(u_bgTime * (1.0 + h * 3.0), 6.28318530718) + h * 40.0);
    float star = step(0.82, h) * (1.0 - smoothstep(0.0, 0.09 / depth + 0.02, d)) * twinkle;
    sum += (f_pal(T + W * h) + 0.4) * star;
  }
  return sum;)";
    if (style == "grid")
        return R"(  float horizon = 0.05;
  vec3 col = f_pal(T + W) * exp(-abs(p.y - horizon) * 5.0) * 0.6;
  if (p.y < horizon) {
    float z = 1.0 / max(horizon - p.y, 0.002);
    vec2 g = vec2(p.x * z, z + u_bgTime * 1.5) * S * 0.6;
    vec2 a = abs(fract(g - 0.5) - 0.5) / max(fwidth(g), vec2(1e-4));
    col += f_pal(T) * (1.0 - min(min(a.x, a.y), 1.0)) * exp(-z * 0.08);
  }
  return col;)";
    if (style == "rays")
        return R"(  float a = f_atan2(p.y, p.x), r = length(p);
  float b = 0.5 + 0.25 * sin(a * floor(5.0 * S + 0.5) + u_bgTime * 0.2) +
            0.25 * sin(a * floor(9.0 * S + 0.5) - u_bgTime * 0.31 + 1.7);
  return f_pal(T + W * r) * b * b * b / (1.0 + r * r * 1.5);)";
    if (style == "plasma")
        return R"(  float t = u_bgTime * 0.4;
  float v = sin(p.x * 3.0 * S + t) + sin(p.y * 4.0 * S - t * 1.3) + sin((p.x + p.y) * 2.5 * S + t * 0.7) +
            sin(length(p * S) * 5.0 - t * 1.1);
  v = v * 0.125 + 0.5;
  return f_pal(T + W * v) * (0.3 + 0.7 * v);)";
    return "  return vec3(0.0);";
}

// A setting as the shader reads it, held to the range check warns about,
// so the warning and what is drawn come from the one table.
QString heldRef(const QString &section, const char *key, const QString &ref) {
    for (const Field &field : presets::fields(section)) {
        if (qstrcmp(field.key, key) != 0)
            continue;
        const auto number = [](double value) {
            return QString::number(value, 'g', 9) + (value == std::floor(value) ? ".0" : "");
        };
        const bool low = !std::isinf(field.heldLow), high = !std::isinf(field.heldHigh);
        if (low && high)
            return QString("clamp(%1, %2, %3)").arg(ref, number(field.heldLow), number(field.heldHigh));
        if (low)
            return QString("max(%1, %2)").arg(ref, number(field.heldLow));
        break;
    }
    return ref;
}

// Fills a template's %name% slots: fixed pieces first, then one per setting.
QString fill(QString text, const QHash<QString, QString> &pieces, const Block &block, const QString &section,
             const QString &prefix, const expr::GlslScope &scope, const expr::Vars &vars) {
    for (auto it = pieces.begin(); it != pieces.end(); ++it)
        text.replace("%" + it.key() + "%", it.value());
    for (auto it = block.numbers.begin(); it != block.numbers.end(); ++it)
        text.replace("%" + QString::fromLatin1(it.key()) + "%",
                     heldRef(section, it.key().constData(), scope.ref(prefix + QString::fromLatin1(it.key()), vars)));
    return text;
}

} // namespace

namespace presets {

QStringList transitionStyles() {
    QStringList styles{"mixed"};
    for (const Transition &transition : Transitions)
        styles << transition.name;
    return styles;
}

void buildShaders(CompiledPreset &p, const expr::Program &pixel, expr::GlslScope &warpScope,
                  const expr::Program &shade, expr::GlslScope &shadeScope) {
    const QString size = QString::number(qMax(1, p.vars.size()));
    const QString edge = p.feedback.choice("edge") == "black"
                             ? "  c *= step(0.0, uv.x) * step(uv.x, 1.0) * step(0.0, uv.y) * step(uv.y, 1.0);\n"
                             : QString();
    const QString warpCode = pixel.glsl(warpScope, p.vars);
    const auto soft = [&](int piece) { return p.readsLight ? QString::fromLatin1(SoftPieces[piece]) : QString(); };
    p.warpShader = fill(WarpTemplate, {{"SIZE", size}, {"PRELUDE", expr::glslPrelude()}, {"BLEND", blendFunction()},
                                       {"CODE", warpCode}, {"EDGE", edge}, {"SOFT", soft(0)}, {"FLOW", soft(1)},
                                       {"SHARPEN", soft(2)}},
                        p.feedback, "feedback", "", warpScope, p.vars);

    const QString mirror = p.post.choice("mirror");
    const QString mirrorCode = mirror == "x" ? "  p.x = -abs(p.x);\n"
                               : mirror == "y" ? "  p.y = -abs(p.y);\n"
                               : mirror == "quad" ? "  p = -abs(p);\n" : QString();
    const QString flip = p.post.choice("echoFlip");
    const QString echoCode = flip == "x" ? "    e.x = -e.x;\n"
                             : flip == "y" ? "    e.y = -e.y;\n"
                             : flip == "xy" ? "    e = -e;\n" : QString();
    const QString shadeCode = shade.glsl(shadeScope, p.vars);
    // The post settings live in the variable table under private names, so
    // the shader reads them from V like everything else.
    p.compositeShader = fill(CompositeTemplate, {{"SIZE", size}, {"PRELUDE", expr::glslPrelude()},
                                                 {"BLEND", blendFunction()}, {"CODE", shadeCode},
                                                 {"MIRROR", mirrorCode}, {"ECHO", echoCode},
                                                 {"BACKGROUND", backgroundCode(p.background.choice("style"))}},
                             p.post, "post", "post.", expr::GlslScope(), p.vars);
    for (auto it = p.background.numbers.begin(); it != p.background.numbers.end(); ++it) {
        const QString key = QString::fromLatin1(it.key());
        p.compositeShader.replace("%bg_" + key + "%",
                                  heldRef("background", it.key().constData(), expr::GlslScope().ref("bg." + key, p.vars)));
    }
}

QString shaderTemplate(const QString &which) {
    if (which == "composite")
        return QString::fromLatin1(CompositeTemplate);
    return QString::fromLatin1(WarpTemplate)
        .replace("%FLOW%", QString::fromLatin1(SoftPieces[1]))
        .replace("%SHARPEN%", QString::fromLatin1(SoftPieces[2]));
}

} // namespace presets
