#pragma once

#include <QByteArray>
#include <vector>

// The engine's shaders, which it writes as GLSL while it runs, in Metal's
// language. Nothing is parsed: both languages are C with vectors, and the
// engine uses little of GLSL, so its text goes over word for word, inside a
// struct whose members are what GLSL has as globals. Around it go GLSL's own
// names for Metal's types and functions. Only the declarations of uniforms,
// inputs and outputs are read, as Metal has those as arguments.
struct MetalShader {
    struct Uniform {
        QByteArray name;
        int at = 0, bytes = 0; // its place in the buffer the shader is given
    };
    QByteArray text; // one function, "shader"
    std::vector<Uniform> uniforms;
    int uniformBytes = 0;
    std::vector<QByteArray> samplers; // texture and sampler 0, 1, 2...
    bool vertices = false;            // reads them from a buffer
    QByteArray error;                 // what it doesn't know, or empty

    static MetalShader fromGlsl(const QByteArray &glsl, bool vertex);
};
