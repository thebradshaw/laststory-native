// A glow samples last frame's EFB copy before overwriting the same address.
// Replaying the frame must leave both the real copy and its history intact.
void check_efb_history() {
    constexpr uint32_t addr = 0x500u << 5;
    assert(opt.interpolate && !mid_mode && !efb_copies.count(addr));
    bp[0x43] = 1;
    bp[0x49] = 0;
    bp[0x4A] = 63 | (31 << 10);
    bp[0x4B] = addr >> 5;
    auto copy = [&](bool replay, int red, bool half = false) {
        mid_mode = replay;
        glBindFramebuffer(GL_FRAMEBUFFER, efb_fbo);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(1, 1, 1, 1);
        const float colour[] = {red / 255.f, 0, 0, 1};
        glClearBufferfv(GL_COLOR, 0, colour);
        efb_copy((12u << 3) | (uint32_t(half) << 9)); // RGBA8
    };
    auto check = [&](const auto& copies, int red, bool half = false) {
        const auto& tex = copies.at(addr);
        assert(tex.name && tex.w == at_scale(half ? 32 : 64) && tex.h == at_scale(half ? 16 : 32));
        std::vector<uint8_t> rgba(tex.w * tex.h * 4);
        glGetTextureImage(tex.name, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.size(), rgba.data());
        assert(glGetError() == GL_NO_ERROR);
        for (size_t i = 0; i < rgba.size(); i += 4)
            assert(rgba[i] == red && !rgba[i+1] && !rgba[i+2] && rgba[i+3] == 255);
    };
    auto next_frame = [] {
        mid_mode = false;
        fr_cur.copies.clear();
        start_copies_kept.clear();
        mid_copies_made.clear();
    };

    // On first use the real copy did not exist at the start of the frame.
    copy(false, 255);
    check(efb_copies, 255);
    copy(true, 32);
    check(mid_copies, 32);
    check(efb_copies, 255);
    assert(!start_copies_kept.count(addr) || !start_copies.at(addr).name);
    next_frame();

    // Reuse the address at two sizes. The first overwrite saves last
    // frame's red texture. Later writes must leave that snapshot alone.
    check(efb_copies, 255);
    copy(false, 192);
    assert(start_copies_kept.count(addr));
    check(start_copies, 255);
    copy(false, 128, true);
    copy(true, 64);
    copy(true, 16, true);
    check(start_copies, 255);
    check(efb_copies, 128, true);
    check(mid_copies, 16, true);
    next_frame();

    // The next real frame inherits the last real write, including its size.
    copy(false, 96);
    check(start_copies, 128, true);
    check(efb_copies, 96);
    next_frame();
    std::puts("PASS EFB history across first use, midpoint replay and address reuse");
}
