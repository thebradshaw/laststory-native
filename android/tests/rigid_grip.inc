#include "weapon_stride.inc"

// A rigid accessory with its own moving model, no indexed skin. Two
// differently sized markers share one origin. Its only BA28 matrix changes
// name for six consecutive ticks, then settles back on the original name.
void check_rigid_grip() {
    const char* capture=std::getenv("TLS_TEST_WEAPON_DIR");
    TlsTraceScenes scenes;
    GLuint preview=0;
    if(capture) {
        assert(scenes.open(capture,tls_trace::ring->header.session,true));
        glGenFramebuffers(1,&preview);
    }
    constexpr int ticks = 12;
    auto submit = [](int frame, uint32_t tag) {
        // At 3x the model moves +24 px and the camera contributes -6 px.
        const float root = -.125f + frame * .025f, pan = frame * -.00625f;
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
        auto matrix = [&](float x, float z) {
            for (float v : {1.f,0.f,0.f,x, 0.f,1.f,0.f,0.f, 0.f,0.f,1.f,z}) put(v);
        };
        put(uint8_t(VC_VIEW)); matrix(pan, 0.f);
        for (int addr : {0x101A, 0x101D}) xfval(addr, width / 2.f);
        for (int addr : {0x101B, 0x101E}) xfval(addr, height / 2.f);
        xfval(0x101F, 4194304.f);
        xfval(0x1020, 1.f); xfval(0x1022, 1.f); xfval(0x1026, 0u);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
        reg(0xf3, 0x3f0000); reg(0xc0, 0xfff0); reg(0xc1, 0xff80);

        put(uint8_t(VC_XFPOSE)); put(tag); put(81u);
        put(root); put(0.f); put(-1.f);
        put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
        matrix(root + pan, -1.f);
        for (int part = 0; part < 2; ++part) {
            const float half = part ? .0125f : .025f;
            reg(0xe0, (part ? 96 : 192) | (255u << 12)); reg(0xe1, 32 | (64u << 12));
            put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
            put(1u); put(uint64_t(7)); put(4u); put(4u);
            for (int i = 0; i < 4; ++i) {
                GVtx v{};
                v.pos[0] = i == 1 || i == 2 ? half : -half;
                v.pos[1] = (part ? .125f : -.125f) + (i >= 2 ? .0625f : -.0625f);
                put(v);
            }
        }
        reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
        reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };
    std::vector<uint8_t> px(3 * width * 3 * height * 4);
    int missed[2]{}, total[2]{};
    double worst[2]{}, last[2]{}, stepError = 0;
    uint32_t previous = 0;
    for (int frame = 0; frame < ticks; ++frame) {
        const uint32_t tag = frame >= 4 && frame <= 8 && frame % 2 == 0 ? 0x8a2u : 0x892u;
        const int flip = tag != previous;
        submit(frame, tag);
        previous = tag;
        for (int mid = frame != 0; mid >= 0; --mid) {
            assert(!showq.empty() && show_mid[showq.front()] == bool(mid));
            const Tex& t = show_ring[showq.front()];
            if(capture) {
                const auto now=Clock::now();
                TlsTraceWork work{};
                work.frame=cnt.frames;
                auto ticket=tls_trace::enqueue(work,now,1,t.w,t.h,mid,true);
                GLint read=0;
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
                glBindFramebuffer(GL_READ_FRAMEBUFFER,preview);
                glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,t.name,0);
                assert(scenes.capture(t.w,t.h,ticket.id,now,mid,true));
                glFinish(); // Test only, make the final read available for the ZIP.
                scenes.capture(0,0,0,now,mid,true);
                glBindFramebuffer(GL_READ_FRAMEBUFFER,read);
            }
            assert(t.w == 3 * width && t.h == 3 * height);
            glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
            assert(glGetError() == GL_NO_ERROR);
            int count[2]{};
            double col[2]{};
            for (int j = 0; j < t.w * t.h; ++j) {
                const int red = px[j * 4];
                if (red != 96 && red != 192) continue;
                const int part = red == 96;
                col[part] += j % t.w + .5;
                ++count[part];
            }
            double error = 0;
            for (int part = 0; part < 2; ++part) {
                assert(count[part] == (part ? 24 : 48) * 84);
                const double x = col[part] / count[part];
                error = std::max(error, std::abs(x - (840 + frame * 18 - mid * 9)));
                if (frame) stepError = std::max(stepError, std::abs(x - last[part] - 9));
                last[part] = x;
            }
            if (mid) {
                ++total[flip];
                missed[flip] += error > .5;
                worst[flip] = std::max(worst[flip], error);
            } else assert(error <= .5);
            showq.pop_front();
        }
        assert(showq.empty());
    }
    std::fprintf(stderr, "3x rigid grip midpoint misses, stable %d/%d (%.2f px max), "
                 "renamed %d/%d (%.2f px max), worst step error %.2f px\n",
                 missed[0], total[0], worst[0], missed[1], total[1], worst[1], stepError);
    assert(total[0] == 5 && total[1] == 6 && !missed[0] && !missed[1] && stepError <= .5);
    if(capture) {
        scenes.close();
        glDeleteFramebuffers(1,&preview);
    }
    if (!capture && !tls_motion_log::active()) check_weapon_stride();
}
