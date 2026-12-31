// From the repository root with GLES headers installed:
// c++ -std=c++20 -Iandroid/native android/tests/gpu_queue.cpp -o /tmp/gpu-queue && /tmp/gpu-queue
// No GL library or device required. Only the three calls below are provided.
#include "gpu_queue.h"
#include "texture_stats.h"
#include <cstdio>
#include <stdexcept>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

struct __GLsync { unsigned serial; bool live; };
namespace {
__GLsync pool[4]{};
unsigned serial = 0, done = 0, live = 0, waits = 0;
bool fail_fence = false, fail_wait = false;
}

extern "C" GLsync GL_APIENTRY glFenceSync(GLenum condition, GLbitfield flags) {
    CHECK(condition == GL_SYNC_GPU_COMMANDS_COMPLETE && flags == 0);
    if (fail_fence) return nullptr;
    for (auto& f : pool) {
        if (f.live) continue;
        f = {++serial, true};
        ++live;
        return &f;
    }
    throw std::runtime_error("More than four outstanding markers");
}

extern "C" GLenum GL_APIENTRY glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) {
    CHECK(sync && sync->live && flags == 0 && timeout == 0);
    ++waits;
    if (fail_wait) return GL_WAIT_FAILED;
    if (sync->serial > done) return GL_TIMEOUT_EXPIRED;
    return sync->serial % 2 ? GL_ALREADY_SIGNALED : GL_CONDITION_SATISFIED;
}

extern "C" void GL_APIENTRY glDeleteSync(GLsync sync) {
    CHECK(sync && sync->live && live);
    sync->live = false;
    --live;
}

int main() {
    TlsGpuQueue queue;
    auto expect = [&](uint64_t polls, uint64_t late, uint64_t peak, uint64_t failures) {
        const auto s = queue.take();
        CHECK(s.polls == polls && s.late == late && s.peak == peak && s.failures == failures);
    };
    queue.completed_frame(); // first boundary cannot have a previous sample
    CHECK(!queue.two_pending() && live == 1 && waits == 0);
    expect(0, 0, 0, 0);
    done = serial;
    queue.completed_frame();
    CHECK(live == 1 && waits == 1);
    expect(1, 0, 0, 0);
    queue.completed_frame();
    queue.completed_frame();
    CHECK(live == 3 && queue.two_pending());
    fail_wait = true;
    CHECK(!queue.two_pending());
    fail_wait = false;
    expect(2, 2, 2, 0);
    expect(0, 0, 0, 0); // taking statistics does not clear the marker ring
    done = serial - 1;
    CHECK(!queue.two_pending());
    queue.completed_frame();
    CHECK(live == 2);
    expect(1, 1, 1, 0);
    const auto before = waits;
    for (int i = 0; i < 1000; ++i) queue.completed_frame();
    CHECK(live == 4 && waits == before + 1000);
    CHECK(queue.two_pending());
    expect(1000, 1000, 4, 0);
    done = serial;
    queue.completed_frame();
    CHECK(live == 1 && waits == before + 1005);
    expect(1, 0, 0, 0);
    fail_wait = true;
    queue.completed_frame();
    fail_wait = false;
    CHECK(live == 1);
    expect(0, 0, 0, 1);
    queue.completed_frame();
    fail_fence = true;
    queue.completed_frame();
    fail_fence = false;
    CHECK(live == 0);
    expect(2, 2, 2, 1);
    queue.completed_frame();
    expect(0, 0, 0, 0);
    done = serial;
    queue.completed_frame();
    queue.shutdown();
    queue.shutdown();
    CHECK(live == 0);
    expect(1, 0, 0, 0);
    CHECK(!queue.two_pending());
    tls_trace::TextureWork tex{1, 131073};
    CHECK(tex.take() == ((1u << 19) | (2u << 25)) && tex.take() == 0);
    tex = {64, UINT64_MAX};
    CHECK(tex.take() == 0xfff80000u && tex.take() == 0);
    std::puts("PASS   Nonblocking GPU queue, delayed completion, saturation, error recovery and shutdown");
}
