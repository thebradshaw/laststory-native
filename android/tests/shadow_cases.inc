// The light pass precedes the only VC_VIEW. It shares the player's indexed
// bone and verified root with the camera pass. A static ground quad samples
// that pass via a projected EFB texture. A separate HUD quad must stay real.
void check_shadow(bool moving, bool rigid=false, const std::string& variant={}) {
    constexpr uint32_t address = 0x500u << 5;
    constexpr int ticks = 8;
    const bool split=!variant.empty();
    const bool generic=variant=="receiver-generic";
    const bool extra=variant=="receiver-offset";
    const bool alias=variant=="receiver-alias";
    const bool multi=alias || variant=="receiver-multi";
    const bool stq=variant=="receiver-stq";
    auto submit = [=](int frame) {
        const float root = -.125f + frame * .025f; // 24 pixels per simulation tick at 3x
        // The second case pans the camera -6 px/tick, while the real
        // light moves +12 px/tick relative to the stationary ground.
        const float camera = moving ? frame * -.00625f : 0.f;
        const float light = moving ? frame * .0125f : 0.f;
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto value) {
            auto p = reinterpret_cast<const uint8_t*>(&value);
            bytes->insert(bytes->end(), p, p + sizeof value);
        };
        auto reg = [&](uint32_t addr, uint32_t value) {
            put(uint8_t(VC_BP)); put((addr << 24) | value);
        };
        auto set = [&](uint16_t addr, auto value) {
            put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
        };
        auto matrix = [&](float x, float z) {
            for (float v : {1.f,0.f,0.f,x, 0.f,1.f,0.f,0.f, 0.f,0.f,1.f,z}) put(v);
        };
        auto pose = [&](float x, bool player, uint32_t tag = 0) {
            if (player) {
                put(uint8_t(VC_XFPOSE)); put(rigid ? (frame%2 ? 0xd02u : 0xd06u) : 0xd00u); put(81u);
                put(root); put(0.f); put(-1.f);
            } else {
                put(uint8_t(VC_XFTAG)); put(tag);
            }
            put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
            matrix(x, -1.f);
        };
        auto draw = [&](int red, float y, float dx = .025f, float dy = .0625f) {
            reg(0xe0, red | (255u << 12)); reg(0xe1, 32 | (64u << 12));
            put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
            put(1u); put(uint64_t(7)); put(4u); put(4u);
            for (int i = 0; i < 4; ++i) {
                GVtx v{};
                if (!red && split) {
                    v.mtx[1+multi] = 30;
                    if (multi) v.mtx[1]= alias && i==3 ? 31 : 60;
                }
                v.pos[0] = i == 1 || i == 2 ? dx : -dx;
                v.pos[1] = y + (i >= 2 ? dy : -dy);
                put(v);
            }
        };
        for (int addr : {0x101A, 0x101D}) set(addr, width / 2.f);
        for (int addr : {0x101B, 0x101E}) set(addr, height / 2.f);
        set(0x101F, 4194304.f);
        set(0x1020, 1.f); set(0x1022, 1.f); set(0x1026, 1u);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
        reg(0xf3, 0x3f0000); reg(0xc0, 0xfff0); reg(0xc1, 0xff80);
        pose(root + .05f + light, true); // ground offset +48 px in light space
        draw(192, -.25f);
        reg(0x4A, (width - 1) | ((height - 1) << 10));
        reg(0x4B, address >> 5); reg(0x51, 0xffffff);
        reg(0x52, (12u << 3) | (1u << 11)); // RGBA8 and clear

        set(0x1026, 0u);
        put(uint8_t(VC_VIEW)); matrix(camera, 0.f);
        pose(camera, false, generic ? 0u : 0x101u);
        const float offset = extra ? frame*.0020833333333333333f : 0.f;
        if (split) {
            put(uint8_t(VC_XFTAG)); put(0x103u);
            put(uint8_t(VC_XF)); put(uint16_t(120)); put(uint16_t(12));
            matrix(camera + offset, -1.f);
        }
        put(uint8_t(VC_TEXEFB)); put(uint8_t(0)); put(address);
        reg(0x00, 1+multi); reg(0x28, 0x40+multi*8); reg(0xc0, 0xfff8);
        reg(0x30, width - 1); reg(0x31, height - 1); reg(0x32,width-1); reg(0x33,height-1);
        reg(0x88, (width - 1) | ((height - 1) << 10) | (6u << 20));
        set(0x1012, 1u); set(0x103F, 1u+multi);
        if (multi) { set(0x1040, 5u<<7); set(0x1050,3u); }
        set(0x1040+multi, stq ? 6u : 4u); set(0x1050+multi, 0u);
        put(uint8_t(VC_XF)); put(uint16_t(0x500)); put(uint16_t(12));
        // Transform from view to light coordinates, then map to [0,1].
        const float u = .5f * (1.f + light - camera - offset);
        for (float v : {.5f,0.f,0.f,u, 0.f,.5f,0.f,.5f, 0.f,0.f,0.f,1.f}) put(v);
        draw(0, 0.f, 1.f, 1.f);
        reg(0x00, 0); reg(0x28, 0); reg(0xc0, 0xfff0);
        set(0x1012, 0u); set(0x103F, 0u);
        pose(root + camera, true);
        draw(96, .25f);

        set(0x1026, 1u);
        pose(root, true); // same tag, but this is the HUD after the final texture copy
        draw(64, .5f);
        reg(0x4B, 0x1000); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };
    std::vector<uint8_t> px(3 * width * 3 * height * 4);
    auto read = [&](const Tex& t) {
        assert(t.w == 3 * width && t.h == 3 * height);
        glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
        assert(glGetError() == GL_NO_ERROR);
    };
    auto center = [&](int red) {
        int count = 0;
        double sum = 0;
        for (int j = 0; j < 3 * width * 3 * height; ++j) {
            if (px[j * 4] != red) continue;
            ++count;
            sum += j % (3 * width) + .5;
        }
        assert(count == 48 * 84);
        return sum / count;
    };
    const bool reference = !tls_shadow_motion || (rigid && !tls_smooth49);
    for (int frame = 0; frame < ticks; ++frame) {
        submit(frame);
        for (int mid = frame != 0; mid >= 0; --mid) {
            assert(!showq.empty() && show_mid[showq.front()] == bool(mid));
            read((mid ? mid_copies : efb_copies).at(address));
            const double copy = center(192);
            read(show_ring[showq.front()]);
            const double ground = center(192), player = center(96), hud = center(64);
            showq.pop_front();
            const int current = 840 + 24 * frame, half = current - 12 * mid;
            const int light = moving ? 12 * frame : 0;
            const int camera = moving ? -6 * frame + 3 * mid : 0;
            const int expected = (reference ? current : half) + 48;
            std::fprintf(stderr, "shadow tick=%d mid=%d EFB=%.1f ground=%.1f player=%.1f HUD=%.1f\n",
                         frame, mid, copy, ground, player, hud);
            assert(player == half + camera && hud == current);
            // A material sharing a row at just one vertex must retain
            // the legacy lookup. A dedicated shadow row stays aligned.
            const int residual=alias && mid ? -3 : 0;
            assert(copy == expected + light && ground == expected + camera + residual);
        }
        assert(showq.empty());
    }
    assert(shadow_detail.receivers == (split && !alias ? ticks-1 : 0));
    assert(shadow_counts.blended == (reference ? 0 : ticks-1));
    assert(smooth_stats.attachments == (rigid && !reference ? ticks-1 : 0));
    std::puts(reference ? "PASS reproduced real-only caster on midpoint" :
                          "PASS shadow copy and projected ground track player, HUD stays real");
}

