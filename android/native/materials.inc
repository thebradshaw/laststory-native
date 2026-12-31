// Included in the renderer. All state belongs to its GL context, never to the shader workers.
constexpr auto ps_reciprocal = [] {
    std::array<float, 1024> table{};
    for (int i = 0; i < 1024; ++i) table[i] = 1.0f / float((i + 1) * 128);
    return table;
}();

struct MaterialBlock {
    PSUniforms value;
    GLintptr offset;
    uint32_t epoch;
};
MaterialBlock material_blocks[64];

const MaterialBlock& material_block(const PSUniforms& u) {
    // A cheap index only. Even with a collision, require the entire final shader
    // block to match, including indirect matrices, fog, grading and LOD bias.
    const uint32_t key = bp[0x88] ^ (bp[0x30] << 6) ^ bp[0x80] ^ bp[0xf3] ^
                         uint32_t(u.reg[0][0]) ^ (uint32_t(u.konst[0][0]) << 3);
    auto& slot = material_blocks[(key * 0x9e3779b9u) >> 26];
    if (slot.epoch != ubo_epoch || !ubo_epoch || std::memcmp(&u, &slot.value, sizeof u)) {
        slot.offset = ubo_put(&u, sizeof u);
        slot.epoch = ubo_epoch; // ubo_put can advance into a new fenced quarter.
        slot.value = u;
    }
    return slot;
}

// Read-only once configured. Sharing a mutable sampler between units could
// change an earlier unit's filtering just before the draw.
struct MaterialSampler {
    uint32_t key;
    GLuint name;
};
MaterialSampler material_last[2][8];
GLuint material_names[64 + 16];
uint32_t material_tags[64 + 16];

void material_setup() {
    ps_valid = false;
    ps_last = nullptr;
    for (auto& slot : material_blocks) slot.epoch = 0;
    for (auto& type : material_last) for (auto& unit : type) unit = {};
    for (auto& s : unit_smp) s = ~0u;
    for (auto& t : unit_tex) t = ~0u;
    for (auto& tag : material_tags) tag = 0;
    for (auto& name : material_names) name = 0;
    glCreateSamplers(64 + 16, material_names);
}

GLuint material_sampler(int m, bool hd, uint32_t m0, uint32_t m1) {
    // ES applies the bias in the shader. HD uses the full mip chain and fixed filters.
    const uint32_t key = hd ? (m0 & 15) : (m0 & 255) | ((m1 & 65535) << 8);
    auto& last = material_last[hd][m];
    if (last.name && last.key == key) return last.name;
    const unsigned base = (key * 0x9e3779b9u) >> 26;
    GLuint s = 0;
    for (unsigned i = 0; i < (hd ? 1u : 4u); ++i) {
        const int index = hd ? 64 + key : (base + i) & 63;
        if (!material_names[index]) break;
        if (material_tags[index] == key + 1) {
            last = {key, material_names[index]};
            return last.name;
        }
        if (!material_tags[index]) {
            material_tags[index] = key + 1;
            s = material_names[index];
            break;
        }
    }
    // The original private sampler is always available on a full probe or missing name.
    if (!s) s = hd ? hd_samplers[m] : samplers[m];
    static const GLint wrap[4] = {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT, GL_REPEAT};
    static const GLint minf[8] = {GL_NEAREST, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST_MIPMAP_LINEAR, GL_NEAREST,
                                  GL_LINEAR, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR};
    glSamplerParameteri(s, GL_TEXTURE_WRAP_S, wrap[m0 & 3]);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_T, wrap[m0 >> 2 & 3]);
    glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, (hd || (m0 & 16)) ? GL_LINEAR : GL_NEAREST);
    glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, hd ? GL_LINEAR_MIPMAP_LINEAR : minf[m0 >> 5 & 7]);
    if (!hd) {
        glSamplerParameterf(s, GL_TEXTURE_MIN_LOD, (float)(m1 & 255) / 16.0f);
        glSamplerParameterf(s, GL_TEXTURE_MAX_LOD, (float)(m1 >> 8 & 255) / 16.0f);
    }
    last = {key, s};
    return s;
}
