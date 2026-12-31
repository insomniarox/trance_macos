#pragma once

#include <QImage>
#include <QOpenGLExtraFunctions>
#include <QString>
#include <algorithm>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include "audio.h"
#include "brush.h"
#include "cover.h"
#include "mesh.h"
#include "morph.h"
#include "preset.h"
#include "sparks.h"
#include "wake.h"

// Draws presets with OpenGL. It knows nothing about windows: give it a
// current context and a framebuffer, and it renders one frame into it. The
// window and the headless `trance render` share it.
//
// Each frame, last frame's picture is warped and faded into a new buffer,
// the layers (waves, bars, shapes, terrain, wireframes, particles) are
// drawn on top, and that buffer goes to the screen through the post pass.
//
// A change of preset is not a cut. For its length both presets run on the
// one picture: the motion and the look hand over place by place, what the
// layers draw turns into what the next preset's draw (see morph.h), and
// their sparks fly on in it.
// Somewhere else to have a preset's two shaders built, so that drawing
// doesn't stop for it. request() hands over the fragment shaders under a
// number; take() gives back one finished pair at a time, oldest first, and
// false when none is ready yet. Only the latest request has to be answered.
class ProgramBuilder {
public:
    struct Result {
        int id = 0;
        unsigned warp = 0, composite = 0; // both 0, with the error, if it could not be built
        QString error;
    };
    virtual ~ProgramBuilder() = default;
    virtual void request(int id, const QString &warp, const QString &composite) = 0;
    virtual bool take(Result *result) = 0;
};

// Some of a layer's points on their way through its color and its point code:
// a lane for each name that differs from point to point, in doubles as the
// formulas have them.
struct PointRun {
    enum Lane { T, I, V, V2, X, Y, Z, R, G, B, A, Size, Lanes };
    static constexpr int Most = expr::Plan::Most;
    double lanes[Lanes][Most];
    const ColorSpec *color = nullptr;
    const expr::Program *code = nullptr;
    std::vector<int> names; // their slots, those the color can read first
    std::vector<int> given; // and only those
    std::vector<double *> at; // each name's lane
    // Whether the points can be worked out together, and how.
    bool together = false;
    const expr::Plan *codePlan = nullptr, *colorPlans[3] = {};
};

class Engine : protected QOpenGLExtraFunctions {
public:
    Engine();
    ~Engine(); // The context must be current.

    // Takes effect on the next frame, changing over in that many seconds.
    // With 0 seconds the preset is swapped in place and keeps what it can of
    // the running state, which is what editing wants.
    void setPreset(const CompiledPreset &preset, double blendSeconds);
    // With a builder, a new preset's shaders are made there and the preset
    // comes on a few frames later, when they are ready; the one showing
    // carries on in the meantime. Without one they are built on the spot,
    // which is what a render to a file wants. The builder must outlive the
    // engine's use of it.
    void setProgramBuilder(ProgramBuilder *builder) { m_builder = builder; }
    // Compiles and links one program in whatever context is current: 0 and
    // the driver's message if it can't.
    static unsigned buildProgram(QOpenGLExtraFunctions *gl, bool es, const QString &vertex, const QString &fragment,
                                 QString *error);
    // The vertex shader every preset's two shaders go with.
    static QString screenVertexShader();
    void setTheme(const ThemeColors &theme);
    // A palette name to use instead of each preset's own; empty to stop.
    void setPaletteOverride(const QString &name);
    // Where the new preset arrives first during a change: an index into
    // presets::transitionStyles(), 0 picking a different one every time.
    void setTransitionStyle(int style) { m_transitionStyle = style; }
    // Small extra scenes that drop in over any preset for a while and leave
    // again; only their layers and code are used. A rate of 0 keeps them away.
    void setVisitors(const QList<CompiledPreset> &visitors, double rate);
    // Writes this into the picture for a few seconds, for the flow to carry
    // off: white text on a clear ground. A null image writes nothing.
    void showText(const QImage &image);
    void setGlass(bool glass) { m_glass = glass; }
    // How solid the dark parts stay in glass mode: 0 lets the desktop
    // through wherever the picture is black, 1 lets none of it through.
    void setGlassOpacity(double opacity) { m_glassOpacity = opacity; }
    void setQuality(double quality) { m_quality = quality; }
    // The tallest picture worked out, in lines: 1440, or up to 2160 for a
    // 4K screen. A smaller window is worked out at its own size either way.
    void setMaxLines(int lines) { m_maxLines = std::clamp(lines, 1440, 2160); }
    void setProgress(double progress) { m_progress = progress; }

