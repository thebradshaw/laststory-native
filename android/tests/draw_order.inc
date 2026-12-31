// Two draws share their geometry, material and first transform. Only the
// hidden draw has named transforms. It does not write colour, but its upper
// vertices sit much higher than the visible draw's. A mismatched replay
// stretches only the upper edge, even though neither endpoint moves.
void check_draw_order() {
    enum class Extra { Named, Shadow, Depth, None };
    auto submit = [](Extra extra, bool loose, bool reverse, bool inherit) {
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto value) {
            auto p = reinterpret_cast<const uint8_t*>(&value);
            bytes->insert(bytes->end(), p, p + sizeof value);
        };
        auto reg = [&](uint32_t addr, uint32_t value) {
            put(uint8_t(VC_BP)); put((addr << 24) | value);
        };
        auto scalar = [&](uint16_t addr, float value) {
            put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
        };
        auto matrix = [&](uint16_t row, uint32_t tag, float x, float y) {
            if (tag) { put(uint8_t(VC_XFTAG)); put(tag); }
            put(uint8_t(VC_XF)); put(uint16_t(row * 4)); put(uint16_t(12));
            for (float f : {1.f,0.f,0.f,x, 0.f,1.f,0.f,y, 0.f,0.f,1.f,-2.f}) put(f);
        };
        for (int addr : {0x101A, 0x101D}) scalar(addr, width / 2.f);
        for (int addr : {0x101B, 0x101E}) scalar(addr, height / 2.f);
        scalar(0x101F, 4194304.f);
        scalar(0x1020, 1.f); scalar(0x1022, 1.f); scalar(0x1026, 0.f);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0); reg(0x43, 1); reg(0xf3, 0x3f0000);
        reg(0xc0, 0xfff0); reg(0xc1, 0xff80);
        reg(0xe0, 210 | (255 << 12)); reg(0xe1, 90 | (134 << 12));
        // Give the loose match a known camera. The exact match also
        // needs to work when too few landmarks are visible to estimate it.
        if (loose)
            for (unsigned i = 0; i < 8; ++i) matrix(9, 0x8001 + 4*i, float(i), 0.f);
        for (int pass = 0; pass < 2; ++pass) {
            const bool visible = bool(pass) != reverse;
            if (!visible && extra == Extra::None) continue;
            if (extra == Extra::Shadow) scalar(0x1026, visible ? 0.f : 1.f);
            const bool untagged = visible || extra == Extra::Depth;
            matrix(0, untagged ? 0 : 0x100, 0.f, 0.f);
            if (!inherit) matrix(3, untagged ? 0 : 0x10c, 0.f, visible ? 0.f : .42f);
            reg(0x41, visible ? 0x18 : 0);
            put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
            put(uint32_t(1)); put(uint64_t(63)); put(uint32_t(4)); put(uint32_t(4));
            for (int i = 0; i < 4; ++i) {
                GVtx v{};
                v.pos[0] = (i == 1 || i == 2) ? .0625f : -.0625f;
                v.pos[1] = i >= 2 ? .10f : -.10f;
                v.mtx[0] = i >= 2 ? 3 : 0;
                // Change the exact key without moving any geometry.
                if (loose && visible && !i) v.tc[0][0] = .01f * float(cnt.frames);
                put(v);
            }
        }
        // An unchanged upper matrix can be inherited from the prior frame.
        // A later slot overwrite must not leak into that draw on replay.
        if (inherit) matrix(3, 0, 0.f, .42f);
        reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
        reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };
    std::vector<uint8_t> pixels(3 * width * 3 * height * 4);
    int frame = 0;
    auto check = [&](Extra extra, bool loose = false, bool reverse = false, bool inherit = false) {
        submit(extra, loose, reverse, inherit);
        for (int middle = frame > 0; middle >= 0; --middle) {
            assert(!showq.empty() && show_mid[showq.front()] == bool(middle));
            const Tex& t = show_ring[showq.front()];
            assert(t.w == 3 * width && t.h == 3 * height);
            glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.size(), pixels.data());
            assert(glGetError() == GL_NO_ERROR);
            int low = t.h, high = -1;
            for (int k = 0; k < t.w * t.h; ++k) if (pixels[k*4] > 150) {
                low = std::min(low, k / t.w);
                high = std::max(high, k / t.w);
            }
            // At depth 2 the two edges project to 47.5% and 52.5%.
            if (low != 638 || high != 705) {
                std::fprintf(stderr, "Draw order frame %d %s has rows %d..%d, expected 638..705\n",
                             frame, middle ? "mid" : "real", low, high);
                std::abort();
            }
            showq.pop_front();
        }
        assert(showq.empty());
        ++frame;
    };
    for (int i = 0; i < 5; ++i) check(Extra::Named, i >= 2);
    std::puts("PASS 3x named and unnamed draws sharing exact and loose keys");

    // Keep a shadow pass, remove it, then insert it again.
    check(Extra::Shadow);
    check(Extra::Shadow);
    check(Extra::None);
    check(Extra::Shadow);
    // Preserve the number of draws while swapping which comes first.
    for (bool loose : {false, true}) {
        check(Extra::Shadow, loose);
        check(Extra::Shadow, loose, true);
        check(Extra::Shadow, loose);
    }
    check(Extra::Named);
    check(Extra::Named, false, true);
    check(Extra::Named);
    std::puts("PASS 3x shadow insertion, removal and reverse draw order");

    // The hidden pass and visible pass can also both be unnamed.
    check(Extra::Depth);
    check(Extra::Depth, false, true);
    check(Extra::Depth);
    std::puts("PASS 3x untagged pass with colour writes disabled");

    check(Extra::None);
    check(Extra::None, false, false, true);
    check(Extra::None);
    std::puts("PASS 3x inherited XF slot overwritten after use");
}
