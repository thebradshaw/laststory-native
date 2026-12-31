// Exercise the same GL sampler names and fenced UBO as actual draws.
static void check_materials() {
    auto check = [](GLuint s, GLenum param, float want) {
        GLfloat actual = 0;
        glGetSamplerParameterfv(s, param, &actual);
        assert(actual == want);
    };
    const GLuint shared = material_sampler(0, false, 0x12, 0x6010);
    assert(shared && shared == material_sampler(1, false, 0x212, 0x6010));
    check(shared, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    check(shared, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    check(shared, GL_TEXTURE_WRAP_S, GL_MIRRORED_REPEAT);
    check(shared, GL_TEXTURE_MIN_LOD, 1);
    check(shared, GL_TEXTURE_MAX_LOD, 6);

    const GLuint hd = material_sampler(0, true, 2, 0x3610);
    assert(hd != shared && hd == material_sampler(0, true, 0x12, 0x6010));
    check(hd, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    check(hd, GL_TEXTURE_MAX_LOD, 1000);
    bool overflow = false;
    for (unsigned i = 0; i < 128; ++i) {
        const GLuint s = material_sampler(0, false, 0x44, 0xff00 | i);
        overflow |= s == samplers[0];
        check(s, GL_TEXTURE_MIN_LOD, i / 16.f);
        check(s, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
        check(s, GL_TEXTURE_WRAP_T, GL_REPEAT);
        check(shared, GL_TEXTURE_MIN_LOD, 1);
    }
    assert(overflow && shared == material_sampler(0, false, 0x12, 0x6010));

    auto bound = [] {
        GLint64 off = -1;
        glGetInteger64i_v(GL_UNIFORM_BUFFER_START, 1, &off);
        assert(off >= 0 && off + sizeof *ps_last <= UBO_CAP);
        return off;
    };
    tls_gles_take_stream_stats();
    bp[0x80] = 0;
    bp[0x88] = 1023;
    set_ps_uniforms();
    const auto first = bound();
    assert(ps_last->texdim[0][0] == 1.f / (1024 * 128));
    assert(ps_last->texdim[0][1] == 1.f / 128);
    bp[0x80] = 0x200;
    set_ps_uniforms();
    assert(bound() != first && ps_last->lodBias[0][0] == 1.f / 32);
    const auto end = ubo_off;
    bp[0x80] = 0;
    set_ps_uniforms();
    assert(ubo_off == end && bound() == first && ps_last->lodBias[0][0] == 0);

    // Three binds, two uploads. Never read back from a write-only GL mapping.
    const auto stats = tls_gles_take_stream_stats();
    assert(stats.binds == 3 && stats.bytes == 2 * sizeof(PSUniforms));

    // Changing a field outside the index must prevent a false hit.
    bp[0x42] ^= 1;
    set_ps_uniforms();
    assert(ubo_off > end && bound() != first);
    // Revisit the previous bias after a real ring transition.
    ubo_off = UBO_QUARTER;
    uint32_t dummy = 0;
    ubo_put(&dummy, sizeof dummy);
    bp[0x42] ^= 1;
    bp[0x80] = 0x200;
    set_ps_uniforms();
    assert(bound() >= GLint64(UBO_QUARTER));
    assert(glGetError() == GL_NO_ERROR);
    std::puts("material sampler, fallback, bias, collision and UBO rollover checks passed");
}
