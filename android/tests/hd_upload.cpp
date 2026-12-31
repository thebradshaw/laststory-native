// Test the mobile renderer's upload loop with real ES storage and pixel readback.
#include "gles.h"
#include "hdtex.h"
#include "texture_stats.h"
#include <EGL/egl.h>
#include <cassert>
#include <cstdio>
#include <deque>

std::deque<HdPicture> pending;
std::vector<int> forgotten;
std::vector<GLuint> hd_names(4);
std::vector<uint32_t> hd_last(4), hd_size(4);
GLuint unit_tex[8]{};
uint64_t hd_used = 0, hd_budget = 6u << 20;
struct { uint64_t frames; } cnt;
int failures = 0;

void rt_log(const char*, ...) { ++failures; }
void hdtex_forget(int i) { forgotten.push_back(i); }
bool hdtex_take(HdPicture& p) {
    if (pending.empty()) return false;
    p = std::move(pending.front());
    pending.pop_front();
    return true;
}
#include "hd_upload.inc"

void enqueue(int index, int w) {
    HdPicture p;
    p.index = index;
    p.w = p.h = w;
    p.gl_format = GL_RGBA8;
    for (; w; w /= 2) {
        p.at.push_back(p.data.size());
        p.data.resize(p.data.size() + p.bytes(p.levels), uint8_t(53 + p.levels));
        ++p.levels;
    }
    pending.push_back(std::move(p));
}

void test() {
    GLuint original;
    glGenTextures(1, &original);
    glBindTexture(GL_TEXTURE_2D, original);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 8, 8);
    assert(glGetError() == GL_NO_ERROR);
    enqueue(0, 1024);
    hd_upload();
    assert(!hd_names[0] && !hd_used && tls_trace::textures.uploaded == (4u << 20));
    hd_upload();
    assert(hd_names[0] && hd_used <= hd_budget && hd_used == tls_trace::textures.uploaded);
    for (int l = 0; l < 11; ++l) {
        int w = 1024 >> l;
        std::vector<uint8_t> readback(w * w * 4);
        glGetTextureImage(hd_names[0], l, GL_RGBA, GL_UNSIGNED_BYTE, readback.size(), readback.data());
        assert(glGetError() == GL_NO_ERROR);
        for (uint8_t c : readback) assert(c == 53 + l);
    }
    // Refuse to evict an active texture, then allow it once idle.
    unit_tex[3] = hd_names[0];
    glBindTextureUnit(3, unit_tex[3]);
    enqueue(1, 512);
    cnt.frames = 1;
    hd_upload();
    assert(!hd_names[1] && hd_names[0] && forgotten.empty() && hd_used <= hd_budget);
    cnt.frames = 40;
    hd_upload();
    assert(hd_names[1] && !hd_names[0] && forgotten == std::vector<int>{0});
    assert(!unit_tex[3] && hd_used == hd_size[1] && hd_used <= hd_budget);
    // A deliberately invalid storage request must never replace the game texture.
    enqueue(2, 4);
    pending.back().levels = 0;
    hd_upload();
    assert(failures == 1 && !hd_names[2] && hd_used == hd_size[1]);
    enqueue(3, 4);
    hd_upload();
    assert(hd_names[3] && hd_used == hd_size[1] + hd_size[3]);
    GLint bound = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    assert(glGetError() == GL_NO_ERROR && GLuint(bound) == original);
    glDeleteTextures(hd_names.size(), hd_names.data());
    glDeleteTextures(1, &original);
}

int main(int argc, char**) {
    auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(display, nullptr, nullptr));
    const EGLint config[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE };
    EGLConfig choice;
    EGLint count;
    assert(eglChooseConfig(display, config, &choice, 1, &count) && count);
    const EGLint version[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    auto context = eglCreateContext(display, choice, EGL_NO_CONTEXT, version);
    const EGLint size[] = { EGL_WIDTH, 8, EGL_HEIGHT, 8, EGL_NONE };
    auto surface = eglCreatePbufferSurface(display, choice, size);
    assert(eglMakeCurrent(display, surface, surface, context));
    std::printf("%s, %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    tls_gles_stream(argc > 1);
    tls_gles_unpack_start();
    test();
    tls_gles_unpack_stop();
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(display, surface);
    eglDestroyContext(display, context);
    eglTerminate(display);
}
