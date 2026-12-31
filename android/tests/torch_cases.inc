// One occluder is culled, and a different section on the opposite side
// of a lamp inherits its draw name. At z=-24, a change of 4 units fits
// inside 18% of the depth. Blending it would cover the lamp for one
// picture even though it was visible in both game frames.
void check_torch(bool rigid = false, int alias = 0) {
    auto submit = [=](float pan, float wall, bool repeat, int tick) {
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto x) {
            const auto* b = reinterpret_cast<const uint8_t*>(&x);
            bytes->insert(bytes->end(), b, b + sizeof x);
        };
        auto reg = [&](uint32_t addr, uint32_t value) {
            put(uint8_t(VC_BP)); put((addr << 24) | value);
        };
        auto xfval = [&](uint16_t addr, auto value) {
            put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
        };
        auto matrix = [&](float x, float z) {
            for (float v : {1.f,0.f,0.f,x+pan, 0.f,1.f,0.f,0.f, 0.f,0.f,1.f,z}) put(v);
        };
        put(uint8_t(VC_VIEW)); matrix(0,0);
        for (int addr : {0x101A, 0x101D}) xfval(addr, width/2.f);
        for (int addr : {0x101B, 0x101E}) xfval(addr, height/2.f);
        xfval(0x101F, 4194304.f);
        xfval(0x1020,1.f); xfval(0x1022,1.f); xfval(0x1026,0u);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
        reg(0xf3, 0x3f0000); reg(0xc0, 0xfff0); reg(0xc1, 0xff80);
        auto quad = [&](uint32_t tag, float x, float w, float h, uint32_t red, bool duplicate) {
            for (int j=0; j<=int(duplicate); ++j) {
                if (alias && tag == 0x505) {
                    // The same stone slab stays on screen at each endpoint.
                    // A second section with identical geometry swaps slot IDs
                    // with it. The real frame pixels must be unchanged either way.
                    const bool swap = tick == 4 || tick == 7 || tick == 11;
                    uint32_t id = (x < 0.f) != swap ? 0x5a0 : 0x5b0;
                    if (alias == 3) {
                        put(uint8_t(VC_XFTAG)); put(id | 1u);
                    } else {
                        put(uint8_t(VC_XFPOSE)); put(id | (alias == 1 ? 2u : 0u));
                        put(77u); put(0.f); put(0.f); put(-24.f);
                    }
                } else if (rigid && tag == 0x505) {
                    // One owner and palette row, different rigid sections.
                    const tls_model::Origin owner{0x80001000u,0x90100000u,{},0x80300000u};
                    uint32_t shape = x < 0.f ? 0x90001000u : 0x90001200u;
                    auto key = owner.matrix_key(owner.palette) ^ shape;
                    uint32_t row = uint32_t((key * 0xFF51AFD7ED558CCDull) >> 32) & ~3u;
                    assert(row);
                    put(uint8_t(VC_XFPOSE)); put(row | 2u); put(77u);
                    put(0.f); put(0.f); put(-24.f);
                } else {
                    put(uint8_t(VC_XFTAG)); put(tag);
                }
                put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
                matrix(x,-24.f);
            }
            reg(0xe0, red | (255u << 12)); reg(0xe1, 32 | (64u << 12));
            put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
            put(uint32_t(1)); put(uint64_t(7)); put(uint32_t(4)); put(uint32_t(4));
            for (int i=0; i<4; ++i) {
                GVtx v{};
                v.pos[0] = i == 1 || i == 2 ? w : -w;
                v.pos[1] = i >= 2 ? h : -h;
                put(v);
            }
        };
        quad(0x501,0.f,.25f,.75f,255,false);
        quad(0x505,wall,.7f,4.f,48,repeat);
        if (alias) quad(0x505,-wall,.7f,4.f,48,false);
        reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
        reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };
    std::vector<uint8_t> px(width*height*9*4);
    int missing = 0, midpoints = 0;
    double worst = 0;
    for (int frame=0; frame<13; ++frame) {
        const float pan = .2f * frame;
        const float wall = alias ? 1.1f : frame%2 ? 2.f : -2.f;
        submit(pan,wall,frame%4 >= 2, frame);
        for (int mid=frame!=0; mid>=0; --mid) {
            assert(!showq.empty() && show_mid[showq.front()] == bool(mid));
            const Tex& t = show_ring[showq.front()];
            assert(t.w == 3*width && t.h == 3*height);
            glGetTextureImage(t.name,0,GL_RGBA,GL_UNSIGNED_BYTE,px.size(),px.data());
            assert(glGetError() == GL_NO_ERROR);
            int lit=0, stone=0;
            double col=0;
            for (int i=0; i<t.w*t.h; ++i) {
                if (px[4*i] == 255) ++lit;
                if (px[4*i] == 48 && (!alias || i%t.w+.5 > 960+40*(pan-mid*.1f))) {
                    ++stone; col += i%t.w+.5;
                }
            }
            if (!mid || !alias) assert(stone && (mid || lit == 20*42));
            if (!mid && alias) assert(stone == 56*224);
            midpoints += mid;
            missing += alias ? (stone != 56*224) : !lit;
            const float target = 960 + 40*(pan - mid*.1f + wall);
            const double error = std::fabs(col/std::max(stone,1) - target);
            assert(mid || error < .51);
            worst = std::max(error,worst);
            showq.pop_front();
        }
        assert(showq.empty());
    }
    std::fprintf(stderr,"3x torch (%s) hidden %d/%d midpoints, worst pillar error %.3f px\n",
                 alias == 1 ? "reassigned rigid" : alias == 2 ? "reassigned indexed" : alias == 3 ? "reassigned ordinary" : rigid ? "rigid sections" : "ordinary",missing,midpoints,worst);
    assert(midpoints == 12 && !missing && worst < .51);
}

