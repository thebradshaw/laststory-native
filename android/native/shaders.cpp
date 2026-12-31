#include "shaders.h"
#include <atomic>
#include <string_view>

std::string tls_gles_shader(const std::string& src) {
    std::string es = src;
    auto replace = [&](std::string_view from, std::string_view to) {
        size_t i = 0;
        while ((i = es.find(from, i)) != std::string::npos) {
            es.replace(i, from.size(), to);
            i += to.size();
        }
    };

    // GX uses integer TEV math and 24-bit depth. ES defaults for fragment
    // integers and texture reads can lose bits even on otherwise highp paths.
    replace("#version 450 core", R"(#version 320 es
precision highp float;
precision highp int;
precision highp sampler2D;
#line 2)");

    // Desktop sets glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE). Convert
    // homogeneous depth before perspective division to keep the same Z test.
    replace("gl_Position = clip;", R"(gl_Position = clip;
    gl_Position.z = 2.0 * clip.z - clip.w;
    gl_PointSize = 1.0;)");
    replace("vec4(p * 2.0 - 1.0, 0.0, 1.0)", "vec4(p * 2.0 - 1.0, -1.0, 1.0)");

    // With a single source, gles.h maps GL_SRC1_* to GL_SRC_*. Keep the
    // EFB alpha override. When it's active the blend factor also sees it.
    replace("layout(location = 0, index = 0) out vec4 o_col;", "layout(location = 0) out vec4 o_col;");
    replace("layout(location = 0, index = 1) out vec4 o_blend;", "vec4 o_blend;");

    // ES has no sampler LOD bias. Pass each map's signed bias to texture()
    // in both the specialised GX shader and its runtime stand-in.
    replace("vec4 u_fogk[3];", "vec4 u_fogk[3]; vec4 u_bias[2];");
    replace("* u_texdim[map].xy)", "* u_texdim[map].xy, u_bias[map / 4][map % 4])");
    replace("* u_texdim[m].xy)", "* u_texdim[m].xy, u_bias[m / 4u][m % 4u])");

    // GLSL ES requires float operands in the FSR weight calculations.
    replace("float len = 0;", "float len = 0.0;");
    replace("float aw = 0;", "float aw = 0.0;");
    replace("(1 - pp.", "(1.0 - pp.");
    return es;
}

int tls_color_mode(int requested) {
    // One comparison setting per game session. Renderer and UI run on
    // different threads. A different mode never triggers a new GL link.
    static std::atomic<int> mode{2};
    if (requested >= 0 && requested <= 2)
        mode.store(requested, std::memory_order_relaxed);
    return mode.load(std::memory_order_relaxed);
}

int tls_color_flags(const uint32_t* bp, const uint32_t* xf) {
    // Keep 2-D interface and full-screen post passes on the original math.
    if (xf[0x1026] != 0) return 0;
    const int mode = tls_color_mode();
    if (mode < 2) return mode;
    // Narrow the experimental positive overflow rule to materials with
    // normals/tangents as texture coordinates, or an indirect texture.
    if ((bp[0] >> 16) & 7) return 2;
    const unsigned coords = xf[0x103F] & 15;
    for (unsigned i = 0; i < coords && i < 8; ++i) {
        const auto tg = xf[0x1040 + i];
        const unsigned source = (tg >> 7) & 31;
        if (((tg >> 4) & 7) == 0 && (source == 1 || source == 3 || source == 4))
            return 2;
    }
    return 1;
}
