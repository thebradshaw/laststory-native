// Compare the real GX generation paths at byte boundaries and exercise the
// high-precision replacement over 24 combinations of add/subtract, bias and scale.
#include "shaders.h"
#include <GLES3/gl32.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <vector>

void gx_shader_gen(const uint32_t*, const uint32_t*, uint8_t, std::string&, std::string&);
void gx_uber_gen(std::string&, std::string&);
void gx_uber_regs(const uint32_t*, uint8_t, uint32_t*);
namespace {
using Pixel = std::array<uint8_t,4>;
void require(bool pass) {
    if (!pass) throw std::runtime_error("GX colour path mismatch");
}
constexpr const char* vertex = R"(#version 450 core
out vec4 v_col0, v_col1;
out vec3 v_tc[8];
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(2.0*p-1.0, 0, 1);
    v_col0 = v_col1 = vec4(1);
    for (int i=0; i<8; ++i) v_tc[i] = vec3(0,0,1);
}
)";
GLuint make(const std::string& fragment) {
    GLuint p = glCreateProgram();
    GLint ok;
    char log[2048]{};
    for (auto type : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        auto s = glCreateShader(type);
        auto src = tls_gles_shader(type == GL_VERTEX_SHADER ? vertex : fragment);
        const char* code = src.c_str();
        glShaderSource(s, 1, &code, nullptr);
        glCompileShader(s);
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { glGetShaderInfoLog(s, sizeof log, nullptr, log); throw std::runtime_error(log); }
        glAttachShader(p, s);
        glDeleteShader(s);
    }
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glGetProgramInfoLog(p, sizeof log, nullptr, log); throw std::runtime_error(log); }
    glUseProgram(p);
    return p;
}
} // namespace

void test_color() {
    uint32_t bp[256]{}, xf[0x1058]{};
    require(tls_color_mode() == 2 && tls_color_flags(bp, xf) == 1);
    xf[0x103F] = 1;
    xf[0x1040] = 1u << 7;
    require(tls_color_flags(bp, xf) == 2);
    xf[0x1026] = 1; // interface, always preserve GX wrap
    require(tls_color_flags(bp, xf) == 0);
    xf[0x1026] = xf[0x1040] = xf[0x103F] = 0;
    bp[0] = 1u << 16;
    for (int i=0; i<3; ++i) require(tls_color_mode(i)==i && tls_color_flags(bp,xf)==i);
    require(tls_color_mode(99)==2);
    bp[0] = 0;
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    GLuint fbo, tex, vao, buffers[2];
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glGenFramebuffers(1,&fbo);
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glGenTextures(1,&tex);
    glBindTexture(GL_TEXTURE_2D,tex);
    glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,256,256);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
    glBindTexture(GL_TEXTURE_2D,0);
    require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glViewport(0,0,1,1);
    glDisable(GL_DITHER);
    glGenBuffers(2,buffers);
    bp[0xF3] = 0x3F0000u;
    bp[0xC1] = 0xFF80u; // alpha = prev.a
    std::string vs,fs;
    for (bool uber : {false,true}) {
        for (uint32_t color : {0xFFF0u,0x0FFFu,0x1FFFu,0x8FFF0u,0x2FF0u}) {
            bp[0xC0] = color;
            if (uber) gx_uber_gen(vs,fs); else gx_shader_gen(bp,xf,0,vs,fs);
            auto p = make(fs);
            uint32_t params[72]{};
            gx_uber_regs(bp,0,params);
            glBindBufferBase(GL_UNIFORM_BUFFER,3,buffers[1]);
            glBufferData(GL_UNIFORM_BUFFER,sizeof params,params,GL_STATIC_DRAW);
            for (int mode : {0,1,2}) {
                int32_t regs[256]{260,259,221,321, -1,-2,-3,0};
                regs[35] = mode;
                glBindBufferBase(GL_UNIFORM_BUFFER,1,buffers[0]);
                glBufferData(GL_UNIFORM_BUFFER,sizeof regs,regs,GL_DYNAMIC_DRAW);
                glDrawArrays(GL_TRIANGLES,0,3);
                Pixel pixel{};
                glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel.data());
                require(glGetError()==GL_NO_ERROR);
                Pixel expected = mode==2 ? Pixel{255,255,221,65} : Pixel{4,3,221,65};
                if (color==0x1FFFu) expected={65,65,65,65}; // alpha as RGB
                if (color==0x8FFF0u) expected={255,255,221,65}; // explicit GX clamp
                if (color==0x2FF0u) expected=mode==2 ? Pixel{255,255,255,65} : Pixel{3,1,218,65};
                require(pixel==expected);
            }
            glDeleteProgram(p);
        }
    }
    // Exercise the identical GLSL helper used by both generated shaders.
    const auto begin = fs.find("ivec3 tlsCombine(");
    require(begin!=std::string::npos);
    const auto end = fs.find("\n}",begin);
    require(end!=std::string::npos);
    const auto p = make("#version 450 core\n"+fs.substr(begin,end+2-begin)+R"(
layout(location=0) out vec4 result;
uniform uvec3 control;
void main() {
    int a=int(gl_FragCoord.x), c=int(gl_FragCoord.y);
    ivec3 v=tlsCombine(ivec3(a),ivec3(255-a),ivec3(c),ivec3(-128,0,180),
                       control.x,control.y,control.z);
    result=vec4(vec3(v & 255)/255.0,1);
}
)");
    glViewport(0,0,256,256);
    std::vector<Pixel> pixels(256*256);
    const auto control=glGetUniformLocation(p,"control");
    for(int bias=0;bias<3;++bias) for(int op=0;op<2;++op) for(int scale=0;scale<4;++scale) {
        glUniform3ui(control,bias,op,scale);
        glDrawArrays(GL_TRIANGLES,0,3);
        glReadPixels(0,0,256,256,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        require(glGetError()==GL_NO_ERROR);
        const int mul = scale==1 ? 2 : scale==2 ? 4 : 1;
        for(int c=0;c<256;++c) for(int a=0;a<256;++a) {
            int t=c+(c>>7);
            int mix=(((a<<8)+(255-2*a)*t)*mul+(op?127:128))>>8;
            for(int i=0;i<3;++i) {
                int base=(i==0?-128:i==1?0:180)+(bias==1?128:bias==2?-128:0);
                int value=(base*mul+(op?-mix:mix))>>(scale==3);
                require(pixels[c*256+a][i]==(value&255));
            }
        }
    }
    glUseProgram(0);
    glDeleteProgram(p);
    glDeleteVertexArrays(1,&vao);
    glDeleteTextures(1,&tex);
    glDeleteFramebuffers(1,&fbo);
    glDeleteBuffers(2,buffers);
    glEnable(GL_DITHER);
    glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    std::puts("PASS   GX RGB stage and final overflow, alpha, signed values and 1572864 precise RGB samples");
}
