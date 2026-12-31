// Regression for camera-only motion on independent BA28 attachments.
// Both owners have two different shape names with the same transform.
// One follows the hand. The other's origin is offset in local space, so
// moving the anchor also rotates that offset. Both have nonuniform scale.
// An idle start far from the world origin used to lock the renderer into
// rejecting every stride as a jump, even at perfectly regular presentation.
void check_weapon_stride() {
    constexpr float sx = 1.025f, sy = 1.03f, sz = 1.04f;
    constexpr float z = -510.f, depth = 20.f;
    const char* repeat=std::getenv("TLS_TEST_WEAPON_STRIDES");
    const int cycles=repeat ? std::clamp(std::atoi(repeat),1,64) : 1;
    const int ticks=1+40*cycles*2;
    std::vector<uint8_t> pixels(3 * width * 3 * height * 4);
    int misses[4]{}, pictures = 0;
    double worst[4]{};
    // Stand still, walk away, stand still, then walk back with a following camera.
    auto stride = [](int t) { return float(std::clamp(t%40-4,0,16) - std::clamp(t%40-24,0,16)); };
    for (int tick=0; tick<ticks; ++tick) {
        // Return to exactly the same idle pose between cycles. Never clear
        // interpolation history, even when speed and swing direction change.
        constexpr float speed[]={1.5f,.875f,2.f,1.25f};
        const int cycle=std::max(0,tick-1)/40;
        const float dx=speed[cycle%4], swing=cycle/4%2 ? -.43f : .43f;
        auto angle = [=](int k, float s) { return (k < 2 ? .22f : -.14f) * std::sin(swing*s); };
        auto xroot = [=](int k, float s) { return 55.f + dx*s + (k < 2 ? .3f : -.3f)*std::sin(.5f*s); };
        auto pan = [=](float s) { return -55.f - (dx-.0625f)*s; };
        const float s=stride(tick), prev=stride(tick-1);
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto v) {
            const auto* p = reinterpret_cast<const uint8_t*>(&v);
            bytes->insert(bytes->end(), p, p + sizeof v);
        };
        auto reg = [&](uint32_t addr, uint32_t v) {
            put(uint8_t(VC_BP)); put((addr << 24) | v);
        };
        auto xfval = [&](uint16_t addr, auto v) {
            put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(v);
        };
        put(uint8_t(VC_VIEW));
        for (float v : {1.f,0.f,0.f,pan(s), 0.f,1.f,0.f,0.f, 0.f,0.f,1.f,-depth-z}) put(v);
        for (int addr : {0x101A, 0x101D}) xfval(addr, width / 2.f);
        for (int addr : {0x101B, 0x101E}) xfval(addr, height / 2.f);
        xfval(0x101F, 4194304.f);
        xfval(0x1020, 1.f); xfval(0x1022, 1.f); xfval(0x1026, 0u);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
        reg(0xf3, 0x3f0000); reg(0xc0, 0xfff0); reg(0xc1, 0xff80);
        // Repeat without clearing prior history. In the second half an
        // orthographic pass reuses the names and the draw order alternates.
        const bool extra = cycle >= cycles;
        auto shape = [&](int k) { return 0xa02u + 4*k + (extra && tick%3==0 ? 0x80 : 0); };
        if (extra) {
            xfval(0x1026, 1u);
            for (int j=0; j<4; ++j) {
                put(uint8_t(VC_XFPOSE)); put(shape(j)); put(0x90u+j/2);
                put(0.f); put(1.f); put(0.f);
                put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
                for (float m : {1.f,0.f,0.f,-3.f, 0.f,1.f,0.f,10.f, 0.f,0.f,1.f,-2.f}) put(m);
            }
            xfval(0x1026, 0u);
        }
        for (int item=0; item<4; ++item) {
            const int k=extra && tick%2 ? 3-item : item;
            const float a=angle(k,s), c=std::cos(a), sn=std::sin(a);
            const float dx=k<2 ? 0.f : -3.265f, dy=k<2 ? 0.f : .605f;
            const float x=xroot(k,s), y=k<2 ? 3.f : -3.f;
            put(uint8_t(VC_XFPOSE)); put(shape(k)); put(0x90u+k/2);
            put(x); put(y); put(z);
            put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
            for (float v : {c*sx, -sn*sy, 0.f, x+pan(s)+c*sx*dx-sn*sy*dy,
                            sn*sx, c*sy, 0.f, y+sn*sx*dx+c*sy*dy,
                            0.f, 0.f, sz, -depth}) put(v);
            reg(0xe0, (64+32*k) | (255u << 12)); reg(0xe1, 32 | (64u << 12));
            put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
            put(1u); put(uint64_t(7)); put(4u); put(4u);
            for (int j=0; j<4; ++j) {
                GVtx v{};
                v.pos[0] = (k%2 ? 0.f : (k<2 ? 6.f : -6.f)) - dx + (j==1 || j==2 ? .4f : -.4f);
                v.pos[1] = -dy + (j>=2 ? .4f : -.4f);
                put(v);
            }
        }
        reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
        reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
        // Ignore the transition from the unrelated preceding grip fixture.
        if (!tick && !showq.empty() && show_mid[showq.front()]) showq.pop_front();
        for (int mid=tick!=0; mid>=0; --mid) {
            assert(!showq.empty() && show_mid[showq.front()]==bool(mid));
            const Tex& t=show_ring[showq.front()];
            assert(t.w==3*width && t.h==3*height);
            glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.size(), pixels.data());
            assert(glGetError()==GL_NO_ERROR);
            int count[4]{};
            double u[4]{}, v[4]{};
            for (int j=0; j<t.w*t.h; ++j) {
                int value=pixels[4*j]-64;
                if (value<0 || value>96 || value%32) continue;
                int k=value/32;
                ++count[k]; u[k]+=j%t.w+.5; v[k]+=j/t.w+.5;
            }
            // Compute the ideal pose analytically, independently of tag matching.
            for (int k=0; k<4; ++k) {
                assert(count[k]>950 && count[k]<1200);
                float x=xroot(k,s)+pan(s), a=angle(k,s);
                if (mid) {
                    x=.5f*(x+xroot(k,prev)+pan(prev));
                    a=.5f*(a+angle(k,prev));
                }
                const float arm=k%2 ? 0.f : (k<2 ? 6*sx : -6*sx);
                const float px=.5f*t.w*(1+(x+arm*std::cos(a))/depth);
                const float py=.5f*t.h*(1+((k<2 ? 3.f : -3.f)+arm*std::sin(a))/depth);
                const double error=std::hypot(px-u[k]/count[k],py-v[k]/count[k]);
                if (mid) {
                    misses[k]+=error>1.;
                    worst[k]=std::max(worst[k],error);
                } else assert(error<=1.);
            }
            showq.pop_front();
            ++pictures;
        }
        assert(showq.empty());
    }
    const char* names[]={"blade","grip","waist tip","waist ring"};
    for (int k=0; k<4; ++k)
        std::fprintf(stderr, "3x stride %s: %d/%d midpoint misses, %.2f px max\n", names[k],misses[k],ticks-1,worst[k]);
    assert(pictures==2*ticks-1 && !misses[0] && !misses[1] && !misses[2] && !misses[3]);
}
