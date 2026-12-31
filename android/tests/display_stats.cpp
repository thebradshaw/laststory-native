// Mock EGL window and finite presentation history, no Android driver required.
#include "display_stats.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

static auto display = reinterpret_cast<EGLDisplay>(1);
static auto surface = reinterpret_cast<EGLSurface>(2);
static const char* extensions = nullptr;
static bool procs = true, supported = true, enabled = true, fail_id = false;
static EGLint error = EGL_SUCCESS, fail_query = EGL_SUCCESS;
static unsigned ids = 0, queries = 0, poll_count[128]{};
static EGLnsecsANDROID values[128]{}, gpu[128]{}, latch[128]{};
static bool has_gpu = false, has_latch = false;

static EGLBoolean EGLAPIENTRY supports(EGLDisplay d, EGLSurface s, EGLint name) {
    assert(d == display && s == surface);
    if (name == EGL_RENDERING_COMPLETE_TIME_ANDROID) return has_gpu;
    if (name == EGL_COMPOSITION_LATCH_TIME_ANDROID) return has_latch;
    assert(name == EGL_DISPLAY_PRESENT_TIME_ANDROID);
    return supported;
}

static EGLBoolean EGLAPIENTRY get_id(EGLDisplay d, EGLSurface s, EGLuint64KHR* id) {
    assert(d == display && s == surface);
    if (fail_id) {
        error = EGL_BAD_SURFACE;
        return EGL_FALSE;
    }
    *id = 9000 + ids++;
    return EGL_TRUE;
}

static EGLBoolean EGLAPIENTRY query(EGLDisplay d, EGLSurface s, EGLuint64KHR id, EGLint n,
                                     const EGLint* names, EGLnsecsANDROID* out) {
    assert(d == display && s == surface);
    assert(n == 1 + has_gpu + has_latch && *names == EGL_DISPLAY_PRESENT_TIME_ANDROID);
    const auto frame = id - 9000;
    assert(frame < 128 && frame + 4 < ids && ids <= frame + 8);
    ++queries;
    ++poll_count[frame];
    if (fail_query != EGL_SUCCESS) {
        error = fail_query;
        fail_query = EGL_SUCCESS;
        return EGL_FALSE;
    }
    *out = values[frame];
    if (has_gpu) {
        assert(names[1] == EGL_RENDERING_COMPLETE_TIME_ANDROID);
        out[1] = gpu[frame];
    }
    if (has_latch) {
        assert(names[n - 1] == EGL_COMPOSITION_LATCH_TIME_ANDROID);
        out[n - 1] = latch[frame];
    }
    return EGL_TRUE;
}

extern "C" {
EGLint eglGetError() {
    const auto saved = error;
    error = EGL_SUCCESS;
    return saved;
}
const char* eglQueryString(EGLDisplay d, EGLint what) {
    assert(d == display && what == EGL_EXTENSIONS);
    return extensions;
}
EGLBoolean eglSurfaceAttrib(EGLDisplay d, EGLSurface s, EGLint name, EGLint value) {
    assert(d == display && s == surface && name == EGL_TIMESTAMPS_ANDROID && value == EGL_TRUE);
    assert(supported);
    if (!enabled) error = EGL_BAD_SURFACE;
    return enabled;
}
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* name) {
    using Proc = __eglMustCastToProperFunctionPointerType;
    if (!std::strcmp(name, "eglGetFrameTimestampSupportedANDROID")) return reinterpret_cast<Proc>(supports);
    if (!std::strcmp(name, "eglGetNextFrameIdANDROID")) return reinterpret_cast<Proc>(get_id);
    assert(!std::strcmp(name, "eglGetFrameTimestampsANDROID"));
    return procs ? reinterpret_cast<Proc>(query) : nullptr;
}
}

