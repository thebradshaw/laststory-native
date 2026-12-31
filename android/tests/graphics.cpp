// Exercise the actual startup arguments and environment, including a return
// to the defaults after a high-resolution session. No game files required.
#include "graphics_options.h"
#include <cassert>
#include <cstdio>

int main() {
    const char* sizes[] = {"1", "1.5", "2", "2.5", "3", "1", "1", "1"};
    const char* strengths[] = {"100", "50", "0", "100"};
    for (int bits = 2047; bits >= 0; --bits) {
        std::vector<std::string> args{"wiiboot", "--vsync"};
        const auto options = TlsGraphicsOptions::decode(bits);
        const bool trial = (bits & 1024) != 0;
        const bool replay = (bits & 8) && !trial;
        assert(options.native_trial == trial && options.smooth == replay);
        assert(std::string(options.mode()) == (trial ? "native 60 trial (save copy)" :
               replay ? "60 interpolated" : "30 original"));
        options.configure(args);
        std::vector<std::string> expected{"wiiboot", "--vsync", "--scale", sizes[bits & 7]};
        if (replay) expected.emplace_back("--interpolate");
        assert(args == expected);
        auto verify = [](const char* key, const char* expected) {
            const char* value = std::getenv(key);
            assert(value && std::string(value) == expected);
        };
        verify("TLS_MTXTAG", replay ? "2" : "0");
        verify("TLS_BLOOM", strengths[(bits >> 4) & 3]);
        verify("TLS_SHADOWS_HQ", (bits & 64) ? "1" : "0");
        verify("TLS_NO_GRADING", (bits & 128) ? "1" : "0");
        verify("TLS_DOF_SOFT", (bits & 256) ? "1" : "0");
        verify("TLS_GODRAYS_HALF", (bits & 512) ? "1" : "0");
    }
    std::puts("PASS   2048 portable graphics bit patterns, arguments, matrix tags and effects");
}
