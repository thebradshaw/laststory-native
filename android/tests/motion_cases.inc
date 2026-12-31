// Included by interpolation.cpp after the GX helpers. Each scene runs in a fresh process.

// A billboard should stay exactly the same size when a camera orbits
// its centre at a constant distance, including reversals.
void check_orbit() {
    unsigned frames = 0, bad = 0;
    for (int degrees : {0, 5, 15, 30, 45, 30, 15, 5, 0}) {
        submit_quad(0.f, degrees * .01745329252f, -1, NAN, false, {.orbit=true});
        while (!showq.empty()) {
            assert(show_mid[showq.front()] == bool(frames % 2));
            const Tex& t = show_ring[showq.front()];
            if (tls_refine_motion || !(frames % 2)) check_texture(t, 320, 3);
            else {
                std::vector<uint8_t> px(t.w*t.h*4);
                glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
                assert(glGetError() == GL_NO_ERROR);
                int w = 0, h = 0;
                for (int x = 0; x < t.w; ++x) w += px[4*(t.h/2*t.w+x)+2] == 192;
                for (int y = 0; y < t.h; ++y) h += px[4*(y*t.w+t.w/2)+2] == 192;
                if (w != 240 || h != 336) ++bad;
            }
            ++frames;
            showq.pop_front();
        }
    }
    assert(frames == 17 && !ist.cuts);
    if (!tls_refine_motion) {
        std::printf("0.30 orbit size errors %u/8\n", bad);
        assert(bad > 0);
        return;
    }
    // Straight motion, in-place turns, unrelated translation, reverse
    // parallax, scale changes and large jumps must keep the original eye.
    auto linear = [](float angle, float x, float y, float z, float scale = 1.f) {
        const float c = scale * std::cos(angle), s = scale * std::sin(angle);
        const float a[12] = {1,0,0,0, 0,1,0,0, 0,0,1,0};
        const float b[12] = {c,0,s,x, 0,scale,0,y, -s,0,c,z};
        float m[12] = {1,0,0,x/2, 0,1,0,y/2, 0,0,1,z/2};
        tls_orbit_eye(a, b, m);
        assert(m[3] == x/2 && m[7] == y/2 && m[11] == z/2);
    };
    linear(0, 1, 0, 0);
    linear(.1f, 0, 0, 0);
    linear(.1f, .1f, .3f, 0);
    linear(.1f, -.1f, 0, 0);
    linear(.1f, .1f, 0, 0, 1.01f);
    linear(1.f, .84f, 0, -.46f);
    std::puts("PASS 3x orbit target, exact image on 17 frames and six non-orbit controls");
}

void check_zoom() {
    std::vector<uint8_t> px(3 * width * 3 * height * 4);
    unsigned frames = 0, bad = 0;
    float prev = 1.f;
    for (float scale : {1.f, 1.05f, 1.f, 1.05f, 1.f}) {
        submit_quad(0.f, 0.f, -1, NAN, false, {.zoom=scale, .repeatZoom=scale != 1.f});
        while (!showq.empty()) {
            const auto& t = show_ring[showq.front()];
            glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
            assert(glGetError() == GL_NO_ERROR);
            const bool mid = show_mid[showq.front()];
            const float expected = 240 * (mid ? 2.f * scale * prev / (scale + prev) : scale);
            int w = 0;
            for (int x = 0; x < t.w; ++x) w += px[4*(t.h/2*t.w+x)+2] == 192;
            if (std::fabs(w - expected) > 1.f) {
                assert(mid);
                ++bad;
                std::fprintf(stderr, "Zoom %u width %d expected %.2f\n", frames, w, expected);
            }
            ++frames;
            showq.pop_front();
        }
        prev = scale;
    }
    assert(frames == 9);
    if (!tls_refine_motion) {
        std::printf("0.30 zoom size errors %u/4\n", bad);
        assert(bad > 0);
        return;
    }
    assert(!bad);
    auto prior = prjs_prev.front();
    auto newer = prior;
    newer[0] = u32(1.05f);
    newer[2] = u32(1.05f);
    prjs_prev = {prior, newer};
    prjs_cur = {newer};
    prj_pair(0); assert(!prj_ok);
    prjs_prev = {prior, prior};
    prj_pair(2); assert(!prj_ok);
    std::puts("PASS 3x zoom through repeated loads, reject ambiguous projections");
}

