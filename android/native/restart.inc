// Included inside gles.cpp's private namespace. The dynamic vertex ring
// already contains each GX group's pieces in order. Only build relative
// indices. The same layout thus works for different vertex bases and poses.
std::atomic<bool> restart_requested{true};
struct RestartBuffer {
    static constexpr size_t page_indices = 128u << 10, pages = 4;
    static constexpr size_t bytes = pages * page_indices * sizeof(uint16_t);
    struct Layout { uint32_t at = 0, pieces = 0; };
    static constexpr unsigned slots = 1024;
    Layout cache[slots]{};
    // Coherent storage is write-only. Compare full lengths in ordinary
    // CPU memory on a cache hit, never rely on the layout hash alone.
    uint16_t lengths[page_indices]{};
    uint16_t* indices = nullptr;
    GLuint vao = 0, restore = 0, buffer = 0;
    EGLContext owner = EGL_NO_CONTEXT;
    GLsync fence[pages]{};
    size_t page = 0, used = 0;

    bool advance() {
        // Once sealed, no further reads of the old page are permitted.
        // If the GPU hasn't finished, use 0.46's path without waiting.
        if (!fence[page]) {
            fence[page] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            if (!fence[page]) { indices = nullptr; return false; }
        }
        const size_t next = (page + 1) % pages;
        if (fence[next]) {
            GLenum status = glClientWaitSync(fence[next], 0, 0);
            if (status == GL_TIMEOUT_EXPIRED) return false;
            if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED) {
                indices = nullptr;
                return false;
            }
            glDeleteSync(fence[next]);
            fence[next] = nullptr;
        }
        page = next;
        used = 0;
        std::fill_n(cache, slots, Layout{});
        return true;
    }

    bool submit(GLenum mode, const GLint* first, const GLsizei* count, GLsizei n) {
        if (!indices || n < 2 || n > 32767 || first[0] < 0 ||
            (mode != GL_TRIANGLE_STRIP && mode != GL_TRIANGLE_FAN && mode != GL_LINE_STRIP))
            return false;
        const int minimum = mode == GL_LINE_STRIP ? 2 : 3;
        uint32_t total = 0, hash = 0;
        for (int i = 0; i < n; ++i) {
            // 0xffff is reserved for restart, compared before baseVertex.
            if (first[i] != int64_t(first[0]) + total || count[i] < minimum ||
                uint32_t(count[i]) > 65535u - total) return false;
            total += count[i];
            hash = (hash ^ uint32_t(count[i])) * 16777619u;
        }
        if (int64_t(first[0]) + total - 1 > std::numeric_limits<GLint>::max() ||
            owner != eglGetCurrentContext() || binding(GL_VERTEX_ARRAY_BINDING) != vao ||
            binding(GL_ELEMENT_ARRAY_BUFFER_BINDING) != restore) return false;
        const size_t needed = total + size_t(n) - 1;
        if (fence[page] && !advance()) return false;
        Layout& layout = cache[hash % slots];
        if (layout.pieces != uint32_t(n) || !std::equal(count, count+n, lengths+layout.at)) {
            if (used + needed > page_indices && !advance()) return false;
            layout = {uint32_t(used), uint32_t(n)};
            const size_t at = page * page_indices + used;
            uint16_t* out = indices + at;
            uint32_t vertex = 0;
            for (int i = 0; i < n; ++i) {
                lengths[used+i] = uint16_t(count[i]);
                if (i) *out++ = 0xffff;
                for (int j = 0; j < count[i]; ++j) *out++ = uint16_t(vertex++);
            }
            tls_gles_upload_fenced(buffer, at * sizeof(uint16_t), needed * sizeof(uint16_t));
            used += needed;
        }
        const auto offset = (page * page_indices + layout.at) * sizeof(uint16_t);
        const bool prior = glIsEnabled(GL_PRIMITIVE_RESTART_FIXED_INDEX);
        if (!prior) glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
        glDrawElementsBaseVertex(mode, GLsizei(needed), GL_UNSIGNED_SHORT,
                                 reinterpret_cast<const void*>(offset), first[0]);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, restore);
        if (!prior) glDisable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
        ++draw_stats.restartGroups;
        draw_stats.restartPieces += n;
        ++draw_stats.restartCalls;
        draw_stats.restartIndices += needed;
        return true;
    }
};
thread_local std::unique_ptr<RestartBuffer> restart;
