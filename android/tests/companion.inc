// A skin quad and a separately drawn detail share one upper joint.
// The palette name is reused. Its previous load came from a different
// local origin, and the detail has no edge crossing a joint of its own.
// Verify both pictures, both orders, and a change of slot for the detail.
void check_companion() {
    std::vector<uint8_t> px(3 * width * 3 * height * 4);
    int misses = 0;
    for (unsigned rig = 0; rig < 4; ++rig) {
        const bool detailFirst = rig & 1;
        const unsigned slot = rig & 2 ? 9 : 3;
        const uint32_t tag = 0x700 + 0x10 * rig;
        for (int frame=0; frame<3; ++frame) {
            const float root = frame*.02f, pan = frame*.01f;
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
            auto draw_part = [&](bool detail) {
                const unsigned upper = detail ? slot : 3;
                const unsigned lower = detail ? upper : 0;
                if (detail && slot != 3) load(slot, tag + 8, frame ? 0.f : .5f);
                reg(0xe0, (detail ? 96 : 192) | (255u << 12)); reg(0xe1, 32 | (64u << 12));
                put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
                put(1u); put((7ull << lower) | (7ull << upper)); put(4u); put(4u);
                for (int i=0; i<4; ++i) {
                    GVtx v{};
                    v.mtx[0] = i >= 2 ? upper : lower;
                    v.pos[0] = (detail ? .16f : 0.f) + (i == 1 || i == 2 ? .05f : -.05f);
                    v.pos[1] = i >= 2 ? .05f : -.05f;
                    // In the first mesh the bind point is half a unit
                    // lower, cancelled by its upper-row translation.
                    // Both draws change geometry, leaving no direct
                    // previous match for either on the second tick.
                    if (!frame && v.mtx[0] == upper) v.pos[1] -= .5f;
                    put(v);
                }
            };
            load(0, tag, 0.f);
            load(3, tag + 8, frame ? 0.f : .5f);
            draw_part(detailFirst);
            draw_part(!detailFirst);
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
                for (int detail = 0; detail <= 1; ++detail) {
                    int lo = t.h, hi = -1, count = 0;
                    double sum = 0;
                    for (int j = 0; j < t.w * t.h; ++j) if (px[j * 4] == (detail ? 96 : 192)) {
                        lo = std::min(lo, j / t.w);
                        hi = std::max(hi, j / t.w);
                        sum += j % t.w + .5;
                        ++count;
                    }
                    const double expectedX = (1. + .03 * (frame - .5 * mid) + .16 * detail) * t.w / 2;
                    const double x = sum / std::max(1, count);
                    if (lo != 638 || hi != 705 || std::abs(x - expectedX) > 1.) {
                        std::fprintf(stderr, "companion %s slot %u frame %d %s %s rows %d..%d x %.2f expected %.2f\n",
                                     detailFirst ? "first" : "last", slot, frame, mid ? "mid" : "real",
                                     detail ? "detail" : "skin", lo, hi, x, expectedX);
                        ++misses;
                    }
                }
                showq.pop_front();
            }
            assert(showq.empty());
        }
    }
    assert(!misses);
    std::puts("PASS detached detail follows its skin across draw orders and palette slots");
}
