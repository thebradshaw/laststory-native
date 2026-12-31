// Test both Android presentation paths with synthetic GX commands and Mesa GLES.
// Include the staged renderer to exercise its record replay and presentation queue.
#include "video.cpp"
#include "benchmark_storage.h"
#include "shader_bootstrap.h"
#include <cassert>

namespace {
constexpr int width = 640, height = 448;
int windowWidth = width, windowHeight = 360;
int expectedCenter;
int expectedProp = -1;

struct QuadOptions {
    bool grip = false, reload = false, mirror = false, reverse = false, samePivot = false;
    bool orbit = false;
    float zoom = 1.f;
    bool repeatZoom = false;
};
void submit_quad(float x, float camera = 0, int prop = -1, float angle = NAN, bool duplicate = false,
                 QuadOptions options = {}) {
    const auto& [grip, reload, mirror, reverse, samePivot, orbit, zoom, repeatZoom] = options;
    auto bytes = std::make_shared<std::vector<uint8_t>>();
    auto put = [&](auto value) {
        auto ptr = reinterpret_cast<const uint8_t*>(&value);
        bytes->insert(bytes->end(), ptr, ptr + sizeof value);
    };
    auto reg = [&](uint32_t addr, uint32_t value) {
        put(uint8_t(VC_BP)); put((addr << 24) | value);
    };
    auto xf_float = [&](uint16_t addr, float value) {
        put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
    };
    auto matrix = [&](float offset) {
        for (int i = 0; i < 12; ++i)
            put(i == 3 ? offset : i % 5 == 0 ? 1.f : 0.f);
    };
    auto view = [&] {
        if (!orbit) { matrix(camera); return; }
        // Move a camera along a unit-radius orbit about the origin.
        const float c = std::cos(camera), s = std::sin(camera);
        for (float v : {c,0.f,-s,0.f, 0.f,1.f,0.f,0.f, s,0.f,c,-1.f}) put(v);
    };
    // A named object moving horizontally under a perspective camera.
    put(uint8_t(VC_VIEW)); view();
    if (camera || orbit) {
        // Eight fixed scenery transforms establish the camera change.
        for (unsigned i = 0; i < 8; ++i) {
            put(uint8_t(VC_XFTAG)); put(uint32_t(0x201 + 4 * i));
            put(uint8_t(VC_XF)); put(uint16_t(12 + i * 12)); put(uint16_t(12)); view();
        }
    }
    if (tls_motion_log::active()) {
        put(uint8_t(VC_XFPOSE)); put(uint32_t(0x100)); put(uint32_t(1));
        put(x); put(0.f); put(0.f);
    } else {
        put(uint8_t(VC_XFTAG)); put(uint32_t(0x101));
    }
    put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
    if (orbit) { // The target faces the camera at every angle.
        for (float v : {1.f,0.f,0.f,0.f, 0.f,1.f,0.f,0.f, 0.f,0.f,1.f,-1.f}) put(v);
    } else matrix(x);
    for (int addr : {0x101A, 0x101D}) xf_float(addr, width / 2.f);
    for (int addr : {0x101B, 0x101E}) xf_float(addr, height / 2.f);
    xf_float(0x101F, 4194304.f);
    for (int pass = 0; pass <= int(repeatZoom); ++pass) {
        xf_float(0x1020, zoom);
        xf_float(0x1022, zoom);
        xf_float(0x1026, 0.f);
    }
    // The indexed quad writes constant RGB (32, 64, 192), then copies and clears.
    reg(0x21, ((width - 1) << 12) | (height - 1));
    reg(0x40, 0x1f);
    reg(0x41, 0x18);
    reg(0x43, 1);
    reg(0xf3, 0x3f0000);
    reg(0xc0, 0xfff0);
    reg(0xc1, 0xff80);
    auto draw = [&](uint64_t key, float half_width, int red, int blue) {
        reg(0xe0, red | (255 << 12));
        reg(0xe1, blue | (64 << 12));
        put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
        put(uint32_t(1)); put(key); put(uint32_t(4)); put(uint32_t(4));
        for (int i = 0; i < 4; ++i) {
            GVtx v{};
            v.pos[0] = i == 1 || i == 2 ? half_width : -half_width;
            v.pos[1] = i >= 2 ? .25f : -.25f;
            if (key == 8 && std::isfinite(angle)) v.pos[1] = i >= 2 ? .375f : .125f;
            if (key == 9) v.pos[1] = i >= 2 ? .0625f : -.0625f;
            v.pos[2] = orbit ? 0.f : -1.f;
            put(v);
        }
    };
    draw(7, .125f, 32, 192);
    if (prop >= 0) {
        // A second transform uses the same matrix slot, with its own motion tag.
        auto load_prop = [&](bool other) {
            put(uint8_t(VC_XFTAG)); put(uint32_t(0x105));
            put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
            const float offset = (prop - 320) / 320.f;
            if (other && !samePivot) matrix(-3.f); // outside the active prop's matching radius
            else if (std::isfinite(angle)) {
                const float a = other ? angle + .8f : angle;
                const float c = std::cos(a), s = std::sin(a);
                const float sign = mirror ? -1.f : 1.f;
                for (float v : {sign*c,-s,0.f,offset, sign*s,c,0.f,0.f, 0.f,0.f,1.f,0.f}) put(v);
            } else matrix(offset);
        };
        if (duplicate && !reverse) load_prop(true);
        load_prop(false);
        if (grip) draw(9, .046875f, 96, 32);
        if (reload) load_prop(false);
        draw(8, .03125f, 192, 32);
        if (duplicate && reverse) load_prop(true);
    }
    reg(0x4A, (width - 1) | ((height - 1) << 10));
    reg(0x4B, 0x1000);
    reg(0x51, 0xffffff);
    reg(0x52, (1u << 14) | (1u << 11));
    put(uint8_t(VC_FRAME));
    exec(bytes);
}

// Check every pixel, including cleared areas where the previous quad stood.
void check_texture(const Tex& t, int center, float scale) {
    assert(t.w == width * scale && t.h == height * scale);
    std::vector<uint8_t> px(t.w * t.h * 4);
    glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
    assert(glGetError() == GL_NO_ERROR);
    const int left = (center - 40) * scale, right = (center + 40) * scale;
    for (int y = 0; y < t.h; ++y) {
        for (int x = 0; x < t.w; ++x) {
            const auto* rgb = &px[4 * (x + y * t.w)];
            if (x >= left && x < right && y >= t.h * 3 / 8 && y < t.h * 5 / 8)
                assert(rgb[0] == 32 && rgb[1] == 64 && rgb[2] == 192);
            else
                assert(rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0);
        }
    }
}

void check_picture(int center, bool mid, float scale) {
    int k = -1;
    if (opt.interpolate) {
        assert(!showq.empty());
        k = showq.front();
        assert(show_mid[k] == mid);
    }
    check_texture(opt.interpolate ? show_ring[k] : xfbs.at(last_xfb), center, scale);
    expectedCenter = center;
    present();
    assert((!opt.interpolate || showing == k) && glGetError() == GL_NO_ERROR);
}

// A long thin prop rotates around a fixed grip. Check its red footprint on
// the actual GLES target against an independent arc, including the midpoint.
void check_attachment() {
    constexpr float camera = -1024.f;
    std::vector<uint8_t> pixels(3 * width * 3 * height * 4);
    auto check = [&](float angle, bool mid) {
        assert(!showq.empty() && show_mid[showq.front()] == mid);
        const Tex& t = show_ring[showq.front()];
        assert(t.w == 3 * width && t.h == 3 * height);
        glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.size(), pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        double sum = 0;
        int count = 0;
        for (int i = 0; i < t.w * t.h; ++i) if (pixels[i * 4] > 100) {
            sum += i % t.w + .5;
            ++count;
        }
        // The prop's centre is .25 units above the grip in model space.
        const float expected = 3 * (440 - 80 * std::sin(angle));
        const double x = sum / std::max(1, count);
        if (!count || std::fabs(x - expected) > 1.) {
            std::fprintf(stderr, "Frame %llu %s centroid %.2f expected %.2f, %llu leaps\n",
                         (unsigned long long)cnt.frames, mid ? "mid" : "real", x, expected,
                         (unsigned long long)ist.pair_leap);
            std::abort();
        }
        showq.pop_front();
    };
    constexpr float swing = 1.57079633f;
    // The first turn after a hold must stay attached. Small rotations at a
    // distant world origin must also survive both unique and repeated tags.
    float prev = 0;
    for (const auto [angle, duplicate] : std::initializer_list<std::pair<float,bool>>{
             {0,false}, {0,false}, {0,false}, {0,false}, {swing,false}, {0,false},
             {.0625f,false}, {0,true}, {.0625f,true}}) {
        submit_quad(-.25f, camera, 440, angle, duplicate);
        if (cnt.frames > 1) check(.5f * (prev + angle), true);
        check(angle, false);
        assert(showq.empty());
        prev = angle;
    }
    assert(!ist.pair_leap && !ist.tag_far && !ist.cuts);
    std::puts("PASS 3x prop rotation after rest, distant world coordinates and repeated tags");
}

// A synthetic walking cycle. The grip and blade are different draws. In
// "passes" the blade sometimes reloads the same pose, while in "siblings"
// a separate offscreen piece has the same tag but never changes order.
void check_walk(const std::string& mode) {
    const bool siblings = mode == "siblings", mirror = mode == "mirror";
    std::vector<uint8_t> pixels(3 * width * 3 * height * 4);
    double worst = 0, worstArea = 0;
    int bad = 0, pictures = 0;
    auto check = [&](float x, float angle, bool mid) {
        assert(!showq.empty() && show_mid[showq.front()] == mid);
        const Tex& t = show_ring[showq.front()];
        assert(t.w == 3 * width && t.h == 3 * height);
        glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.size(), pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        double sum[2]{};
        int count[2]{};
        for (int i = 0; i < t.w * t.h; ++i) {
            const uint8_t red = pixels[i * 4];
            if (red != 96 && red != 192) continue;
            const int piece = red == 192;
            sum[piece] += i % t.w + .5;
            ++count[piece];
        }
        // Model centres are (0,0) and (0,.25). Both areas should
        // stay constant under the orthogonal transform, including reflections.
        const double error = std::max(std::abs(sum[0]/std::max(count[0],1) - 3*x),
            std::abs(sum[1]/std::max(count[1],1) - 3*(x - 80*std::sin(angle))));
        const double area = std::max(std::abs(count[0]/7560. - 1), std::abs(count[1]/10080. - 1));
        worst = std::max(worst, error);
        worstArea = std::max(worstArea, area);
        if (error > 1.0 || area > .03) {
            assert(mid);
            ++bad;
        }
        ++pictures;
        showq.pop_front();
    };
    float lastAngle = 0, lastX = 440;
    for (int i = 0; i < 29; ++i) {
        const float phase = std::max(0, i - 4) * .523598776f;
        const int x = i < 4 ? 440 : 448 + std::lround(72 * std::sin(phase));
        float a = .2f * std::sin(phase);
        if (mode == "slide") a = 0;
        if (mirror || mode == "start") a = i >= 4 && i <= 5 ? 1.57079633f : 0.f;
        const bool mixed = mode == "mixed", reorder = mode == "reorder", pivot = mode == "pivot";
        submit_quad(-.25f, -1024.f, x, a, siblings || mixed || reorder || pivot,
                    {.grip=true, .reload=(mode == "passes" || mixed) && i%2,
                     .mirror=mirror, .reverse=(reorder || pivot) && i%2, .samePivot=pivot});
        if (i) check(.5f * (lastX + x), .5f * (lastAngle + a), true);
        check(x, a, false);
        assert(showq.empty());
        lastX = x;
        lastAngle = a;
    }
    std::fprintf(stderr, "3x walk %s: %d/%d outside tolerance, worst %.3f px, area error %.2f%%, queue %d\n",
                 mode.c_str(), bad, pictures, worst, 100 * worstArea, int(tag_find(0x105)->queue));
    const bool legacyIssue = !tls_refine_motion && (mode == "mixed" || mode == "reorder" || mode == "pivot");
    assert(pictures == 57 && !ist.cuts);
    if (legacyIssue) assert(bad > 0);
    else assert(!bad && !tag_find(0x105)->queue && !ist.pair_leap && !ist.tag_far);
}

// Replay Model_DrawShapeMtx's three XF loads, without a draw, so the
// intermediate XF words can be checked before restoring the live frame.
void check_shape_normals() {
    auto run = [](uint32_t tag, bool mismatch, bool ortho) {
        std::vector<uint8_t> bytes;
        auto put = [&](auto x) {
            const auto* p = reinterpret_cast<const uint8_t*>(&x);
            bytes.insert(bytes.end(), p, p + sizeof x);
        };
        auto load = [&](uint32_t name, uint16_t addr, const std::array<float,12>& m, bool normal = false) {
            if (name) { put(uint8_t(VC_XFTAG)); put(name); }
            put(uint8_t(VC_XF)); put(addr); put(uint16_t(normal ? 9 : 12));
            for (int i = 0; i < 12; ++i) if (!normal || i % 4 != 3) put(m[i]);
        };
        // Rotate 90 degrees, with unequal scales to distinguish the normal
        // matrix from the position matrix and from its simple transpose.
        const std::array<float,12> a{2,0,0,1, 0,1,0,2, 0,0,1,-3};
        const std::array<float,12> b{0,-1,0,1, 2,0,0,2, 0,0,1,-3};
        const std::array<float,12> n{0,-1,0,0, .5f,0,0,0, 0,0,1,0};
        auto normal = n;
        if (mismatch) normal[4] = .25f;
        tags.clear();
        std::fill(tag_slots.begin(), tag_slots.end(), TagSlot{});
        auto& t = *tag_find(0x111, true);
        t.prev.emplace_back(); t.cur.emplace_back();
        std::memcpy(t.prev.back().data(), a.data(), 48);
        std::memcpy(t.cur.back().data(), b.data(), 48);
        load(0x111, 0, b);
        load(0, 0x400, normal, true);
        load(tag, 12, n);
        ++mid_gen;
        mid_mode = true;
        view_ok = cam_ok = false;
        xf[0x1026] = ortho;
        exec_bytes(bytes.data(), bytes.size());
        mid_mode = false;
        const bool fix = tag == 0x112 && !mismatch && !ortho;
        const float c = std::sqrt(.5f);
        const std::array<float,12> half{.5f*c,-c,0,0, .5f*c,c,0,0, 0,0,1,0};
        for (int r = 0; r < 3; ++r) for (int j = 0; j < 3; ++j) {
            const int i = 4*r+j;
            assert(std::fabs(f32(xf[0x400+3*r+j]) - (fix ? half[i] : normal[i])) < .0001f);
            assert(std::fabs(f32(xf[12+i]) - (fix ? half[i] : n[i])) < .0001f);
            assert(f32(xf_real[12+i]) == n[i]);
            assert(f32(xf[12+4*r+3]) == 0.f);
        }
    };
    run(0x113, false, false); // texture
    run(0x115, false, false); // ordinary position
    run(0x112, true, false);  // different source normals
    run(0x112, false, true);  // orthographic
    run(0x112, false, false);
    std::puts("PASS shape normal lighting and texgen, separate texture and position tags");
}

#include "motion_cases.inc"
#include "vault_cases.inc"
#include "pose_cases.inc"
#include "light_sheet_cases.inc"
#include "model_motion.h"
#include "torch_cases.inc"
#include "spike_cases.inc"
#include "skin_masks.inc"
#include "spatial_guard.inc"
#include "companion.inc"
#include "rigid_grip.inc"
#include "draw_order.inc"
#include "projected_pieces.inc"
#include "efb_history.inc"
#include "shadow_cases.inc"
#include "proxy491_cases.inc"
#include "smooth49_cases.inc"
#include "material_cases.inc"

void check_cut() {
    // A new shot must forget motion and ordering learned in the old one.
    // Texture checks still need their own history to identify light sheets.
    TagRec r;
    r.queue = true;
    r.step[0] = 1; r.step[1] = 2; r.step[2] = 3;
    r.cur.push_back(Mtx12{41});
    r.pcur.add(41);
    advance_tag(r, false);
    assert(r.queue && r.step[0] == 1 && r.step[1] == 2 && r.step[2] == 3);
    assert(r.cur.empty() && r.prev.size() == 1 && r.prev[0][0] == 41);
    r.cur.push_back(Mtx12{42});
    r.pcur.add(42);
    advance_tag(r, true);
    assert(!r.queue && r.step[0] == -1 && r.step[1] == -1 && r.step[2] == -1);
    assert(r.cur.empty() && r.prev.size() == 1 && r.prev[0][0] == 42);
    assert(r.pcur.n == 0 && r.pprev.has(42) && r.pprev2.has(41));

    // Establish a stationary pose, then cut to a shot where the quad
    // moves. Carrying the old pose history across the cut falsely flags
    // this motion as a teleport and snaps the midpoint to x=440.
    for (int i = 0; i < 4; ++i) {
        submit_quad(.375f, .375f);
        if (i) check_picture(440, true, 3);
        check_picture(440, false, 3);
    }
    submit_quad(-.375f, -.375f);
    assert(ist.cuts == 1 && showq.size() == 1);
    check_picture(200, false, 3);
    submit_quad(.375f, -.375f);
    assert(ist.cuts == 1 && showq.size() == 2 && ist.pair_leap == 0);
    check_picture(320, true, 3);
    check_picture(440, false, 3);
    // A pair of rapid cuts as seen near the end of the 0.22 field trace.
    // Poison unused slots in both scratch buffers. Replay must only index
    // the live draws and overwrite the entire first transform each time.
    for (auto* frame : {&fr_prev, &fr_cur})
        frame->xfs.resize(XI_WORDS * 64, 0x7fc00000u);
    for (int i = 0; i < 2; ++i) {
        const float camera = i ? -.375f : .375f;
        submit_quad(camera, camera);
        assert(ist.cuts == 2 + i && showq.size() == 1);
        assert(fr_prev.draws.size() == 1 && fr_prev.xfs.size() == XI_WORDS * 64);
        assert(fr_prev.xfs[3] == u32(camera));
        assert(fr_prev.xfs[XI_WORDS] == 0x7fc00000u);
        check_picture(i ? 200 : 440, false, 3);
    }
    submit_quad(-.125f, -.375f);
    assert(ist.cuts == 3 && showq.size() == 2);
    check_picture(240, true, 3);
    check_picture(280, false, 3);
    std::puts("PASS 3x camera cuts, consecutive cuts, reused transform slots and first moving midpoint");
}

// A moving body and independently animated prop, with six shots. A 240px
// move on the second frame of a new shot catches stale motion learned during
// the previous hold. Later steps include reversals, camera pans, fast motion
// and a simulated renderer backlog. All positions are in source pixels. The
// expected intermediate poses come from the authored path, independently of
// the renderer's match decisions and the measured pixels.
void check_motion() {
    struct Pose { int x, prop, camera; };
    struct Step { int x, reach, pan; };
    constexpr Step path[] = {
        {-120, 76, 0}, {120, 84, 0}, {104, 92, 0}, {84, 96, 4},
        {56, 96, 8}, {24, 90, 12}, {0, 78, 16}, {-24, 64, 20},
        {-56, 62, 24}, {-84, 64, 20}, {-92, 68, 16}, {-40, 76, 12},
        {72, 86, 8}, {108, 80, 4}, {120, 76, 0}, {120, 76, 0},
        {120, 76, 0}, {120, 76, 0},
    };
    Pose prev{};
    unsigned real = 0, middle = 0, cuts = 0, busy = 0;
    auto show = [&](int x, int prop, bool mid) {
        assert(!showq.empty() && show_mid[showq.front()] == mid);
        expectedCenter = x;
        expectedProp = prop;
        present(); // wrapped swap reads the actual 3x window
        assert(glGetError() == GL_NO_ERROR);
    };
    for (unsigned shot = 0; shot < 6; ++shot) {
        const int dir = shot % 2 ? -1 : 1;
        for (unsigned k = 0; k < std::size(path); ++k) {
            const auto [x, reach, pan] = path[k];
            const Pose now{320 + dir * (x + pan), 320 + dir * (x + pan + reach), dir * (120 + pan)};
            const bool cut = shot && k == 0;
            // One cut coincides with a skipped replay. The first moving
            // midpoint of that shot must still use the new pose as its anchor.
            const bool skip = (shot == 1 && cut) ||
                              ((shot == 2 || shot == 5) && (k == 6 || k == 7 || k == 11));
            const bool interpolate = real && !cut && !skip;
            q_frames = skip;
            submit_quad((now.x - 320) / 320.f, now.camera / 320.f, now.prop);
            assert(showq.size() == 1u + interpolate);
            cuts += cut;
            busy += skip;
            assert(ist.busy == busy);
            if (interpolate) {
                show((prev.x + now.x) / 2, (prev.prop + now.prop) / 2, true);
                ++middle;
            }
            show(now.x, now.prop, false);
            ++real;
            assert(showq.empty());
            prev = now;
        }
    }
    // Only cuts that would otherwise have produced a midpoint affect pacing.
    assert(ist.cuts + 1 == cuts);
    assert(cnt.frames == real && ist.frames == middle && ist.shown == real + middle);
    assert(!ist.dropped && !ist.repeats && !ist.pair_leap);
    // A stationary view across a backlog still needs teleport rejection.
    // Reusing the same model after culling it on one side of the room must
    // not make it sweep across the screen. Keep the camera and prop fixed.
    q_frames = 1;
    submit_quad((prev.x - 320) / 320.f, prev.camera / 320.f, prev.prop);
    show(prev.x, prev.prop, false);
    q_frames = 0;
    submit_quad(.375f, prev.camera / 320.f, prev.prop);
    show(440, prev.prop, true);
    show(440, prev.prop, false);
    real += 2;
    ++middle;
    ++busy;
    assert(showq.empty() && ist.pair_leap == 1 && ist.busy == busy);
    assert(cnt.frames == real && ist.frames == middle && ist.shown == real + middle);
    assert(!ist.dropped && !ist.repeats);
    std::printf("PASS 3x moving scene, two tagged objects, %u real + %u interpolated, "
                "%u cuts, %u backlog skips including one cut, stationary reuse\n",
                real, middle, cuts, busy);
}

// Fill and wrap the ring twice while a picture is still on screen. Each
// producer texture is overwritten on its next use, so aliasing loses pixels.
void check_backlog() {
    const bool transfer = !std::getenv("TLS_LEGACY_PACING");
    const int held = showing;
    const GLuint heldName = show_ring[held].name;
    const auto before = phone_output;
    Tex src{};
    int slots[17];
    for (int i = 0; i < 17; ++i) {
        const int center = 80 + 24 * i;
        std::vector<uint8_t> pixels(width * height * 4);
        for (int y = height * 3 / 8; y < height * 5 / 8; ++y)
            for (int x = center - 40; x < center + 40; ++x) {
                auto rgb = &pixels[4 * (x + y * width)];
                rgb[0] = 32; rgb[1] = 64; rgb[2] = 192; rgb[3] = 255;
            }
        ensure_tex(src, width, height, 1);
        glTextureSubImage2D(src.name, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        const GLuint input = src.name;
        GLuint prior[SHOW_RING];
        for (int j = 0; j < SHOW_RING; ++j) prior[j] = show_ring[j].name;
        const auto pending = showq;
        if (i == 3) show_next = pending.front();  // force a wrapped slot still in use
        if (i == 9) show_next = held;
        int k = slots[i] = show_put(src, i % 2 == 0);
        assert(showq.back() == k && showq.size() <= 4);
        assert(std::find(pending.begin(), pending.end(), k) == pending.end());
        assert(k != held && show_ring[held].name == heldName);
        if (transfer) {
            assert(show_ring[k].name == input && src.name == prior[k]);
        } else {
            assert(src.name == input && show_ring[k].name != input);
        }
        assert(glGetError() == GL_NO_ERROR);
    }
    check_texture(show_ring[held], expectedCenter, 1);
    assert(showq.size() == 4 && ist.dropped == 13 && showing == held);
    // The oldest intermediate picture is dropped first, except for the new arrival.
    for (int i : {11, 13, 15, 16}) {
        assert(showq.front() == slots[i]);
        check_picture(80 + 24 * i, i % 2 == 0, 1);
    }
    assert(showq.empty() && ist.shown == 16 && ist.repeats == 1);
    present();
    assert(ist.shown == 16 && ist.repeats == 2 && ist.dropped == 13);
    assert(phone_output.frames == before.frames + 4 && phone_output.middle == before.middle + 1);
    glDeleteTextures(1, &src.name);
    std::printf("PASS presentation ring %s, 17 queued, 13 drops, 4 shown, 1 repeat\n",
                transfer ? "ownership transfer" : "legacy copy");
}

void check_between_passes() {
    // Continue the original motion from x=480. Leave the real picture in
    // the queue while the next frame arrives, with its deadline due.
    submit_quad(.375f);
    check_picture(460, true, 1);
    assert(showq.size() == 1 && !show_mid[showq.front()]);
    const int waiting = showq.front();
    const auto shown = ist.shown;
    expectedCenter = 440;
    paced = true;
    g_dd_pending.store(1);
    present_between_passes();
    g_dd_pending.store(0);
    q.push_back(Chunk{{}, 0, true});
    present_between_passes();
    q.pop_back();
    assert(ist.shown == shown && showq.size() == 1);
    submit_quad(.25f);
    assert(ist.shown == shown + 1 && showing == waiting && showq.size() == 2);
    check_picture(420, true, 1);
    check_picture(400, false, 1);
    assert(showq.empty() && glGetError() == GL_NO_ERROR);
    std::puts("PASS between-pass presentation, draw-done and readback priority");
}
}

// A driver may ignore invalidation. Make every discarded depth sample
// unusable in the test so an accidental dependency cannot silently pass.
static int discarded = 0, color_discards = 0;
static bool poison = false;
extern "C" decltype(glInvalidateFramebuffer) __real_glInvalidateFramebuffer;
extern "C" void __wrap_glInvalidateFramebuffer(GLenum target, GLsizei n, const GLenum* a) {
    __real_glInvalidateFramebuffer(target, n, a);
    if (!poison) return;
    if (n == 1 && *a == GL_COLOR_ATTACHMENT0) {
        GLint fbo;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
        assert(target == GL_DRAW_FRAMEBUFFER && GLuint(fbo) == copy_fbo);
        glColorMask(1, 1, 1, 1);
        const float bad[] = {1, 0, 1, 0};
        glClearBufferfv(GL_COLOR, 0, bad);
        ++color_discards;
        return;
    }
    assert(mid_mode && target == GL_DRAW_FRAMEBUFFER && n == 1 && *a == GL_DEPTH_ATTACHMENT);
    GLint fbo, depth;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
    glGetFramebufferAttachmentParameteriv(target, *a, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &depth);
    assert(GLuint(fbo) == efb_fbo && GLuint(depth) == efb_dep && efb_dep != mid_dep && efb_dep != start_dep);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST), mask;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    const float bad = .125f;
    glClearBufferfv(GL_DEPTH, 0, &bad);
    glDepthMask(mask);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    ++discarded;
}