// One draw uses three palette slots. Two normals follow their bones (one
// carries non-uniform scale), the third is intentionally independent.
void check_palette_lighting() {
    auto submit = [](float angle) {
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto x) {
            const auto* p = reinterpret_cast<const uint8_t*>(&x);
            bytes->insert(bytes->end(), p, p + sizeof x);
        };
        auto xfval = [&](uint16_t addr, auto value) {
            put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
        };
        auto reg = [&](uint32_t addr, uint32_t value) {
            put(uint8_t(VC_BP)); put((addr << 24) | value);
        };
        put(uint8_t(VC_VIEW));
        for (int i = 0; i < 12; ++i) put(i%5 == 0 ? 1.f : 0.f);
        for (int addr : {0x101A, 0x101D}) xfval(addr, width / 2.f);
        for (int addr : {0x101B, 0x101E}) xfval(addr, height / 2.f);
        xfval(0x101F, 4194304.f);
        xfval(0x1020, 1.f);
        xfval(0x1022, 1.f);
        xfval(0x1026, 0u);
        xfval(0x1009, 1u); xfval(0x100C, 0xffffffffu); xfval(0x100E, 0x106u);
        xfval(0x603, 0xffffffffu); xfval(0x60a, 10000.f);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
        reg(0xf3, 0x3f0000); reg(0xc0, 0xfffa); reg(0xc1, 0xff80);
        reg(0xe0, 255u << 12);
        const int slots[] = {0, 3, 27};
        uint64_t rows = 0;
        for (int i = 0; i < 3; ++i) {
            const int row = slots[i];
            rows |= 7ull << row;
            const float t = angle * (i == 0 ? .5f : 1.f);
            const float c = std::cos(t), s = std::sin(t), k = i == 1 ? 2.f : 1.f;
            put(uint8_t(VC_XFTAG)); put(uint32_t(0x201 + 4*i));
            put(uint8_t(VC_XF)); put(uint16_t(row*4)); put(uint16_t(12));
            for (float v : {k*c,-s,0.f,(i-1)*.5f, k*s,c,0.f,0.f, 0.f,0.f,1.f,0.f}) put(v);
            put(uint8_t(VC_XF)); put(uint16_t(0x400+3*row)); put(uint16_t(9));
            if (i == 2) for (float v : {1.f,0.f,0.f, 0.f,2.f,0.f, 0.f,0.f,1.f}) put(v);
            else for (float v : {c/k,-s,0.f, s/k,c,0.f, 0.f,0.f,1.f}) put(v);
        }
        put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
        put(uint32_t(1)); put(rows); put(uint32_t(12)); put(uint32_t(12));
        for (int row : slots) for (int i = 0; i < 4; ++i) {
            GVtx v{};
            v.mtx[0] = row;
            v.pos[0] = i == 1 || i == 2 ? .0625f : -.0625f;
            v.pos[1] = i >= 2 ? .0625f : -.0625f;
            v.pos[2] = -1.f;
            v.nrm[0] = 1.f;
            put(v);
        }
        reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
        reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };
    int worst = 0;
    auto check = [&](float angle, bool mid) {
        assert(!showq.empty() && show_mid[showq.front()] == mid);
        const Tex& t = show_ring[showq.front()];
        std::vector<uint8_t> px(t.w * t.h * 4);
        glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
        assert(glGetError() == GL_NO_ERROR);
        for (int i = 0; i < 3; ++i) {
            const int light = px[4 * (t.w * (t.h / 2) + t.w * (i+1) / 4)];
            const int expected = std::lround(255 * std::cos(angle * (i == 2 ? 0.f : i == 0 ? .5f : 1.f)));
            if (std::abs(light - expected) > 1) {
                assert(mid && i != 2);
                std::fprintf(stderr, "%s bone %d lighting %d, expected %d\n", mid ? "mid" : "real", i, light, expected);
            }
            worst = std::max(worst, std::abs(light - expected));
        }
        showq.pop_front();
    };
    float prior = 0;
    for (float angle : {0.f, 1.04719755f, .35f, .2f, .7f, 0.f}) {
        submit(angle);
        if (cnt.frames > 1) check((prior + angle)*.5f, true);
        check(angle, false);
        assert(showq.empty());
        prior = angle;
    }
    std::fprintf(stderr, "3x palette max light error %d of 255\n", worst);
    assert(tls_refine_motion ? worst <= 1 : worst > 1);
}