// Link an asynchronous EGL history to the native file by application ID.
// The oldest ring slot may be recycled before a late timestamp arrives.
static void trace_fixture(const char* dir) {
    using namespace tls_trace;
    using namespace std::chrono_literals;
    assert(!start(dir, 512, 12) && !start(dir, 0, 4) && !start(dir, 128, 12));
    assert(start(dir, 7, 12) && !visuals());
    assert(draw_trace.start(dir, ring->header.session));
    assert(draw_trace.data->header.session == ring->header.session);
    ++segment;
    TlsDisplayStats sampler;
    ids = 0;
    has_gpu = has_latch = true;
    sampler.init(display, surface);
    assert(sampler.available());
    TlsTraceWork work;
    assert(ring->header.version == 2);
    assert(!std::memcmp(ring->header.reserved, "EV22", 4));
    assert(!std::memcmp(ring->header.reserved + 8, "C051M052", 8));
    // The largest measured interval, peak buffer, surface request and
    // guest VI fallback must be independently representable in one record.
    for (bool requested : {true, false}) {
        high_rate_hint = requested;
        for (bool fallback : {false, true}) {
            for (unsigned units = 0; units <= 128; ++units) {
                Picture p{};
                p.observed = cadence_data(units * 125us, true, -1'337'000ns, fallback);
                assert(!(p.observed & interval_mask));
                p.observed |= 500'000'000;
                assert((p.observed & interval_mask) == 500'000'000);
                assert(bool(p.observed & fallback_vi) == fallback);
                assert(bool(p.observed & full_cushion) == (units == 128));
                assert(cadence_offset(p) == -1'337'000ns);
                assert(((p.observed >> 56) & 127) == std::min(units, 127u));
                assert(bool(p.observed >> 63) == requested);
            }
        }
    }
    assert(!guest_state.load());
    activity_note(ThpDecode);
    activity_note(BlockingRead);
    textures.wait_ns = 23999;
    textures.upload_ns = 70'000'000;
    textures.storage_ns = 4000;
    textures.uploaded = 18 * 1024 * 1024 + 1;
    for (unsigned i = 0; i < 11; ++i) {
        work.frame = i/2 + 1;
        if (!(i&1)) {
            work.draws.groups += 3;
            work.draws.pieces += 100;
            work.draws.legacyCalls += 97;
            work.draws.calls += 4;
            work.draws.restartGroups += 1;
            work.draws.restartCalls += 1;
            work.draws.restartPieces += 94;
            work.draws.restartIndices += 624;
            work.draws.stripPieces += 94;
            work.draws.fallbackGroups += 1;
            work.draws.fallbackCalls += 2;
        }
        for (size_t j=0; j < work.steps.size(); ++j) work.steps[j] += 20 + j;
        if (i == 3) bookmark = true;
        if (i == 2) {
            textures.uploaded = 4096;
            textures.streamed = true;
        }
        if (i == 1) guest_sample(0x89abcdef, true, true, false, false, true);
        if (i == 3) guest_sample(0, false, true, true, true, false);
        if (i == 4) {
            work.steps[1] += 65536;
            work.steps[2] += 65536;
            work.steps[3] += 1u << 24;
        }
        const auto now = zero + 1ms + i * 16ms;
        auto item = enqueue(work, now, 2, 1920, 1344, (i & 1) != 0, true);
        assert(item.id == i + 1 && item.mark == (i == 3));
        const auto& row = draw_trace.data->records[i];
        assert(row.id == item.id && row.game == work.frame);
        if (i&1) assert(!row.groups && !row.pieces && !row.actual && !row.legacy);
        else assert(row.groups == 3 && row.pieces == 100 && row.legacy == 97 && row.actual == 4 &&
                    row.restartGroups == 1 && row.restartPieces == 94 && row.restartIndices == 624 &&
                    row.restartCalls == 1 && row.fallbackGroups == 1 && row.fallbackCalls == 2 &&
                    row.stripPieces == 94 && !row.fanPieces);
        values[i] = int64_t(ring->header.session + stamp(now + 20ms));
        gpu[i] = values[i] - 14'000'000;
        latch[i] = values[i] - 8'000'000;
        if (i == 1) values[i] = EGL_TIMESTAMP_INVALID_ANDROID;
        sampler.before_swap();
        TlsSwapInfo info;
        info.picture_id = item.id;
        sampler.after_swap(true, info);
    }
    const auto& records = ring->pictures;
    assert(records[0].activity == (ThpDecode | BlockingRead));
    assert(records[0].links == 21 && records[0].learned == 22 && records[0].fallback == 23);
    for (unsigned i : {1u, 2u}) {
        assert(records[i].links == 0xcdef0015 && records[i].learned == 0x89ab0016);
        assert(records[i].fallback == (23u | (Sampled | Foreground | Accelerated | Cinematic) << 24));
    }
    assert(records[3].links == 21 && records[3].learned == 22 && records[3].fallback == 0x11000017);
    assert(records[4].links == 65535 && records[4].learned == 65535 && records[4].fallback == 0x11ffffff);
    assert(records[0].tex_wait_us == 23 && records[0].upload_us == 65535 && records[0].storage_us == 4);
    assert(records[0].upload_kib == 18433 && (records[0].flags >> 25) == 127);
    assert(records[0].depth_in == 2 && records[0].width == 1920 && records[0].height == 1344);
    assert(records[1].activity == EglInvalid && !records[1].tex_wait_us && !records[1].upload_us &&
           !records[1].storage_us && !records[1].upload_kib);
    assert(records[2].upload_kib == 0x80000004u && !records[3].upload_kib);
    assert(records[0].egl_id == 9000 && records[0].display == 21'000'000);
    assert(records[0].gpu == 7'000'000 && records[0].latch == 13'000'000);
    assert((records[1].flags & Invalid) && records[1].display == 0);
    assert(records[3].flags & Mark);
    assert(records[3].added == 33 && records[3].queue_us == 34 && records[3].idle_us == 35);
    assert(records[6].display && !records[7].display && sampler.take().gaps == 1);
    for (unsigned i=11; i <= capacity; ++i)
        enqueue(work, zero + 1ms + i*16ms, 1, 1920, 1344, false, true);
    displayed(1, 98, values[0], 0, 0);
    evict(1, zero + 1000s);
    assert(records[0].id == capacity + 1 && !records[0].display && !records[0].evict);
    assert(draw_trace.data->records[0].id == capacity+1 && !draw_trace.data->records[0].legacy);
    finish();
    assert(!draw_trace.data);
    // Play for many minutes before and after a visual mark. Half the
    // thumbnail reads are skipped, so the retained history spans >256 IDs.
    assert(start(dir, 7 | 1024 | 32768, 12) && rolling());
    const uint64_t mark = 2 * capacity + 4;
    const auto record = [&](uint64_t id) {
        return enqueue(work, zero + 16ms * int64_t(id), 1, 1920, 1344, false, true);
    };
    for (uint64_t id = 1; id < mark; ++id) {
        assert(record(id).id == id);
        if (!(id % 2)) update(id, [](Picture& p) { p.flags |= Sample; });
    }
    assert(!clip_limit);
    bookmark = true;
    assert(record(mark).mark);
    const auto limit = clip_limit;
    assert(limit > mark + 120 && limit <= mark + capacity - 401);
    for (uint64_t id = mark + 1; id <= mark + 2 * capacity; ++id) {
        if (id == mark + 60) bookmark = true;
        if (id == mark + 90) ++segment; // surface replacement
        assert(record(id).id == (id <= limit ? id : 0));
    }
    assert(ring->header.last == limit && !std::memcmp(ring->header.reserved + 4, "HOLD", 4));
    assert(ring->pictures[(mark - 1) % capacity].flags & Mark);
    for (uint64_t id = mark - 400; id < mark + 30; ++id)
        assert(ring->pictures[(id - 1) % capacity].id == id);
    displayed(limit, 100, int64_t(ring->header.session + 99), 0, 0);
    assert(ring->pictures[(limit - 1) % capacity].display == 99);
    finish();
    activity_note(ThpDecode);
    assert(!activity_take() && !guest_state.load());
    assert(start(dir, 7, 12) && ring->header.last == 0 && !ring->pictures[0].id && !clip_limit);
    finish();
    std::puts("PASS   trace wrap, delayed EGL, long-session visual marks, missing samples and new session");
}

