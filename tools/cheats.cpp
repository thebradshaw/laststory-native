// The Last Story — SETUP's Cheats page. tools/cheats.py puts each cheat's change into the recompiled
// code behind tls_cheat(N); this answers it.
//
// TLS_CHEATS="health,lives,skill,arrows,exp=4,gold,spells,run,steal" (any of them, in any order): each name
// switches its cheat on; exp takes the factor the experience is multiplied by (2 to 100).
// Nothing is kept outside the game's own memory, so save states need nothing from here.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {
// The same order as cheats.py's switch numbers.
const char* const kNames[] = {"health", "lives", "skill", "arrows", "exp", "gold", "spells", "run", "steal"};
constexpr int kCount = sizeof kNames / sizeof *kNames;

struct Cheats {
    uint32_t on[kCount] = {};
    Cheats() {
        const char* e = std::getenv("TLS_CHEATS");
        if (!e || !*e) return;
        std::string all(e), said;
        for (size_t at = 0; at <= all.size();) {
            size_t end = all.find(',', at);
            if (end == std::string::npos) end = all.size();
            std::string one = all.substr(at, end - at), value;
            if (size_t eq = one.find('='); eq != std::string::npos) { value = one.substr(eq + 1); one.resize(eq); }
            for (int i = 0; i < kCount; ++i) {
                if (one != kNames[i]) continue;
                uint32_t v = 1;
                if (i == 4) {                         // exp: the factor; 1 or less is off
                    const long f = value.empty() ? 2 : std::strtol(value.c_str(), nullptr, 10);
                    v = f < 2 ? 0 : f > 100 ? 100 : (uint32_t)f;
                }
                on[i] = v;
                if (v) said += (said.empty() ? "" : ", ") + one + (i == 4 ? " x" + std::to_string(v) : "");
            }
            at = end + 1;
        }
        if (!said.empty()) std::fprintf(stderr, "cheats: %s\n", said.c_str());
    }
};
const Cheats cheats;
}  // namespace

uint32_t tls_cheat(int which) { return which >= 0 && which < kCount ? cheats.on[which] : 0; }
