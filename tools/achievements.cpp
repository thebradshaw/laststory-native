// The Last Story — RetroAchievements (casual mode), with rcheevos' rc_client.
//
// RetroAchievements' rules for recompilations (docs.retroachievements.org, "Recomps & Decomps"): casual mode only,
// the original game's set as it is, the player's own disc named by its hash, a User-Agent of the port's own, the
// achievements' conditions read from the console's memory by rcheevos (never written here), only a login token kept.
//
// The launcher signs in (it keeps the name and the token, never the password) and hashes the disc when it unpacks
// it (tools/rahash). It hands them over as TLS_RA_USER, TLS_RA_TOKEN and TLS_RA_HASH; without all three this does
// nothing. TLS_RA_HOST: another server, for tests. TLS_RA_MESSAGES=0: no unlock messages on the screen.
//
// The console's memory as RetroAchievements numbers it for the Wii: MEM1 from 0 (24 MiB), MEM2 from 0x10000000
// (64 MiB). The runtime keeps both as the console does, big-endian, at g_mem + 0x80000000 + that number.
#include "achievements.h"
#include "http.h"
#include "rt.h"
#include "state.h"
#include "rc_client.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace {
using Clock = std::chrono::steady_clock;
rc_client_t* client = nullptr;
std::string user_agent;
std::atomic<int64_t> last_frame{0};                  // (steady clock, ms) when rc_client_do_frame last ran
bool messages = true;

int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

// ---- the messages: one at a time, each for a while, in the save states' strip (notice.cpp draws it)
std::mutex said_mx;
std::condition_variable said_cv;
std::deque<std::pair<std::string, double>> to_say;
// (the strip's font is drawn a byte to a letter, as Latin-1: what is beyond it becomes a question mark)
std::string latin1(const char* s) {
    std::string out;
    for (const unsigned char* p = (const unsigned char*)s; p && *p;) {
        uint32_t cp = *p++;
        int more = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : cp >= 0xC0 ? 1 : 0;
        if (more) cp &= 0x3F >> more;
        for (; more && (*p & 0xC0) == 0x80; --more) cp = cp << 6 | (*p++ & 0x3F);
        if (cp == 0x2018 || cp == 0x2019) cp = '\'';
        else if (cp == 0x201C || cp == 0x201D) cp = '"';
        else if (cp == 0x2013 || cp == 0x2014) cp = '-';
        else if (cp == 0x2026) { out += "..."; continue; }
        out += cp < 0x100 ? (char)cp : '?';
    }
    return out;
}
void sayer();
void queue(const std::string& text, double seconds) {
    static const bool started = (std::thread(sayer).detach(), true);      // (no std::call_once: it does not link in the Windows build)
    (void)started;
    std::lock_guard<std::mutex> lk(said_mx);
    to_say.emplace_back(text, seconds);
    said_cv.notify_one();
}
void say(const std::string& text, double seconds = 4.5) {
    rt_log("achievements: %s", text.c_str());
    if (messages) queue(text, seconds);
}
void sayer() {
    for (;;) {
        std::pair<std::string, double> m;
        {
            std::unique_lock<std::mutex> lk(said_mx);
            said_cv.wait(lk, [] { return !to_say.empty(); });
            m = to_say.front();
            to_say.pop_front();
        }
        state_tell(m.first, m.second);
        std::this_thread::sleep_for(std::chrono::milliseconds((int)(m.second * 1000) + 300));
    }
}

// ---- what rc_client asks for
uint32_t RC_CCONV read_memory(uint32_t address, uint8_t* buffer, uint32_t n, rc_client_t*) {
    const uint64_t end = (uint64_t)address + n;
    const bool mem1 = end <= 0x01800000u, mem2 = address >= 0x10000000u && end <= 0x14000000u;
    if (!mem1 && !mem2) {                             // (rc_client reads inside one region: this is the edge of one)
        uint32_t got = 0;
        for (; got < n; ++got) {
            const uint32_t a = address + got;
            if (!(a < 0x01800000u || (a >= 0x10000000u && a < 0x14000000u))) break;
            buffer[got] = g_mem[0x80000000u + a];
        }
        return got;
    }
    std::memcpy(buffer, g_mem + 0x80000000u + address, n);
    return n;
}

void RC_CCONV server_call(const rc_api_request_t* request, rc_client_server_callback_t callback, void* data, rc_client_t*) {
    std::string url = request->url, post = request->post_data ? request->post_data : "";
    std::thread([url, post, callback, data] {
        std::string body;
        const int status = http_request(url, post, user_agent, body);
        if (!status) rt_log("achievements: no answer from %s: %s", url.c_str(), body.c_str());
        rc_api_server_response_t r{};
        r.body = status ? body.c_str() : nullptr;
        r.body_length = status ? body.size() : 0;
        r.http_status_code = status ? status : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        callback(&r, data);
    }).detach();
}