static void check_depth_restore() {
    // In the normal route, the XFB clears 448 lines of a 528-line EFB.
    // Keep the unshown rows distinct from the clear and the poison.
    const int w = at_scale(EFB_W), h = at_scale(EFB_H), shown = at_scale(height);
    std::vector<float> pixels(w * h);
    auto verify = [&](GLuint tex, float top, float bottom) {
        assert(tls_gles_read_depth(tex, w, h, pixels.data()));
        for (int i = 0; i < w * h; ++i)
            assert(pixels[i] == (i < w * shown ? top : bottom));
    };
    auto paint = [&](GLuint fbo, float value) {
        ds_valid = false;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glDisable(GL_SCISSOR_TEST);
        glDepthMask(GL_TRUE);
        glClearBufferfv(GL_DEPTH, 0, &value);
    };
    poison = true;
    paint(efb_fbo, .875f);
    submit_quad(.25f);
    assert(discarded == 1 && showq.size() == 2);
    check_picture(440, true, S);
    check_picture(400, false, S);
    verify(efb_dep, 1.f, .875f);
    verify(mid_dep, .125f, .125f);
    for (bool partial : {true, false}) {
        if (!partial) {
            paint(efb_fbo, .5f);
            xfb_clean.on = false;
            start_keep();
        }
        assert(start_clean.on == partial);
        paint(mid_fbo, .125f);
        std::swap(efb_fbo, mid_fbo);
        start_back();
        std::swap(efb_fbo, mid_fbo);
        verify(mid_dep, partial ? 1.f : .5f, partial ? .875f : .5f);
    }
    // Use the actual fast restore path with two distinct colour/depth
    // regions. The midpoint may consume the snapshot once. Neither a
    // skipped midpoint nor a diagnostic multi-replay may consume it.
    const auto live = efb_fbo, live_c = efb_col, live_z = efb_dep;
    for (bool single : {false, true}) for (bool partial : {true, false}) {
        paint(efb_fbo, .75f);
        glColorMask(1, 1, 1, 1);
        const float red[] = {1,0,0,1};
        glClearBufferfv(GL_COLOR, 0, red);
        xfb_clean = {partial, height, {0,1,0,1}, .25};
        start_keep();
        paint(mid_fbo, .125f);
        const auto saved = start_fbo;
        std::swap(efb_fbo, mid_fbo); std::swap(efb_col, mid_col); std::swap(efb_dep, mid_dep);
        restore_replay_start(single);
        assert((efb_fbo == saved) == (single && fast_scene));
        assert(!ds_valid);
        verify(efb_dep, partial ? .25f : .75f, .75f);
        std::vector<uint8_t> rgba(w * h * 4);
        glGetTextureImage(efb_col, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.size(), rgba.data());
        for (int i = 0; i < w*h; ++i) {
            const bool green = partial && i < w*shown;
            assert(rgba[4*i] == (green ? 0 : 255) && rgba[4*i+1] == (green ? 255 : 0));
            assert(!rgba[4*i+2] && rgba[4*i+3] == 255);
        }
        std::swap(efb_fbo, mid_fbo); std::swap(efb_col, mid_col); std::swap(efb_dep, mid_dep);
        assert(efb_fbo == live && efb_col == live_c && efb_dep == live_z);
        verify(efb_dep, .75f, .75f);
    }
    // Poison a dead copy target. The full-screen shader must replace all
    // its pixels, even if an earlier pass had left colour writes masked.
    opt.interpolate = false;
    bp[0x49] = 0;
    bp[0x4a] = 63 | (31 << 10);
    bp[0x4b] = 0x500;
    bp[0x43] = 1;
    for (bool half : {false, true}) {
        glColorMask(0, 0, 0, 0);
        efb_copy((12u << 3) | (unsigned(half) << 9));
        const Tex& result = efb_copies.at(0x500 << 5);
        std::vector<uint8_t> rgba(result.w * result.h * 4);
        glGetTextureImage(result.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.size(), rgba.data());
        assert(result.w == at_scale(half ? 32 : 64) && result.h == at_scale(half ? 16 : 32));
        for (size_t i = 0; i < rgba.size(); i += 4)
            assert(rgba[i] == 255 && !rgba[i+1] && !rgba[i+2] && rgba[i+3] == 255);
    }
    opt.interpolate = true;
    assert(color_discards == (fast_scene ? 2 : 0));
    poison = false;
    assert(glGetError() == GL_NO_ERROR);
    std::puts("PASS replay depth discard, live depth retained, clear plus tail and full restore");
    std::puts(fast_scene ? "PASS single-use replay snapshot and full/half copy overwrite" :
                           "PASS 0.21 snapshot and copy fallback");
}