    void render(const AudioFrame &audio, double dt, unsigned targetFbo, int width, int height);

    // Why the last preset could not be shown; empty when all is well.
    QString error() const { return m_error; }
    double variable(const QString &name) const;
    bool changing() const { return bool(m_old); }
    int visitorCount() const { return int(m_visitors.size()); }
    // For the debug overlay: how far a change of preset has come (1 when
    // none is under way) and the pattern it arrives in, who is visiting,
    // how many sparks are alive, how many vertices the last frame drew, and
    // whether a preset's shaders are still being built.
    double changeProgress() const { return m_old ? double(m_blend) : 1.0; }
    QString changePattern() const;
    // How many of the arriving preset's layers are made from one of the leaving
    // preset's, sparks from sparks included, and how many it has. Settled as the
    // change begins; 0 and 0 when none is under way.
    std::pair<int, int> pairedLayers() const;
    QStringList visitorNames() const;
    int particleCount() const;
    int vertexCount() const { return m_lastVertices; }
    bool building() const { return m_awaitedId != 0; }
    // The feedback, post and background settings the preset showing drives,
    // by a formula or from its frame code, as they came out for the last
    // frame: "driven", a list of {name, value} in the editor's order, named
    // as code names them. Settings that stay as typed are left out. Pixel
    // code may still change the feedback ones place by place, which
    // pixelCode says. "own" is the same for the preset's own variables that
    // frame code assigns, and "time" and "frame" are its clocks.
    QVariantMap liveSettings() const;
    // The costly passes the last frame took that not every frame does:
    // ripples, softCopy and change (two presets at once) are true or false,
    // bloomLevels how many sizes the glow is worked out at.
    QVariantMap passes() const;
    // What the picture's buffers take of the graphics memory.
    qint64 bufferBytes() const;
    // Whether the picture is kept in half floats, or in 8 bits a channel
    // where the graphics card can't draw to half floats.
    bool wideBuffers() const { return m_wide; }
    // The size the picture is worked out at, which the quality setting and
    // the line limit make smaller than the window.
    int pictureWidth() const { return m_width; }
    int pictureHeight() const { return m_height; }

private:
    struct Target {
        GLuint fbo = 0, texture = 0;
        int width = 0, height = 0;
    };
    using Point = Brush::Point;
    using SheetPoint = Brush::SheetPoint;
    using SheetView = Brush::SheetView;
    using Turn = Brush::Turn;
    struct LayerState {
        std::vector<Spark> particles;
        double owed = 0; // fractional particles still to be born
        // During a change: its sparks go over to a layer of the new preset, a
        // few at a time.
        bool passing = false;
        std::vector<float> history; // terrain and wireframe rows, newest first
        int rows = 0, cols = 0;
        double phase = 0;
        double taken = 0; // samples a wireframe has taken, for its travel
        std::vector<float> peaks;
        // A wireframe's own reading of the spectrum, or that of each copy of a
        // mesh, which may hear a stretch of its own.
        std::vector<Bins> bins = std::vector<Bins>(1);
        // A mesh's shape, made when its shape or detail changes.
        mesh::Geometry mesh;
        QString meshShape;
        int meshDetail = 0;
    };
    struct Slots {
        int time, dt, frame, fps, bass, mid, treb, vol, bassAtt, midAtt, trebAtt, volAtt, beat, beats, aspect,
            progress, t, i, v, v2, n, count, x, y, r, g, b, a, radius, angle, size, r2, g2, b2, a2, warpSpeed,
            rad, ang, zoom, zoomexp, rot, warp, warpScale, cx, cy, dx, dy, sx, sy, darkenCenter, bgSpeed;
        int band[AudioFrame::Bands], bandAtt[AudioFrame::Bands];
        int z, travel;
    };
    // How a layer's light meets what is under it: covering it, adding to
    // it, or keeping the brighter of the two, which never grows past the
    // layer's own color however often it is drawn there.
    enum class Blend : uint8_t { Over, Add, Max };
    // A wave as it is about to be drawn, kept apart from the drawing, as a
    // change of preset turns it into something else first.
    struct WaveShape {
        std::vector<Point> points;
        std::vector<float> levels; // how loud the sound is at each point
        bool closed = false, dots = false;
        float halfWidth = 0;
        // Each point's own half width, when the point code sets size; else empty.
        std::vector<float> widths;
        QString mirror;
    };
    // Makes a spot of a place on a layer. What doesn't show sheds no sparks;
    // only a wave does, unseen too, so that they can come from any line.
    static void shed(std::vector<Spot> &spots, float opacity, const Spot &spot);
    // One preset, running.
    struct Scene {
        CompiledPreset p;
        GLuint warp = 0, composite = 0, paletteTexture = 0;
        Slots s = {};
        std::vector<std::pair<int, const expr::Program *>> feedbackPrograms, postPrograms, backgroundPrograms;
        // The motion boxes' values this frame, stored only once all are
        // worked out.
        std::vector<double> motion;
        // The variables as the feedback pass gets them. The layers' code goes
        // on changing the preset's own while it draws, and what follows the
        // picture's flow must follow the one the picture was moved by.
        std::vector<double> warpValues;
        std::vector<LayerState> layers;
        bool ranInit = false, colorsDirty = true, hasColors = false;
        // Its clocks: `time` and `frame` as its code sees them, and how far
        // its warp and background have moved. They start with the preset.
        double time = 0, warpTime = 0, backgroundTime = 0;
        qint64 frames = 0;
        float lut[256][3] = {}, lutFrom[256][3] = {}, lutTo[256][3] = {};
        float lutFade = 1, paletteSpan = 1;
        std::vector<Spot> waveSpots, barSpots, shapeSpots;
        // The solid layers drawn so far, kept only for sparks with depth.
        Cover cover;
        bool covers = false;
        // Visitors only: when it came, how long it stays, how much it shows.
        double age = 0, life = 0;
        std::vector<double> scratch;
        // What flowAt gives each place a value of its own: x, y, rad, ang
        // and every name the pixel code sets.
        std::vector<int> flowNames;
        // What flowAt worked out last and the settings it was from, as it is
        // asked point after point and they seldom differ from one to the
        // next. Not a number to begin with, which nothing equals.
        struct {
            double zoom = std::numeric_limits<double>::quiet_NaN(), sx = zoom, sy = zoom, rot = zoom, k = zoom;
            double warpTime = zoom;
            double zoomK = 0, sxK = 0, syK = 0, ca = 1, sa = 0;
            double f0 = 0, f1 = 0, f2 = 0, f3 = 0;
        } flow;
    };

