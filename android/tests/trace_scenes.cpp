// Surfaceless GLES test. The fixture imitates the presenter's current
// game texture, pack state and separate window. No Android or disc needed.
#include "trace_scenes.h"
#include <EGL/egl.h>
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace std::chrono_literals;
using Time = std::chrono::steady_clock::time_point;
namespace {
unsigned reads = 0, maps = 0, polls = 0;
bool busy = false, fail = false;
constexpr unsigned file_size = 11'526'464, stride = 57'632;
unsigned expected_scale = 1;
constexpr uint64_t session = 0x1122334455667788ULL;
constexpr auto start = Time{} + 1000s;
GLuint source, draw, color, pack;

void state() {
    auto check = [](GLenum name, GLint expected) {
        GLint value;
        glGetIntegerv(name, &value);
        assert(value == expected);
    };
    check(GL_READ_FRAMEBUFFER_BINDING, source);
    check(GL_DRAW_FRAMEBUFFER_BINDING, draw);
    check(GL_RENDERBUFFER_BINDING, color);
    check(GL_PIXEL_PACK_BUFFER_BINDING, pack);
    check(GL_PACK_ALIGNMENT, 8);
    check(GL_PACK_ROW_LENGTH, 236);
    check(GL_PACK_SKIP_PIXELS, 4);
    check(GL_PACK_SKIP_ROWS, 2);
    assert(glIsEnabled(GL_SCISSOR_TEST));
    assert(glGetError() == GL_NO_ERROR);
}

uint64_t field(int fd, unsigned offset) {
    uint64_t result;
    assert(pread(fd, &result, 8, offset) == 8);
    return result;
}

void record(int fd, unsigned seq, uint64_t id, Time time, uint32_t flags) {
    const auto width = 160 * expected_scale, height = 90 * expected_scale;
    const auto expected_stride = 32 + width * height * 4;
    const auto offset = 64 + ((seq - 1) % 200) * expected_stride;
    assert(field(fd, 12) == width + (uint64_t(height) << 32));
    assert(field(fd, 24) == 200 + (uint64_t(expected_stride) << 32));
    assert(field(fd, offset) == seq);
    assert(field(fd, offset+8) == id);
    assert(field(fd, offset+16) == uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count()));
    assert(field(fd, offset+24) == flags);
    std::vector<uint32_t> pixels(width * height);
    const ssize_t bytes = pixels.size() * sizeof(uint32_t);
    assert(pread(fd, pixels.data(), bytes, offset+32) == bytes);
    // Top half blue, bottom half yellow. The game's source already has
    // top row first, unlike a direct read of the Android window.
    for (unsigned i=0; i<pixels.size(); ++i)
        assert(pixels[i] == (i < pixels.size()/2 ? 0xffff0000U : 0xff00ffffU));
}
} // namespace

extern "C" {
GLenum __real_glClientWaitSync(GLsync, GLbitfield, GLuint64);
GLenum __wrap_glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 time) {
    assert(!flags && !time);
    ++polls;
    if (busy) return GL_TIMEOUT_EXPIRED;
    return __real_glClientWaitSync(sync, flags, time);
}
void* __real_glMapBufferRange(GLenum, GLintptr, GLsizeiptr, GLbitfield);
void* __wrap_glMapBufferRange(GLenum target, GLintptr off, GLsizeiptr n, GLbitfield flags) {
    assert(!busy && target == GL_PIXEL_PACK_BUFFER && flags == GL_MAP_READ_BIT
           && n == 57600 * expected_scale * expected_scale);
    ++maps;
    return fail ? nullptr : __real_glMapBufferRange(target, off, n, flags);
}
void __real_glReadPixels(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
void __wrap_glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void* out) {
    GLint pbo;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pbo);
    assert(pbo && GLuint(pbo) != pack && out == nullptr
           && w == 160 * int(expected_scale) && h == 90 * int(expected_scale));
    ++reads;
    __real_glReadPixels(x, y, w, h, fmt, type, out);
}
void __real_glFinish();
void __wrap_glFinish() { assert(false && "capture must never force GPU completion"); }
} // extern "C"

