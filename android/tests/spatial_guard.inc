// A recycled joint can survive a per-mesh history check. Keep the visible
// quad 68 pixels high at 3x except during a genuine rapid joint movement.
// The camera and model move independently, so freezing the pose also fails.
void check_spatial_guard() {
    enum Variant { NewSlot, LocalShift, MixedPasses, NoHistory, FastJoint, ShiftedJoint };
    struct Case { const char* name; Variant kind; float displacement; };
    const Case cases[] = {
        {"palette slot 3 to 9", NewSlot, .50f},
        {"local position change", LocalShift, .40f},
        {"incompatible previous passes", MixedPasses, .55f},
        {"outside local matching tolerance", NoHistory, .50f},
        {"rapid joint extension and return", FastJoint, .50f},
        {"rapid joint with uniform local shift", ShiftedJoint, .50f},
    };
    int failures = 0;
    std::vector<uint8_t> px(3 * width * 3 * height * 4);
    // Exercise more than the original failing draws. Keep the expected
    // joint rise an integer number of pixels to avoid edge ambiguity.
    const unsigned rounds = std::getenv("TLS_TEST_SPATIAL_SWEEP") ? 16 : 1;
    for (unsigned rig = 0; rig < rounds * std::size(cases); ++rig) {
        const auto& [name, kind, offset] = cases[rig % std::size(cases)];
        const unsigned turn = rig / std::size(cases);
        const float displacement = turn ? (130 + (rig * 47) % 107) / 336.f : offset;
        const float drive = turn & 1 ? -.02f : .02f;
        const float camera = turn & 2 ? -.01f : .01f;
        const uint8_t primitive[] = {0x80, 0x90, 0x98, 0xa0};
        const int corners[][6] = {{0,1,2,3}, {0,1,2,0,2,3}, {0,1,3,2}, {0,1,2,3}};
        const unsigned shape = turn / 4;
        const uint32_t vertices = shape == 1 ? 6 : 4;
        const uint32_t tag = 0x700 + 0x10 * rig;
        for (int frame = 0; frame < 3; ++frame) {
            const float root = frame * drive, pan = frame * camera;
            const bool rapid = kind == FastJoint || kind == ShiftedJoint;
            const float local = frame * (kind == LocalShift ? .0002f : kind == ShiftedJoint ? .003f : 0.f);
            const unsigned top = kind == NewSlot && frame ? 9 + 3 * (turn % 7) : 3;
            auto bytes = std::make_shared<std::vector<uint8_t>>();
            auto put = [&](auto v) {
                const auto* p = reinterpret_cast<const uint8_t*>(&v);
                bytes->insert(bytes->end(), p, p + sizeof v);
            };
            auto xfval = [&](uint16_t addr, auto v) {
                put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(v);
            };
            auto reg = [&](uint32_t addr, uint32_t v) {
                put(uint8_t(VC_BP)); put((addr << 24) | v);
            };
            auto matrix = [&](float x, float y, float z) {
                for (float v : {1.f,0.f,0.f,x, 0.f,1.f,0.f,y, 0.f,0.f,1.f,z}) put(v);
            };
            auto load = [&](int row, uint32_t id, float y) {
                if (id) {
                    put(uint8_t(VC_XFPOSE)); put(id); put(21u + rig);
                    put(root); put(0.f); put(-1.f);
                }
                put(uint8_t(VC_XF)); put(uint16_t(row * 4)); put(uint16_t(12));
                matrix(root + pan, y, -1.f);
            };
            put(uint8_t(VC_VIEW)); matrix(pan, 0.f, 0.f);
            for (int a : {0x101A, 0x101D}) xfval(a, width / 2.f);
            for (int a : {0x101B, 0x101E}) xfval(a, height / 2.f);
            xfval(0x101F, 4194304.f);
            xfval(0x1020, 1.f); xfval(0x1022, 1.f); xfval(0x1026, 0u);
            reg(0x21, ((width - 1) << 12) | (height - 1));
            reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
            reg(0xf3, 0x3f0000); reg(0xc0, 0xfff0); reg(0xc1, 0xff80);
            reg(0xe0, 192 | (255u << 12)); reg(0xe1, 32 | (64u << 12));
            auto draw_quad = [&] {
                put(uint8_t(VC_DRAW)); put(primitive[shape]); put(uint8_t(0));
                put(uint32_t(1)); put(7ull | (7ull << top)); put(vertices); put(vertices);
                for (unsigned j = 0; j < vertices; ++j) {
                    const int i = corners[shape][j];
                    GVtx v{};
                    v.mtx[0] = i >= 2 ? top : 0;
                    // A common small translation changes even the first
                    // and last vertices. NoHistory instead widens the lower
                    // edge symmetrically so no uniform shift matches it.
                    v.pos[0] = local + (i == 1 || i == 2 ? .05f : -.05f);
                    if (kind == NoHistory && frame && i < 2) v.pos[0] += i ? .003f : -.003f;
                    v.pos[1] = i >= 2 ? .05f : -.05f;
                    put(v);
                }
            };
            load(0, tag, 0.f);
            if (rapid) {
                // Same tag at every endpoint, moving up and back in two
                // ticks. Both halfway pictures must show half the reach.
                load(top, tag + 4, frame == 1 ? displacement : 0.f);
            } else {
                if (!frame && kind != MixedPasses) load(6, tag + 8, displacement);
                load(top, tag + (frame ? 8 : 4), 0.f);
            }
            draw_quad();
            if (!frame && kind == MixedPasses) {
                // Two internally consistent previous poses. The next
                // frame uses the first pose's lower tag and the second
                // pose's upper tag. Each row can match a different pass.
                reg(0x41, 0);
                load(0, tag + 12, displacement);
                load(top, tag + 8, displacement);
                draw_quad();
                reg(0x41, 0x18);
            }
            reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
            reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
            put(uint8_t(VC_FRAME));
            exec(bytes);
            // Skip the transition between two unrelated test rigs.
            if (!frame && rig && !showq.empty() && show_mid[showq.front()]) showq.pop_front();
            for (int mid = frame != 0; mid >= 0; --mid) {
                assert(!showq.empty() && show_mid[showq.front()] == bool(mid));
                const Tex& t = show_ring[showq.front()];
                assert(t.w == 3 * width && t.h == 3 * height);
                glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
                assert(glGetError() == GL_NO_ERROR);
                int lo = t.h, hi = -1, count = 0;
                double sum = 0;
                for (int j = 0; j < t.w * t.h; ++j) if (px[j * 4] == 192) {
                    lo = std::min(lo, j / t.w);
                    hi = std::max(hi, j / t.w);
                    sum += j % t.w + .5;
                    ++count;
                }
                // 638.4 .. 705.6 covers exactly 68 sample centres, 638.5 .. 705.5.
                const double rise = rapid ? displacement * (mid ? .5 : frame == 1) : 0.;
                const int expectedHi = 705 + int(std::lround(rise * t.h / 2));
                const double expectedX = (1. + (drive + camera) * (frame - .5 * mid) + local) * t.w / 2;
                const double x = sum / std::max(1, count);
                if (lo != 638 || hi != expectedHi || std::abs(x - expectedX) > 1.) {
                    std::fprintf(stderr, "%s frame %d %s rows %d..%d expected 638..%d, x %.2f expected %.2f\n",
                                 name, frame, mid ? "mid" : "real", lo, hi, expectedHi, x, expectedX);
                    ++failures;
                }
                showq.pop_front();
            }
            assert(showq.empty());
        }
    }
    assert(!failures);
    std::printf("PASS %u pictures with slot changes, local motion, conflicting passes and rapid extension\n", 30*rounds);
}