    void initialize();
    GLuint build(const QString &vertex, const QString &fragment, QString *error);
    void ensureTarget(Target &target, int width, int height, bool wide, GLenum filter);
    void releaseTarget(Target &target);
    // With programs handed in, those are used instead of building them.
    std::unique_ptr<Scene> makeScene(const CompiledPreset &preset, bool shaders, QString *error, GLuint warp = 0,
                                     GLuint composite = 0);
    void destroyScene(std::unique_ptr<Scene> &scene);
    // Takes a scene off the picture and deletes it a few frames later, when
    // the card is done with the frames that used it.
    void retireScene(std::unique_ptr<Scene> &scene);
    void startPending();
    void collectBuilt();
    void adopt(std::unique_ptr<Scene> scene, double blendSeconds, const QString &error);
    void rebuildColors(Scene &scene);
    void uploadPalette(Scene &scene);
    void updateScene(Scene &scene, double progress);
    void manageVisitors();
    // The stages of render(), in order.
    void prepareTargets(int width, int height);
    float advanceChange(double dt);
    void makeSoft(const Target &from);
    void warpPicture(const Target &previous, const Target &current, float mix);
    void drawLayerPass(const Target &previous, const Target &current, float mix);
    void drawBloom(const Target &current, float mix);
    void present(unsigned targetFbo, int width, int height, float mix);
    void warpScene(Scene &scene, const Target &from, const Target &to, float blend, GLuint other);
    void compositeScene(Scene &scene, GLuint fbo, int width, int height, float blend, GLuint snapshot, bool glass);
    // Which half of a change a scene's layers are, if any.
    enum class Side : uint8_t { Alone, Leaving, Arriving };
    void drawLayers(Scene &scene, float alpha, Side side);
    void drawLayer(const Block &layer, LayerState &state);
    static QString lends(Scene &scene, const Block &layer);
    void beginMorph();
    void findCovered();
    morph::Lines *lendsTo(Side side, int layer);
    float shareOf(Side side, int layer, float alpha) const;
    void drawMorph(int layer);
    void drawGathering();
    void drawText();
    void emitText();
    void overlayText(GLuint fbo, int width, int height);
    void sampleAt(double t, float out[3]) const;
    void evalColor(const ColorSpec *spec, float out[3]);
    // A color from the numbers its formulas gave.
    void toColor(const ColorSpec &spec, const double part[3], float out[3]) const;
    void beginPoints(PointRun &run, const std::vector<PointRun::Lane> &given,
                     const std::vector<PointRun::Lane> &changed, const ColorSpec *color,
                     const expr::Program *code) const;
    void workOut(PointRun &run, int count);
    void uploadVariables(GLuint program, const Scene &scene);
    // Moves up to expr::Plan::Most places to where the picture there is
    // carried by this frame's feedback.
    void flowAt(Scene &scene, float *x, float *y, int count);
    void carry(Scene &scene, float *x, float *y) const;

