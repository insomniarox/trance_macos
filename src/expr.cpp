#include "expr.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace expr {

namespace {

enum Op : uint8_t {
    OpLoad, OpSpread, OpFinite, OpBefore, // steps only a plan has
    OpNeg, OpNot,
    OpAdd, OpSub, OpMul, OpDiv, OpMod, OpPow,
    OpLt, OpGt, OpLe, OpGe, OpEq, OpNe, OpAnd, OpOr,
    OpSelect,
    OpCall // and the functions after it, in their order
};

enum Fn {
    FnSin, FnCos, FnTan, FnAsin, FnAcos, FnAtan, FnAtan2,
    FnAbs, FnSign, FnFloor, FnCeil, FnFract, FnInt, FnSqrt, FnSqr, FnExp, FnLog, FnPow,
    FnMin, FnMax, FnMod, FnClamp, FnMix, FnStep, FnSmoothstep,
    FnIf, FnAbove, FnBelow, FnEqual, FnBand, FnBor, FnBnot,
    FnRand, FnNoise, FnLength, FnTri, FnPaletteR, FnPaletteG, FnPaletteB, FnChoose
};

struct FnInfo {
    const char *name;
    int minArgs, maxArgs;
    Fn id;
    const char *glsl; // %1..%3 are the arguments
};

const FnInfo functions[] = {
    {"sin", 1, 1, FnSin, "sin(%1)"},
    {"cos", 1, 1, FnCos, "cos(%1)"},
    {"tan", 1, 1, FnTan, "tan(%1)"},
    {"asin", 1, 1, FnAsin, "asin(clamp(%1,-1.0,1.0))"},
    {"acos", 1, 1, FnAcos, "acos(clamp(%1,-1.0,1.0))"},
    {"atan", 1, 2, FnAtan, "atan(%1)"},
    {"atan2", 2, 2, FnAtan2, "f_atan2(%1,%2)"},
    {"abs", 1, 1, FnAbs, "abs(%1)"},
    {"sign", 1, 1, FnSign, "sign(%1)"},
    {"floor", 1, 1, FnFloor, "floor(%1)"},
    {"ceil", 1, 1, FnCeil, "ceil(%1)"},
    {"fract", 1, 1, FnFract, "fract(%1)"},
    {"int", 1, 1, FnInt, "trunc(%1)"},
    {"sqrt", 1, 1, FnSqrt, "sqrt(abs(%1))"},
    {"sqr", 1, 1, FnSqr, "f_sqr(%1)"},
    {"exp", 1, 1, FnExp, "exp(min(%1,60.0))"},
    {"log", 1, 1, FnLog, "f_log(%1)"},
    {"pow", 2, 2, FnPow, "f_pow(%1,%2)"},
    {"min", 2, 2, FnMin, "min(%1,%2)"},
    {"max", 2, 2, FnMax, "max(%1,%2)"},
    {"mod", 2, 2, FnMod, "f_mod(%1,%2)"},
    {"clamp", 3, 3, FnClamp, "f_clamp(%1,%2,%3)"},
    {"mix", 3, 3, FnMix, "mix(%1,%2,%3)"},
    {"step", 2, 2, FnStep, "step(%1,%2)"},
    {"smoothstep", 3, 3, FnSmoothstep, "f_smoothstep(%1,%2,%3)"},
    {"if", 3, 3, FnIf, "((%1)!=0.0?(%2):(%3))"},
    {"above", 2, 2, FnAbove, "float((%1)>(%2))"},
    {"below", 2, 2, FnBelow, "float((%1)<(%2))"},
    {"equal", 2, 2, FnEqual, "float((%1)==(%2))"},
    {"band", 2, 2, FnBand, "float((%1)!=0.0&&(%2)!=0.0)"},
    {"bor", 2, 2, FnBor, "float((%1)!=0.0||(%2)!=0.0)"},
    {"bnot", 1, 1, FnBnot, "float((%1)==0.0)"},
    {"rand", 0, 1, FnRand, ""},
    {"noise", 1, 2, FnNoise, ""},
    {"length", 2, 2, FnLength, "length(vec2(%1,%2))"},
    {"tri", 1, 1, FnTri, "f_tri(%1)"},
    {"palette_r", 1, 1, FnPaletteR, "f_palette(%1).r"},
    {"palette_g", 1, 1, FnPaletteG, "f_palette(%1).g"},
    {"palette_b", 1, 1, FnPaletteB, "f_palette(%1).b"},
    {"choose", 3, 65, FnChoose, ""}, // which, then one for each layer or copy of a mesh there can be
};

} // namespace

QStringList functionNames() {
    QStringList names;
    for (const auto &fn : functions)
        names << QString::fromLatin1(fn.name);
    return names;
}