int main(int argc, char** argv) {
    assert(argc == 2);
    auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(display, nullptr, nullptr));
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                            EGL_RED_SIZE,8, EGL_GREEN_SIZE,8, EGL_BLUE_SIZE,8, EGL_ALPHA_SIZE,8, EGL_NONE};
    EGLConfig config;
    EGLint n;
    assert(eglChooseConfig(display, attrs, &config, 1, &n) && n);
    const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    auto context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    const EGLint size[] = {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
    auto window = eglCreatePbufferSurface(display, config, size);
    assert(context && window && eglMakeCurrent(display, window, window, context));

    TlsTraceScenes scenes;
    // A disabled trace must leave even unrelated GL error state alone.
    glEnable(GL_INVALID_ENUM);
    scenes.burst(start);
    assert(!scenes.capture(16, 16, 1, start, false, true));
    scenes.close();
    assert(glGetError() == GL_INVALID_ENUM && reads == 0 && maps == 0 && polls == 0);
    assert(!scenes.open(nullptr, session));

    glGenFramebuffers(1, &source);
    glGenFramebuffers(1, &draw);
    glGenRenderbuffers(1, &color);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 16, 16);
    glBindFramebuffer(GL_FRAMEBUFFER, draw);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    glClearColor(1,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, source);
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    constexpr int w = 1920, h = 1344;
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    glClearColor(0,0,1,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0,h/2,w,h/2);
    glClearColor(1,1,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(1,1,2,2);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    glGenBuffers(1, &pack);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    glPixelStorei(GL_PACK_ROW_LENGTH, 236);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 4);
    glPixelStorei(GL_PACK_SKIP_ROWS, 2);

    assert(scenes.open(argv[1], session));
    state();
    auto path = std::string(argv[1]) + "/scenes.bin";
    const int fd = open(path.c_str(), O_RDONLY);
    assert(fd >= 0 && lseek(fd, 0, SEEK_END) == file_size);
    char magic[8];
    assert(pread(fd, magic, 8, 0) == 8 && !memcmp(magic, "TLSSC015", 8));
    assert(field(fd, 32) == session);
    assert(field(fd, 64) == 0);
    assert(scenes.capture(w,h,101,start,true,false));
    state();
    assert(maps == 0);
    __real_glFinish(); // test fixture only
    assert(!scenes.capture(w,h,102,start+299ms,false,true));
    state();
    record(fd,1,101,start,1);
    // Delayed GPU. Fill every PBO, then skip new work. No mapping.
    busy = true;
    for (int i=1; i<=5; ++i) assert(scenes.capture(w,h,102+i,start+i*300ms,false,true) == (i<=3));
    assert(reads == 4 && maps == 1);
    busy = false;
    __real_glFinish();
    for (int i=1; i<=3; ++i) {
        assert(!scenes.capture(w,h,108+i,start+1500ms+i*1ms,false,true));
        record(fd,1+i,102+i,start+i*300ms,2);
    }
    state();
    // A marked moment captures consecutive images for up to a second.
    scenes.burst(start+2s);
    for (int i=0; i<61; ++i) {
        assert(scenes.capture(w,h,200+i,start+2s+i*16ms,i%2,true) == (i<60));
        __real_glFinish();
    }
    record(fd,5,200,start+2s,6);
    record(fd,64,259,start+2s+944ms,7);
    assert(!scenes.capture(w,h,261,start+3s,false,true));
    assert(reads == 64 && maps == 64);
    scenes.close();
    state();

    // Pause and resume retain session history. Write past ring wrap.
    assert(scenes.open(argv[1], session));
    for (int i=0; i<150; ++i) {
        assert(scenes.capture(w,h,300+i,start+4s+i*300ms,false,true));
        __real_glFinish();
    }
    assert(!scenes.capture(w,h,451,start+4s+149*300ms+1ms,false,true));
    record(fd,214,449,start+4s+149*300ms,2);
    record(fd,15,210,start+2s+10*16ms,6);
    assert(lseek(fd, 0, SEEK_END) == file_size);
    state();
    // A failed map disables this optional feature without breaking blits.
    assert(scenes.capture(w,h,452,start+50s,false,true));
    __real_glFinish();
    fail = true;
    assert(!scenes.capture(w,h,453,start+51s,false,true));
    assert(!scenes.capture(w,h,454,start+52s,false,true));
    state();
    scenes.close();
    assert(scenes.open(argv[1], session+1));
    assert(field(fd,32) == session+1);
    for (unsigned i=0; i<200; ++i) assert(!field(fd,64+i*stride));
    // If only the window is available, decline capture.
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
    assert(!scenes.capture(w,h,455,start+53s,false,true));
    scenes.close();

    // Rolling capture keeps a full-rate history, then only 30 pictures
    // after the first mark, even when the panel is faster than 60 Hz.
    glBindFramebuffer(GL_READ_FRAMEBUFFER,source);
    fail = false;
    expected_scale = 2;
    assert(scenes.open(argv[1], session+2, true));
    assert(lseek(fd, 0, SEEK_END) == 46'086'464);
    const auto mark = start + 60s;
    for (int i=0; i<220; ++i) {
        assert(scenes.capture(w,h,500+i,mark-(220-i)*16ms,i%2,true));
        __real_glFinish();
    }
    scenes.burst(mark);
    for (int i=0; i<30; ++i) {
        if (i == 8) scenes.burst(mark+64ms);  // must not extend the clip
        assert(scenes.capture(w,h,800+i,mark+i*8ms,i%2,false));
        __real_glFinish();
    }
    assert(!scenes.capture(w,h,830,mark+240ms,false,false));
    record(fd,51,550,mark-170*16ms,10);
    record(fd,220,719,mark-16ms,11);
    record(fd,221,800,mark,12);
    record(fd,250,829,mark+232ms,13);
    const unsigned saved_reads = reads, saved_polls = polls;
    scenes.close();
    TlsTraceScenes resumed;
    assert(resumed.open(argv[1], session+2, true));
    resumed.burst(mark+300ms);
    assert(!resumed.capture(w,h,831,mark+300ms,false,false));
    assert(!resumed.capture(w,h,832,mark+1s,false,false));
    assert(reads == saved_reads && polls == saved_polls);
    record(fd,51,550,mark-170*16ms,10);
    resumed.close();
    state();

    // A new session gets a new ring. With the GPU busy, the time limit
    // ends submissions, but completed samples can still drain afterwards.
    assert(scenes.open(argv[1], session+3, true));
    assert(!field(fd,64));
    const auto slow = mark + 2s;
    scenes.burst(slow);
    busy = true;
    for (int i=0; i<4; ++i)
        assert(scenes.capture(w,h,900+i,slow+i*100ms,false,true) == (i<3));
    scenes.burst(slow+400ms);
    assert(!scenes.capture(w,h,905,slow+500ms,false,true));
    assert(!field(fd,64));
    busy = false;
    __real_glFinish();
    assert(!scenes.capture(w,h,906,slow+501ms,false,true));
    record(fd,1,900,slow,14);
    record(fd,3,902,slow+200ms,14);
    assert(reads == saved_reads + 3);
    scenes.close();
    assert(resumed.open(argv[1], session+3, true));
    resumed.burst(slow+600ms);
    assert(!resumed.capture(w,h,907,slow+600ms,false,true));
    resumed.close();
    expected_scale = 1;
    assert(resumed.open(argv[1], session+4));
    assert(lseek(fd, 0, SEEK_END) == file_size);
    assert(!field(fd, 64));
    resumed.close();
    state();
    close(fd);
    assert(glGetError()==GL_NO_ERROR);
    assert(eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    assert(eglDestroySurface(display,window) && eglDestroyContext(display,context));
    assert(eglTerminate(display));
    std::puts("PASS   3x game thumbnails, orientation, GL state, busy PBOs, 160x90 burst, 320x180 rolling clip, ring wrap, resume and session isolation");
}