void RC_CCONV log_line(const char* message, const rc_client_t*) { rt_log("rcheevos: %s", message); }

void RC_CCONV on_event(const rc_client_event_t* e, rc_client_t*) {
    switch (e->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
        say("Achievement unlocked: " + latin1(e->achievement->title) + " (" + std::to_string(e->achievement->points) + ")");
        break;
    case RC_CLIENT_EVENT_GAME_COMPLETED: say("Every achievement of The Last Story unlocked", 6); break;
    case RC_CLIENT_EVENT_DISCONNECTED: say("RetroAchievements can't be reached: unlocks will be sent later", 4); break;
    case RC_CLIENT_EVENT_RECONNECTED: say("RetroAchievements reached again: unlocks sent", 3.5); break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
        if (e->server_error) rt_log("achievements: server error in %s: %s", e->server_error->api ? e->server_error->api : "?",
                                    e->server_error->error_message ? e->server_error->error_message : "?");
        break;
    case RC_CLIENT_EVENT_RESET: break;               // (only when hardcore is switched on, which it never is here)
    default: break;
    }
}

void RC_CCONV game_loaded(int result, const char* error, rc_client_t* c, void*) {
    if (result == RC_NO_GAME_LOADED) {
        say("RetroAchievements doesn't know this copy of the disc: no achievements", 5);
        return;
    }
    if (result != RC_OK) {
        say(error && *error ? std::string("RetroAchievements: the achievements could not be loaded (") + error + ")"
                            : std::string("RetroAchievements can't be reached: no achievements this time"), 5);
        return;
    }
    rc_client_user_game_summary_t s{};
    rc_client_get_user_game_summary(c, &s);
    say("RetroAchievements: " + std::to_string(s.num_unlocked_achievements) + " of " + std::to_string(s.num_core_achievements) +
            " achievements unlocked (casual mode)", 5);
}

void RC_CCONV logged_in(int result, const char* error, rc_client_t* c, void* hash) {
    if (result != RC_OK) {
        if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED)
            say(std::string("RetroAchievements: not signed in (") + (error && *error ? error : "the sign-in has run out") + "). Sign in again in the launcher", 6);
        else say("RetroAchievements can't be reached: no achievements this time", 5);
        return;
    }
    rc_client_begin_load_game(c, static_cast<std::string*>(hash)->c_str(), game_loaded, nullptr);
}

// While the game is held (the exit menu, a window in the background) no frames come: rc_client is kept up instead.
void idler() {
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (now_ms() - last_frame.load() > 1500) rc_client_idle(client);
    }
}
}  // namespace

void achievements_start(const char* version) {
    const char* user = std::getenv("TLS_RA_USER");
    const char* token = std::getenv("TLS_RA_TOKEN");
    const char* hash = std::getenv("TLS_RA_HASH");
    if (!user || !*user || !token || !*token || !hash || !*hash) return;
    if (const char* e = std::getenv("TLS_RA_MESSAGES"); e && *e == '0') messages = false;
    client = rc_client_create(read_memory, server_call);
    if (!client) return;
    rc_client_set_hardcore_enabled(client, 0);       // casual mode only: RetroAchievements' rule for recompilations
    rc_client_enable_logging(client, RC_CLIENT_LOG_LEVEL_INFO, log_line);
    rc_client_set_event_handler(client, on_event);
    if (const char* host = std::getenv("TLS_RA_HOST"); host && *host) rc_client_set_host(client, host);
    char clause[64] = "";
    rc_client_get_user_agent_clause(client, clause, sizeof clause);
    user_agent = std::string("TheLastStory-Native/") + version + " (" + http_os_name() + ") " + clause;
    rt_log("achievements: signing in as %s (%s)", user, user_agent.c_str());
    static std::string disc_hash = hash;
    last_frame = now_ms();
    std::thread(idler).detach();
    rc_client_begin_login_with_token(client, user, token, logged_in, &disc_hash);
}

void achievements_frame() {
    if (!client) return;
    const int64_t t = now_ms();
    last_frame = t;
    rc_client_do_frame(client);
    static int64_t from = t;                         // (once, for log.txt: should be 60, the console's retraces)
    static int n = 0;
    if (from >= 0 && ++n && t - from >= 20000) {
        char presence[256] = "";
        rc_client_get_rich_presence_message(client, presence, sizeof presence);
        rt_log("achievements: %.1f checks a second; rich presence: %s", n * 1000.0 / (double)(t - from), presence);
        from = -1;
    }
}

void achievements_say(const std::string& text, double seconds) { queue(latin1(text.c_str()), seconds); }

void achievements_state_loaded() {
    if (client) rc_client_reset(client);             // what the achievements were waiting for starts again
}
