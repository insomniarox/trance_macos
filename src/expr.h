#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

// The little language every preset is written in. One syntax, two targets:
// programs run on the CPU once a frame (or once a point), and the same
// programs are emitted as GLSL to run once a pixel.
namespace expr {

// Every program in a preset shares one table, so a value the frame program
// computes can be read by a wave, a shape, or the pixel shader.
class Vars {
public:
    // Finds the variable, creating it when a program mentions it first.
    int slot(const QString &name);
    int find(const QString &name) const { return m_index.value(name, -1); }
    // A variable the engine provides; reading it is never a mistake.
    int declare(const QString &name, double value = 0);
    void markAssigned(int slot) { m_defined[slot] = true; }
    const QString &name(int slot) const { return m_names[slot]; }
    int size() const { return int(values.size()); }
    double get(const QString &name) const;
    // Names that are read somewhere but never assigned: almost always typos.
    QStringList undefined() const;

    std::vector<double> values;

private:
    QHash<QString, int> m_index;
    QStringList m_names;
    std::vector<bool> m_defined;
};

// Which names are plain GLSL locals while emitting a shader; everything else
// reads the frame's value from the uniform array V.
struct GlslScope {
    QHash<QString, QString> locals;
    void predeclare(const QString &name) { locals.insert(name, "l_" + name); }
    QString ref(const QString &name, const Vars &vars) const;
};

class Plan;

class Program {
public:
    static Program constant(double value);

    // Statements are separated by ';' or a line break. Each is an assignment
    // (x = ..., x += ...) or a bare expression. Returns false with a message.
    bool parse(const QString &source, Vars &vars, QString *error);
    bool isEmpty() const { return m_statements.empty(); }
    bool isConstant() const { return m_constant; }
    int statementCount() const { return int(m_statements.size()); }
    // Whether any statement reads the variable in this slot.
    bool reads(int slot) const;
    // Whether any statement assigns to it.
    bool assigns(int slot) const;
    // Whether a statement reads it to work out something else: one that
    // only updates the name itself (spin = spin + dt) keeps it, nothing more.
    bool readsForAnother(int slot) const;
    // The first name any statement assigns, or -1 when none does.
    int firstAssigned() const;
    // Whether a statement reads it before any statement has assigned it:
    // what it reads there is whatever the last run left.
    bool readsBeforeSetting(int slot) const;
    // Whether a statement works out a value only to drop it: one that
    // assigns nothing, but for the last when its value is what is wanted.
    bool discards(bool lastIsWanted) const;
    // Whether it is a small state machine: a name builds up over time (it
    // adds to itself by `dt`, a slot), something tests it against a limit,
    // and what the test finds goes into the name's own next value. A glide
    // that is faster up than down tests itself against its goal, no limit.
    bool keepsStages(int dt) const;

    // Runs every statement and returns the value of the last one.
    double run(std::vector<double> &values) const;
    // The same for many points at once, when these are the slots that differ
    // from point to point. Null when there are no statements.
    const Plan *together(const std::vector<int> &varying) const;
    // Whether it assigns to anything the other reads, but for these slots.
    bool feeds(const Program &other, const std::vector<int> &but) const;

    // The statements as GLSL. An assigned name becomes a local, declared on
    // first use and seeded from the frame's value when it has one.
    QString glsl(GlslScope &scope, const Vars &vars) const;

private:
    friend class Parser;
    friend class Plan;
    struct Node {
        enum Kind : uint8_t { Number, Variable, Unary, Binary, Ternary, Call, Item } kind = Number;
        int op = 0;         // operator, function, or variable slot
        double number = 0;
        // What it works on. choose() has its first Item and its number, and
        // an Item the next one and its value.
        int a = -1, b = -1, c = -1;
    };
    struct Statement {
        int target = -1; // slot, or -1 for a bare expression
        int root = -1;
        int position = -1; // where it begins in the source
    };
    bool nodeReads(int node, int slot) const;
    // What a name is worked out from: the slots read, and those of them
    // compared with something.
    struct Sources {
        QSet<int> read, tested;
    };
    void gather(int node, bool compared, Sources *sources) const;
    // Whether it compares two values: h > e, above(h, e).
    static bool isTest(const Node &node);
    // Whether it takes the name's own value from another's, as a glide
    // toward a goal does: (goal - name).
    bool glides(int node, int slot) const;
    // Whether it compares the name with something that never changes.
    bool meetsLimit(int node, int slot) const;
    // False with *error, and *where the statement that went wrong begins.
    bool compile(QString *error, int *where);
    int held(int node) const;
    QString glslNode(int node, const GlslScope &scope, const Vars &vars, int *randCalls) const;