// Synthetic pose palette. The first segment bends about an off-centre
// elbow. The second is its mirror. Their common root travels along the
// axis of rotation, while the camera pans. The endpoint coordinates are
// authored independently of the bind-space origin.
void check_joints(bool moving = false, bool centred = false) {
    auto submit = [=](float angle, float pan, float depth, float root) {
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto x) {
            const auto* p = reinterpret_cast<const uint8_t*>(&x);
            bytes->insert(bytes->end(), p, p + sizeof x);
        };
        auto xfval = [&](uint16_t addr, auto value) {
            put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
        };
        auto reg = [&](uint32_t addr, uint32_t value) {
            put(uint8_t(VC_BP)); put((addr << 24) | value);
        };
        put(uint8_t(VC_VIEW));
        for (int i = 0; i < 12; ++i) put(i == 3 ? pan : i%5 == 0 ? 1.f : 0.f);
        for (int addr : {0x101A, 0x101D}) xfval(addr, width / 2.f);
        for (int addr : {0x101B, 0x101E}) xfval(addr, height / 2.f);
        xfval(0x101F, 4194304.f);
        xfval(0x1020, 1.f);
        xfval(0x1022, 1.f);
        xfval(0x1026, 0u);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
        reg(0xf3, 0x3f0000); reg(0xc0, 0xfff0); reg(0xc1, 0xff80);
        reg(0xe0, 192 | (255u << 12)); reg(0xe1, 32 | (64u << 12));
        const float bind = centred ? 0.f : .625f;
        const float c = std::cos(angle), s = std::sin(angle);
        for (int side : {-1, 1}) {
            put(uint8_t(moving ? VC_XFPOSE : VC_XFTAG));
            put(uint32_t(side < 0 ? 0x208 : 0x20c));
            if (moving) { put(uint32_t(1)); put(0.f); put(root); put(-depth); }
            put(uint8_t(VC_XF)); put(uint16_t(side < 0 ? 0 : 12)); put(uint16_t(12));
            for (float v : {side*c, -side*s, 0.f, pan+side*(.42f-c*bind),
                            s,c,0.f,root-s*bind, 0.f,0.f,1.f,-depth}) put(v);
        }
        put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
        put(uint32_t(1)); put(uint64_t(63)); put(uint32_t(8)); put(uint32_t(8));
        for (int row : {0,3}) for (int i = 0; i < 4; ++i) {
            GVtx v{};
            v.mtx[0] = row;
            v.pos[0] = bind + (i == 1 || i == 2 ? .035f : -.035f);
            v.pos[1] = i >= 2 ? .34f : -.06f;
            put(v);
        }
        reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
        reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };
    double worst = 0;
    int misses = 0, checked = 0;
    std::vector<uint8_t> px(width*height*9*4);
    auto check = [&](float angle, float pan, float depth, float root, bool mid) {
        assert(!showq.empty() && show_mid[showq.front()] == mid);
        const Tex& t = show_ring[showq.front()];
        assert(t.w == width * 3 && t.h == height * 3);
        glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
        assert(glGetError() == GL_NO_ERROR);
        double x[2]{}, y[2]{};
        int count[2]{};
        for (int i = 0; i < t.w * t.h; ++i) if (px[i * 4] == 192) {
            const int j = i % t.w >= t.w / 2;
            x[j] += i % t.w + .5;
            y[j] += i / t.w + .5;
            ++count[j];
        }
        for (int side : {-1,1}) {
            const int j = side > 0;
            const float tx = (1.f + (pan+side*(.42f-.14f*std::sin(angle)))/depth) * t.w/2;
            const float ty = (1.f + (root + .14f*std::cos(angle))/depth) * t.h/2;
            assert(count[j]);
            const double error = std::hypot(x[j]/count[j]-tx, y[j]/count[j]-ty);
            if (error > .6) ++misses;
            if (!mid) assert(error <= .6);
            worst = std::max(worst, error);
            ++checked;
        }
        showq.pop_front();
    };
    float prior = 0, lastPan = 0, lastDepth = 1, lastRoot = 0;
    for (int i=0; i<25; ++i) {
        const float a = .74f * std::sin(i * .52f);
        const float pan = .08f * std::sin(i * .31f);
        const float depth = 1.f + .15f * std::sin(i * .26f);
        const float root = moving ? .12f*std::sin(i*.58f+.24f) : 0.f;
        submit(a, pan, depth, root);
        if (i) check((a+prior)/2, (pan+lastPan)/2, (depth+lastDepth)/2, (root+lastRoot)/2, true);
        check(a, pan, depth, root, false);
        lastRoot = root;
        assert(showq.empty());
        prior = a; lastPan = pan; lastDepth = depth;
    }
    std::fprintf(stderr,"3x joints %s: %d/%d outside tolerance, worst %.3f px\n",centred ? "centred" : moving ? "moving" : "axial",misses,checked,worst);
    assert(checked == 98 && !ist.cuts && !ist.pair_leap && !ist.tag_far);
    assert(tls_refine_motion ? !misses : misses > 0);
}

