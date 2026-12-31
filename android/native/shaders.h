#pragma once
#include <cstdint>
#include <string>

// Adapts wiikit's generated GX shaders and fullscreen passes for GLSL ES 3.20.
std::string tls_gles_shader(const std::string& src);

// The fourth alpha word is unused by GX. Select the per-draw RGB path there.
int tls_color_mode(int requested = -1);
int tls_color_flags(const uint32_t* bp, const uint32_t* xf);