    std::vector<Node> m_nodes;
    std::vector<Statement> m_statements;
    std::shared_ptr<const Plan> m_plan;             // for one point
    mutable std::shared_ptr<const Plan> m_together; // for many, once asked for
    bool m_constant = false;
};

// A program as the steps that work it out, for one point or for up to Most of
// them. For many, each step is done for every point before the next, so
// choosing what to do is paid for once, and what is the same for all the
// points is worked out once. Only steps that need what they themselves left at
// the point before are done point by point. The results are those of one point
// after the other, to the last bit; only rand() draws its numbers in another order.
class Plan {
public:
    static constexpr int Most = 64;
    Plan(const Program &program, const std::vector<int> &varying);
    const std::vector<int> &varying() const { return m_varying; }
    // For a plan where nothing varies.
    double run(std::vector<double> &values) const;
    // lanes[k] holds the k-th varying slot's value at each point, and
    // afterwards what the program left in it; the table is left as the last
    // point leaves it. result, when given, gets each point's value.
    void run(std::vector<double> &values, double *const *lanes, int count, double *result) const;

private:
    // Where a value is: in a lane, one for each point, or on its own.
    struct Ref {
        Ref() {}
        Ref(bool inLane, int where) : lane(inLane), at(where) {}
        bool lane = false;
        int at = -1;
    };
    struct Step {
        uint8_t op;
        bool lane;
        int to, a, b, c;
    };
    void compile(const Program &program);
    void order();
    Ref node(const Program &program, int index);
    Ref choice(const Program &program, const Program::Node &chosen);
    Ref step(int op, Ref a, Ref b = Ref(), Ref c = Ref());
    Ref constant(double value);
    int spread(Ref ref);
    static std::array<int, 3> takes(const Step &step);
    bool inLoop(int step) const { return step >= m_loop && step < m_loopEnd; }
    std::vector<int> lastUses() const;
    std::vector<int> places(int *used) const;
    void share();
    void single(const Step &step, const std::vector<double> &values, double *at) const;

    std::vector<Step> m_steps;
    int m_loop = 0, m_loopEnd = 0; // those from the first to the second are done point by point
    std::vector<double> m_constants; // the values on their own, as they begin
    std::vector<int> m_varying;
    std::vector<int> m_inputs;  // each varying slot's lane, -1 if not read
    std::vector<int> m_outputs; // and the one it ends in, -1 if not assigned
    std::vector<std::pair<int, Ref>> m_leave; // slots to store at the end
    Ref m_result;
    int m_lanes = 0;
    QHash<int, Ref> m_now;    // while compiling: where a slot's value is
    QHash<int, int> m_spread; // and which lane holds a value on its own
};

// Helper functions the emitted GLSL calls; goes in front of any shader that
// embeds a program. Expects a `uniform float u_seed` and the palette as a texture,
// `uniform sampler2D u_palette`.
QString glslPrelude();

// A preset's colors, 256 of them round a loop, at t: whole numbers are its
// start. White when there are none.
using Colors = const float (*)[3];
void colorAt(Colors colors, double t, float out[3]);
// Those that palette_r(), palette_g() and palette_b() read from now on, on this
// thread. They must stay until others are set, or none.
void usePalette(Colors colors);

// Smooth value noise in 0..1, the CPU twin of the shader's f_noise.
double noise(double x, double y);

// Every function formulas can call, in the order the docs list them.
QStringList functionNames();

} // namespace expr