// Two different level sections can turn around the same authoring pivot.
// A shared root by itself cannot justify such a turn. An actual indexed
// companion in the same model and view on BOTH sides can.
void check_rigid_turn() {
    constexpr std::array<float,12> eye{1,0,0,0,0,1,0,0,0,0,1,0};
    views_prev = views_cur = {eye};
    xf[0x1026] = 0;
    view_idx = 1;
    view_ok = view_pair(0,view_inv_prev,view_inv_cur,view_half);
    assert(view_ok);
    for (int skin = 0; skin < 4; ++skin) {
        for (int degrees : {90,180}) {
            const uint32_t model = 101u + 2*skin + (degrees==180);
            const uint32_t marker = model * 4;
            auto send = [&](bool indexed, bool turn) {
                std::vector<uint8_t> bytes;
                auto put = [&](auto v) {
                    const auto* b = reinterpret_cast<const uint8_t*>(&v);
                    bytes.insert(bytes.end(),b,b+sizeof v);
                };
                put(uint8_t(VC_XFPOSE));
                // Same high bits. A rigid piece must not collide with its skin.
                put(marker | (indexed ? 0u : 2u)); put(model);
                put(0.f); put(0.f); put(-24.f);
                put(uint8_t(VC_XF)); put(uint16_t(indexed ? 12 : 0)); put(uint16_t(12));
                const float c = turn ? (degrees==90 ? 0.f : -1.f) : 1.f;
                const float s = turn && degrees==90 ? 1.f : 0.f;
                for (float v : {c,-s,0.f,0.f,s,c,0.f,0.f,0.f,0.f,1.f,-24.f}) put(v);
                exec_bytes(bytes.data(),bytes.size());
            };
            for (int tick=0; tick<=5; ++tick) {
                const bool turn = tick==5;
                const bool indexed = skin & (turn ? 2 : 1);
                ++cnt.frames;
                send(false,turn);
                if (indexed) send(true,false);
                mid_mode = true;
                ++mid_gen;
                send(false,turn);
                if (turn) {
                    if (skin != 3) {
                        // Reject the jump. Never squash an unverified wall to zero area.
                        assert(xf[0] == xf_real[0] && xf[4] == xf_real[4] && !(row_prev_ok & 7));
                    } else {
                        assert((row_prev_ok & 7)==7);
                        if (degrees==90) assert(f32(xf[0])>.5f && f32(xf[4])>.5f);
                    }
                }
                if (indexed) send(true,false);
                mid_mode = false;
                tls_poses_advance();
                for (auto& [name,rec] : tags) advance_tag(rec,false);
            }
        }
    }
    std::puts("PASS rigid turns after rest, 90/180 degrees, with and without indexed companions");
}
