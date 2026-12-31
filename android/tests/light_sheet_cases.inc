// A pair of ordinary light sheets can share a matrix name. Their centres
// stay fixed as they turn, even when the sort order changes. The small spin
// makes a full matrix equality test insufficient for either sheet.
void check_light_sheets() {
    struct Sheet { float x, degrees; };
    auto load = [](uint32_t tag, Sheet sheet, float pan) {
        std::vector<uint8_t> bytes;
        auto put = [&](auto v) {
            const auto* p = reinterpret_cast<const uint8_t*>(&v);
            bytes.insert(bytes.end(), p, p+sizeof v);
        };
        put(uint8_t(VC_XFTAG)); put(tag);
        put(uint8_t(VC_XF)); put(uint16_t(0)); put(uint16_t(12));
        const float angle = sheet.degrees * .01745329252f;
        const float c = std::cos(angle), s = std::sin(angle);
        for (float v : {c,-s,0.f,sheet.x+pan, s,c,0.f,0.f, 0.f,0.f,1.f,-3.f}) put(v);
        exec_bytes(bytes.data(), bytes.size());
        return f32(xf[3]);
    };
    xf[0x1026] = 0;
    const std::array<float,12> eye = {1,0,0,0, 0,1,0,0, 0,0,1,0};
    uint32_t tag = 0xD01u;
    float worst = 0;
    for (float pan : {0.f, .06f}) {
        views_prev = views_cur = {eye};
        views_cur[0][3] = pan;
        view_idx = 1;
        view_ok = view_pair(0,view_inv_prev,view_inv_cur,view_half);
        assert(view_ok);
        auto run = [&](const char* order, Sheet first, Sheet second) {
            load(tag, {0.f,0.f}, 0.f);
            load(tag, {.15f,35.f}, 0.f);
            advance_tag(*tag_find(tag), false);
            for (Sheet p : {first,second})
                assert(load(tag,p,pan) == p.x+pan);
            mid_mode = true; ++mid_gen;
            float error = 0;
            for (Sheet p : {first,second}) {
                float x = load(tag,p,pan) - pan*.5f;
                assert(std::isfinite(x));
                error = std::max(error, std::fabs(x-p.x));
            }
            mid_mode = false;
            std::printf("Light sheets %s pan %.2f peak centre error %.6f\n", order, pan, error);
            worst = std::max(worst,error);
            tag += 4; // separate histories, ordinary position tags (low bits 01)
        };
        run("stable", {0.f,37.f}, {.15f,2.f});
        run("swapped", {.15f,2.f}, {0.f,37.f});
        run("turnover", {.15f,2.f}, {.30f,37.f});
        run("arrival first", {.30f,37.f}, {.15f,2.f});
    }
    assert(worst < 1.e-5f);
    std::puts("PASS light sheets keep their world centres through rotation, reordering and turnover");
}