    void buildWave(const Block &layer, WaveShape &shape);
    void emitWave(const WaveShape &shape);
    void lendWave(const WaveShape &shape);
    void lendBar(const float tip[4], bool first, bool ring, const float (&at)[4][2]);
    void lendShape(const float center[4], const float rim[4], float half, const Point &border);
    void lendSheet(const std::vector<SheetPoint> &grid, int rows, int across, const SheetView &view,
                   const QString &style, float halfWidth);
    void drawGround(const std::vector<Point> &grid, int rows, int cols, const QString &style, float halfWidth);
    void lendMesh(const mesh::Geometry &shape, const std::vector<SheetPoint> &points, const SheetView &view,
                  bool dots, float halfWidth);
    void drawBars(const Block &layer, LayerState &state);
    void drawShape(const Block &layer);
    void drawTerrain(const Block &layer, LayerState &state);
    void drawWireframe(const Block &layer, LayerState &state);
    const std::vector<float> &takeSamples(const Block &layer, LayerState &state, int rows, int bins);
    SheetView buildSheet(const Block &layer, const LayerState &state, const std::vector<float> &live, int rows,
                         int across, bool folded, std::vector<SheetPoint> &grid);
    void drawMesh(const Block &layer, LayerState &state);
    void drawMeshCopy(const Block &layer, const mesh::Geometry &shape, Bins &hearing);
    SheetView placeMesh(const Block &layer, const mesh::Geometry &g, Bins &hearing,
                        std::vector<SheetPoint> &points, std::vector<float> &levels);
    bool hidesSparks(const Block &layer) const;
    void coverSparks(const SheetPoint &a, const SheetPoint &b, const SheetPoint &c, const SheetView &view);
    void drawParticles(const Block &layer, LayerState &state);
    void handOverSparks(float share);
    void drawSparks(const Sparks &s, const Block &layer, std::vector<Spark> &sparks, float shown);
    void drawVectors(const Block &layer);
    void darkenCenter();

    void drawTriangles();
    void flush(Blend blend);

    bool m_initialized = false;
    bool m_es = false;
    bool m_wide = false; // half-float buffers are available
    int m_maxTexture = 1024; // the widest and tallest picture the card can hold

    // The preset showing, the one it is taking over from (only during a
    // change), the one a change left until the card is done with it, and
    // whichever of them, or a visitor, is being worked on.
    std::unique_ptr<Scene> m_scene, m_old, m_retired;
    int m_retiredFrames = 0; // frames until m_retired is deleted
    // What is being drawn: the scene whose settings, code and spots the
    // layers use, whose palette palette(...) reads (its own, or the showing
    // preset's when it has none of its own). How much of it shows is
    // m_brush.alpha: all of it normally, part of it while presets change over
    // or a visitor fades. Set together, by drawFor(), so that the three
    // always agree.
    struct Drawing {
        Scene *scene = nullptr;
        const Scene *colors = nullptr;
    } m_on;
    void drawFor(Scene *scene, float alpha);
    // Whose palette a scene goes by.
    const Scene *colorsOf(const Scene *scene) const;
    // The scene whose flow carries what is being drawn: its own, the leaving
    // preset's too, or the showing preset's for a visitor, which has none.
    Scene &flowing();
    CompiledPreset m_pending;
    bool m_hasPending = false;
    double m_pendingBlend = 0;
    QString m_error;

