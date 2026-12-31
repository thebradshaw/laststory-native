// Included in the WiiKit renderer. The portable loader hands us complete
// RGBA8 mip chains, even on phones without desktop compression extensions.
// Reserve space before creating a GL object. Leave the current scene intact
// if it fills the cache, retrying after older textures have fallen out of use.
bool hd_room(size_t bytes) {
    if (hd_used + bytes <= hd_budget) return true;
    static uint64_t retry = 0;
    if (cnt.frames < retry) return false;
    std::vector<std::pair<uint32_t, size_t>> old;
    for (size_t i = 0; i < hd_names.size(); ++i)
        if (hd_names[i] && uint64_t(hd_last[i]) + 30 < cnt.frames) old.emplace_back(hd_last[i], i);
    std::sort(old.begin(), old.end());
    for (const auto& entry : old) {
        const size_t i = entry.second;
        for (GLuint& u : unit_tex) if (u == hd_names[i]) u = 0;
        glDeleteTextures(1, &hd_names[i]);
        hd_names[i] = 0;
        hd_used -= hd_size[i];
        hd_size[i] = 0;
        hdtex_forget(int(i));
        if (hd_used + bytes <= hd_budget * 9 / 10) break;
    }
    if (hd_used + bytes <= hd_budget) return true;
    retry = cnt.frames + 8;
    return false;
}

void hd_upload() {
    if (hd_names.empty()) return;
    static HdPicture p;
    static GLuint t = 0;
    static int level = 0, row = 0;
    auto failed = [](GLenum error) {
        static bool reported = false;
        if (!reported) rt_log("hd textures: upload failed (%x), keeping original texture", unsigned(error));
        reported = true;
        if (t) glDeleteTextures(1, &t);
        t = 0;
        // Keep this index unavailable for this session. Retrying every draw
        // would loop forever on an unsupported allocation.
        p = HdPicture{};
    };
    bool first = true;
    size_t remaining = 4u << 20;
    for (int uploads = 0; uploads < 64 && remaining; ++uploads) {
        if (p.index < 0 && !hdtex_take(p)) return;
        if (!t && !hd_room(p.data.size())) return;
        if (first) {
            // Errors from earlier rendering commands do not belong to this upload.
            for (int i = 0; i < 8 && glGetError() != GL_NO_ERROR; ++i) {}
            first = false;
        }
        if (!t) {
            glCreateTextures(GL_TEXTURE_2D, 1, &t);
            if (t) glTextureStorage2D(t, p.levels, GL_RGBA8, p.w, p.h);
            const GLenum error = glGetError();
            if (!t || error != GL_NO_ERROR) { failed(error); return; }
            level = row = 0;
        }
        const size_t line = p.row_bytes(level);
        const int rows = p.rows(level);
        const int n = std::min(rows - row, int(std::min<size_t>(1u << 20, remaining) / line));
        if (!n) return;
        glTextureSubImage2D(t, level, 0, row, std::max(1, p.w >> level), n, GL_RGBA,
                            GL_UNSIGNED_BYTE, p.data.data() + p.at[level] + size_t(row) * line);
        if (const GLenum error = glGetError(); error != GL_NO_ERROR) { failed(error); return; }
        remaining -= size_t(n) * line;
        if ((row += n) < rows) continue;
        row = 0;
        if (++level < p.levels) continue;
        const size_t i = size_t(p.index);
        hd_names[i] = t;
        hd_size[i] = uint32_t(p.data.size());
        hd_used += hd_size[i];
        hd_last[i] = uint32_t(cnt.frames);
        t = 0;
        p = HdPicture{};
    }
}
