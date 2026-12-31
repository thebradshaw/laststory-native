// Host test for the same GX generator and fullscreen shaders used in the APK.
// Run with EGL_PLATFORM=surfaceless on headless Mesa, passing runtime/video.cpp.
#include "probe_triangle.h"
#include "edges.h"
#include "fsr1.h"
#include "video.h"
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>

void gx_uber_gen(std::string&, std::string&);
void test_adapter();
void test_pixel_trace();
void test_color();

namespace {
void check(const char* name, const std::string& vs, const std::string& fs) {
    std::printf("%s\n", name);
    if (auto error = tls_probe::check_program(vs, fs); !error.empty()) throw std::runtime_error(error);
}

void test_shaders(const std::string& video) {
    // Read the embedded literals directly to catch changes to the runtime.
    auto literal = [&](const std::string& name) {
        const std::string marker = name + " = R\"(";
        const auto pos = video.find(marker);
        if (pos == std::string::npos) throw std::runtime_error("Missing " + name);
        const auto start = pos + marker.size();
        return video.substr(start, video.find(")\";", start) - start);
    };
    std::string vs = literal("FULLSCREEN_VS"), fs;
    check("EFB copy", vs, literal("COPY_FS"));
    check("Flash fix", vs, literal("FIX_FS"));
    check("Edge smoothing", vs, EDGES_FS);
    check("FSR EASU", vs, FSR_EASU_FS);
    check("FSR RCAS", vs, FSR_RCAS_FS);

    std::puts("GX color and depth readback");
    if (auto error = tls_probe_triangle(); !error.empty()) throw std::runtime_error(error);
    uint32_t bp[256] = {}, xf[0x1058] = {};
    bp[0xF3] = 0x3F0000;
    xf[0x1009] = 2;
    xf[0x100E] = 0x686;
    xf[0x1012] = 1;
    xf[0x103F] = 8;
    bp[0] = 8 | (15 << 10) | (4 << 16); // 8 texgens, 16 TEV stages, 4 indirect
    bp[0x42] = 1 << 8;
    bp[0xF1] = 5 << 21;
    bp[0xE8] = 1 << 10;
    for (unsigned i = 0; i < 8; ++i) {
        xf[0x1040 + i] = ((i + 5) << 7) | 2;
        bp[0x28 + i] = (0x40 | i | i << 3) * 0x1001;
    }
    for (unsigned i = 0; i < 16; ++i) {
        bp[0x10 + i] = 0x2F0 | (i & 3);
        bp[0xC0 + 2 * i] = 0x88AF0;
        bp[0xC1 + 2 * i] = 0x89400;
    }
    gx_shader_gen(bp, xf, VTX_COL1, vs, fs);
    check("GX textured, indirect, lights, fog, destination alpha", vs, fs);
    gx_uber_gen(vs, fs);
    check("GX stand-in", vs, fs);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Pass the path to patched runtime/video.cpp");
    std::ifstream file(argv[1]);
    if (!file) throw std::runtime_error("Cannot open video.cpp");
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    EGLConfig cfg;
    EGLint count = 0;
    if (!eglInitialize(d, nullptr, nullptr) || !eglChooseConfig(d, attrs, &cfg, 1, &count) || !count)
        throw std::runtime_error("No EGL config. On headless Mesa try EGL_PLATFORM=surfaceless");
    EGLSurface surf = eglCreatePbufferSurface(d, cfg, size);
    EGLContext ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, version);
    if (!ctx || !surf || !eglMakeCurrent(d, surf, surf, ctx))
        throw std::runtime_error("Cannot create an OpenGL ES 3.2 context");
    std::printf("%s / %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    test_shaders(std::string(std::istreambuf_iterator<char>(file), {}));
    test_color();
    test_pixel_trace();
    test_adapter();
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, ctx);
    eglDestroySurface(d, surf);
    eglTerminate(d);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