// Check the final scaled blit before the window swaps. The back buffer is
// undefined after the real swap. Its RGB format may have fewer than 8 bits.
extern "C" bool __real_SDL_GL_SwapWindow(SDL_Window*);
void check_final_blit(int expectedCenter) {
    const int zoom = windowHeight / 360;
    const int origin = (windowWidth - width * zoom) / 2;
    std::vector<uint8_t> row(windowWidth * 4);
    glReadPixels(0, windowHeight / 2, windowWidth, 1, GL_RGBA, GL_UNSIGNED_BYTE, row.data());
    for (int x = 0; x < windowWidth; ++x) {
        bool covered = x >= origin + (expectedCenter - 40) * zoom && x < origin + (expectedCenter + 40) * zoom;
        const bool prop = expectedProp >= 0 && x >= origin + (expectedProp - 10) * zoom &&
                          x < origin + (expectedProp + 10) * zoom;
        if ((row[x * 4 + 2] > 100) != covered || (row[x * 4] > 100) != prop) {
            std::fprintf(stderr, "Picture %llu at x=%d, expected centres %d and %d, saw RGB %u %u %u\n",
                         (unsigned long long)ist.shown, x, expectedCenter, expectedProp,
                         row[4*x], row[4*x+1], row[4*x+2]);
            std::abort();
        }
    }
    if (zoom == 3) {
        std::vector<uint8_t> col(windowHeight * 4);
        glReadPixels(origin + expectedCenter * zoom, 0, 1, windowHeight, GL_RGBA, GL_UNSIGNED_BYTE, col.data());
        for (int y = 0; y < windowHeight; ++y) {
            bool covered = y >= windowHeight * 3 / 8 && y < windowHeight * 5 / 8;
            assert((col[y * 4 + 2] > 100) == covered);
        }
    }
}