namespace {

const FnInfo *findFunction(const QString &name) {
    for (const auto &fn : functions)
        if (name == QLatin1String(fn.name))
            return &fn;
    return nullptr;
}

double random01() {
    static thread_local uint64_t state = 0x9E3779B97F4A7C15ull;
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return double(state >> 11) / double(1ull << 53);
}

thread_local Colors palette = nullptr;

// How much red, green or blue (part 0, 1 or 2) the palette has at t.
template <int Part> double paletteAt(double t) {
    float rgb[3];
    colorAt(palette, t, rgb);
    return rgb[Part];
}

// std::floor, which is a call into the C library unless the build may use
// SSE4.1, and the noise below is in the innermost loop particles have.
// Beyond these sizes every number is whole already.
float floorOf(float v) {
    if (!(std::abs(v) < 8388608.f))
        return v;
    const float whole = float(int32_t(v));
    return whole > v ? whole - 1 : whole;
}
double floorOf(double v) {
    if (!(std::abs(v) < 4503599627370496.0))
        return v;
    const double whole = double(int64_t(v));
    return whole > v ? whole - 1 : whole;
}

// The shader's f_hash, step for step and in the same single precision, so
// that noise() in pixel code gives the CPU (which works out where particles
// and motion vectors are carried) the same field the picture flows along.
float latticeHash(float x, float y) {
    const auto fract = [](float v) { return v - floorOf(v); };
    float qx = fract(x * 0.1031f), qy = fract(y * 0.1031f), qz = fract(x * 0.1031f);
    const float d = qx * (qy + 33.33f) + qy * (qz + 33.33f) + qz * (qx + 33.33f);
    qx += d;
    qy += d;
    qz += d;
    return fract((qx + qy) * qz);
}

// Division by zero is zero rather than infinity, so one bad frame of audio
// can't poison a feedback buffer with NaNs.
double safeDiv(double a, double b) { return std::abs(b) < 1e-9 ? 0.0 : a / b; }
double safeMod(double a, double b) { return std::abs(b) < 1e-9 ? 0.0 : a - b * std::floor(a / b); }
// Zero to a power below zero is one divided by zero, so it is zero as well,
// and zero to the power of zero is one. The card's pow leaves both undefined,
// so f_pow in the shaders says the same.
double safePow(double a, double b) {
    if (a == 0)
        return b == 0 ? 1.0 : 0.0;
    const double r = std::pow(std::abs(a), b);
    return (a < 0 && std::fmod(std::abs(b), 2.0) == 1.0) ? -r : r;
}
double finite(double v) { return std::isfinite(v) ? v : 0.0; }

QString glslNumber(double v) {
    if (!std::isfinite(v))
        return "0.0";
    QString s = QString::number(v, 'g', 9);
    if (!s.contains('.') && !s.contains('e') && !s.contains("inf") && !s.contains("nan"))
        s += ".0";
    return v < 0 ? "(" + s + ")" : s;
}

struct Token {
    enum Type { End, Number, Identifier, Operator, LeftParen, RightParen, Comma, Separator } type = End;
    QString text;
    double number = 0;
    int position = 0;
};

bool isNameStart(QChar c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

// Says where in the source a mistake is, in *where, when it fails.
bool tokenize(const QString &source, QList<Token> *tokens, QString *error, int *where) {
    int depth = 0;
    int i = 0;
    const int n = source.size();
    auto push = [&](Token::Type type, const QString &text, int position, double number = 0) {
        tokens->append(Token{type, text, number, position});
    };
    while (i < n) {
        const QChar c = source[i];
        if (c == '\n' || c == ';') {
            // A line break ends a statement unless it sits inside parentheses
            // or straight after an operator, so long expressions can wrap.
            const bool open = c == '\n' && (depth > 0 || (!tokens->isEmpty() &&
                              (tokens->last().type == Token::Operator || tokens->last().type == Token::Comma)));
            if (!open && !tokens->isEmpty() && tokens->last().type != Token::Separator)
                push(Token::Separator, ";", i);
            ++i;
        } else if (c.isSpace()) {
            ++i;
        } else if (c == '/' && i + 1 < n && source[i + 1] == '/') {
            while (i < n && source[i] != '\n')
                ++i;
        } else if (c.isDigit() || (c == '.' && i + 1 < n && source[i + 1].isDigit())) {
            const int start = i;
            while (i < n && (source[i].isDigit() || source[i] == '.'))
                ++i;
            if (i < n && (source[i] == 'e' || source[i] == 'E')) {
                int j = i + 1;
                if (j < n && (source[j] == '+' || source[j] == '-'))
                    ++j;
                if (j < n && source[j].isDigit()) {
                    i = j;
                    while (i < n && source[i].isDigit())
                        ++i;
                }
            }
            bool ok = false;
            const double value = source.mid(start, i - start).toDouble(&ok);
            if (!ok) {
                *error = QString("Bad number '%1'").arg(source.mid(start, i - start));
                *where = start;
                return false;
            }
            push(Token::Number, source.mid(start, i - start), start, value);
        } else if (isNameStart(c)) {
            const int start = i;
            while (i < n && (isNameStart(source[i]) || (source[i] >= '0' && source[i] <= '9')))
                ++i;
            push(Token::Identifier, source.mid(start, i - start), start);
        } else if (c == '(') {
            ++depth;
            push(Token::LeftParen, "(", i++);
        } else if (c == ')') {
            --depth;
            push(Token::RightParen, ")", i++);
        } else if (c == ',') {
            push(Token::Comma, ",", i++);
        } else {
            static const char *const operators[] = {"<=", ">=", "==", "!=", "&&", "||", "+=", "-=", "*=", "/=",
                                                    "+", "-", "*", "/", "%", "^", "<", ">", "!", "?", ":", "="};
            bool matched = false;
            for (const char *op : operators) {
                const QLatin1String text(op);
                if (QStringView(source).mid(i, text.size()) == text) {
                    push(Token::Operator, text, i);
                    i += text.size();
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                // Names become names in the shaders too, which take only
                // these; a letter like é would fail there with a message
                // about the shader rather than the formula.
                *error = c.isLetterOrNumber()
                             ? QString("Names are written with a to z, 0 to 9 and _, not '%1'").arg(c)
                             : QString("Unexpected '%1'").arg(c);
                *where = i;
                return false;
            }
        }
    }
    while (!tokens->isEmpty() && tokens->last().type == Token::Separator)
        tokens->removeLast();
    push(Token::End, "", n);
    return true;
}

} // namespace

// ---------------------------------------------------------------- variables

int Vars::slot(const QString &name) {
    const auto it = m_index.constFind(name);
    if (it != m_index.constEnd())
        return *it;
    const int index = int(values.size());
    m_index.insert(name, index);
    m_names << name;
    values.push_back(0);
    m_defined.push_back(false);
    return index;
}

int Vars::declare(const QString &name, double value) {
    const int index = slot(name);
    values[index] = value;
    m_defined[index] = true;
    return index;
}

double Vars::get(const QString &name) const {
    const int index = find(name);
    return index < 0 ? 0.0 : values[index];
}

QStringList Vars::undefined() const {
    QStringList names;
    for (int i = 0; i < m_names.size(); ++i)
        if (!m_defined[i])
            names << m_names[i];
    return names;
}

QString GlslScope::ref(const QString &name, const Vars &vars) const {
    const auto it = locals.constFind(name);
    if (it != locals.constEnd())
        return *it;
    const int slot = vars.find(name);
    return slot < 0 ? QString("0.0") : QString("V[%1]").arg(slot);
}

// ------------------------------------------------------------------- parser

// How far a formula may go, so that the parser, which calls itself for
// every bracket, sign and function, and the code and shader writers, which
// go down the tree of operations, never run out of stack (1 MB on Windows):
// brackets, signs and functions inside one another, and operations built on
// one another, as a long sum is. The built-in presets need 6 and 16.
constexpr int MaxNesting = 64, MaxChain = 256;
// How much one formula or block of code may do: it runs each frame, for
// each point or copy, or for each pixel, and its cost grows with every
// operation. The largest built-in block holds about 1430.
constexpr int MaxOperations = 2048;

class Parser {
public:
    Parser(Program &program, Vars &vars, const QList<Token> &tokens)
        : m_program(program), m_vars(vars), m_tokens(tokens) {}

    // Where the first mistake is in the source, or -1.
    int errorPosition() const { return m_errorPosition; }

    bool run(QString *error) {
        while (peek().type != Token::End) {
            if (peek().type == Token::Separator) {
                ++m_index;
                continue;
            }
            if (!statement())
                break;
            if (peek().type != Token::End && peek().type != Token::Separator) {
                fail(QString("Unexpected '%1'").arg(peek().text));
                break;
            }
        }
        if (!m_error.isEmpty()) {
            *error = m_error;
            return false;
        }
        return true;
    }

private:
    const Token &peek(int ahead = 0) const { return m_tokens[qMin(m_index + ahead, int(m_tokens.size()) - 1)]; }
    bool isOperator(const char *text, int ahead = 0) const {
        return peek(ahead).type == Token::Operator && peek(ahead).text == QLatin1String(text);
    }
    bool accept(const char *text) {
        if (!isOperator(text))
            return false;
        ++m_index;
        return true;
    }
    int fail(const QString &message) {
        if (m_error.isEmpty()) {
            m_error = message;
            m_errorPosition = peek().position;
        }
        return -1;
    }
    // A mistake of the whole block, which no one line holds.
    int failWhole(const QString &message) {
        const bool first = m_error.isEmpty();
        fail(message);
        if (first)
            m_errorPosition = -1;
        return -1;
    }
    int tooLong() {
        return fail(QString("Expression is too long: at most %1 operations one after another").arg(MaxChain));
    }
    int add(const Program::Node &node) {
        int height = 1;
        for (const int child : {node.a, node.b, node.c})
            if (child >= 0)
                height = qMax(height, m_heights[size_t(child)] + 1);
        if (height > MaxChain)
            return tooLong();
        if (m_program.m_nodes.size() >= MaxOperations)
            return failWhole(QString("Too much in one block: at most %1 numbers, names and operations").arg(MaxOperations));
        m_program.m_nodes.push_back(node);
        m_heights.push_back(height);
        return int(m_program.m_nodes.size()) - 1;
    }
    int binary(int op, int a, int b) {
        Program::Node node;
        node.kind = Program::Node::Binary;
        node.op = op;
        node.a = a;
        node.b = b;
        return add(node);
    }
    int variable(const QString &name) {
        Program::Node node;
        node.kind = Program::Node::Variable;
        node.op = m_vars.slot(name);
        return add(node);
    }

    bool statement() {
        Program::Statement statement;
        statement.position = peek().position;
        static const char *const assignments[] = {"=", "+=", "-=", "*=", "/="};
        static const int compound[] = {-1, OpAdd, OpSub, OpMul, OpDiv};
        if (peek().type == Token::Identifier && peek(1).type == Token::Operator) {
            for (int i = 0; i < 5; ++i) {
                if (!isOperator(assignments[i], 1))
                    continue;
                const QString name = peek().text;
                if (findFunction(name)) {
                    fail(QString("'%1' is a function and can't be assigned").arg(name));
                    return false;
                }
                m_index += 2;
                int value = ternary();
                if (value < 0)
                    return false;
                if (compound[i] >= 0)
                    value = binary(compound[i], variable(name), value);
                statement.target = m_vars.slot(name);
                m_vars.markAssigned(statement.target);
                statement.root = value;
                m_program.m_statements.push_back(statement);
                return true;
            }
        }
        statement.root = ternary();
        if (statement.root < 0)
            return false;
        m_program.m_statements.push_back(statement);
        return true;
    }

    // a ? b : c ? d : ... calls itself for each one, so a long chain is
    // stopped here, where it would only be told too long once parsed, by
    // which time it would have run out of stack.
    int ternary() {
        const int condition = logicalOr();
        if (condition < 0 || !accept("?"))
            return condition;
        if (m_ternaries >= MaxChain)
            return tooLong();
        ++m_ternaries;
        const int yes = ternary();
        int no = -1;
        if (yes >= 0 && accept(":"))
            no = ternary();
        else if (yes >= 0)
            fail("Expected ':' after '?'");
        --m_ternaries;
        if (no < 0)
            return -1;
        Program::Node node;
        node.kind = Program::Node::Ternary;
        node.a = condition;
        node.b = yes;
        node.c = no;
        return add(node);
    }

    // One precedence level of left-associative binary operators.
    template <typename Next>
    int level(std::initializer_list<std::pair<const char *, int>> operators, Next next) {
        int left = (this->*next)();
        while (left >= 0) {
            bool matched = false;
            for (const auto &[text, op] : operators) {
                if (accept(text)) {
                    const int right = (this->*next)();
                    if (right < 0)
                        return -1;
                    left = binary(op, left, right);
                    matched = true;
                    break;
                }
            }
            if (!matched)
                break;
        }
        return left;
    }
    int logicalOr() { return level({{"||", OpOr}}, &Parser::logicalAnd); }
    int logicalAnd() { return level({{"&&", OpAnd}}, &Parser::equality); }
    int equality() { return level({{"==", OpEq}, {"!=", OpNe}}, &Parser::comparison); }
    int comparison() { return level({{"<=", OpLe}, {">=", OpGe}, {"<", OpLt}, {">", OpGt}}, &Parser::sum); }
    int sum() { return level({{"+", OpAdd}, {"-", OpSub}}, &Parser::product); }
    int product() { return level({{"*", OpMul}, {"/", OpDiv}, {"%", OpMod}}, &Parser::unary); }

    // Every bracket, sign and function argument comes through here.
    int unary() {
        if (m_nesting >= MaxNesting)
            return fail("Expression is nested too deeply");
        ++m_nesting;
        const int result = prefixed();
        --m_nesting;
        return result;
    }

    int prefixed() {
        if (accept("-") || accept("!")) {
            const bool negate = m_tokens[m_index - 1].text == "-";
            const int operand = unary();
            if (operand < 0)
                return -1;
            Program::Node node;
            node.kind = Program::Node::Unary;
            node.op = negate ? OpNeg : OpNot;
            node.a = operand;
            return add(node);
        }
        if (accept("+"))
            return unary();
        return power();
    }

    // Binds tighter than the unary minus on its left (-x^2 is -(x^2)) and
    // groups to the right (2^3^2 is 2^9).
    int power() {
        const int base = primary();
        if (base < 0 || !accept("^"))
            return base;
        const int exponent = unary();
        if (exponent < 0)
            return -1;
        return binary(OpPow, base, exponent);
    }

    int primary() {
        const Token token = peek();
        if (token.type == Token::Number) {
            ++m_index;
            Program::Node node;
            node.number = token.number;
            return add(node);
        }
        if (token.type == Token::LeftParen) {
            ++m_index;
            const int inner = ternary();
            if (inner < 0)
                return -1;
            if (peek().type != Token::RightParen)
                return fail("Missing ')'");
            ++m_index;
            return inner;
        }
        if (token.type == Token::Identifier) {
            ++m_index;
            if (peek().type != Token::LeftParen) {
                if (findFunction(token.text))
                    return fail(QString("'%1' is a function; write %1(...)").arg(token.text));
                return variable(token.text);
            }
            return call(token.text);
        }
        if (token.type == Token::End || token.type == Token::Separator)
            return fail("Unfinished expression");
        return fail(QString("Unexpected '%1'").arg(token.text));
    }

    // A function, from its opening bracket on.
    int call(const QString &name) {
        const FnInfo *fn = findFunction(name);
        if (!fn && name == "lerp")
            return fail("Unknown function 'lerp'; mix(a, b, t) does the same");
        if (!fn)
            return fail(QString("Unknown function '%1'").arg(name));
        ++m_index;
        std::vector<int> args;
        while (peek().type != Token::RightParen || !args.empty()) {
            const int arg = ternary();
            if (arg < 0)
                return -1;
            args.push_back(arg);
            if (peek().type != Token::Comma)
                break;
            ++m_index;
        }
        if (peek().type != Token::RightParen)
            return fail(QString("Missing ')' after %1(").arg(name));
        ++m_index;
        const int count = int(args.size());
        if (count < fn->minArgs || count > fn->maxArgs) {
            return fail(fn->minArgs == fn->maxArgs
                            ? QString("%1() takes %2 argument(s), not %3").arg(name).arg(fn->minArgs).arg(count)
                            : QString("%1() takes %2 to %3 arguments, not %4")
                                  .arg(name).arg(fn->minArgs).arg(fn->maxArgs).arg(count));
        }
        if (fn->id == FnChoose)
            args = {items(args), args[0]};
        args.resize(3, -1);
        Program::Node node;
        node.kind = Program::Node::Call;
        node.op = int(fn - functions);
        node.number = count;
        node.a = args[0];
        node.b = args[1];
        node.c = args[2];
        return add(node);
    }

    // What choose() picks from, each with the next: a node has room for three.
    int items(const std::vector<int> &args) {
        int next = -1;
        for (size_t k = args.size() - 1; k > 0; --k) {
            Program::Node node;
            node.kind = Program::Node::Item;
            node.a = next;
            node.b = args[k];
            next = add(node);
        }
        return next;
    }

    Program &m_program;
    Vars &m_vars;
    const QList<Token> &m_tokens;
    int m_index = 0;
    int m_nesting = 0;
    int m_ternaries = 0; // how many a ? b : c this one is inside
    std::vector<int> m_heights; // each node's, as add() works it out
    QString m_error;
    int m_errorPosition = -1;
};

// ------------------------------------------------------------------ program

Program Program::constant(double value) {
    Program program;
    Node node;
    node.number = value;
    program.m_nodes.push_back(node);
    program.m_statements.push_back(Statement{-1, 0});
    program.m_plan = std::make_shared<Plan>(program, std::vector<int>());
    program.m_constant = true;
    return program;
}

bool Program::reads(int slot) const {
    for (const Node &node : m_nodes)
        if (node.kind == Node::Variable && node.op == slot)
            return true;
    return false;
}

bool Program::assigns(int slot) const {
    for (const Statement &statement : m_statements)
        if (statement.target == slot)
            return true;
    return false;
}

bool Program::readsForAnother(int slot) const {
    for (const Statement &statement : m_statements)
        if (statement.target != slot && nodeReads(statement.root, slot))
            return true;
    return false;
}

int Program::firstAssigned() const {
    for (const Statement &statement : m_statements)
        if (statement.target >= 0)
            return statement.target;
    return -1;
}

bool Program::nodeReads(int node, int slot) const {
    if (node < 0)
        return false;
    const Node &n = m_nodes[size_t(node)];
    if (n.kind == Node::Variable)
        return n.op == slot;
    return nodeReads(n.a, slot) || nodeReads(n.b, slot) || nodeReads(n.c, slot);
}

bool Program::readsBeforeSetting(int slot) const {
    for (const Statement &statement : m_statements) {
        if (nodeReads(statement.root, slot))
            return true;
        if (statement.target == slot)
            return false;
    }
    return false;
}

bool Program::discards(bool lastIsWanted) const {
    const size_t counted = lastIsWanted && !m_statements.empty() ? m_statements.size() - 1 : m_statements.size();
    for (size_t i = 0; i < counted; ++i)
        if (m_statements[i].target < 0)
            return true;
    return false;
}

bool Program::isTest(const Node &node) {
    static const QSet<int> operators{OpLt, OpGt, OpLe, OpGe, OpEq, OpNe};
    static const QSet<int> calls{FnAbove, FnBelow, FnEqual, FnStep};
    return (node.kind == Node::Binary && operators.contains(node.op)) ||
           (node.kind == Node::Call && calls.contains(node.op));
}

void Program::gather(int node, bool compared, Sources *sources) const {
    if (node < 0)
        return;
    const Node &n = m_nodes[size_t(node)];
    if (n.kind == Node::Variable) {
        sources->read.insert(n.op);
        if (compared)
            sources->tested.insert(n.op);
        return;
    }
    // Which one choose() takes is a test; what it takes isn't.
    if (n.kind == Node::Call && n.op == FnChoose) {
        gather(n.a, compared, sources);
        return gather(n.b, true, sources);
    }
    compared = compared || isTest(n);
    for (const int part : {n.a, n.b, n.c})
        gather(part, compared, sources);
}

bool Program::glides(int node, int slot) const {
    if (node < 0)
        return false;
    const Node &n = m_nodes[size_t(node)];
    if (n.kind == Node::Binary && n.op == OpSub) {
        const Node &from = m_nodes[size_t(n.b)];
        if (from.kind == Node::Variable && from.op == slot)
            return true;
    }
    return glides(n.a, slot) || glides(n.b, slot) || glides(n.c, slot);
}

bool Program::meetsLimit(int node, int slot) const {
    if (node < 0)
        return false;
    const Node &n = m_nodes[size_t(node)];
    if (isTest(n)) {
        Sources compared;
        gather(node, false, &compared);
        if (compared.read == QSet<int>{slot})
            return true;
    }
    return meetsLimit(n.a, slot) || meetsLimit(n.b, slot) || meetsLimit(n.c, slot);
}

bool Program::keepsStages(int dt) const {
    QHash<int, Sources> names;
    QSet<int> building;
    for (const Statement &statement : m_statements) {
        if (statement.target < 0)
            continue;
        Sources found;
        gather(statement.root, false, &found);
        // An envelope, e = e + (h - e)*min(1, dt*(h > e ? 20 : 5)), only
        // picks its speed by which side of its goal it is on.
        if (glides(statement.root, statement.target) && !meetsLimit(statement.root, statement.target))
            found.tested.remove(statement.target);
        names[statement.target].read.unite(found.read);
        names[statement.target].tested.unite(found.tested);
        if (nodeReads(statement.root, dt) && nodeReads(statement.root, statement.target))
            building.insert(statement.target);
    }
    for (const int tank : building) {
        // Everything the tank's next value comes from, however far back.
        QSet<int> behind = names[tank].read;
        QList<int> open(behind.cbegin(), behind.cend());
        while (!open.isEmpty())
            for (const int source : names.value(open.takeLast()).read)
                if (!behind.contains(source)) {
                    behind.insert(source);
                    open << source;
                }
        for (const int source : std::as_const(behind))
            if (names.value(source).tested.contains(tank))
                return true;
    }
    return false;
}

bool Program::parse(const QString &source, Vars &vars, QString *error) {
    m_nodes.clear();
    m_statements.clear();
    m_plan.reset();
    m_together.reset();
    m_constant = false;
    QList<Token> tokens;
    QString message;
    int where = -1;
    bool ok = tokenize(source, &tokens, &message, &where);
    const bool tokenized = ok;
    if (ok) {
        Parser parser(*this, vars, tokens);
        ok = parser.run(&message);
        where = parser.errorPosition();
    }
    if (!ok || !compile(&message, &where)) {
        m_nodes.clear();
        m_statements.clear();
        // In code of more than one line, the line the mistake is on. The end
        // of the source counts as its last line with anything on it.
        const int last = int(source.trimmed().isEmpty() ? 0 : source.size() - 1);
        if (where >= 0 && source.trimmed().contains('\n')) {
            int at = qMin(where, last);
            // A statement that went on past a line break, inside brackets or
            // after an operator, and then went wrong was left unfinished on
            // the line it broke from: a ')' never closed, or an operator with
            // nothing after it but a comment.
            if (tokenized && !ok) {
                const Token *before = nullptr;
                for (const Token &token : tokens)
                    if (token.position < where)
                        before = &token;
                if (before && before->type != Token::Separator &&
                    QStringView(source).mid(before->position, where - before->position).contains('\n'))
                    at = before->position;
            }
            while (at > 0 && source[at].isSpace())
                --at;
            message = QString("Line %1: %2").arg(source.left(at).count('\n') + 1).arg(message);
        }
        if (error)
            *error = message;
        return false;
    }
    m_constant = m_statements.size() == 1 && m_statements[0].target < 0 &&
                 m_nodes[m_statements[0].root].kind == Node::Number;
    return true;
}

// How many values a formula may hold at once while it is worked out from left
// to right.
constexpr int MaxHeld = 48;

int Program::held(int index) const {
    if (index < 0)
        return 0;
    const Node &node = m_nodes[size_t(index)];
    return qMax(1, qMax(held(node.a), qMax(node.b < 0 ? 0 : held(node.b) + 1, node.c < 0 ? 0 : held(node.c) + 2)));
}

bool Program::compile(QString *error, int *where) {
    for (const Statement &statement : m_statements)
        if (held(statement.root) >= MaxHeld) {
            *error = "Expression is nested too deeply";
            *where = statement.position;
            return false;
        }
    m_plan = std::make_shared<Plan>(*this, std::vector<int>());
    return true;
}

double Program::run(std::vector<double> &values) const { return m_plan ? m_plan->run(values) : 0; }

bool Program::feeds(const Program &other, const std::vector<int> &but) const {
    for (const Statement &statement : m_statements)
        if (statement.target >= 0 && other.reads(statement.target) &&
            std::find(but.begin(), but.end(), statement.target) == but.end())
            return true;
    return false;
}

const Plan *Program::together(const std::vector<int> &varying) const {
    if (isEmpty())
        return nullptr;
    if (!m_together || m_together->varying() != varying)
        m_together = std::make_shared<Plan>(*this, varying);
    return m_together.get();
}

// --------------------------------------------------------------------- plan

namespace {

// Steps are done for one point (Known is 1) or for `count` of them (Known is
// 0): f of what the lanes hold at each.
template <int Known> struct Lanes {
    double *__restrict to;
    const double *__restrict a, *__restrict b, *__restrict c;
    int count;

    template <class F> void one(F f) const {
        const int n = Known ? Known : count;
        for (int k = 0; k < n; ++k)
            to[k] = f(a[k]);
    }
    template <class F> void two(F f) const {
        const int n = Known ? Known : count;
        for (int k = 0; k < n; ++k)
            to[k] = f(a[k], b[k]);
    }
    template <class F> void three(F f) const {
        const int n = Known ? Known : count;
        for (int k = 0; k < n; ++k)
            to[k] = f(a[k], b[k], c[k]);
    }
};

// The functions that are an operator by another name.
int operatorOf(int fn) {
    switch (fn) {
    case FnBnot: return OpNot;
    case FnMod: return OpMod;
    case FnPow: return OpPow;
    case FnBelow: return OpLt;
    case FnAbove: return OpGt;
    case FnStep: return OpLe;
    case FnEqual: return OpEq;
    case FnBand: return OpAnd;
    case FnBor: return OpOr;
    case FnIf: return OpSelect;
    }
    return -1;
}

// What every operator does, and below it every function: the only place the
// arithmetic is written on the processor's side. glslPrelude() holds the
// shaders'.
template <int Known> void applyOperator(int op, const Lanes<Known> &on) {
    switch (op) {
    case OpFinite: return on.one([](double x) { return finite(x); });
    case OpNeg: return on.one([](double x) { return -x; });
    case OpNot: return on.one([](double x) { return x == 0 ? 1.0 : 0.0; });
    case OpAdd: return on.two([](double x, double y) { return x + y; });
    case OpSub: return on.two([](double x, double y) { return x - y; });
    case OpMul: return on.two([](double x, double y) { return x * y; });
    case OpDiv: return on.two(safeDiv);
    case OpMod: return on.two(safeMod);
    case OpPow: return on.two(safePow);
    case OpLt: return on.two([](double x, double y) { return x < y ? 1.0 : 0.0; });
    case OpGt: return on.two([](double x, double y) { return x > y ? 1.0 : 0.0; });
    case OpLe: return on.two([](double x, double y) { return x <= y ? 1.0 : 0.0; });
    case OpGe: return on.two([](double x, double y) { return x >= y ? 1.0 : 0.0; });
    case OpEq: return on.two([](double x, double y) { return x == y ? 1.0 : 0.0; });
    case OpNe: return on.two([](double x, double y) { return x != y ? 1.0 : 0.0; });
    case OpAnd: return on.two([](double x, double y) { return x != 0 && y != 0 ? 1.0 : 0.0; });
    case OpOr: return on.two([](double x, double y) { return x != 0 || y != 0 ? 1.0 : 0.0; });
    case OpSelect: return on.three([](double x, double y, double z) { return x != 0 ? y : z; });
    }
}

template <int Known> void applyFunction(int fn, const Lanes<Known> &on) {
    switch (fn) {
    case FnSin: return on.one([](double x) { return std::sin(x); });
    case FnCos: return on.one([](double x) { return std::cos(x); });
    case FnTan: return on.one([](double x) { return std::tan(x); });
    case FnAsin: return on.one([](double x) { return std::asin(std::min(1.0, std::max(-1.0, x))); });
    case FnAcos: return on.one([](double x) { return std::acos(std::min(1.0, std::max(-1.0, x))); });
    case FnAtan: return on.one([](double x) { return std::atan(x); });
    case FnAtan2: return on.two([](double x, double y) { return x == 0 && y == 0 ? 0.0 : std::atan2(x, y); });
    case FnAbs: return on.one([](double x) { return std::abs(x); });
    case FnSign: return on.one([](double x) { return x > 0 ? 1.0 : x < 0 ? -1.0 : 0.0; });
    case FnFloor: return on.one([](double x) { return std::floor(x); });
    case FnCeil: return on.one([](double x) { return std::ceil(x); });
    case FnFract: return on.one([](double x) { return x - std::floor(x); });
    case FnInt: return on.one([](double x) { return std::trunc(x); });
    case FnSqrt: return on.one([](double x) { return std::sqrt(std::abs(x)); });
    case FnSqr: return on.one([](double x) { return x * x; });
    case FnExp: return on.one([](double x) { return std::exp(std::min(x, 60.0)); });
    case FnLog: return on.one([](double x) { return std::log(std::max(std::abs(x), 1e-9)); });
    case FnMin: return on.two([](double x, double y) { return std::min(x, y); });
    case FnMax: return on.two([](double x, double y) { return std::max(x, y); });
    case FnClamp:
        return on.three([](double x, double y, double z) { return std::min(std::max(x, std::min(y, z)), std::max(y, z)); });
    case FnMix: return on.three([](double x, double y, double z) { return x + (y - x) * z; });
    case FnSmoothstep:
        return on.three([](double x, double y, double z) {
            const double t = std::min(1.0, std::max(0.0, (z - x) / (y - x)));
            return x == y ? (z >= x ? 1.0 : 0.0) : t * t * (3 - 2 * t);
        });
    case FnRand: return on.one([](double x) { return random01() * x; });
    case FnNoise: return on.two(noise);
    case FnLength: return on.two([](double x, double y) { return std::sqrt(x * x + y * y); });
    case FnPaletteR: return on.one(paletteAt<0>);
    case FnPaletteG: return on.one(paletteAt<1>);
    case FnPaletteB: return on.one(paletteAt<2>);
    case FnTri: return on.one([](double x) { return std::abs((x - std::floor(x)) * 2 - 1); });
    }
}

template <int Known> void apply(int op, const Lanes<Known> &on) {
    if (op < OpCall)
        applyOperator(op, on);
    else
        applyFunction(op - OpCall, on);
}

} // namespace

Plan::Plan(const Program &program, const std::vector<int> &varying) : m_varying(varying) {
    compile(program);
    if (!varying.empty()) {
        order();
        share();
    }
    m_now.clear();
    m_spread.clear();
}

void Plan::compile(const Program &program) {
    for (const int slot : m_varying)
        m_now.insert(slot, Ref{true, m_lanes++});
    // A name read before it is set holds what the point before left there.
    std::vector<size_t> before;
    QSet<int> assigned;
    for (const Program::Statement &statement : program.m_statements)
        if (statement.target >= 0)
            assigned.insert(statement.target);
    for (const int slot : std::as_const(assigned))
        if (!m_varying.empty() && !m_now.contains(slot) && program.readsBeforeSetting(slot)) {
            before.push_back(m_steps.size());
            m_steps.push_back(Step{OpBefore, true, m_lanes, -1, slot, -1});
            m_now.insert(slot, Ref{true, m_lanes++});
        }
    for (const Program::Statement &statement : program.m_statements) {
        m_result = step(OpFinite, node(program, statement.root));
        if (statement.target >= 0)
            m_now.insert(statement.target, m_result);
    }
    for (const int slot : std::as_const(assigned))
        m_leave.push_back({slot, m_now.value(slot)});
    if (m_varying.empty())
        return;
    for (const size_t k : before) {
        const int left = spread(m_now.value(m_steps[k].b));
        m_steps[k].a = left;
    }
    for (const int slot : m_varying)
        m_outputs.push_back(assigned.contains(slot) ? spread(m_now.value(slot)) : -1);
    m_result = Ref{true, spread(m_result)};
}

// Puts the steps in the order they are done in. Most need nothing from another
// point, and are done for all the points before the next step. Those that feed
// themselves from one point to the next, as a sum does (heard = heard + v), can
// only be done point by point: they go in the middle, from m_loop to m_loopEnd,
// with what they need before them and what needs them after.
void Plan::order() {
    std::vector<Step> first, left, last;
    for (const Step &step : m_steps)
        (step.lane ? left : first).push_back(step);
    // Moves those that can go to another list, and again while that lets more go.
    const auto move = [&](std::vector<Step> &to, const auto &canGo, const auto &gone) {
        for (size_t before = left.size() + 1; left.size() < before;) {
            before = left.size();
            std::vector<Step> kept;
            for (const Step &step : left)
                if (canGo(step)) {
                    to.push_back(step);
                    gone(step);
                } else {
                    kept.push_back(step);
                }
            left = std::move(kept);
        }
    };
    // What needs nothing that is still to be worked out.
    std::vector<char> known(size_t(m_lanes), 0);
    std::fill_n(known.begin(), m_varying.size(), 1);
    move(first,
         [&](const Step &step) {
             const std::array<int, 3> from = takes(step);
             return std::all_of(from.begin(), from.end(), [&](int lane) { return lane < 0 || known[size_t(lane)]; });
         },
         [&](const Step &step) { known[size_t(step.to)] = 1; });
    // What nothing still to be worked out needs, from the end back.
    std::vector<int> needed(size_t(m_lanes), 0);
    const auto count = [&](const Step &step, int by) {
        for (const int lane : takes(step))
            if (lane >= 0)
                needed[size_t(lane)] += by;
    };
    for (const Step &step : left)
        count(step, 1);
    std::reverse(left.begin(), left.end());
    move(last, [&](const Step &step) { return needed[size_t(step.to)] == 0; },
         [&](const Step &step) { count(step, -1); });
    m_loop = int(first.size());
    m_loopEnd = m_loop + int(left.size());
    m_steps = std::move(first);
    m_steps.insert(m_steps.end(), left.rbegin(), left.rend());
    m_steps.insert(m_steps.end(), last.rbegin(), last.rend());
}

Plan::Ref Plan::constant(double value) {
    m_constants.push_back(value);
    return Ref{false, int(m_constants.size()) - 1};
}

// The lane that holds this value for every point.
int Plan::spread(Ref ref) {
    if (ref.lane)
        return ref.at;
    if (const auto it = m_spread.constFind(ref.at); it != m_spread.constEnd())
        return *it;
    m_steps.push_back(Step{OpSpread, true, m_lanes, ref.at, -1, -1});
    m_spread.insert(ref.at, m_lanes);
    return m_lanes++;
}

// One more step, worked out once when nothing it takes differs from point to
// point. Each point has a random number of its own.
Plan::Ref Plan::step(int op, Ref a, Ref b, Ref c) {
    const bool lane = a.lane || b.lane || c.lane || (op == OpCall + int(FnRand) && !m_varying.empty());
    const auto from = [&](Ref ref) { return lane ? (ref.at < 0 ? -1 : spread(ref)) : qMax(ref.at, 0); };
    Step next{uint8_t(op), lane, -1, from(a), from(b), from(c)};
    next.to = lane ? m_lanes++ : constant(0).at;
    m_steps.push_back(next);
    return Ref{lane, next.to};
}

Plan::Ref Plan::node(const Program &program, int index) {
    if (index < 0)
        return {};
    const Program::Node &n = program.m_nodes[size_t(index)];
    if (n.kind == Program::Node::Number)
        return constant(n.number);
    if (n.kind == Program::Node::Variable) {
        if (const auto it = m_now.constFind(n.op); it != m_now.constEnd())
            return *it;
        const Ref value = constant(0);
        m_steps.push_back(Step{OpLoad, false, value.at, n.op, -1, -1});
        m_now.insert(n.op, value);
        return value;
    }
    if (n.kind == Program::Node::Call && n.op == FnChoose)
        return choice(program, n);
    const Ref a = node(program, n.a);
    Ref b = node(program, n.b);
    const Ref c = node(program, n.c);
    if (n.kind == Program::Node::Ternary)
        return step(OpSelect, a, b, c);
    if (n.kind != Program::Node::Call)
        return step(n.op, a, b);
    // The three functions that can go without an argument.
    const int fn = functions[n.op].id;
    if (const int op = operatorOf(fn); op >= 0)
        return step(op, a, b, c);
    if (fn == FnRand)
        return step(OpCall + int(FnRand), n.a < 0 ? constant(1) : a);
    if (fn == FnNoise && n.b < 0)
        b = constant(0);
    return step(OpCall + (fn == FnAtan && n.b >= 0 ? int(FnAtan2) : fn), a, b, c);
}

// choose(): its number is worked out once, and then compared with 1, 2 and so
// on: below 1 is the first, and past the end the last.
Plan::Ref Plan::choice(const Program &program, const Program::Node &chosen) {
    const Ref which = node(program, chosen.b);
    std::vector<Ref> values;
    for (int k = chosen.a; k >= 0; k = program.m_nodes[size_t(k)].a)
        values.push_back(node(program, program.m_nodes[size_t(k)].b));
    Ref result = values.back();
    for (size_t k = values.size() - 1; k-- > 0;)
        result = step(OpSelect, step(OpLt, which, constant(double(k + 1))), values[k], result);
    return result;
}

// The lanes a step takes from, -1 where it takes none.
std::array<int, 3> Plan::takes(const Step &step) {
    if (!step.lane || step.op == OpSpread)
        return {-1, -1, -1};
    if (step.op == OpBefore)
        return {step.a, -1, -1};
    return {step.a, step.b, step.c};
}

// For each lane the last step that takes from it: -1 for none, and past the
// end for what the plan hands back.
std::vector<int> Plan::lastUses() const {
    std::vector<int> last(size_t(m_lanes), -1);
    const auto use = [&last](int lane, size_t step) {
        if (lane >= 0)
            last[size_t(lane)] = int(step);
    };
    for (size_t s = 0; s < m_steps.size(); ++s)
        for (const int lane : takes(m_steps[s])) // the loop needs its lanes to its end
            use(lane, inLoop(int(s)) ? size_t(m_loopEnd) - 1 : s);
    for (const int lane : m_outputs)
        use(lane, m_steps.size());
    for (const auto &[slot, ref] : m_leave)
        use(ref.lane ? ref.at : -1, m_steps.size());
    use(m_result.at, m_steps.size());
    return last;
}

// A place for each lane, as few as they need, each free again after its last
// use, so that a long program's stay in the processor's cache. -1 for one of
// m_varying that is never read.
std::vector<int> Plan::places(int *used) const {
    const std::vector<int> last = lastUses();
    std::vector<int> place(size_t(m_lanes), -1), free;
    std::vector<std::vector<int>> done(m_steps.size() + 1); // the lanes whose last use each step is
    for (int lane = 0; lane < m_lanes; ++lane)
        if (last[size_t(lane)] >= 0)
            done[size_t(last[size_t(lane)])].push_back(lane);
    const auto take = [&](int lane) {
        if (free.empty())
            free.push_back((*used)++);
        place[size_t(lane)] = free.back();
        free.pop_back();
    };
    for (int lane = 0; lane < int(m_varying.size()); ++lane)
        if (last[size_t(lane)] >= 0)
            take(lane);
    const auto make = [&](const Step &step) {
        if (!step.lane)
            return;
        take(step.to);
        if (last[size_t(step.to)] < 0) // worked out and never read
            free.push_back(place[size_t(step.to)]);
    };
    for (int s = 0; s < int(m_steps.size()); ++s) {
        // The loop's all have theirs from its start: a step in it can take what
        // a later one left at the point before.
        if (s == m_loop)
            std::for_each(m_steps.begin() + m_loop, m_steps.begin() + m_loopEnd, make);
        if (!inLoop(s))
            make(m_steps[size_t(s)]);
        for (const int lane : done[size_t(s)])
            free.push_back(place[size_t(lane)]);
    }
    return place;
}

// Puts the lanes in their places.
void Plan::share() {
    int used = 0;
    const std::vector<int> place = places(&used);
    const auto move = [&place](int &lane) { lane = lane < 0 ? -1 : place[size_t(lane)]; };
    m_inputs.assign(place.begin(), place.begin() + int(m_varying.size()));
    for (Step &step : m_steps) {
        if (!step.lane)
            continue;
        const std::array<int, 3> from = takes(step);
        int *const at[3] = {&step.a, &step.b, &step.c};
        for (size_t k = 0; k < 3; ++k)
            if (from[k] >= 0)
                move(*at[k]);
        move(step.to);
    }
    for (int &lane : m_outputs)
        move(lane);
    for (auto &[slot, ref] : m_leave)
        if (ref.lane)
            move(ref.at);
    move(m_result.at);
    m_lanes = used;
}

namespace {
// The values a plan works in, kept from one run to the next.
std::vector<double> &workspace(int which, size_t size) {
    static thread_local std::vector<double> spaces[2];
    if (spaces[which].size() < size)
        spaces[which].resize(size);
    return spaces[which];
}
} // namespace

double Plan::run(std::vector<double> &values) const {
    double *const at = workspace(0, m_constants.size()).data();
    std::copy(m_constants.begin(), m_constants.end(), at);
    for (const Step &step : m_steps)
        single(step, values, at);
    for (const auto &[slot, ref] : m_leave)
        values[size_t(slot)] = at[ref.at];
    return m_result.at < 0 ? 0 : at[m_result.at];
}

void Plan::single(const Step &step, const std::vector<double> &values, double *at) const {
    if (step.op == OpLoad)
        at[step.to] = values[size_t(step.a)];
    else
        apply(step.op, Lanes<1>{at + step.to, at + step.a, at + step.b, at + step.c, 1});
}

void Plan::run(std::vector<double> &values, double *const *lanes, int count, double *result) const {
    double *const at = workspace(0, m_constants.size()).data();
    double *const places = workspace(1, size_t(m_lanes) * Most).data();
    std::copy(m_constants.begin(), m_constants.end(), at);
    const auto lane = [places](int k) { return places + size_t(k) * Most; };
    const size_t bytes = size_t(count) * sizeof(double);
    for (size_t k = 0; k < m_inputs.size(); ++k)
        if (m_inputs[k] >= 0)
            memcpy(lane(m_inputs[k]), lanes[k], bytes);
    // One step, for the points from one up to another.
    const auto work = [&](const Step &step, int from, int until) {
        const auto start = [&](int k) { return k < 0 ? nullptr : lane(k) + from; };
        if (!step.lane) {
            single(step, values, at);
        } else if (step.op == OpSpread) {
            std::fill(start(step.to), lane(step.to) + until, at[step.a]);
        } else if (step.op == OpBefore) {
            for (int k = from; k < until; ++k)
                lane(step.to)[k] = k > 0 ? lane(step.a)[k - 1] : values[size_t(step.b)];
        } else {
            apply(step.op, Lanes<0>{start(step.to), start(step.a), start(step.b), start(step.c), until - from});
        }
    };
    const auto steps = [&](int first, int end, int from, int until) {
        for (int s = first; s < end; ++s)
            work(m_steps[size_t(s)], from, until);
    };
    steps(0, m_loop, 0, count);
    for (int k = 0; k < count && m_loop < m_loopEnd; ++k)
        steps(m_loop, m_loopEnd, k, k + 1);
    steps(m_loopEnd, int(m_steps.size()), 0, count);
    for (size_t k = 0; k < m_outputs.size(); ++k) {
        if (m_outputs[k] >= 0)
            memcpy(lanes[k], lane(m_outputs[k]), bytes);
        values[size_t(m_varying[k])] = lanes[k][count - 1];
    }
    for (const auto &[slot, ref] : m_leave)
        values[size_t(slot)] = ref.lane ? lane(ref.at)[count - 1] : at[ref.at];
    if (result)
        memcpy(result, lane(m_result.at), bytes);
}

// --------------------------------------------------------------------- GLSL

QString Program::glslNode(int index, const GlslScope &scope, const Vars &vars, int *randCalls) const {
    const Node &node = m_nodes[index];
    auto sub = [&](int child) { return glslNode(child, scope, vars, randCalls); };
    switch (node.kind) {
    case Node::Number:
        return glslNumber(node.number);
    case Node::Variable:
        return scope.ref(vars.name(node.op), vars);
    case Node::Unary:
        return node.op == OpNeg ? "(-" + sub(node.a) + ")" : "float(" + sub(node.a) + "==0.0)";
    case Node::Ternary:
        return "((" + sub(node.a) + ")!=0.0?(" + sub(node.b) + "):(" + sub(node.c) + "))";
    case Node::Binary: {
        const QString a = sub(node.a), b = sub(node.b);
        switch (node.op) {
        case OpAdd: return "(" + a + "+" + b + ")";
        case OpSub: return "(" + a + "-" + b + ")";
        case OpMul: return "(" + a + "*" + b + ")";
        case OpDiv: return "f_div(" + a + "," + b + ")";
        case OpMod: return "f_mod(" + a + "," + b + ")";
        case OpPow: return "f_pow(" + a + "," + b + ")";
        case OpLt: return "float(" + a + "<" + b + ")";
        case OpGt: return "float(" + a + ">" + b + ")";
        case OpLe: return "float(" + a + "<=" + b + ")";
        case OpGe: return "float(" + a + ">=" + b + ")";
        case OpEq: return "float(" + a + "==" + b + ")";
        case OpNe: return "float(" + a + "!=" + b + ")";
        case OpAnd: return "float(" + a + "!=0.0&&" + b + "!=0.0)";
        case OpOr: return "float(" + a + "!=0.0||" + b + "!=0.0)";
        }
        return "0.0";
    }
    case Node::Call: {
        const FnInfo &fn = functions[node.op];
        const int argc = int(node.number);
        if (fn.id == FnChoose)
            return QString("float[%1](%2)[int(clamp(%3,0.0,%4.0))]")
                .arg(argc - 1).arg(sub(node.a), sub(node.b)).arg(argc - 2);
        const QString a = argc > 0 ? sub(node.a) : QString();
        const QString b = argc > 1 ? sub(node.b) : QString();
        const QString c = argc > 2 ? sub(node.c) : QString();
        if (fn.id == FnRand) // Each call site gets its own stream.
            return QString("(f_rand(%1.0)*%2)").arg((*randCalls)++).arg(argc ? a : QString("1.0"));
        if (fn.id == FnNoise)
            return "f_noise(vec2(" + a + "," + (argc > 1 ? b : QString("0.0")) + "))";
        if (fn.id == FnAtan && argc == 2)
            return "f_atan2(" + a + "," + b + ")";
        QString text = QLatin1String(fn.glsl);
        text.replace("%1", a);
        text.replace("%2", b);
        text.replace("%3", c);
        return text;
    }
    case Node::Item:
        return node.a < 0 ? sub(node.b) : sub(node.b) + "," + sub(node.a);
    }
    return "0.0";
}

QString Program::glsl(GlslScope &scope, const Vars &vars) const {
    QString code;
    int randCalls = 0;
    for (const auto &statement : m_statements) {
        if (statement.target < 0)
            continue;
        const QString name = vars.name(statement.target);
        // The right side is emitted first, so `q = q * 2` reads the frame's
        // q before the local of the same name exists.
        const QString value = glslNode(statement.root, scope, vars, &randCalls);
        if (scope.locals.contains(name)) {
            code += QString("  %1 = %2;\n").arg(scope.locals.value(name), value);
        } else {
            scope.predeclare(name);
            code += QString("  float %1 = %2;\n").arg(scope.locals.value(name), value);
        }
    }
    return code;
}

QString glslPrelude() {
    return QStringLiteral(R"(
float f_sqr(float x) { return x * x; }
float f_div(float a, float b) { return abs(b) < 1e-9 ? 0.0 : a / b; }
float f_mod(float a, float b) { return abs(b) < 1e-9 ? 0.0 : a - b * floor(a / b); }
float f_pow(float a, float b) {
  if (a == 0.0) return b == 0.0 ? 1.0 : 0.0;
  float r = pow(abs(a), b);
  return (a < 0.0 && mod(abs(b), 2.0) == 1.0) ? -r : r;
}
float f_log(float x) { return log(max(abs(x), 1e-9)); }
float f_atan2(float y, float x) { return (x == 0.0 && y == 0.0) ? 0.0 : atan(y, x); }
float f_clamp(float x, float a, float b) { return min(max(x, min(a, b)), max(a, b)); }
float f_smoothstep(float a, float b, float x) {
  if (a == b) return float(x >= a);
  float t = clamp((x - a) / (b - a), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}
// Half a step on, as the first of the 256 colors is at 0 and not half a step in.
vec3 f_palette(float t) { return texture(u_palette, vec2(t + 0.5 / 256.0, 0.5)).rgb; }
float f_tri(float x) { return abs(fract(x) * 2.0 - 1.0); }
float f_hash(vec2 p) {
  vec3 q = fract(vec3(p.xyx) * 0.1031);
  q += dot(q, q.yzx + 33.33);
  return fract((q.x + q.y) * q.z);
}
float f_noise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(f_hash(i), f_hash(i + vec2(1.0, 0.0)), f.x),
             mix(f_hash(i + vec2(0.0, 1.0)), f_hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
float f_rand(float stream) { return f_hash(gl_FragCoord.xy + vec2(u_seed * 61.7 + stream * 17.3, u_seed * 23.1)); }
)");
}

void colorAt(Colors colors, double t, float out[3]) {
    if (!colors) {
        out[0] = out[1] = out[2] = 1;
        return;
    }
    const double position = (t - std::floor(t)) * 256.0;
    const int index = int(position) & 255;
    const float f = float(position - int(position));
    const float *a = colors[index], *b = colors[(index + 1) & 255];
    for (int c = 0; c < 3; ++c)
        out[c] = a[c] + (b[c] - a[c]) * f;
}

void usePalette(Colors colors) { palette = colors; }

double noise(double x, double y) {
    const double fx = floorOf(x), fy = floorOf(y);
    double tx = x - fx, ty = y - fy;
    tx = tx * tx * (3 - 2 * tx);
    ty = ty * ty * (3 - 2 * ty);
    const float ix = float(fx), iy = float(fy);
    const double a = latticeHash(ix, iy), b = latticeHash(ix + 1, iy);
    const double c = latticeHash(ix, iy + 1), d = latticeHash(ix + 1, iy + 1);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}

} // namespace expr
