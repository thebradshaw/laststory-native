// The Last Story — the port's own achievements (the list and what each watches: achievement_list.h).
//
// No account, nothing sent anywhere: the launcher names a file (TLS_ACHIEVEMENTS, achievements.txt beside the
// game) and the game keeps the unlocks and the counters there, one NAME=VALUE a line:
//   story_cave=2027-01-02 14:05        an unlock, with when it came
//   count.battles=12                    a counter (count.seconds: the time played)
// The launcher's Achievements page reads the same file. TLS_ACH_MESSAGES=0: no messages on the screen.
// With cheats on (TLS_CHEATS) nothing unlocks and the counters stay as they are. TLS_ACH_LOG=1: what it sees, in log.txt.
#include "achievement_list.h"
#include "achievements.h"
#include "ppc.h"
#include "rt.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>

namespace {
constexpr uint32_t kProgress = 0x808856C0 - 0x6290;  // (the pointer at -0x6290(r13))
constexpr uint32_t kInventory = 0x808856C0 - 0x61D0; // (at -0x61d0(r13))
constexpr uint32_t kStoryPoint = 0x10D0, kGold = 0x6000;

bool on = false, messages = true, paused = false;
std::string file;
std::mutex mx;
std::map<std::string, std::string> unlocked;        // id -> when
std::map<std::string, uint64_t> counts;             // counter -> count (and "seconds")
bool dirty = false;
std::map<std::string, uint32_t> last_seen;          // animation -> the game update it was last drawn at

bool ram(uint32_t p) { return !(p & 3) && p >= 0x80000000u && p < 0x81800000u; }

void load() {
    std::ifstream in(std::filesystem::u8path(file));
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k.starts_with("count.")) counts[k.substr(6)] = std::strtoull(v.c_str(), nullptr, 10);
        else unlocked[k] = v;
    }
}

void save() {                                        // (written aside, then put in its place: never half a file)
    const std::string tmp = file + ".new";
    {
        std::ofstream out(std::filesystem::u8path(tmp), std::ios::binary | std::ios::trunc);
        out << "# The Last Story: this PC's achievements (the game writes this; the launcher shows it)\n";
        for (const Achievement& a : kAchievements)
            if (auto it = unlocked.find(a.id); it != unlocked.end()) out << a.id << '=' << it->second << '\n';
        for (auto& [k, v] : unlocked) {              // (ones a later version knows: kept)
            bool known = false;
            for (const Achievement& a : kAchievements) known |= k == a.id;
            if (!known) out << k << '=' << v << '\n';
        }
        for (auto& [k, v] : counts) out << "count." << k << '=' << v << '\n';
        if (!out) { rt_log("achievements: %s could not be written", file.c_str()); return; }
    }
    std::error_code ec;
    std::filesystem::rename(std::filesystem::u8path(tmp), std::filesystem::u8path(file), ec);
    if (ec) rt_log("achievements: %s could not be written: %s", file.c_str(), ec.message().c_str());
    dirty = false;
}

uint64_t count(const char* id) { auto it = counts.find(id); return it == counts.end() ? 0 : it->second; }

std::string now_text() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%d %H:%M", &tm);
    return b;
}

// Looks at everything once: what has come true unlocks (several at once when a later save is loaded).
void check(bool in_game, uint32_t story, uint32_t gold) {
    int fresh = 0;
    for (const Achievement& a : kAchievements) {
        if (unlocked.count(a.id)) continue;
        bool done = false;
        switch (a.kind) {
        case AchKind::Story: done = in_game && story >= a.value && story <= 999999; break;
        case AchKind::Gold: done = in_game && gold >= a.value && gold <= 999999; break;
        case AchKind::Count: done = count(a.counter) >= a.value; break;
        case AchKind::Hours: done = count("seconds") >= (uint64_t)a.value * 3600; break;
        }
        if (!done) continue;
        unlocked[a.id] = now_text();
        rt_log("achievements: unlocked %s (%s)", a.id, a.name);
        if (messages) achievements_say(std::string("Achievement: ") + a.name, 4.5);
        ++fresh;
    }
    if (fresh) save();
}
}  // namespace

void local_achievements_start() {
    const char* f = std::getenv("TLS_ACHIEVEMENTS");
    if (!f || !*f) return;
    file = f;
    if (const char* e = std::getenv("TLS_ACH_MESSAGES"); e && *e == '0') messages = false;
    paused = std::getenv("TLS_CHEATS") != nullptr;
    std::lock_guard<std::mutex> lk(mx);
    load();
    on = true;
    int n = 0;
    for (const Achievement& a : kAchievements) n += unlocked.count(a.id) ? 1 : 0;
    rt_log("achievements: this PC's own, %d of %d unlocked (%s)%s", n, kAchievementCount, file.c_str(),
           paused ? "; paused while cheats are on" : "");
}

void local_achievements_frame() {
    if (!on) return;
    static uint32_t n = 0;
    if (++n % 30) return;                            // (twice a second is plenty)
    const uint32_t prog = ld32(kProgress), inv = ld32(kInventory);
    const bool in_game = ram(prog) && ram(inv);
    if (n == 30 * 20 && paused && messages) achievements_say("Achievements are paused while cheats are on", 4);
    if (paused) return;
    std::lock_guard<std::mutex> lk(mx);
    if (in_game) {
        static uint32_t half = 0;                    // (time played: the game started or loaded)
        if (++half % 2 == 0) { ++counts["seconds"]; if (counts["seconds"] % 60 == 0) dirty = true; }
    }
    const uint32_t story = in_game ? ld32(prog + kStoryPoint) : 0, gold = in_game ? ld32(inv + kGold) : 0;
    static const bool log = std::getenv("TLS_ACH_LOG") != nullptr;    // (for tests: what it sees, every 10 seconds)
    if (log && n % 600 == 0) rt_log("achievements: story point %u, gold %u, %llu s played", story, gold, (unsigned long long)counts["seconds"]);
    check(in_game, story, gold);
    if (dirty) save();
}

void local_achievements_seen(const char* d2a, uint32_t update) {
    if (!on || paused || !d2a) return;
    for (const AchCounter& c : kAchCounters)
        for (const char* name : c.names) {
            if (!name || std::strcmp(name, d2a)) continue;
            std::lock_guard<std::mutex> lk(mx);
            auto [it, fresh] = last_seen.try_emplace(d2a, update);
            // a new showing: not drawn for a second (30 game updates) before this
            if (fresh || update - it->second > 30) { ++counts[c.id]; dirty = true; rt_log("achievements: %s, %llu", c.id, (unsigned long long)counts[c.id]); }
            it->second = update;
        }
}