extern "C" bool __wrap_SDL_GL_SwapWindow(SDL_Window* window) {
    check_final_blit(expectedCenter);
    return __real_SDL_GL_SwapWindow(window);
}

// Verify the same replay and transfer through the actual threaded show_put
// path. This wrapper runs in the other context and reads only fixed data.
static constexpr int centers[] = {240, 260, 280, 300, 320, 340, 360, 380, 400, 440, 460, 480};
static unsigned checked = 0;
static const auto producer = std::this_thread::get_id();
static bool pressure_test = false, overlap_test = false;
static std::atomic<bool> hold_swap{false}, arrived{false};
// Simulate delayed GPU markers without disturbing the real shared-context
// dependencies. Only producer-side, zero-timeout probes see a timeout.
extern "C" decltype(glClientWaitSync) __real_glClientWaitSync;
extern "C" GLenum __wrap_glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) {
    if (hold_swap.load() && std::this_thread::get_id() == producer && !flags && !timeout)
        return GL_TIMEOUT_EXPIRED;
    return __real_glClientWaitSync(sync, flags, timeout);
}
extern "C" decltype(eglSwapBuffers) __real_eglSwapBuffers;
extern "C" EGLBoolean __wrap_eglSwapBuffers(EGLDisplay d, EGLSurface surface) {
    assert(checked < std::size(centers));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    if (pressure_test) {
        const int actual[] = {240, overlap_test ? 260 : 280, overlap_test ? 280 : 300, 320, 340, 360};
        assert(checked < 6);
        check_final_blit(actual[checked++]);
        if (checked == 1) {
            arrived = true;
            const auto end = Clock::now() + std::chrono::seconds(5);
            while (hold_swap) { assert(Clock::now() < end); SDL_Delay(1); }
        }
    } else check_final_blit(centers[checked++]);
    return __real_eglSwapBuffers(d, surface);
}

