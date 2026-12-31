// A two-joint quad with the upper and lower edges on different rows. Both
// endpoints have the same height. A bad pairing stretches only the middle
// picture, so check the rendered pixels of every picture, including recovery.
void check_spike(bool stale) {
    enum Variant { Basic, Tint, Colour, InnerUV, FirstUV, Normal, Materials, OtherMesh,
                   Conflict, TextureChange, Combined };
    struct Case {
        const char* name;
        int firstPasses, laterPasses;
        Variant variant = Basic;
    };
    const Case cases[] = {
        {"stationary alias", 1, 1},
        {"moving alias", 1, 1},
        {"identical passes", 2, 2},
        {"lighting passes", 2, 2, Tint},
        {"removed pass", 2, 1},
        {"added pass", 1, 2},
        {"vertex colour", 1, 1, Colour},
        {"interior UV", 1, 1, InnerUV},
        {"first UV", 1, 1, FirstUV},
        {"vertex normal", 1, 1, Normal},
        {"two materials", 2, 2, Materials},
        {"different interior position", 2, 2, OtherMesh},
        {"conflicting history", 2, 1, Conflict},
        {"33 identical passes", 33, 33},
        {"texture ID change", 1, 1, TextureChange},
        {"colour, UV and lighting", 2, 2, Combined},
    };
    int failures = 0;
    std::vector<uint8_t> px(3 * width * 3 * height * 4);
    for (unsigned rig = 0; rig < (stale ? 1u : std::size(cases)); ++rig) {
        const auto& scene = cases[rig];
        const char* name = stale ? "inherited row" : scene.name;
        const Variant variant = scene.variant;
        const bool moving = rig != 0;
        const uint32_t tag = 0x500 + 0x10 * rig;
        for (int frame = 0; frame < 3; ++frame) {
            const float root = moving * frame * .02f, pan = moving * frame * .01f;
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
                    put(uint8_t(VC_XFPOSE)); put(id); put(11u + rig);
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
            load(0, tag, 0.f);
            if (stale) {
                // The second draw inherits row 3 from the previous frame.
                if (frame != 1) load(3, 0, 0.f);
            } else {
                // Another joint of the same model supplies the new tag's
                // history, but it has never moved the top of this mesh.
                if (!frame) load(6, tag + 8, 1.f);
                load(3, tag + (frame ? 8 : 4), 0.f);
            }
            const int passes = frame ? scene.laterPasses : scene.firstPasses;
            for (int pass = 0; pass < passes; ++pass) {
                // Keep red constant for readback while varying the material.
                if (variant == Tint || variant == Combined)
                    reg(0xe1, (pass ? 128u : 32u) | (64u << 12));
                if (variant == Materials || variant == TextureChange) {
                    reg(0x28, 0x40);
                    put(uint8_t(VC_TEXBIND)); put(uint8_t(0));
                    put(uint32_t(1234 + (variant == Materials ? pass : frame)));
                } else reg(0x28, 0);
                if (pass && (variant == OtherMesh || variant == Conflict)) {
                    // Add a second pose to history without changing the image.
                    // For Conflict the geometry also matches, so there is no
                    // unique previous pose. The moving root is still valid.
                    reg(0x41, 0);
                    load(3, tag + 12, .20f);
                }
                put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
                put(uint32_t(1)); put(uint64_t(0x3f)); put(uint32_t(4)); put(uint32_t(4));
                for (int i = 0; i < 4; ++i) {
                    GVtx v{};
                    v.mtx[0] = i >= 2 ? 3 : 0;
                    v.pos[0] = i == 1 || i == 2 ? .05f : -.05f;
                    v.pos[1] = i >= 2 ? .05f : -.05f;
                    if (variant == Colour || variant == Combined) v.col[0][0] = 240 + frame;
                    if (variant == InnerUV && i == 1) v.tc[0][0] = frame * .15f;
                    if (variant == FirstUV || variant == Combined) v.tc[0][0] = i % 2 + frame * .1f;
                    if (variant == Normal) v.nrm[0] = frame * .1f;
                    if (variant == OtherMesh && pass && i == 2) v.pos[1] += .01f;
                    put(v);
                }
            }
            reg(0x41, 0x18); // restore colour writes for the EFB clear
            // A future load must not change any vertex already submitted.
            if (stale && frame == 1) load(3, 0, .5f);
            reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
            reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
            put(uint8_t(VC_FRAME));
            exec(bytes);
            // Skip the transition between two unrelated test rigs.
            if (!frame && moving && !showq.empty() && show_mid[showq.front()]) showq.pop_front();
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
                const double expectedX = (1. + moving * .03 * (frame - .5 * mid)) * t.w / 2;
                const double x = sum / std::max(1, count);
                if (lo != 638 || hi != 705 || std::abs(x - expectedX) > 1.) {
                    std::fprintf(stderr, "%s frame %d %s rows %d..%d expected 638..705, x %.2f expected %.2f\n",
                                 name, frame, mid ? "mid" : "real", lo, hi, x, expectedX);
                    ++failures;
                }
                showq.pop_front();
            }
            assert(showq.empty());
        }
    }
    assert(!failures);
    std::puts(stale ? "PASS inherited skin row replay" : "PASS stationary, moving and multi-pass skin aliases");
}