// Multi-joint checks in a rotated light. The first joint translates with
// the root, the second moves independently. Neither may change on a veto.
void check_shadow_guards() {
    shadow_reset();
    fr_cur.draws.clear();
    for (int i=0; i<4; ++i) {
        fr_cur.draws.push_back({});
        fr_cur.draws.back().kind = 1;
        if (i==2) shadow_sample(100, false); // filter consumes the second write
        shadow_copy(i<2 ? 100 : 200, i==3);
    }
    shadow_sample(200, true);
    for (int i=0; i<4; ++i) assert(fr_cur.draws[i].shadow_source == (i==1 || i==2));
    shadow_reset();
    fr_cur.draws.clear();
    views_cur = {{1,0,0,0, 0,1,0,0, 0,0,1,0}};
    views_prev = views_cur;
    tls_poses.clear();
    auto& g = tls_poses[tls_pose_key(81, 1)];
    for (int frame=0; frame<2; ++frame) {
        if (frame) g.advance();
        const float x = .125f*frame;
        for (int j=0; j<2; ++j) {
            const float y = j*(.5f-x);
            const float b[] = {1,0,0,x, 0,1,0,y, 0,0,1,-1};
            Mtx12 bits;
            std::memcpy(bits.data(),b,48);
            g.observe({81,{x,0,-1}}, 4+4*j, bits.data());
            const float caster[] = {0,-1,0,2-y, 1,0,0,x, 0,0,1,-1};
            std::memcpy(xf_real+12*j,caster,48);
        }
    }
    for (int i=0; i<6; ++i) { row_owner[i] = 81; row_tag[i] = 4+4*(i/3); }
    draw_rows = row_named = 63;
    uint32_t out[XI_POS];
    auto apply = [&](bool expect) {
        std::memcpy(out, xf_real, sizeof out);
        shadow_midpoint(out);
        if (!expect) { assert(!std::memcmp(out,xf_real,sizeof out)); return; }
        assert(f32(out[7]) == .0625f && f32(out[19]) == .0625f);
        assert(f32(out[3]) == 2 && f32(out[15]) == 1.5625f);
        assert(f32(xf_real[7]) == .125f && f32(xf_real[15]) == 1.625f);
    };
    apply(true);
    xf_real[15] = u32(1.75f); apply(false); xf_real[15] = u32(1.625f);
    row_owner[4] = 82; apply(false); row_owner[4] = 81;
    row_named = 31; apply(false); row_named = 63;
    g.bones[8].conflict = true; apply(false); g.bones[8].conflict = false;
    g.bones[8].paired = false; apply(false); g.bones[8].paired = true;
    g.now.xyz[0] = 9; apply(false); g.now.xyz[0] = .125f;
    views_prev.clear(); apply(false); views_prev = views_cur;
    apply(true);
    assert(!g.checked && shadow_counts.blended == 2);
    // The same two joints appear on a perspective mesh. Swap the
    // previous tag references to simulate reused palette addresses.
    // The verified mesh should override both names in the shadow too.
    std::array<uint8_t,4+4*sizeof(GVtx)> raw{};
    uint32_t count=4;
    std::memcpy(raw.data(),&count,4);
    for (int i=0;i<4;++i) {
        GVtx v{};
        v.pos[0]=float(i);
        v.mtx[0]=i<2 ? 0 : 3;
        std::memcpy(raw.data()+4+i*sizeof v,&v,sizeof v);
    }
    DrawRec mesh{};
    mesh.vtx=raw.data(); mesh.vtx_len=raw.size(); mesh.primitive=0x80;
    mesh.rows=63; mesh.owner=81; mesh.view=1; mesh.kind=10;
    mesh.skin_key=tls_skin_key(mesh,4,1);
    fr_prev.draws={mesh}; fr_cur.draws={mesh};
    fr_prev.xfs.resize(XI_WORDS); fr_cur.xfs.resize(XI_WORDS);
    for (int j=0;j<2;++j) {
        auto& b=g.bones[4+4*j];
        std::memcpy(fr_prev.xfs.data()+12*j,b.last.data(),48);
        std::memcpy(fr_cur.xfs.data()+12*j,b.now.data(),48);
    }
    prev_skin[mesh.skin_key].push_back(0);
    spatial_meshes[tls_pose_key(81,1)].push_back(0);
    spatial_tags={4,4,4,8,8,8};
    std::swap(g.bones[4].last,g.bones[8].last);
    auto corrected = [&](bool expected) {
        std::memcpy(out,xf_real,sizeof out);
        shadow_midpoint(out,&mesh,0x80,4,1);
        assert((f32(out[3])==2 && f32(out[15])==1.5625f)==expected);
    };
    corrected(true);
    spatial_tags[0]=12; corrected(false); spatial_tags[0]=4;
    tls_smooth49=false; corrected(false); tls_smooth49=true;
    assert(smooth_stats.skin_shadows==1);
    std::puts("PASS shadow palette, rotated light, history, teleport, EFB and mesh ownership checks");
}
