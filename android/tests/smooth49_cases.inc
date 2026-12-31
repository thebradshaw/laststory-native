// Independent Smooth 60 regressions at 3x. Each case starts a fresh renderer.
// Every submitted tick after the first must queue one midpoint, then its real
// picture. Derive expected pixels from the motion script, not renderer state.
struct Smooth49Frame {
    std::shared_ptr<std::vector<uint8_t>> bytes = std::make_shared<std::vector<uint8_t>>();
    void put(auto value) {
        auto p = reinterpret_cast<const uint8_t*>(&value);
        bytes->insert(bytes->end(), p, p + sizeof value);
    }
    void reg(uint32_t addr, uint32_t value) {
        put(uint8_t(VC_BP)); put((addr << 24) | value);
    }
    void set(uint16_t addr, auto value) {
        put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
    }
    void matrix(float x) {
        for (float v : {1.f,0.f,0.f,x, 0.f,1.f,0.f,0.f, 0.f,0.f,1.f,0.f}) put(v);
    }
    void view(float x = 0.f) {
        put(uint8_t(VC_VIEW)); matrix(x);
    }
    void pose(uint32_t tag, float x) {
        put(uint8_t(VC_XFPOSE)); put(tag); put(81u);
        put(x); put(0.f); put(-1.f);
    }
    void load(int row, uint32_t tag, float x) {
        if (tag && !(tag & 3)) pose(tag, x);
        else { put(uint8_t(VC_XFTAG)); put(tag); }
        put(uint8_t(VC_XF)); put(uint16_t(row*4)); put(uint16_t(12)); matrix(x);
    }
    void quads(uint64_t rows, uint32_t n) {
        put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
        put(1u); put(rows); put(n); put(n);
    }
    Smooth49Frame() {
        view();
        for (int a : {0x101A,0x101D}) set(a, width/2.f);
        for (int a : {0x101B,0x101E}) set(a, height/2.f);
        set(0x101F,4194304.f); set(0x1020,1.f); set(0x1022,1.f); set(0x1026,0u);
        reg(0x21,((width-1)<<12)|(height-1)); reg(0x40,0x1f); reg(0x41,0x18);
        reg(0x43,1); reg(0xf3,0x3f0000); reg(0xc0,0xfff0); reg(0xc1,0xff80);
    }
    void submit(int tick, auto inspect) {
        reg(0x4A,(width-1)|((height-1)<<10)); reg(0x4B,0x1000); reg(0x51,0xffffff);
        reg(0x52,(1u<<14)|(1u<<11)); put(uint8_t(VC_FRAME)); exec(bytes);
        static std::vector<uint8_t> px(3*width*3*height*4);
        for (int mid = tick != 0; mid >= 0; --mid) {
            assert(!showq.empty() && show_mid[showq.front()] == bool(mid));
            const Tex& t = show_ring[showq.front()];
            assert(t.w == 3*width && t.h == 3*height);
            glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
            assert(glGetError() == GL_NO_ERROR);
            inspect(bool(mid), px);
            showq.pop_front();
        }
        assert(showq.empty());
    }
};

void check_smooth49_lighting(bool spin) {
    // Separate indexed draws cover the direct and inverse-transpose bases.
    // Slot 27 uses a deliberately independent normal. In the moving light
    // case all three share a single draw, with stationary geometry.
    constexpr int slots[] = {0,3,27};
    constexpr float angles[] = {0.f,1.04719755f,1.15191731f,1.25663706f,1.3613568f,1.46607657f};
    int worst = 0;
    for (int tick = 0; tick < int(std::size(angles)); ++tick) {
        const float angle = angles[tick];
        Smooth49Frame f;
        f.set(0x1009,1u); f.set(0x100C,0xffffffffu); f.set(0x100E,0x106u);
        f.set(0x603,0xffffffffu);
        f.set(0x60a,10000.f * (spin ? std::cos(angle) : 1.f));
        f.set(0x60b,10000.f * (spin ? std::sin(angle) : 0.f));
        f.reg(0xc0,0xfffa); f.reg(0xe0,255u<<12);
        uint64_t rows = 0;
        for (int i = 0; i < 3; ++i) {
            const int row = slots[i];
            rows |= 7ull << row;
            const float t = spin ? 0.f : angle * (i == 0 ? .5f : 1.f);
            const float c = std::cos(t), s = std::sin(t), k = i == 1 ? 2.f : 1.f;
            f.pose(0x200 + 4*i, 0.f);
            f.put(uint8_t(VC_XF)); f.put(uint16_t(row*4)); f.put(uint16_t(12));
            for (float v : {k*c,-s,0.f,(i-1)*.5f, k*s,c,0.f,0.f, 0.f,0.f,1.f,-1.f}) f.put(v);
            f.put(uint8_t(VC_XF)); f.put(uint16_t(0x400+3*row)); f.put(uint16_t(9));
            if (i == 2) for (float v : {1.f,0.f,0.f, 0.f,2.f,0.f, 0.f,0.f,1.f}) f.put(v);
            else for (float v : {c/k,-s,0.f, s/k,c,0.f, 0.f,0.f,1.f}) f.put(v);
        }
        if (spin) f.quads(rows, 12);
        for (int row : slots) {
            if (!spin) f.quads(7ull << row, 4);
            for (int j = 0; j < 4; ++j) {
                GVtx v{};
                v.mtx[0] = row;
                v.pos[0] = j == 1 || j == 2 ? .0625f : -.0625f;
                v.pos[1] = j >= 2 ? .0625f : -.0625f;
                v.nrm[0] = 1.f;
                f.put(v);
            }
        }
        f.submit(tick, [&](bool mid, const auto& px) {
            const float a = mid ? .5f*(angle+angles[tick-1]) : angle;
            for (int i = 0; i < 3; ++i) {
                const int value = px[4*(3*width*(3*height/2) + 3*width*(i+1)/4)];
                const int expected = std::lround(255*std::cos(a*(spin ? 1.f : i==2 ? 0.f : i==0 ? .5f : 1.f)));
                const int error = std::abs(value - expected);
                if (error > 1) std::fprintf(stderr, "tick=%d mid=%d normal=%d light=%d expected=%d\n",
                                             tick, mid, slots[i], value, expected);
                if (!mid || (!spin && i == 2)) assert(error <= 1);
                worst = std::max(worst, error);
            }
        });
    }
    std::fprintf(stderr, "%s maximum error %d/255\n", spin ? "rotating light" : "split normals", worst);
    assert(worst <= 1);
}

