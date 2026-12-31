// Move one attachment point with the root through a changing, weighted
// basis. Alongside it, exercise rigid scale, reflection and translation.
void check_pose_math() {
    mid_at(.5f);
    float worst = 0.f;
    for (int i = 0; i < 4096; ++i) {
        const float angle = .001f + 1.27f * (i % 257)/256.f;
        const float rad = i * .034f, ca = std::cos(rad), sa = std::sin(rad);
        const float sign = i & 1 ? -1.f : 1.f;
        const float x = ca*3.f, y = sa*7.f, z = ca*sa*9.f;
        const float delta[] = {sa, .7f*ca, sa-.4f};
        const float pivot[] = {32.1f, 0.f, -25.f};
        auto make = [&](float phase) {
            const float c = std::cos(angle*phase), s = std::sin(angle*phase);
            // Rz(rad) * Rx(angle*phase) * S, with S symmetric positive
            // definite. The local reflection is present at both endpoints.
            const float q = (i & 2) ? (phase-.5f)*.42f : 0.f;
            float rot[] = {ca,-sa*c,sa*s,0, sa,ca*c,-ca*s,0, 0,s,c,0};
            float skew[] = {sign,q,0,0, sign*q,1.f+q,q,0, 0,q,1.f-q,0};
            float m[12];
            aff_mul(rot, skew, m);
            for (int r=0; r<3; ++r) {
                const int k = r*4;
                m[k+3] = pivot[r] + phase*delta[r] - (m[k]*x+m[k+1]*y+m[k+2]*z);
            }
            Mtx12 out;
            std::memcpy(out.data(), m, sizeof m);
            return out;
        };
        auto a = make(0), b = make(1), exact = make(.5f);
        Mtx12 half;
        assert(mtx_halfway(a.data(),b.data(),half.data(),true,0x80,delta));
        for (int r=0; r<3; ++r) {
            int k=4*r;
            float centre = f32(half[k])*x + f32(half[k+1])*y + f32(half[k+2])*z + f32(half[k+3]);
            float err = std::fabs(centre - (pivot[r] + delta[r]*.5f));
            assert(err < 2.e-5f);
            worst = std::max(worst,err);
            if (!(i & 2)) for (int j=k; j<k+4; ++j)
                assert(std::fabs(f32(half[j])-f32(exact[j])) < 2.e-5f);
        }
    }
    std::fprintf(stderr,"PASS 4096 moving pivots, worst world error %.8f\n", worst);
}

// Recreate two actors and a hidden shadow pass with the same row name.
// Never borrow a position from an unrelated view, frame or instance.
void check_pose_history() {
    auto load = [](uint32_t actor, float x, bool shadow) {
        std::vector<uint8_t> bytes;
        auto put = [&](auto v) {
            const auto* p = reinterpret_cast<const uint8_t*>(&v);
            bytes.insert(bytes.end(), p, p+sizeof v);
        };
        put(uint8_t(VC_XFPOSE)); put(0xd00u); put(actor);
        put(x); put(0.f); put(-10.f);
        put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
        for (float v : {1.f,0.f,0.f,x, 0.f,1.f,0.f,0.f, 0.f,0.f,1.f,-10.f}) put(v);
        xf[0x1026] = shadow;
        exec_bytes(bytes.data(), bytes.size());
        return f32(xf[3]);
    };
    const std::array<float,12> eye = {1,0,0,0, 0,1,0,0, 0,0,1,0};
    tls_poses.clear();
    views_prev = views_cur = {eye};
    view_idx = 1;
    view_ok = view_pair(0,view_inv_prev,view_inv_cur,view_half);
    assert(view_ok);
    auto advance = [] {
        tls_poses_advance();
        advance_tag(*tag_find(0xd00), false);
    };
    load(11,0.f,true);
    advance();
    assert(tls_poses.empty());
    load(11,1.f,false);
    mid_mode = true; ++mid_gen;
    assert(load(11,1.f,false) == 1.f);
    mid_mode = false;
    load(12,-2.f,false);
    advance();
    load(12,-1.f,false);
    load(11,2.f,false);
    mid_mode = true; ++mid_gen;
    assert(load(11,2.f,false) == 1.5f);
    assert(load(12,-1.f,false) == -1.5f);
    mid_mode = false;
    advance();
    advance();
    assert(tls_poses.empty());
    std::puts("PASS pose history isolates shadows, actors, reordered rows and expired roots");
}

