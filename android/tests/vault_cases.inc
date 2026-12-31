// Two pieces in one palette. A panning camera sees the same vertical
// travel at two world scales. The mirrored piece can start a step slower.
void check_vaults() {
    struct Pose { float pan, left, right, turn; };
    auto submit = [](Pose p, float units, uint32_t tag, bool repeat, int red, bool anchored) {
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto x) {
            const auto* b = reinterpret_cast<const uint8_t*>(&x);
            bytes->insert(bytes->end(), b, b + sizeof x);
        };
        auto xfval = [&](uint16_t addr, auto value) {
            put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
        };
        auto reg = [&](uint32_t addr, uint32_t value) {
            put(uint8_t(VC_BP)); put((addr << 24) | value);
        };
        put(uint8_t(VC_VIEW));
        for (int i = 0; i < 12; ++i) put(i == 3 ? units*p.pan : i%5 == 0 ? 1.f : 0.f);
        for (int addr : {0x101A, 0x101D}) xfval(addr, width / 2.f);
        for (int addr : {0x101B, 0x101E}) xfval(addr, height / 2.f);
        xfval(0x101F, 4194304.f);
        xfval(0x1020, 1.f); xfval(0x1022, 1.f); xfval(0x1026, 0u);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
        reg(0xf3, 0x3f0000); reg(0xc0, 0xfff0); reg(0xc1, 0xff80);
        reg(0xe0, red | (255u << 12)); reg(0xe1, 32 | (64u << 12));
        constexpr float bind = .625f;
        auto load = [&](int side, float angle, float root) {
            const float c = std::cos(angle), s = std::sin(angle);
            put(uint8_t(anchored ? VC_XFPOSE : VC_XFTAG)); put(side < 0 ? tag : tag+4);
            if (anchored) { put(17u); put(0.f); put(units*root); put(-units); }
            put(uint8_t(VC_XF)); put(uint16_t(side < 0 ? 0 : 12)); put(uint16_t(12));
            for (float v : {side*c,-side*s,0.f,units*(p.pan+side*(.42f-c*bind)),
                            s,c,0.f,units*(root-s*bind), 0.f,0.f,1.f,-units}) put(v);
        };
        load(-1, 0, p.left);
        load(1, p.turn, p.right);
        if (repeat) load(1, p.turn, p.right);
        put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
        put(uint32_t(1)); put(uint64_t(63)); put(uint32_t(8)); put(uint32_t(8));
        for (int row : {0,3}) for (int i = 0; i < 4; ++i) {
            GVtx v{};
            v.mtx[0] = row;
            v.pos[0] = units * (bind + (i == 1 || i == 2 ? .035f : -.035f));
            v.pos[1] = units * (i >= 2 ? .34f : -.06f);
            put(v);
        }
        reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
        reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };

    std::vector<uint8_t> px(width*height*9*4);
    uint32_t tag = 0x300;
    for (std::string scene : {"lead", "fast", "split", "small", "single", "repeated", "changing",
                              "hold", "teleport", "recover", "root-jump", "root-fast"}) {
        tag += 8; // Separate histories, including the initial step with no velocity.
        const bool hold = scene == "hold", teleport = scene == "teleport" || scene == "root-jump";
        const bool recover = scene == "recover";
        const bool owner = scene == "root-fast" || scene == "root-jump";
        const bool large = scene == "single" || scene == "repeated" || scene == "changing";
        const float units = large ? 100.f : (hold || scene == "small" ? 1.f : 25.f);
        Pose prev{};
        int snaps = 0;
        double worst = 0;
        for (int i = 0; i < (teleport ? 12 : 25); ++i) {
            float y = (std::abs(i%12 - 6)-3) * .14f;
            if (hold) y = 0;
            if (recover) y = (std::abs(i%8 - 4)-2)*.23f;
            // First a genuine 21-unit jump after rest, then a replacement
            // with the same names and a different material. Neither may smear.
            if (teleport) y = i >= 5 && i < 10 ? .42f : -.42f;
            const int red = teleport && i >= 10 ? 128 : 192;
            Pose cur{.08f*std::sin(i*.31f), y, y, hold && (i/5)%2 ? .7853981634f : 0.f};
            if (!i && (scene == "lead" || scene == "split")) cur.left -= .06f;
            if (!i && scene == "lead") cur.right -= .06f;
            const bool repeat = scene == "repeated" || scene == "small" || (scene == "changing" && i%2);
            const auto before = ist;
            submit(cur, units, tag, repeat, red, owner);
            if (!i && cnt.frames > 1) { // Discard the transition between unrelated scenes.
                assert(!showq.empty() && show_mid[showq.front()]);
                showq.pop_front();
            }
            for (int mid = i != 0; mid >= 0; --mid) {
                assert(!showq.empty() && show_mid[showq.front()] == bool(mid));
                const Tex& t = show_ring[showq.front()];
                assert(t.w == 3 * width && t.h == 3 * height);
                glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
                assert(glGetError() == GL_NO_ERROR);
                double x[2]{}, ysum[2]{};
                int count[2]{}, lo = t.w, hi = 0;
                for (int k = 0; k < t.w * t.h; ++k) if (px[k*4]) {
                    assert(px[k*4] == red);
                    const int col = k % t.w, j = col >= t.w/2;
                    x[j] += col + .5;
                    ysum[j] += k/t.w + .5;
                    ++count[j];
                    if (j) { lo = std::min(lo, col); hi = std::max(hi, col); }
                }
                const float pan = mid ? (prev.pan + cur.pan)/2 : cur.pan;
                const float angle = mid ? (prev.turn + cur.turn)/2 : cur.turn;
                // The right piece must actually turn 22.5 degrees on the
                // first midpoint after a hold, with the pivot still fixed.
                const float span = (.07f*std::cos(angle) + .4f*std::sin(angle))*t.w/2;
                // Rasterising the two sloped corners can lose a pixel each.
                assert(std::abs(hi-lo+1 - span) < 3.f);
                for (int n : count) assert(std::abs(n/(.07*.4*t.w*t.h/4) - 1) < .02);
                auto error = [&](float left, float right) {
                    const double dx = x[0]/count[0] - (1 + pan - .42f)*t.w/2;
                    const double dy = ysum[0]/count[0] - (1 + left + .14f)*t.h/2;
                    const double rx = x[1]/count[1] - (1 + pan + .42f - .14f*std::sin(angle))*t.w/2;
                    const double ry = ysum[1]/count[1] - (1 + right + .14f*std::cos(angle))*t.h/2;
                    return std::max(std::hypot(dx,dy), std::hypot(rx,ry));
                };
                double err = error(cur.left, cur.right);
                bool refused = false;
                if (mid && !teleport) {
                    const double half = error((prev.left+cur.left)/2, (prev.right+cur.right)/2);
                    // Only the first fast step may fall back, and both pieces
                    // must agree. No later refusal, even of an overwritten load.
                    if (i == 1 && recover && half > .6) ++snaps;
                    else {
                        err = half;
                        refused = ist.pair_leap != before.pair_leap || ist.tag_far != before.tag_far ||
                                  ist.tag_refused != before.tag_refused || ist.view_new != before.view_new;
                    }
                }
                if (refused || err > .6)
                    std::fprintf(stderr, "%s step %d %s error %.3f px, rejected load %d\n",
                                 scene.c_str(), i, mid ? "mid" : "real", err, refused);
                assert(!refused && err <= .6);
                worst = std::max(worst, err);
                showq.pop_front();
            }
            assert(showq.empty() && !ist.cuts);
            prev = cur;
        }
        assert(snaps == int(recover));
        std::printf("PASS 3x vault %s, initial fallback %d, worst %.3f px\n", scene.c_str(), snaps, worst);
    }
}