int main(int argc, char** argv) {
    TlsDisplayStats stats;
    auto swap = [&](unsigned count = 1) {
        while (count--) {
            const auto before = queries;
            stats.before_swap();
            assert(before == queries);
            stats.after_swap(true, {ids + .1, ids + .2, ids + .3, ids + .4, ids, ids % 2 == 0});
            assert(queries - before <= 2 && error == EGL_SUCCESS);
        }
    };
    auto init = [&]() {
        stats.init(display, surface);
        assert(error == EGL_SUCCESS);
        return stats.available();
    };
    stats.init(EGL_NO_DISPLAY, surface);
    stats.init(display, EGL_NO_SURFACE);
    assert(!init());
    extensions = "EGL_ANDROID_get_frame_timestamps2 AEGL_ANDROID_get_frame_timestamps";
    assert(!init());
    extensions = "EGL_A  EGL_ANDROID_get_frame_timestamps EGL_B";
    procs = false;
    assert(!init());
    procs = true;
    supported = false;
    assert(!init());
    supported = true;
    enabled = false;
    assert(!init());
    swap(8);
    assert(!ids && !queries);

    enabled = true;
    assert(init());
    constexpr EGLnsecsANDROID t = 9'000'000'000'000'000LL;
    values[0] = t;
    values[1] = EGL_TIMESTAMP_PENDING_ANDROID;
    values[2] = t + 25'000'000;
    values[3] = EGL_TIMESTAMP_INVALID_ANDROID;
    values[4] = t + 58'333'333;
    swap(4);
    assert(!queries);
    swap(2);
    assert(queries == 2 && !stats.take().unavailable);
    values[1] = t + 16'683'333;
    swap();
    auto sample = stats.take();
    assert(poll_count[1] == 2 && sample.intervals == 2 && sample.short_intervals == 1);
    assert(sample.worst.queued == 2 && sample.interval_ns == 16'683'333);
    assert(sample.interval_at == values[1]);
    assert(sample.gpu_lead_ms == -1 && sample.latch_lead_ms == -1);
    assert(!sample.gaps && !sample.late_intervals && !sample.unavailable);
    assert(std::abs(sample.error_ms - 8.366666) < 1e-6);
    swap(2);
    sample = stats.take();
    assert(sample.intervals == 1 && sample.late_intervals == 1 && sample.gaps == 1);
    assert(sample.unavailable == 1 && !sample.short_intervals);
    assert(std::abs(sample.max_gap_ms - 33.333333) < 1e-6);
    assert(!sample.interval_ns && sample.worst.queued == 5);
    assert(sample.delivered_ns == 33'333'333);

    values[5] = t; // regresses
    values[6] = t + 100'000'000;
    values[7] = t + 5'000'000'000;
    values[8] = values[7] + 16'683'333;
    swap(4);
    sample = stats.take();
    assert(sample.unavailable == 2 && !sample.gaps && sample.intervals == 1);
    fail_query = EGL_BAD_ACCESS; // EGL history expired
    values[10] = values[8] + 33'366'666;
    swap(2);
    sample = stats.take();
    assert(stats.available() && sample.unavailable == 1 && !sample.intervals);

    for (int i = 11; i < 40; ++i) values[i] = EGL_TIMESTAMP_PENDING_ANDROID;
    swap(22);
    sample = stats.take();
    assert(sample.unavailable && !sample.intervals && poll_count[11] == 4);
    assert(!sample.valid_mid && !sample.invalid_mid && !sample.longest_invalid_mid);
    surface = reinterpret_cast<EGLSurface>(3);
    assert(init());
    const auto first = ids;
    values[first] = t;
    values[first+2] = t + 16'683'333;
    swap();
    stats.before_swap();
    error = EGL_BAD_SURFACE;
    stats.after_swap(false);
    assert(eglGetError() == EGL_BAD_SURFACE);
    swap(5);
    sample = stats.take();
    assert(!poll_count[first+1] && !sample.unavailable && sample.intervals == 1);
    assert(sample.worst.queued == first + 3);
    fail_query = EGL_BAD_SURFACE;
    swap();
    assert(!stats.available() && stats.take().unavailable == 1);
    assert(init());
    fail_id = true;
    swap(3);
    assert(!stats.available() && stats.take().unavailable == 1);
    fail_id = false;

    for (unsigned mask = 0; mask < 4; ++mask) {
        has_gpu = mask & 1;
        has_latch = mask & 2;
        assert(init());
        // Wrap the ring and force a delayed worst gap followed by a
        // normal picture, both polled in the same after_swap call.
        const auto base = ids, before = queries;
        for (unsigned i = 0; i < 10; ++i) values[base + i] = t + i * 16'650'000LL;
        const auto worst = base + 10;
        values[worst] = EGL_TIMESTAMP_PENDING_ANDROID;
        swap(15);
        assert(queries == before + 11 && stats.take().intervals == 9);
        values[worst] = values[worst - 1] + 49'940'000;
        gpu[worst] = values[worst] - 11'125'000;
        latch[worst] = values[worst] - 6'750'000;
        values[worst + 1] = values[worst] + 16'300'000;
        swap();
        sample = stats.take();
        assert(sample.gaps == 1 && sample.intervals == 2 && sample.interval_ns == 16'300'000);
        assert(sample.worst.wait_ms == worst + 1 + .1 && sample.worst.wake_ms == worst + 1 + .2);
        assert(sample.worst.swap_ms == worst + 1 + .3 && sample.worst.prev_swap_ms == worst + 1 + .4);
        assert(sample.worst.queued == worst + 1 && sample.worst.middle == ((worst + 1) % 2 == 0));
        assert(sample.gpu_lead_ms == (has_gpu ? 11.125 : -1));
        assert(sample.latch_lead_ms == (has_latch ? 6.75 : -1));
        assert(!stats.take().worst.queued && !stats.take().interval_ns);
        // Secondary times may arrive late or never. They must not
        // invalidate a presentation, delay polling, or leak old metrics.
        values[worst + 2] = values[worst + 1] + 17'000'000;
        gpu[worst + 2] = latch[worst + 2] = values[worst + 2] - 5'000'000;
        values[worst + 3] = values[worst + 2] + 17'000'001;
        gpu[worst + 3] = EGL_TIMESTAMP_PENDING_ANDROID;
        latch[worst + 3] = EGL_TIMESTAMP_INVALID_ANDROID;
        swap(2);
        sample = stats.take();
        assert(sample.interval_ns == 17'000'000 && !sample.unavailable);
        assert(sample.gpu_lead_ms == -1 && sample.latch_lead_ms == -1);
        assert(sample.worst.queued == worst + 4 && poll_count[worst + 3] == 1);
    }
    // Some drivers reject the combined query. Retain the ID and retry
    // present-only with the regular polling budget.
    assert(init());
    const auto rejected = ids;
    values[rejected] = t;
    values[rejected + 1] = t + 33'290'000;
    fail_query = EGL_BAD_PARAMETER;
    swap(5);
    assert(poll_count[rejected] == 1 && stats.available());
    has_gpu = has_latch = false;
    swap();
    sample = stats.take();
    assert(poll_count[rejected] == 2 && !sample.unavailable && sample.gaps == 1);
    assert(sample.worst.queued == rejected + 2 && sample.gpu_lead_ms == -1 && sample.latch_lead_ms == -1);

    // With ids starting at zero the swap helper marks odd slots as middle.
    // Three invalid midpoints span two reports, with real pictures in between.
    ids = 0;
    assert(init());
    for (unsigned i = 0; i < 12; ++i) values[i] = t + i * 16'650'000LL;
    for (unsigned i : {1u, 3u, 5u, 9u, 10u}) values[i] = EGL_TIMESTAMP_INVALID_ANDROID;
    swap(9); // Through slot 4 after the four-swap polling delay.
    auto totals = stats.take();
    assert(totals.unavailable == 2 && totals.intervals == 2 && totals.gaps == 2);
    assert(!totals.valid_mid && totals.invalid_mid == 2 && totals.longest_invalid_mid == 2);
    swap(2);
    sample = stats.take();
    assert(!sample.valid_mid && sample.invalid_mid == 1 && sample.longest_invalid_mid == 3);
    totals.add_mid(sample);
    swap(5); // Slot 7 resets the run. Invalid real slot 10 is not a midpoint.
    sample = stats.take();
    assert(sample.unavailable == 2 && sample.valid_mid == 2);
    assert(sample.invalid_mid == 1 && sample.longest_invalid_mid == 1);
    totals.add_mid(sample);
    assert(totals.valid_mid == 2 && totals.invalid_mid == 4 && totals.longest_invalid_mid == 3);
    sample = stats.take();
    assert(!sample.valid_mid && !sample.invalid_mid && !sample.longest_invalid_mid);
    if (argc == 2) trace_fixture(argv[1]);
    std::puts("PASS   EGL scan-out, per-picture swap and GPU/latch timing, bounded polling, fallback and resume");
}