// Admission controls for the local pivot check. Keep this test compilable
// when running the pixel tests against a separately staged older renderer.
template<class Pose>
void check_attachment_limits() {
    const float eye[12] = {1,0,0,0, 0,1,0,0, 0,0,1,0};
    auto observe = [](Pose& p, float x, float pivot, float scale=1.f, unsigned id=31,
                      unsigned tag=6, float skew=0.f) {
        const float raw[] = {scale,skew,0,x-scale*pivot, 0,std::fabs(scale),0,2, 0,0,std::fabs(scale),-10};
        Mtx12 m;
        std::memcpy(m.data(),raw,sizeof raw);
        p.observe(TlsRoot{id,{x,2,-10}},tag,m.data());
    };
    auto start = [&](float pivot=3.f, float scale=1.f) {
        Pose p;
        observe(p,0,pivot,scale);
        p.advance();
        return p;
    };
    auto reject = [&](Pose p) { assert(!p.attached(eye,eye)); };
    auto p=start();
    observe(p,0,3); reject(p);                  // stationary scenery
    p=start(); observe(p,1,3.01f); reject(p);   // pivot slipped
    p=start(); observe(p,1,3,-1); reject(p);    // reflection change
    p=start(); observe(p,1,3,1.05f); reject(p); // scale jump
    p=start(); observe(p,1,3,1,31,6,.1f); reject(p);
    p=start(); observe(p,1,3,1,32); reject(p);  // owner changed
    p=start(); observe(p,1,3); observe(p,1,3,1,31,8); reject(p); // indexed
    p=start(); observe(p,1,3); observe(p,1,4,1,31,10); reject(p);
    p=start(7); observe(p,1,7); reject(p);      // distant pivot
    p=start(); p.advance(); observe(p,1,3); reject(p); // missing history
    p=start(); observe(p,1,3,1,31,10);
    assert(p.attached(eye,eye));                // same pose under a new tag
    p.decide(eye,eye); assert(!p.snap);
    p.advance(); observe(p,1,3);
    assert(p.attached(eye,eye));                // carry across rest
    p.advance(); observe(p,100,3);
    assert(p.attached(eye,eye));
    p.decide(eye,eye); assert(p.snap);          // never interpolate a teleport
    p.advance(); observe(p,100,3); reject(p);
    std::fprintf(stderr,"PASS attachment limits, rest and teleport recovery\n");
}