    // The change in progress: 0 to 1, how fast, and its pattern.
    float m_blend = 1, m_blendRate = 0, m_patternSeed = 0;
    int m_pattern = 0, m_transitionStyle = 0, m_lastPattern = 0;
    // Until the change's first feedback pass: the patterns that remember
    // must not take up what the picture's alpha held before it.
    bool m_freshChange = false;
    float m_mix = 1;
    float m_step = 1; // the share of what was left of the change that this frame took
    // What the change turns into what: the layers that pair up, the lines
    // each of the old ones lent this frame and how they go over. Gathering is
    // the transition in which they all break up into sparks instead.
    struct Morphing {
        bool gathering = false;
        std::vector<int> partner;     // of each new layer, the old one it is made from or -1
        std::vector<int> partnerOf;   // of each old layer, the new one
        std::vector<char> covered;    // whether something filled lies over an old layer; empty until settled
        std::vector<morph::Lines> lent; // by each old layer
        std::vector<char> used;       // whether a new layer took them up this frame
        std::vector<morph::Plan> plans; // of each new layer
        morph::Lines from, into;      // into: what the layer being drawn lends
        morph::Stroke stroke;
    } m_morph;
    // Where the layer being drawn puts its lines, if a change wants them, and
    // whether as one line where it could give one for each of its parts, and
    // whether they may take its place at once.
    morph::Lines *m_lend = nullptr;
    bool m_lendOne = false, m_lendWhole = false;
    // How a frame's layers make up for its length; see drawLayerPass().
    float m_rateGain = 1;
    GLint m_primCover = -1, m_primGain = -1, m_primKeep = -1, m_primTexAlpha = -1;
    WaveShape m_wave;

    QList<CompiledPreset> m_visitorPool;
    std::vector<std::unique_ptr<Scene>> m_visitors;
    double m_visitorRate = 0, m_visitorCheck = 0;
    int m_lastVisitor = -1;

    QImage m_textImage;
    bool m_textPending = false;
    GLuint m_textTexture = 0;
    float m_textAge = 1e9f, m_textAspect = 1;
    // This frame's title: its size and its color, alpha 0 when none shows.
    float m_textWidth = 0, m_textHeight = 0, m_textColor[4] = {0, 0, 0, 0};

    ThemeColors m_theme;
    QString m_paletteOverride;

    GLuint m_prim = 0, m_bright = 0;
    GLuint m_emptyVao = 0, m_primVao = 0, m_vbo = 0;
    // Bloom's tuning, the same for every preset; a preset's bloom and
    // bloomThreshold work on top of it.
    // - Levels: how many sizes the glow is worked out at, halving from 360
    //   lines, half a 720-line picture. The last, 11 lines, sets how far it
    //   can reach.
    //   The levels are those lines at any size of picture, so the glow
    //   reaches the same share of the screen in each; a smaller one leaves
    //   out the levels finer than half its own height.
    // - Scatter: how much of the wider level each level takes on the way
    //   back up, from 0 to 1. Higher reaches further and is fainter close
    //   in; 0.7 reaches about a sixth of the screen past a bright edge.
    // - Glow: how bright all of it is. Above 1 gives back the light that
    //   scatter moves out of the near glow, without retuning any preset;
    //   1.5 brings the near glow of a 720-line picture back to what the
    //   single quarter-size blur that bloom used to be gave.
    static constexpr int BloomLevels = 6;
    static constexpr double ClockLimit = 65536; // seconds; see updateScene
    static constexpr float BloomScatter = 0.7f, BloomGlow = 1.5f;
    // The soft copy of last frame that sharpen and light flow read: this
    // many lines at any size of picture, so it is as soft on any screen.
    static constexpr int SoftLines = 180;
    Target m_buffers[2], m_bloom[BloomLevels], m_snapshot, m_other, m_soft[2];
    Wake m_wake;
    bool m_rippling = false; // the change under way is the ripples transition
    int m_bloomTop = 0; // the finest level this size of picture has
    int m_current = 0;
    int m_width = 0, m_height = 0;
    float m_aspect = 1;

    Brush m_brush;
    std::vector<float> m_uniforms;
    int m_frameVertices = 0, m_lastVertices = 0;
    std::vector<Point> m_points;
    AudioFrame m_audio;

    double m_time = 0, m_dt = 1.0 / 60, m_fps = 60, m_progress = 0;
    // The frames' length without the odd late one, and what the trails, and the
    // light laid down on them, take this frame's for.
    double m_pace = 1.0 / 60, m_trailDt = 1.0 / 60;
    // A preset whose shaders are being built elsewhere, and the number the
    // builder knows it by; anything older that comes back is thrown away.
    ProgramBuilder *m_builder = nullptr;
    CompiledPreset m_awaited;
    double m_awaitedBlend = 0;
    int m_awaitedId = 0, m_lastRequest = 0;
    bool m_glass = false;
    double m_glassOpacity = 0;
    double m_quality = 1;
    int m_maxLines = 1440;
    Dice m_dice;
};
