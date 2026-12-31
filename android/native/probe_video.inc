// Included in the staged video.cpp so diagnostics exercise wiikit's real
// allocations, VAO layout, shader linker, EFB and CPU -> GPU upload path.
std::string tls_probe_renderer() {
    setup();
    if (!copy_prog || !standin) return "EFB copy or GX stand-in did not link";
    const auto setup_error = glGetError();
    if (setup_error) return "Renderer setup GL error " + std::to_string(setup_error);
    const uint32_t sample[4] = {0x11223344, 0x01020304, 0x87654321, 0xdeadbeef};
    const GLintptr at = ubo_put(sample, sizeof sample);
    uint32_t got[4] = {};
    glGetNamedBufferSubData(ubo_ring, at, sizeof got, got);
    if (std::memcmp(sample, got, sizeof sample)) return "Uniform upload mismatch";
    glBindFramebuffer(GL_FRAMEBUFFER, efb_fbo);
    glClearDepthf(0.375f);
    glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    uint8_t rgba[4] = {};
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    float z = 0;
    if (!tls_gles_read_depth(efb_dep, 1, 1, &z) || std::abs(z - 0.375f) > 0.0001f)
        return "EFB depth readback mismatch";
    if (rgba[0] != 64 || rgba[1] != 128 || rgba[2] != 191 || rgba[3] != 255 || glGetError())
        return "EFB colour readback mismatch";
    // Feed an indexed quad through the same command reader, vertex staging
    // ring and generated TEV shader as a recorded frame. Its depth is 1/4.
    // A distinct colour and untouched neighbouring pixel catch stale clears.
    std::vector<uint8_t> rec;
    auto put = [&](auto value) {
        auto bytes = reinterpret_cast<const uint8_t*>(&value);
        rec.insert(rec.end(), bytes, bytes + sizeof value);
    };
    auto reg = [&](uint32_t addr, uint32_t value) {
        put(uint8_t(VC_BP)); put((addr << 24) | value);
    };
    auto transform = [&](uint16_t addr, uint32_t value) {
        put(uint8_t(VC_XF)); put(addr); put(uint16_t(1)); put(value);
    };
    const auto one = std::bit_cast<uint32_t>(1.0f);
    for (int addr : {0, 5, 10, 0x101A, 0x101B, 0x101D, 0x101E, 0x1020, 0x1022})
        transform(addr, one);
    transform(0x101F, std::bit_cast<uint32_t>(4194304.0f));
    transform(0x1026, 1); // orthographic
    reg(0x21, 0);         // scissor to a single pixel
    reg(0x40, 0x13);      // depth less, update enabled
    reg(0x41, 0x18);      // RGB and alpha
    reg(0x43, 1);
    reg(0xf3, 0x3f0000);  // alpha test always passes
    reg(0xc0, 0xfff0);
    reg(0xc1, 0xff80);
    reg(0xe0, 32 | (255 << 12));
    reg(0xe1, 192 | (64 << 12));
    put(uint8_t(VC_DRAW)); put(uint8_t(0x80)); put(uint8_t(0));
    put(uint32_t(1)); put(uint64_t(7)); put(uint32_t(4)); put(uint32_t(4));
    for (int i = 0; i < 4; ++i) {
        GVtx v{};
        v.pos[0] = i == 1 || i == 2 ? 1.0f : -1.0f;
        v.pos[1] = i >= 2 ? 1.0f : -1.0f;
        put(v);
    }
    exec_bytes(rec.data(), rec.size());
    uint8_t pair[8] = {};
    glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, pair);
    const uint8_t expected[8] = {32, 64, 192, 255, 64, 128, 191, 255};
    if (std::memcmp(pair, expected, sizeof pair) || !tls_gles_read_depth(efb_dep, 1, 1, &z)
            || std::abs(z - 0.25f) > 0.0001f || glGetError())
        return "GX indexed quad, scissor or depth mismatch";
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return {};
}