// Changing the bind-space origin must not change the position of a
// rotating joint. Include rotations about non-axis-aligned 3D axes and
// compare every component at the pivot. Also exercise the 0.30 switch.
void check_pivots() {
    const bool original = tls_refine_motion;
    int checks = 0;
    float worst = 0.f, oldWorst = 0.f;
    for (int i = 0; i < 256; ++i) {
        float x = std::cos(.7f*i), y = std::sin(.7f*i), z = std::sin(.23f*i);
        const float length = std::sqrt(x*x+y*y+z*z);
        x /= length; y /= length; z /= length;
        const float p[] = {.7f, -.9f, .3f};
        const float t[] = {1.f, .4f, -3.f};
        const float axis[] = {x,y,z};
        auto pose = [&](float angle, float slide) {
            const float c = std::cos(angle), s = std::sin(angle), h = 1-c;
            const float r[] = {c+x*x*h, x*y*h-z*s, x*z*h+y*s, x*y*h+z*s,
                               c+y*y*h, y*z*h-x*s, x*z*h-y*s, y*z*h+x*s, c+z*z*h};
            Mtx12 m;
            for (int j = 0; j < 3; ++j) {
                float d = t[j] + slide*axis[j];
                for (int k = 0; k < 3; ++k) {
                    const float element = r[j*3+k] * (k == 1 && i%2 ? -.5f : .5f);
                    m[4*j+k] = u32(element);
                    d -= element * p[k];
                }
                m[j*4+3] = u32(d);
            }
            return m;
        };
        const float angle = .11f * i;
        const float step = .51f * std::sin(i*.13f);
        const auto a = pose(angle, 0), b = pose(angle + step, .04f);
        const auto expected = pose(angle + step*.5f, .02f);
        Mtx12 result{}, old{}, reference{};
        tls_refine_motion = false;
        assert(mtx_halfway(a.data(), b.data(), old.data(), true, 0x210));
        tls_refine_motion = true;
        assert(mtx_halfway(a.data(), b.data(), reference.data(), true, 0x211));
        assert(old == reference);
        assert(mtx_halfway(a.data(), b.data(), result.data(), true, 0x210));
        for (int j = 0; j < 12; ++j) {
            worst = std::max(worst, std::abs(f32(result[j])-f32(expected[j])));
            oldWorst = std::max(oldWorst, std::abs(f32(old[j])-f32(expected[j])));
        }
        ++checks;
    }
    tls_refine_motion = original;
    assert(worst < 2.e-6f && oldWorst > .005f);
    std::printf("PASS %d 3D joint poses, mirrored bases and 0.30 comparison, max element error %.8g vs %.8g\n",
                checks, worst, oldWorst);
}