// Hold the first swap, enqueue a pair, then offer a second pair with two
// unsignalled game frames. After release, verify the next midpoint returns.
static void test_pressure() {
    pressure_test = true;
    overlap_test = std::getenv("TLS_016_GPU") == nullptr;
    hold_swap = true;
    assert(phone_presenter.start() && phone_presenter.gpu_pacing() == overlap_test);
    submit_quad(-.25f);
    auto deadline = Clock::now() + std::chrono::seconds(5);
    while (!arrived) { assert(Clock::now() < deadline); SDL_Delay(1); }
    assert(!phone_presenter.pair_would_overflow());
    submit_quad(-.125f);
    assert(phone_queue.two_pending() && phone_presenter.pair_would_overflow());
    submit_quad(0.f);
    assert(ist.busy == unsigned(overlap_test) && ist.frames == 2u - unsigned(overlap_test));
    assert(phone_output.pressure_skips == unsigned(overlap_test));
    assert(bool(trace_work.gpu_flags & tls_trace::PressureSkip) == overlap_test);
    hold_swap = false;
    TlsFramePerf perf;
    auto drain = [&](unsigned expected) {
        auto end = Clock::now() + std::chrono::seconds(5);
        while (phone_output.frames < expected) {
            assert(!phone_presenter.failed() && Clock::now() < end);
            SDL_Delay(1);
            phone_presenter.take().merge(phone_output, perf);
        }
        assert(phone_output.frames == expected);
    };
    drain(4);
    assert(phone_output.thread_drops == unsigned(!overlap_test));
    submit_quad(.125f);
    drain(6);
    assert(phone_output.midpoint_pacing == (overlap_test && !std::getenv("TLS_017_PACING") &&
                                             !std::getenv("TLS_018_PACING")));
    assert(phone_output.protect_targets == (overlap_test && !std::getenv("TLS_017_PACING") &&
                                             !std::getenv("TLS_020_TARGETS")));
    assert(phone_output.early_flushes == 2u * unsigned(overlap_test));
    assert(phone_presenter.stop() && checked == 6);
    std::printf("PASS simulated GPU pressure at 3x, %s, real pixels and midpoint recovery\n",
                phone_output.protect_targets ? "0.21" :
                overlap_test ? (std::getenv("TLS_017_PACING") ? "0.17" : std::getenv("TLS_018_PACING") ? "0.18" : "0.19") : "0.16");
}

