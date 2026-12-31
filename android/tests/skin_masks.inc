// Reference rasterizer for moving, rotating two- to four-joint quads.
// Pixels exactly on the edge depend on subpixel quantisation in the host GL implementation.
void check_masks() {
    // 0 normal. 1 reassign joint tags. 2/3/4 also repeat a pass, change a
    // colour or animate UVs. 5 combines all three and moves the upper
    // joint independently of the model, with a known linear midpoint.
    struct Actor {
        float x, y, z, a, b, phi, speed;
    };
    constexpr int count = 20;
    Actor actor[count];
    for (int i = 0; i < count; ++i) {
        actor[i] = {-.8f + .4f * (i % 5),
                    -.75f + .5f * (i / 5),
                    1.f + i * .43f,
                    .018f + .014f * (i % 7),
                    .024f + .016f * ((i * 7) % 9),
                    i * .41f,
                    (i % 2 ? 1.f : -1.f) * (.07f + .059f * (i % 10))};
    }
    const int steps = getenv("TLS_MASK_LONG") ? 91 : 13;
    const int mode = getenv("TLS_MASK_SCENE") ? atoi(getenv("TLS_MASK_SCENE")) : 1;
    assert(mode >= 0 && mode <= 5);
    if (mode == 5)
        for (auto& m : actor) {
            m.phi = m.speed = 0.f;
            m.y -= .04f; // Leave room at the top of each cell for the independently rising edge.
        }
    auto raise = [&](int i, int f) {
        return mode == 5 ? .65f * actor[i].b * std::sin(f * .51f + i * .13f) : 0.f;
    };
    auto cx = [](int step) { return .012f * std::sin(step * .29f); };
    auto cy = [](int step) { return .015f * std::cos(step * .31f); };
    auto rx = [](int i, int step) { return .006f * std::cos(i + step * .25f); };
    auto ry = [](int i, int step) { return .012f * std::sin(i + step * .48f); };
    auto submit = [&](int f) {
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto v) {
            const auto* p = reinterpret_cast<const uint8_t*>(&v);
            bytes->insert(bytes->end(), p, p + sizeof v);
        };
        auto xfval = [&](uint16_t addr, auto v) {
            put(uint8_t(VC_XF));
            put(addr);
            put(uint16_t(1));
            put(v);
        };
        auto reg = [&](uint32_t addr, uint32_t v) {
            put(uint8_t(VC_BP));
            put(addr << 24 | v);
        };
        auto matrix = [&](float x, float y, float z, float a) {
            float c = std::cos(a), s = std::sin(a);
            for (float v : {c, -s, 0.f, x, s, c, 0.f, y, 0.f, 0.f, 1.f, z})
                put(v);
        };
        put(uint8_t(VC_VIEW));
        matrix(cx(f), cy(f), 0, 0);
        for (int a : {0x101A, 0x101D})
            xfval(a, width / 2.f);
        for (int a : {0x101B, 0x101E})
            xfval(a, height / 2.f);
        xfval(0x101F, 4194304.f);
        xfval(0x1020, 1.f);
        xfval(0x1022, 1.f);
        xfval(0x1026, 0u);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f);
        reg(0x41, 0x18);
        reg(0x43, 1);
        reg(0xf3, 0x3f0000);
        reg(0xc0, 0xfff0);
        reg(0xc1, 0xff80);
        for (int k = 0; k < count; ++k) {
            const int i = (f % 2) ? count - 1 - k : k;
            const auto& m = actor[i];
            const int n = mode == 5 ? 2 : 2 + i % 3;
            const float x = m.z * (m.x + rx(i, f)), y = m.z * (m.y + ry(i, f));
            auto joint = [&](int row, int id, float delta) {
                put(uint8_t(VC_XFPOSE));
                put(uint32_t(0x10000 + 64 * i + 4 * id));
                put(uint32_t(i + 1));
                put(x);
                put(y);
                put(-m.z);
                put(uint8_t(VC_XF));
                put(uint16_t(row * 12));
                put(uint16_t(12));
                matrix(x + cx(f), y + cy(f) + delta * m.z, -m.z, m.phi + m.speed * f);
            };
            bool swap = mode && (f + i) % 4 >= 2;
            joint(6, swap ? n - 1 : n, i % 2 ? .17f : -.17f);
            for (int j = 0; j < n; ++j)
                joint(j, j == n - 1 && swap ? n : j, j == n - 1 ? raise(i, f) : 0.f);
            reg(0xe0, (80 + i * 8) | (255u << 12));
            reg(0xe1, 32 | (64u << 12));
            auto drawMarker = [&]() {
                put(uint8_t(VC_DRAW));
                put(uint8_t(0x80));
                put(uint8_t(0));
                put(uint32_t(1));
                put((uint64_t(1) << (3 * n)) - 1);
                put(uint32_t(4));
                put(uint32_t(4));
                for (int j = 0; j < 4; ++j) {
                    GVtx v{};
                    v.mtx[0] = 3 * (j * n / 4);
                    v.pos[0] = m.z * (j == 1 || j == 2 ? m.a : -m.a);
                    v.pos[1] = m.z * (j >= 2 ? m.b : -m.b);
                    if (mode == 3 || mode == 5)
                        v.col[1][0] = uint8_t(f + 1);
                    if (mode == 4 || mode == 5)
                        v.tc[0][0] = .003f * f;
                    put(v);
                }
            };
            drawMarker();
            if (mode == 2 || mode == 5)
                drawMarker();
        }
        reg(0x4A, (width - 1) | ((height - 1) << 10));
        reg(0x4B, 0x1000);
        reg(0x51, 0xffffff);
        reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };
    std::vector<uint8_t> px;
    unsigned long long scanned = 0, excess = 0, holes = 0, border = 0;
    int bad[2]{}, seen[2]{}, failActors = 0;
    float maxOutside = 0;
    // The reference uses the analytic inverse transform at each pixel
    // centre. Check the whole grid including empty space around each body.
    for (int f = 0; f < steps; ++f) {
        submit(f);
        for (int mid = f != 0; mid >= 0; --mid) {
            assert(!showq.empty() && show_mid[showq.front()] == bool(mid));
            const Tex& t = show_ring[showq.front()];
            assert(t.w % 5 == 0 && t.h % 4 == 0);
            px.resize(size_t(t.w) * t.h * 4);
            glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
            assert(glGetError() == GL_NO_ERROR);
            bool badpic = false;
            ++seen[mid];
            for (int i = 0; i < count; ++i) {
                auto m = actor[i];
                double th = double(m.phi) + double(m.speed) * (f - .5 * mid), c = std::cos(th),
                       s = std::sin(th);
                double xx = m.x + .5 * (rx(i, f) + rx(i, f - mid) + (cx(f) + cx(f - mid)) / m.z);
                double yy = m.y + .5 * (ry(i, f) + ry(i, f - mid) + (cy(f) + cy(f - mid)) / m.z);
                const double lift = .5 * (raise(i, f) + raise(i, f - mid));
                yy += .5 * lift;
                // A neighbouring shape must never fall inside the tested cell.
                assert(std::abs(xx - (-.8 + .4 * (i % 5))) + m.a * std::abs(c) +
                       (m.b + .5 * lift) * std::abs(s) < .2);
                assert(std::abs(yy - (-.75 + .5 * (i / 5))) + m.a * std::abs(s) +
                       (m.b + .5 * lift) * std::abs(c) < .25);
                int missing = 0, extra = 0;
                for (int y = t.h * (i / 5) / 4; y < t.h * (1 + i / 5) / 4; ++y) {
                    const double dy = (2 * y + 1.) / t.h - 1 - yy;
                    for (int x = t.w * (i % 5) / 5; x < t.w * (1 + i % 5) / 5; ++x) {
                        const double dx = (2 * x + 1.) / t.w - 1 - xx;
                        const double d = .5 * t.h *
                                         std::max(std::abs(dx * c + dy * s) - m.a,
                                                  std::abs(dy * c - dx * s) - m.b - .5 * lift);
                        const auto red = px[4 * (y * t.w + x)];
                        if (d < -.1 && red != 80 + i * 8)
                            ++missing;
                        if (d > .1 && red != 0) {
                            ++extra;
                            maxOutside = std::max(float(d), maxOutside);
                        }
                        if (std::abs(d) <= .1)
                            ++border;
                    }
                }
                holes += missing;
                excess += extra;
                if (missing || extra) {
                    if (failActors < 3)
                        fprintf(stderr, "step %d mid %d actor %d missing %d excess %d\n", f, mid, i,
                                missing, extra);
                    badpic = true;
                    ++failActors;
                }
            }
            bad[mid] += badpic;
            scanned += t.w * t.h;
            showq.pop_front();
        }
        assert(showq.empty());
    }
    std::printf("MASKS mode %d real bad %d/%d mid bad %d/%d bad silhouettes %d/%d compared %llu edge "
                "band %llu extra %llu missing %llu worst distance %.2f\n",
                mode, bad[0], seen[0], bad[1], seen[1], failActors, count * (seen[0] + seen[1]),
                scanned - border, border, excess, holes, maxOutside);
    assert(!failActors && seen[0] == steps && seen[1] == steps - 1);
}