// A vault seen up close. Markers on a single skeleton have different local
// origins, so their matrix translations can travel very different distances.
// All their projected pivots must describe the same vertical trajectory.
// Use the pixels of both the replay and the original frame as the oracle.
void check_poses() {
    struct Case {
        const char* name;
        float depth, rise, turn;
        bool skin = false, jump = false;
        int passes = 1;
        bool arriving = false, singular = false;
        int trace = -1;
    };
    // The hand's matrix crosses the old 0.65-depth limit on takeoff.
    // On landing, elbow rotation nearly cancels the translation of its
    // matrix, even as the joint itself moves by 0.22 times the depth.
    // Blade edge heights (1080-line recordings, x=1380) at the start
    // of each lift and three subsequent 30 Hz endpoints. Repeated capture
    // frames are excluded. Use this screen displacement to drive the rig.
    // Local joint angles, mesh and camera remain synthetic.
    constexpr float lift[4][4] = {
        {482,424,324,233}, {482,425,329,243}, // 26730, both vaults
        {482,425,328,242}, {481,424,330,248}  // 26732, both vaults
    };
    const Case cases[] = {
        {"takeoff", 25.f, .14f, -.6981317f},
        {"landing", 6.f, -.22f, -.44f},
        {"weighted", 25.f, .14f, .60f, true},
        {"jump", 6.f, .48f, .40f, false, true},
        {"passes", 25.f, .14f, -.6981317f, true, false, 12},
        {"new", 25.f, .14f, -.6981317f, false, false, 1, true},
        {"collapse", 25.f, .14f, -.6981317f, false, false, 1, false, true},
        {"26730-a", 25.f, 0.f, -.72f, true, false, 1, false, false, 0},
        {"26730-b", 25.f, 0.f, -.72f, true, false, 1, false, false, 1},
        {"26732-a", 25.f, 0.f, -.72f, true, false, 1, false, false, 2},
        {"26732-b", 25.f, 0.f, -.72f, true, false, 1, false, false, 3},
    };
    constexpr float bind[] = {0.f, .50f, 1.25f};
    constexpr float spacing = .52f;
    uint32_t tag = 0x500;
    auto heightAt = [&](const Case& scene, float phase) {
        if (scene.trace < 0) return (phase-.5f)*scene.rise;
        const float* h = lift[scene.trace];
        return (h[0]-h[int(phase*3+.5f)])/540.f - .2f;
    };
    auto submit = [&](const Case& scene, float phase, float pan, bool again) {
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
        const float depth = scene.depth, root = heightAt(scene, phase);
        put(uint8_t(VC_VIEW));
        for (int i = 0; i < 12; ++i) put(i == 3 ? depth*pan : i%5 == 0 ? 1.f : 0.f);
        for (int addr : {0x101A, 0x101D}) xfval(addr, width / 2.f);
        for (int addr : {0x101B, 0x101E}) xfval(addr, height / 2.f);
        xfval(0x101F, 4194304.f);
        xfval(0x1020, 1.f); xfval(0x1022, 1.f); xfval(0x1026, 0u);
        reg(0x21, ((width - 1) << 12) | (height - 1));
        reg(0x40, 0x1f); reg(0x41, 0x18); reg(0x43, 1);
        reg(0xf3, 0x3f0000); reg(0xc0, 0xfff0); reg(0xc1, 0xff80);
        reg(0xe0, 192 | (255u << 12)); reg(0xe1, 32 | (64u << 12));
        auto load = [&](int j) {
            put(uint8_t(VC_XFPOSE)); put(tag + 4u*j + (scene.arriving && j == 2 && phase > .5f ? 12u : 0u));
            put(17u); put(0.f); put(depth*root); put(-depth);
            put(uint8_t(VC_XF)); put(uint16_t(12*j)); put(uint16_t(12));
            // Rigid shoulder, optionally sheared elbow, mirrored hand.
            const float angle = j ? phase*scene.turn : 0.f;
            const float c = std::cos(angle), s = std::sin(angle);
            const float mirror = j == 2 ? -1.f : 1.f;
            const float shear = j == 1 && scene.skin ? .15f : 0.f;
            const float x = pan + spacing*(j-1);
            // Collapse an unused local Z axis on a planar face. A valid
            // screen-space midpoint still exists even without a rotation.
            const float zscale = scene.singular && j == 1 && phase > .5f ? 0.f : 1.f;
            for (float v : {mirror*c, mirror*(shear*c-s), 0.f, depth*(x-mirror*c*bind[j]),
                            s, c+shear*s, 0.f, depth*(root-s*bind[j]), 0.f,0.f,zscale,-depth}) put(v);
        };
        for (int j = 0; j < 3; ++j) load(j);
        if (again) for (int n=0; n<scene.passes; ++n) load(2); // Identical hand matrix, changing pass count.
        put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
        put(uint32_t(1)); put(uint64_t(0x1ff)); put(uint32_t(12)); put(uint32_t(12));
        for (int j = 0; j < 3; ++j) for (int i = 0; i < 4; ++i) {
            GVtx v{};
            v.mtx[0] = 3*j;
            v.pos[0] = depth * (bind[j] + (i == 1 || i == 2 ? .04f : -.04f));
            v.pos[1] = depth * (i >= 2 ? .04f : -.04f);
            put(v);
        }
        reg(0x4A, (width - 1) | ((height - 1) << 10)); reg(0x4B, 0x1000);
        reg(0x51, 0xffffff); reg(0x52, (1u << 14) | (1u << 11));
        put(uint8_t(VC_FRAME));
        exec(bytes);
    };
    std::vector<uint8_t> px(width*height*9*4);
    int misses = 0;
    for (const auto& scene : cases) {
        tag += 16;
        double worst = 0, split = 0;
        float lastPhase = 0, lastPan = 0;
        // Rest, sudden launch, hold and reverse. The camera keeps moving.
        for (int i = 0; i < 12; ++i) {
            const float phase = scene.trace < 0 ? (i >= 5 && i < 10 ? 1.f : 0.f) :
                                std::clamp(std::min(i-3,10-i),0,3) / 3.f;
            const float pan = .04f * std::sin(i*.49f);
            submit(scene, phase, pan, i%2);
            if (i == 0 && cnt.frames > 1) {
                assert(!showq.empty() && show_mid[showq.front()]);
                showq.pop_front();
            }
            for (int mid = i != 0; mid >= 0; --mid) {
                assert(!showq.empty() && show_mid[showq.front()] == bool(mid));
                const Tex& t = show_ring[showq.front()];
                assert(t.w == 3 * width && t.h == 3 * height);
                glGetTextureImage(t.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.size(), px.data());
                assert(glGetError() == GL_NO_ERROR);
                double x[3]{}, y[3]{};
                int count[3]{};
                for (int k = 0; k < t.w*t.h; ++k) if (px[k*4] == 192) {
                    const int col = k%t.w, j = 3*col/t.w;
                    x[j] += col + .5;
                    y[j] += k/t.w + .5;
                    ++count[j];
                }
                const float camera = mid ? (lastPan + pan)*.5f : pan;
                const float y0 = heightAt(scene, lastPhase), y1 = heightAt(scene, phase);
                const float expectedY = (1.f + (mid && !scene.jump ? .5f*(y0+y1) : y1))*t.h/2;
                for (int j = 0; j < 3; ++j) {
                    // Allow the area contraction of a linearly blended skin row.
                    const double area = count[j]/(.08*.08*t.w*t.h/4);
                    assert(area > .80 && area < 1.05);
                    const float expectedX = (1.f + camera + spacing*(j-1))*t.w/2;
                    const double err = std::hypot(x[j]/count[j]-expectedX, y[j]/count[j]-expectedY);
                    const double dy = std::abs(y[j]/count[j] - y[0]/count[0]);
                    if (err >= .75 || dy > 1.) {
                        std::fprintf(stderr, "%s step %d %s row %d error %.3f px, vertical split %.3f px\n",
                                     scene.name, i, mid ? "mid" : "real", 3*j, err, dy);
                        ++misses;
                    }
                    worst = std::max(worst, err);
                    split = std::max(split, dy);
                }
                showq.pop_front();
            }
            assert(showq.empty());
            lastPhase = phase;
            lastPan = pan;
        }
        std::fprintf(stderr, "3x pose %s, worst marker %.3f px, vertical split %.3f px\n",
                     scene.name, worst, split);
    }
    assert(!misses && !ist.cuts);
    assert(pose_counts.blended && pose_counts.affine && pose_counts.carried && pose_counts.jumps);
    check_pose_math();
    check_pose_history();
    []<class P>() {
        if constexpr (requires(P p) { p.attached(nullptr,nullptr); })
            check_attachment_limits<P>();
    }.operator()<TlsPose>();
}