void check_guarded_pair() {
    auto pose = [](float x, float angle = 0.f) {
        Mtx12 out{};
        float c = std::cos(angle), s = std::sin(angle);
        float m[]{c,-s,0,x,s,c,0,0,0,0,1,0};
        std::memcpy(out.data(), m, sizeof m);
        return out;
    };
    for (int i=0; i<12; ++i) view_inv_prev[i]=view_inv_cur[i]=(i%5==0 ? 1.f : 0.f);
    TagRec g;
    auto partner = [](TagRec& tag, size_t i) {
        tag.group_view = UINT32_MAX;
        return tls_pose_partner(tag, i);
    };
    g.prev = {pose(0),pose(1)};
    g.cur = {pose(1.05f),pose(-.05f),pose(-.05f)};
    assert(partner(g,0)==1 && partner(g,1)==0 && partner(g,2)==0);
    g.cur = {pose(1.05f),pose(1.03f),pose(0)};
    assert(partner(g,0)==SIZE_MAX);  // count changed, different sibling
    g.cur = {pose(.01f),pose(.02f)};
    assert(partner(g,0)==SIZE_MAX);  // would consume same previous member
    g.prev = {pose(.04f),pose(.05f)};
    assert(partner(g,0)==SIZE_MAX);  // two possible matches
    g.prev = {pose(0),pose(1)};
    g.cur = {pose(1),pose(5)};
    assert(partner(g,0)==SIZE_MAX);  // queue replacement, one survives
    g.cur = {pose(0),pose(1),pose(1),pose(1),pose(1)};
    assert(partner(g,0)==SIZE_MAX);  // >4
    g.cur = {pose(1.05f),pose(-.05f)};
    g.cur[0][1]=u32(.01f);
    assert(partner(g,0)==SIZE_MAX);  // shear
    g.cur[0]=pose(1.05f);
    g.cur[0][0]=u32(-1.f);
    assert(partner(g,0)==SIZE_MAX); // flip
    g.cur[0]=pose(INFINITY);
    assert(partner(g,0)==SIZE_MAX);
    g.cur[0]=pose(1.05f,.25f);
    assert(partner(g,0)==SIZE_MAX); // too much rotation
    g.cur={pose(2.1f),pose(2.9f)};
    view_inv_cur[3]=-2.f;
    assert(partner(g,0)==0 && partner(g,1)==1); // camera
    view_inv_cur[3]=0;
    g.prev={pose(0),pose(0,.8f)};
    g.cur={pose(.1f,.9f),pose(.1f,.1f)};
    assert(partner(g,0)==1 && partner(g,1)==0);
    // The cached result survives duplicate loads but cannot be reused for a new camera.
    assert(tls_pose_partner(g,0)==1);
    ++view_idx;
    view_inv_cur[3]=5.f;
    assert(tls_pose_partner(g,1)==SIZE_MAX);
    view_inv_cur[3]=0.f;
    ++view_idx;
    assert(tls_pose_partner(g,0)==1);
    std::puts("PASS small-group aliases, mismatched counts, one-to-one, ambiguous, replacement queue, cap, shear, flip, inf, large turn, pan, pivot");
}