#ifdef TLS_DEVICE_WIIKIT
// The full clock and SDL audio driver are exercised in freeze.cpp. This
// harness checks actual pixels and the presentation thread across a pause.
void tls_play::open_menu() { assert(false); }
void tls_freeze_time(bool) {}
#endif

static void test_threaded() {
    auto trace_dir = std::getenv("TLS_TEST_TRACE");
    if (trace_dir) {
        assert(tls_trace::start(trace_dir, 7 | 1024 | 32768, 12));
        assert(tls_trace::rolling());
        assert(tls_motion_log::start(trace_dir, tls_trace::ring->header.session));
    }
    paced = true;
    auto context = SDL_GL_GetCurrentContext();
    auto surface = eglGetCurrentSurface(EGL_DRAW);
    TlsPresentationLifecycle lifecycle(phone_presenter);
    assert(lifecycle.installed() && phone_presenter.start());
    auto notify = [](SDL_EventType type) {
        SDL_Event e{};
        e.type = type;
        assert(SDL_PushEvent(&e)); // Verify watch delivery before polling.
        SDL_FlushEvent(type);
    };
    TlsFramePerf timing;
    for (int i = 0; i < 7; ++i) {
        if (trace_dir && (i == 1 || i == 4)) tls_trace::bookmark = true;
        q_frames = (i == 5);
        submit_quad((i - 2) * .125f);
        const auto limit = Clock::now() + std::chrono::seconds(5);
        const unsigned expected = 1 + 2 * i - unsigned(i >= 5);
        do {
            assert(!phone_presenter.failed() && Clock::now() < limit);
            SDL_Delay(1);
            phone_presenter.take().merge(phone_output, timing);
        } while (phone_output.frames < expected);
        assert(phone_output.frames == expected && !phone_output.thread_drops);
        assert(showq.empty() && glGetError() == GL_NO_ERROR);
#ifdef TLS_DEVICE_WIIKIT
        if (i == 1 || i == 3) {
            tls_play::set(true);
            std::thread cpu(tls_play::checkpoint);
            while (!tls_play::parked.load()) SDL_Delay(1);
            SDL_Delay(160);
            assert(phone_presenter.active() && !phone_presenter.failed());
            assert(phone_presenter.take().output.frames == 0);
            tls_play::set(false);
            cpu.join();
        }
#endif
        if (i == 3) {
            notify(SDL_EVENT_WILL_ENTER_BACKGROUND);
            assert(!phone_presenter.active() && lifecycle.suspended());
            assert(eglGetCurrentSurface(EGL_DRAW) == surface);
            assert(SDL_GL_MakeCurrent(win, nullptr));
            notify(SDL_EVENT_WILL_ENTER_FOREGROUND);
            assert(lifecycle.suspended() && !lifecycle.resumed());
            assert(SDL_GL_MakeCurrent(win, context));
            notify(SDL_EVENT_DID_ENTER_FOREGROUND);
            assert(!lifecycle.suspended() && lifecycle.resumed() && !lifecycle.resumed());
            assert(phone_presenter.start());
        }
    }
    lifecycle.close();
    assert(!phone_presenter.active() && eglGetCurrentSurface(EGL_DRAW) == surface);
    assert(checked == 12 && phone_output.middle == 5);
#ifdef TLS_DEVICE_WIIKIT
    // The second pause overlaps lifecycle teardown, which already resets
    // timing. The first must not count the idle gap as a displayed frame.
    assert(phone_output.intervals == 9);
    std::puts("PASS pause on a live presenter, lifecycle restart and uninterrupted midpoint pixels");
#else
    assert(phone_output.intervals == 10);
#endif
    assert(cnt.frames == 7 && ist.frames == 5 && ist.busy == 1 && !ist.dropped);
    const auto gpu = phone_queue.take();
    assert(gpu.polls == 6 && !gpu.failures);
    assert(timing.present.count() > 0 && phone_output.peak_queue <= 3);
    // Resume in the SDL context and verify the fallback can immediately
    // recycle the ring and present the next two images.
    submit_quad(.375f);
    check_picture(460, true, 3);
    check_picture(440, false, 3);
    if (trace_dir) {
        using namespace tls_trace;
        assert(ring->header.last == 12);
        unsigned marked = 0, samples = 0, replays = 0, skips = 0, draws = 0;
        for (unsigned j = 0; j < ring->header.last; ++j) {
            auto& p = ring->pictures[j];
            assert(p.id == j+1 && p.game && p.enqueue <= p.begin && p.begin <= p.blit_end);
            assert(p.blit_end <= p.swap_begin && p.swap_begin <= p.swap_end);
            assert(p.width == 1920 && p.height == 1344 && p.segment == 1 + unsigned(j >= 7));
            assert((p.flags & Swapped) && !(p.flags & (Failed | Evicted)));
            assert(p.activity & tls_trace::MidpointPacing);
            assert(p.activity & tls_trace::ProtectTargets);
            assert((p.flags & GpuPacing) && (p.flags & FenceChecked) && !(p.flags & PressureSkip));
            if (p.flags & Middle) assert(p.flags & RealFlush);
            marked += !!(p.flags & Mark);
            samples += !!(p.flags & Sample);
            replays += !!(p.flags & Middle);
            skips += p.behind;
            draws += p.draws;
        }
        assert(marked == 2 && samples >= 2 && replays == 5 && skips == 1 && draws == 12);
        tls_motion_log::finish();
        finish();
        std::puts("PASS GX workload, paired pictures, two trace segments, marks and thumbnail requests");
    }
    std::puts("PASS GX replay to shared EGL presenter at 3x, 7 real + 5 interpolated, pause, resume and fallback");
}

