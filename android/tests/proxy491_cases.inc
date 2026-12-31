// A simplified two-joint caster has no perspective model. Both independent
// rigid references follow it in the same light pass, before the first view.
// Their different velocities force the proxy to use its own pose history.
void check_shadow_proxy(const std::string& test) {
    const bool proof=test.starts_with("proxy-proof-");
    const bool sibling=test=="proxy-proof-sibling", duplicate=test=="proxy-proof-duplicate";
    const bool history=test=="proxy-proof-history";
    const bool moving=test!="proxy-fixed", bad=test=="proxy-conflict" || test=="proxy-proof-light";
    const bool expectProof=test=="proxy-proof-alias" || sibling;
    // With a tracking camera the first shadow marker should stay fixed.
    // Changing just one legal rigid tag defeats the history check while
    // both attachments still blend. Expect an alternating 12-pixel error.
    const bool track=proof || test.starts_with("proxy-bridge");
    const bool alternate=track && !proof && test!="proxy-bridge-control";
#ifdef TLS_HOST_ANCHOR_TRIAL
    const bool unresolved=false;
#else
    const bool unresolved=alternate;
#endif
    const bool different=test=="proxy-palette" || test=="proxy-bridge-light";
    const bool wrong=test=="proxy-joints" || (track && !proof && !different);
    const bool fallback=unresolved || (proof && !expectProof);
    const bool warp=test=="proxy-teleport", reused=test=="proxy-reused";
    constexpr uint32_t address = 0x500u << 5;
    constexpr int ticks = 8;
    auto submit = [=](int frame) {
        const float camera = track ? -.025f * frame : moving ? -.00625f * frame : 0.f;
        const float light = moving ? .0125f * frame : 0.f;
        const float root = -.125f + .025f * frame;
        const float anchors[] = {-.5f + .0125f * frame, proof ? -.5f + .0125f * frame : .6f - .0125f * frame};
        auto bytes = std::make_shared<std::vector<uint8_t>>();
        auto put = [&](auto v) {
            auto p = reinterpret_cast<const uint8_t*>(&v);
            bytes->insert(bytes->end(), p, p + sizeof v);
        };
        auto reg = [&](uint32_t a, uint32_t v) {
            put(uint8_t(VC_BP)); put((a << 24) | v);
        };
        auto set = [&](uint16_t a, auto v) {
            put(uint8_t(VC_XF)); put(a); put(uint16_t(1)); put(v);
        };
        auto matrix = [&](float x, float z) {
            for (float v : {1.f,0.f,0.f,x, 0.f,1.f,0.f,0.f, 0.f,0.f,1.f,z}) put(v);
        };
        auto pose = [&](uint32_t owner, uint32_t tag, unsigned row, float origin, float x) {
            if (owner) {
                put(uint8_t(VC_XFPOSE)); put(tag); put(owner);
                put(origin); put(0.f); put(-1.f);
            } else { put(uint8_t(VC_XFTAG)); put(tag); }
            put(uint8_t(VC_XF)); put(uint16_t(4*row)); put(uint16_t(12));
            matrix(x, -1.f);
        };
        auto draw = [&](unsigned red, float y, unsigned quads=1, float dx=.025f, float dy=.0625f) {
            reg(0xe0, red | (255u << 12)); reg(0xe1, 32 | (64u << 12));
            put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
            put(1u); put(uint64_t(quads==2 ? 63 : 7)); put(4u*quads); put(4u*quads);
            for (unsigned j=0; j<quads; ++j) for (int i=0; i<4; ++i) {
                GVtx v{};
                v.mtx[0] = 3*j;
                v.pos[0] = i==1 || i==2 ? dx : -dx;
                v.pos[1] = y + (i>=2 ? dy : -dy);
                // Two rigid shapes share a single transform. Use a local
                // offset so both shapes are measurable independently.
                if (proof && (red==128 || red==80)) v.pos[0]+=.15f;
                if (duplicate && j==1) v.pos[0]+=.1f;
                // Preserve the first and last vertices and the 2D footprint.
                // A changed interior position must veto the history match.
                if (history && j==1 && i==2 && (frame&1)) v.pos[2]=.0625f;
                put(v);
            }
        };
        for (int a : {0x101a,0x101d}) set(a,width/2.f);
        for (int a : {0x101b,0x101e}) set(a,height/2.f);
        set(0x101f,4194304.f); set(0x1020,1.f); set(0x1022,1.f); set(0x1026,1u);
        reg(0x21,((width-1)<<12)|(height-1)); reg(0x40,0x1f);
        reg(0x41,0x18); reg(0x43,1); reg(0xf3,0x3f0000);
        reg(0xc0,0xfff0); reg(0xc1,0xff80);

        // Unless duplicated, the second joint travels 36 px per tick
        // despite the root moving only 24 px per tick.
        const float origin=root+(warp && (frame&1) ? 3.f : 0.f);
        const unsigned id=reused && (frame&1) ? 201 : 81;
        const float second=duplicate ? root : root+.1f+.0125f*frame;
        if (sibling) {
            // One match cannot certify the light on this earlier draw.
            // A later two-joint sibling must supply the independent proof.
            pose(id,0xd10,0,origin,root+.05f+light);
            draw(224,-.5f);
        }
        pose(id,0xd00,0,origin,root+.05f+light);
        pose(id,0xd04,3,origin,second+.05f+light);
        draw(192,-.25f,2);
        auto tag=[&](int j) -> uint32_t { return 0xe02+4*j+((alternate && j && (frame&1)) ? 8 : 0); };
        for (int j=0; j<2; ++j) {
            // Each anchor alone is valid. In the negative case they infer
            // light origins that differ by 96 px, so neither can certify 81.
            const float shift = bad && j ? .1f : 0.f;
            pose(proof ? 82 : 82+j,tag(j),0,anchors[j],anchors[j]+.05f+light+shift);
            draw(160-32*j,-.25f);
        }
        reg(0x4a,(width-1)|((height-1)<<10)); reg(0x4b,address>>5);
        reg(0x51,0xffffff); reg(0x52,(12u<<3)|(1u<<11)); // RGBA8, then clear

        set(0x1026,0u);
        put(uint8_t(VC_VIEW)); matrix(camera,0.f);
        pose(0,0x101,0,0.f,camera);
        put(uint8_t(VC_TEXEFB)); put(uint8_t(0)); put(address);
        reg(0x00,1); reg(0x28,0x40); reg(0xc0,0xfff8);
        reg(0x30,width-1); reg(0x31,height-1);
        reg(0x88,(width-1)|((height-1)<<10)|(6u<<20));
        set(0x1012,1u); set(0x103f,1u); set(0x1040,4u); set(0x1050,0u);
        put(uint8_t(VC_XF)); put(uint16_t(0x500)); put(uint16_t(12));
        const float u=.5f*(1.f+light-camera);
        for (float v : {.5f,0.f,0.f,u, 0.f,.5f,0.f,.5f, 0.f,0.f,0.f,1.f}) put(v);
        draw(0,0.f,1,1.f,1.f);
        reg(0x00,0); reg(0x28,0); reg(0xc0,0xfff0);
        set(0x1012,0u); set(0x103f,0u);
        for (int j=0; j<2; ++j) {
            pose(proof ? 82 : 82+j,tag(j),0,anchors[j],anchors[j]+camera);
            draw(96-16*j,.25f);
        }
        if (proof) {
            // The camera palette has two aliases for each real transform.
            // None of these view tags is a shadow tag. Both matrices must
            // match the same camera bone at both endpoints under one owner.
            for (unsigned j=0; j<4; ++j) {
                bool other=(j&1)!=0;
                if (test=="proxy-proof-swap" && (frame&1)) other=!other;
                const float skew=other && test=="proxy-proof-endpoints" && (frame&1) ? .04f : 0.f;
                const auto model=other && test=="proxy-proof-owner" ? 84u : id;
                pose(model,0x1300+4*j,3*j,origin,(other ? second : root)+camera+skew);
            }
        } else if (wrong || different) {
            pose(81,0xd00,0,root,root+camera);
            pose(81,wrong ? 0xd08 : 0xd04,3,root,root+camera+.345f);
        }
        set(0x1026,1u);
        pose(81,0xd00,0,root,root); // Same owner and tag, outside the sampled pass.
        draw(64,.5f);
        reg(0x4b,0x1000); reg(0x52,(1u<<14)|(1u<<11));
        put(uint8_t(VC_FRAME)); exec(bytes);
    };

    // Check the exact covered columns of every marker so two opposite
    // errors cannot cancel in a centroid. Each quad occupies 48 x 84 px.
    std::vector<uint8_t> px(3*width*3*height*4);
    auto inspect = [&](const Tex& t, int frame, int mid, bool screen) {
        assert(t.w==3*width && t.h==3*height);
        glGetTextureImage(t.name,0,GL_RGBA,GL_UNSIGNED_BYTE,px.size(),px.data());
        assert(glGetError()==GL_NO_ERROR);
        const int camera=track ? -24*frame+12*mid : moving ? -6*frame+3*mid : 0;
        const int light=moving ? 12*frame : 0;
        const int offset=48+(screen ? camera : light);
        const bool active=tls_shadow_motion && tls_smooth49;
        const int proxyHalf=active && !bad && !fallback && !warp && !reused ? mid : 0;
        const int a=840+24*frame-12*proxyHalf+offset;
        if (track && screen) assert(a==888+(fallback ? 12*mid : 0));
        const int b=duplicate ? a+96 : 936+36*frame-18*proxyHalf+offset;
        const int referenceHalf=active ? mid : 0;
        const int left=480+12*frame, right=proof ? left+144 : 1536-12*frame;
        const int step=proof ? -6 : 6;
        const int centers[]={a,b,left-6*referenceHalf+offset,
            right+step*referenceHalf+offset+(bad ? 96 : 0),
            left-6*mid+camera,right+step*mid+camera,840+24*frame,a};
        constexpr int colors[]={192,192,160,128,96,80,64,224};
        const int markers=screen ? 7 : 4;
        std::array<int,256> index;
        index.fill(-1);
        for (int i=0; i<7; ++i) index[colors[i]]=i;
        if (sibling) index[224]=7;
        int columns[8][48]{};
        for (int j=0; j<t.w*t.h; ++j) {
            int i=index[px[4*j]];
            if (i<0) continue;
            const int x=j%t.w;
            if (i==1 && x<(a+b)/2) i=0;
            const int col=x-centers[i]+24;
            const bool expected=i<markers || (i==7 && sibling);
            if (!expected || col<0 || col>=48)
                std::fprintf(stderr,"proxy tick=%d mid=%d screen=%d red=%d x=%d expected center=%d\n",
                             frame,mid,screen,colors[i],x,centers[i]);
            assert(expected && col>=0 && col<48);
            ++columns[i][col];
        }
        for (int i=0; i<markers; ++i) for (int h : columns[i]) assert(h==84);
        if (sibling) for (int h : columns[7]) assert(h==84);
    };
    for (int frame=0; frame<ticks; ++frame) {
        submit(frame);
        for (int mid=frame!=0; mid>=0; --mid) {
            assert(!showq.empty() && show_mid[showq.front()]==bool(mid));
            inspect((mid ? mid_copies : efb_copies).at(address),frame,mid,false);
            inspect(show_ring[showq.front()],frame,mid,true);
            showq.pop_front();
        }
        assert(showq.empty());
    }
    if (proof) {
        const unsigned bodies=(sibling ? 2u : 1u)*(ticks-1);
        assert(tls_shadow_motion && tls_smooth49);
        assert(shadow_detail.proxies==(expectProof ? bodies : 0));
        assert(shadow_detail.no_anchor==(!expectProof && !history ? bodies : 0));
        assert(shadow_detail.no_history==(history ? bodies : 0));
        assert(shadow_detail.no_pose==0 && shadow_detail.indexed==0);
        assert(smooth_stats.attachments==2*(ticks-1));
        assert(shadow_counts.blended==2*(ticks-1)+(expectProof ? bodies : 0));
        std::printf("PASS %s, one rigid owner, %u confirmed body draws, ground and HUD\n",
                    test.c_str(),expectProof ? bodies : 0);
        return;
    }
    if (tls_shadow_motion && tls_smooth49) {
        assert(shadow_detail.proxies==(bad || unresolved || warp || reused ? 0 : ticks-1));
        assert(shadow_detail.no_anchor==(bad || unresolved ? ticks-1 : 0));
        assert(shadow_detail.no_history==(reused ? ticks-1 : 0));
        assert(shadow_detail.no_joints==(wrong ? ticks-1 : 0));
        assert(shadow_detail.rejected_light==(different ? ticks-1 : 0));
        assert(shadow_counts.blended<=shadow_counts.paired && shadow_counts.paired<=shadow_counts.owned);
    }
    if (track) {
        assert(shadow_detail.no_pose==0 && shadow_detail.indexed==0 && smooth_stats.attachments==2*(ticks-1));
        std::puts(unresolved ? "PASS tracking camera, rigid tags alternate, 12 px shadow vibration reproduced" :
                              "PASS tracking camera, shadow remains fixed on every frame");
        return;
    }
    std::puts(bad ? "PASS disagreeing light references keep proxy real, rigid anchors still blend" :
                    "PASS shadow-only joints, later light references, projected ground and HUD");
}