void check_smooth49(const std::string& test) {
    if (test == "s49-normals" || test == "s49-light") {
        check_smooth49_lighting(test == "s49-light");
        return;
    }
    const bool mesh = test == "s49-mesh", view = test == "s49-view", additive = test == "s49-additive";
    assert(mesh || view || additive);
    int misses = 0;
    for (int tick = 0; tick <= 8; ++tick) {
        Smooth49Frame f;
        // Redundant views move before and after the draw on alternate odd
        // ticks. The last two transitions use a genuinely different camera.
        if (view && tick == 7) f.view(.5f);
        else if (view && tick%4 == 1) f.view();
        // Establish a valid stationary scenery estimate. This exercises the
        // static-draw shortcut when only the interior vertices deform.
        if (mesh) for (int i = 0; i < 10; ++i) f.load(3+3*i, 0x901+i*4, 1.f+i);
        const float dx = tick*.025f;
        auto draw = [&](int lane, uint32_t tag, float mx, float vx, bool edge = false, bool pair = false) {
            // Separate slots keep each quad's GX draw key unique, including
            // the untagged additive control and the two-particle batch.
            const int row = lane*3;
            f.load(row, tag, mx);
            f.reg(0xe0,(32+16*lane)|(255u<<12)); f.reg(0xe1,32|(64u<<12));
            f.quads(7ull << row, pair ? 8 : 4);
            for (int j = 0; j < (pair ? 8 : 4); ++j) {
                GVtx v{};
                v.mtx[0] = row;
                if (mesh && lane == 5) v.tc[0][0] = tick%2 ? .5f : 0.f;
                const bool right = j%4 == 1 || j%4 == 2;
                const float offset = j >= 4 ? -vx : edge && !right ? 0.f : vx;
                v.pos[0] = -.125f + (right ? .05f : -.05f) + offset;
                v.pos[1] = -.875f + (lane+j/4)*.25f + (j%4 >= 2 ? .0625f : -.0625f);
                v.pos[2] = -1.f;
                f.put(v);
            }
        };
        if (mesh) {
            draw(0, 0, 0.f, dx);                 // loose match, CPU only
            draw(1, 0xd09, 0.f, dx);             // named CPU motion
            draw(2, 0xd11, dx/2, dx/2);          // half matrix, half vertex
            draw(3, 0xd15, dx, -dx);             // exact cancellation
            draw(4, 0, 0.f, dx, true);           // endpoints stay fixed
            draw(5, 0xd19, 0.f, dx);             // changing texture cell
            draw(6, 0xd1d, 0.f, tick%2 ? .25f : 0.f); // discontinuity
        } else if (view) {
            draw(0, 0x500, dx, 0.f);             // verified indexed actor
            if (tick%4 == 3 && tick != 7) f.view();
        } else {
            f.reg(0x41,0x139);
            draw(0, 0, 0.f, dx);                 // one persistent additive quad
            draw(1, 0xd15, dx, 0.f);             // matrix-only control
            draw(2, 0, 0.f, dx, false, true);    // opposed particle motion
            f.reg(0x41,0x18);
        }
        f.set(0x1026,1u);
        draw(7, 0xd21, dx, 0.f);                 // HUD always uses the real tick
        f.submit(tick, [&](bool mid, const auto& px) {
            const int current = 24*tick, half = current - 12*mid;
            auto check = [&](int lane, int left, int right, bool held = false) {
                const int red = 32 + 16*(additive && lane == 3 ? 2 : lane);
                int lo = 3*width, hi = 0, count = 0;
                for (int y = lane*168; y < (lane+1)*168; ++y)
                    for (int x = 0; x < 3*width; ++x) if (px[4*(3*width*y+x)] == red) {
                        lo = std::min(lo, x); hi = std::max(hi, x+1); ++count;
                    }
                if (lo != 792+left || hi != 888+right || count != 84*(hi-lo)) {
                    std::fprintf(stderr, "%s tick=%d mid=%d lane=%d bounds=%d..%d expected=%d..%d count=%d\n",
                                 test.c_str(), tick, mid, lane, lo, hi, 792+left, 888+right, count);
                    assert(mid && !held);
                    ++misses;
                }
            };
            if (mesh) {
                for (int lane : {0,1,2}) check(lane,half,half);
                check(3,0,0);
                check(4,0,half);
                check(5,current,current,true);
                const int jump = tick%2 ? 240 : 0;
                check(6,jump,jump,true);
            } else if (view) {
                const int step = tick >= 7 ? current : half;
                check(0,step,step,tick >= 7);
            } else {
                check(0,half,half);
                check(1,half,half);
                check(2,current,current,true);
                check(3,-current,-current,true);
            }
            check(7,current,current,true);
        });
    }
    std::fprintf(stderr, "%s midpoint misses %d\n", test.c_str(), misses);
    assert(!misses);
}
