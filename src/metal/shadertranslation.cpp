#include "shadertranslation.h"

#include <QRegularExpression>
#include <QString>
#include <algorithm>

namespace {

// What GLSL calls by other names. A sampler is a texture and how it is read,
// which Metal keeps apart.
const char *const Prelude = R"(#include <metal_stdlib>
using namespace metal;
typedef float2 vec2;
typedef float3 vec3;
typedef float4 vec4;
struct sampler2D {
  texture2d<float> pixels;
  sampler how;
};
static inline vec4 texture(sampler2D from, vec2 at) { return from.pixels.sample(from.how, at); }
static inline float atan(float y, float x) { return atan2(y, x); }
static inline float mod(float a, float b) { return a - b * floor(a / b); }
static inline vec2 mod(vec2 a, float b) { return a - b * floor(a / b); }
static inline vec3 mod(vec3 a, float b) { return a - b * floor(a / b); }
#define discard discard_fragment()
// Metal's own may miss a power of two by a hair. The feedback pass rounds to
// steps of such a power for the buffer to hold them exactly, and the card
// cuts off what is short of one: every frame would lose a step.
static inline vec3 whole_exp2(vec3 power) {
  vec3 whole = floor(power), rest = power - whole;
  return ldexp(select(exp2(rest), vec3(1.0), rest == 0.0), int3(whole));
}
#define exp2 whole_exp2
)";

struct Type {
    const char *name;
    int bytes, aligned; // as Metal lays out a struct
};
const Type Types[] = {{"float", 4, 4}, {"int", 4, 4}, {"vec2", 8, 8}, {"vec3", 16, 16}, {"vec4", 16, 16}};

} // namespace

MetalShader MetalShader::fromGlsl(const QByteArray &glsl, bool vertex) {
    static const QRegularExpression comments("//[^\n]*|/\\*.*?\\*/", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression directives("^\\s*(#version|precision)[^\n]*$", QRegularExpression::MultilineOption);
    // A declaration ends in a semicolon with no bracket on the way, which a
    // function's parameters don't.
    static const QRegularExpression declarations(
        "(?:layout\\s*\\(\\s*location\\s*=\\s*(\\d+)\\s*\\)\\s*)?\\b(uniform|in|out)\\s+(\\w+)\\s+([^;(){}]+);");
    static const QRegularExpression one("^(\\w+)(?:\\s*\\[\\s*(\\d+)\\s*\\])?$");
    static const QRegularExpression written("\\b(?:in)?out\\s+(\\w+)\\s+(\\w+)");
    static const QRegularExpression entry("\\bvoid\\s+main\\s*\\(\\s*\\)");

    MetalShader made;
    const auto unknown = [&made](const QString &what) { made.error = ("Not translated to Metal: " + what).toUtf8(); };
    QString body = QString::fromUtf8(glsl).remove(comments).remove(directives);

    // The struct's members and how each is set, and the arguments they come
    // from.
    QString members, given, uniforms, inputs, outputs, arguments, result;
    const auto member = [&](const QString &type, const QString &name, const QString &value) {
        members += "  " + type + " " + name + ";\n";
        if (!value.isEmpty())
            given += (given.isEmpty() ? " : " : ", ") + name + "(" + value + ")";
    };
    int at = 0, widest = 4;
    for (const QRegularExpressionMatch &match : declarations.globalMatch(body)) {
        const QString location = match.captured(1), kind = match.captured(2), type = match.captured(3);
        for (const QString &part : match.captured(4).split(',')) {
            const QRegularExpressionMatch declared = one.match(part.trimmed());
            const QString name = declared.captured(1), count = declared.captured(2);
            const auto known = std::find_if(std::begin(Types), std::end(Types), [&](const Type &t) { return type == t.name; });
            if (kind == "uniform" && type == "sampler2D" && declared.hasMatch() && count.isEmpty()) {
                const QString number = QString::number(made.samplers.size());
                member("sampler2D", name, "sampler2D{t" + number + ", s" + number + "}");
                arguments += QString(", texture2d<float> t%1 [[texture(%1)]], sampler s%1 [[sampler(%1)]]").arg(number);
                made.samplers.push_back(name.toLatin1());
            } else if (!declared.hasMatch() || known == std::end(Types) || (!count.isEmpty() && kind != "uniform")) {
                unknown(match.captured(0));
            } else if (kind == "uniform") {
                // An array is read where it is: copied for every pixel it would
                // be a table of its own in each.
                at = (at + known->aligned - 1) / known->aligned * known->aligned;
                const int bytes = known->bytes * std::max(1, count.toInt());
                made.uniforms.push_back({name.toLatin1(), at, bytes});
                at += bytes;
                widest = std::max(widest, known->aligned);
                uniforms += "  " + type + " " + part.trimmed() + ";\n";
                member(count.isEmpty() ? type : "constant " + type + " *", name, "uniforms." + name);
            } else if (kind == "in") {
                inputs += "  " + type + " " + name +
                          (vertex ? " [[attribute(" + location + ")]];\n" : " [[user(" + name + ")]];\n");
                made.vertices = made.vertices || vertex;
                member(type, name, "in." + name);
            } else {
                outputs += "  " + type + " " + name + " [[user(" + name + ")]];\n";
                member(type, name, {});
                result += vertex ? "  out." + name + " = run." + name + ";\n" : "  return run." + name + ";\n";
            }
        }
    }
    made.uniformBytes = (at + widest - 1) / widest * widest;
    body.remove(declarations).replace(written, "thread \\1 &\\2").replace(entry, "void run_main()");

    QString text = QString::fromLatin1(Prelude) + "struct Uniforms {\n" + uniforms + "};\nstruct In {\n" +
                   (vertex ? "" : "  float4 at [[position]];\n") + inputs + "};\n";
    if (vertex) {
        member("int", "gl_VertexID", "int(id)");
        member("vec4", "gl_Position", {});
        // OpenGL's first row of pixels is the bottom one and Metal's the top.
        // Drawn upside down here, every picture lies in memory as OpenGL has
        // it, and what the shaders say of up, down and rows holds.
        text += "struct Out {\n  float4 at [[position]];\n" + outputs + "};\n";
        result = "  Out out;\n" + result +
                 "  out.at = run.gl_Position * float4(1.0, -1.0, 1.0, 1.0);\n  return out;\n";
    } else {
        member("vec4", "gl_FragCoord", "in.at");
    }
    const QString takes = QString(made.vertices || !vertex ? "In in [[stage_in]]" : "") +
                          (vertex ? QString(made.vertices ? ", " : "") + "uint id [[vertex_id]]" : QString()) +
                          (made.uniforms.empty() ? "" : ", constant Uniforms &uniforms [[buffer(0)]]") + arguments;
    static const QRegularExpression attributes("\\s*\\[\\[[^\\]]*\\]\\]");
    const QString passed = QString(takes).remove(attributes);
    static const QRegularExpression types("(?:constant Uniforms &|texture2d<float> |sampler |uint |In )");
    text += "struct Shader {\n" + members + "  Shader(" + passed + ")" + given + " {}\n" + body + "};\n" +
            (vertex ? "vertex Out" : "fragment float4") + " shader(" + takes + ") {\n  Shader run(" +
            QString(passed).remove(types) + ");\n  run.run_main();\n" + result + "}\n";
    made.text = text.toUtf8();
    return made;
}
