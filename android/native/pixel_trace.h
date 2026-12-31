#pragma once
#include <GLES3/gl32.h>
#include <cstdint>
#include <string>

// UI thread. Coordinates relative to the picture, from its top left.
// Empty until a completed trace is available. A new request supersedes an old one.
void tls_trace_request(float x, float y);
std::string tls_trace_report();

// Renderer thread. efb is the RGBA8 colour texture. Call frame at each real
// XFB copy before its clear, with the source rectangle in scaled texels.
void tls_trace_frame(GLuint efb, int x, int y, int width, int height);
void tls_trace_draw(GLuint efb, const uint32_t* bp, const uint32_t* xf, uint8_t vflags, GLuint prog);
void tls_trace_clear(GLuint efb);