static void check_async_shaders(bool bootstrap, float scale) {
    assert(phone_async.active() && standin && scale == 3);
    if (bootstrap) {
        assert(!phone_prepare && cnt.linked == 1);
        for (unsigned i = 0; i < 95; ++i) {
            bp[0xc0] = 0x80000 | ((i / 12) << 12) | ((i % 12) << 8) | 0xdd;
            assert(program_for(0) != standin);
            phone_shader_boundary();
            assert(phone_prepare == (i == 94));
        }
        assert(cnt.linked == 96);
        bp[0xc0] = 0x87bdd;
        assert(program_for(0) == standin);
        assert(phone_output.learned == 1);
        std::puts("PASS 96 initial shader links then live learning in the same session");
        return;
    }
    assert(phone_prepare && !cnt.linked && phone_output.learned == 1);
    // A delayed worker fence may never block a draw. Re-request the same
    // GLSL through two distinct GX keys and exercise the hot lookup cache.
    auto key = bp[0x27];
    for (unsigned i = 0; i < 8; ++i) {
        bp[0x27] = key ^ (i & 1);
        assert(program_for(0) == standin);
    }
    assert(programs_by_source.size() == 1 && programs.size() >= 2);
    auto expire = Clock::now() + std::chrono::seconds(10);
    while (!phone_async.complete() && Clock::now() < expire)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(phone_async.complete());
    phone_shader_boundary();
    assert(!phone_async.promoted && program_for(0) == standin);
    hold_swap = false;
    while (!phone_async.promoted && Clock::now() < expire) {
        phone_shader_boundary();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const GLuint specialized = program_for(0);
    assert(phone_async.promoted == 1 && glIsProgram(specialized) && specialized != standin);
    bp[0x27] = key;
    assert(program_for(0) == specialized);
    const auto before = phone_output.fallback;
    submit_quad(.5f);
    check_picture(480, true, scale);
    check_picture(480, false, scale);
    assert(before == phone_output.fallback && !cnt.linked);
    // Force cache rehashes as a new area adds 96 different materials,
    // including a burst which arrives before the first job completes.
    auto material = [](unsigned i) {
        bp[0xc0] = 0x80000 | ((i / 12) << 12) | ((i % 12) << 8) | 0xdd;
        return program_for(0);
    };
    for (unsigned i = 0; i < 96; ++i) {
        assert(material(i) == standin && material(i) == standin && material(i) == standin);
        if (i == 0) phone_shader_boundary();
    }
    expire = Clock::now() + std::chrono::seconds(45);
    while (phone_async.promoted < 97 && Clock::now() < expire) {
        phone_shader_boundary();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(phone_async.promoted == 97 && phone_async.failed == 0 && cnt.linked == 0);
    for (unsigned i = 0; i < 96; ++i) assert(material(i) != standin);
    bp[0xc0] = 0xfff0;
    assert(program_for(0) == specialized);
    std::puts("PASS 96-material burst, no renderer-thread links or failed specializations");
    // Leave one job outstanding for shutdown.
    bp[0xc0] = 0x87bcd;
    for (unsigned i = 0; i < 8; ++i) assert(program_for(0) == standin);
    phone_shader_boundary();
    std::puts("PASS live shared shader, delayed fence, GX aliases, specialized real and middle pixels");
}

int main(int argc, char** argv) {
    assert(argc == 3);
    if (auto* dir=std::getenv("TLS_TEST_SHADOW_DIR")) {
        assert(tls_shadow_capture::start(dir));
        std::atexit(tls_shadow_capture::finish);
    }
    const float scale = std::atof(argv[1]);
    const bool smooth = std::atoi(argv[2]) == 60;
    // Verify both a full HD handheld and the 1920-wide picture within a
    // wider display, using the actual 1920 x 1344 source and Android blit.
    if (scale == 3.f) {
        windowHeight = 1080;
        windowWidth = smooth ? 2340 : 1920;
    }
    assert(SDL_Init(SDL_INIT_VIDEO));
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    win = SDL_CreateWindow("Interpolation", windowWidth, windowHeight, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    assert(win);
    auto context = SDL_GL_CreateContext(win);
    assert(context);
    VideoOptions o{};
    o.widescreen = true;
    o.interpolate = smooth;
    o.scale = scale;
    if (auto path = std::getenv("TLS_TEST_SHADER_CACHE")) o.shader_cache = path;
    // Run a fresh process for preparation and each measured pass. Exercise
    // the actual filesystem copy and the renderer that opens that copy.
    const char* suite = std::getenv("TLS_TEST_CACHE_SUITE");
    int slot = -1;
    if (suite) {
        slot = std::stoi(std::getenv("TLS_TEST_CACHE_SLOT"));
        assert(slot >= 0 && slot <= 7);
        const std::filesystem::path root(suite);
        const int id = 1230 + slot;
        std::filesystem::create_directories(root / "benchmark20/123");
        auto dir = tls_bench::prepare(root, id);
        tls_bench::seed(root / "normal", dir);
        assert(tls_shader_cache_ready(dir) == !tls_bench::warming(id));
        if (tls_bench::warming(id)) setenv("TLS_SYNC_SHADERS", "1", 1);
        else unsetenv("TLS_SYNC_SHADERS");
        o.shader_cache = (dir / "gx-es-v2").string();
    }
    tls_refine_motion = !std::getenv("TLS_TEST_030");
    video_configure(o);
    S_most = S_least = S;
    tls_gles_stream(true);
    setup();
    assert(glGetError() == GL_NO_ERROR && !pres_on);
    if (std::getenv("TLS_TEST_MATERIALS")) { check_materials(); return 0; }

    if (std::getenv("TLS_TEST_PRESENTER") || std::getenv("TLS_TEST_CUT") || std::getenv("TLS_TEST_MOTION")
            || std::getenv("TLS_TEST_ATTACHMENT")) {
        const char* walk = std::getenv("TLS_TEST_WALK");
        assert(smooth && (scale == 3 || (walk && std::strcmp(walk, "masks") == 0)));
        if (walk) {
            const std::string test(walk);
            if (test == "masks") check_masks();
            else if (test == "companion" || test == "rigid-grip" || test == "spatial") {
                if (auto* dir = std::getenv("TLS_TEST_WEAPON_DIR")) {
                    assert(tls_trace::start(dir, 7|1024|32768|(1<<20), 12));
                    assert(tls_weapon::start(dir,tls_trace::ring->header.session));
                }
                if (auto* dir = std::getenv("TLS_TEST_GUARD_DIR"))
                    assert(tls_motion_log::start(dir, 12345));
                if (test == "companion") check_companion();
                else if (test == "rigid-grip") check_rigid_grip();
                else check_spatial_guard();
                tls_weapon::finish();
                if (std::getenv("TLS_TEST_WEAPON_DIR")) tls_trace::finish();
                tls_motion_log::finish();
            }
            else if (test == "orbit") check_orbit();
            else if (test == "zoom") check_zoom();
            else if (test == "lighting") check_palette_lighting();
            else if (test == "poses") check_poses();
            else if (test == "lights") check_light_sheets();
            else if (test == "spike") check_spike(false);
            else if (test == "inherit") check_spike(true);
            else if (test == "draw-order") check_draw_order();
            else if (test == "projected") check_projected_pieces();
            else if (test == "torch") check_torch();
            else if (test == "rigid-turn") check_rigid_turn();
            else if (test == "rigid-swap") check_torch(true, 1);
            else if (test == "indexed-swap") check_torch(true, 2);
            else if (test == "ordinary-swap") check_torch(true, 3);
            else if (test == "sections") check_torch(true);
            else if (test == "history") check_efb_history();
            else if (test.starts_with("s49-")) check_smooth49(test);
            else if (test.starts_with("proxy-")) {
                tls_smooth49=test!="proxy-off";
                check_shadow_proxy(test);
            }
            else if (test.starts_with("receiver-")) check_shadow(true,false,test);
            else if (test == "shadow-guards") check_shadow_guards();
            else if (test == "shadow-rigid" || test == "shadow-rigid-off") {
                tls_smooth49 = test == "shadow-rigid";
                check_shadow(true,true);
            }
            else if (test == "shadow" || test == "shadow-moving" || test == "shadow-off") {
                tls_shadow_motion = test != "shadow-off";
                check_shadow(test != "shadow");
            }
            else if (test == "vaults") check_vaults();
            else if (test == "moving" || test == "centred") check_joints(true, test == "centred");
            else if (test == "joints") { check_joints(); check_pivots(); check_guarded_pair(); }
            else check_walk(test);
        }
        else if (std::getenv("TLS_TEST_ATTACHMENT")) { check_attachment(); check_shape_normals(); }
        else if (std::getenv("TLS_TEST_MOTION")) check_motion();
        else if (std::getenv("TLS_TEST_CUT")) check_cut();
        else if (std::getenv("TLS_TEST_PRESSURE")) test_pressure();
        else test_threaded();
        phone_async.shutdown();
        phone_queue.shutdown();
        tls_gles_unpack_stop();
        SDL_GL_DestroyContext(context);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 0;
    }

    const bool async_test = std::getenv("TLS_TEST_ASYNC") != nullptr;
    const bool bootstrap = std::getenv("TLS_BOOTSTRAP_SHADERS") != nullptr;
    if (async_test && !bootstrap) hold_swap = true;
    // The ninth picture wraps the eight-slot ring. Then simulate one waiting
    // frame to test the 30 FPS fallback and the resumption of interpolation.
    for (int i = 0; i < 7; ++i) {
        q_frames = (i == 5);
        submit_quad((i - 2) * .125f);
        const bool mid = smooth && i != 0 && i != 5;
        assert(showq.size() == (smooth ? 1u + mid : 0u));
        if (mid) check_picture(240 + 40 * i - 20, true, scale);
        check_picture(240 + 40 * i, false, scale);
        assert(showq.empty() && S == scale);
    }
    present();   // redisplay the last picture without counting it as new
    const unsigned extra = smooth ? 5 : 0;
    assert(cnt.frames == 7 && cnt.presents == 8 + extra && ist.frames == extra);
    assert(!ist.dropped && (!smooth || (ist.shown == 12 && ist.repeats == 1 && ist.busy == 1)));
    assert(phone_output.frames == 7 + extra && phone_output.middle == extra);
    if (async_test) check_async_shaders(bootstrap, scale);
    if (auto phase = std::getenv("TLS_TEST_CACHE_PASS")) {
        const std::string pass(phase);
        const bool cold = pass == "cold", sync = pass == "sync";
        const bool unsupported = pass == "unsupported";
        assert(!phone_async.active());
        assert(phone_prepare == !sync && (standin == 0) == unsupported);
        assert(programs_by_source.size() == 1);
        const auto prog = programs_by_source.begin()->second;
        assert(prog && (prog == standin) == cold);
        assert(phone_output.learned == unsigned(cold));
        assert(phone_output.fallback == (cold ? cnt.draws : 0));
        assert(cnt.linked == unsigned(sync || unsupported));
        if (pass == "first-restart") assert(phone_links == 1);
        else if (pass == "binary-restart") assert(phone_links == 0 || program_binary(prog).empty());
        else assert(phone_links == 0);
        std::printf("PASS shader cache %s, %u links at startup, %u during play\n",
                    phase, phone_links, unsigned(cnt.linked));
    }
    if (suite) {
        assert(phone_prepare == (slot < 6));
        assert(!phone_output.fallback && !phone_output.learned && cnt.draws);
        for (unsigned a = 0; a < 8; ++a) {
            for (unsigned b = 0; b < 12; ++b) {
                bp[0xc0] = 0x80000 | (a << 12) | (b << 8) | 0xdd;
                auto prog = program_for(0);
                assert(prog && prog != standin);
            }
        }
        assert(programs_by_source.size() >= 64);
        assert(slot >= 6 ? cnt.linked >= 64 : cnt.linked == 0);
        assert(!phone_output.learned && !phone_output.fallback);
        assert(tls_shader_cache_ready(std::filesystem::path(o.shader_cache).parent_path()));
        assert(!tls_shader_cache_ready(std::filesystem::path(suite) / "normal"));
        std::printf("PASS shader suite slot %d: %zu materials, %u linked in play, zero fallback draws\n",
                    slot, programs_by_source.size(), unsigned(cnt.linked));
        phone_async.shutdown();
        phone_queue.shutdown();
        tls_gles_unpack_stop();
        SDL_GL_DestroyContext(context);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 0;
    }
    auto gpu = phone_queue.take();
    assert(async_test || (gpu.polls == 6 && !gpu.failures));
    if (!async_test && smooth && scale > 1.f && !std::getenv("TLS_TEST_CACHE_PASS")) check_depth_restore();
    if (smooth && scale == 1.f) {
        check_backlog();
        if (!std::getenv("TLS_LEGACY_PACING")) check_between_passes();
    }
    phone_async.shutdown();
    phone_queue.shutdown();
    assert(glGetError() == GL_NO_ERROR);
    tls_gles_unpack_stop();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(win);
    SDL_Quit();
    std::printf("PASS %dx%d to %dx%d, %s FPS mode, 7 real + %u interpolated\n",
                int(width * scale), int(height * scale), windowWidth, windowHeight, argv[2], extra);
}
