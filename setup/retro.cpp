// SETUP: RetroAchievements (retro.h). The sign-in and the look-up go through rcheevos' own requests and answers,
// sent with tools/http.cpp, the same as the game's.
#include "retro.h"
#include "../tools/http.h"
#include "rc_api_runtime.h"
#include "rc_api_user.h"
#include "rc_error.h"
#include <SDL3/SDL.h>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;
namespace {
const char* const kFile = "retroachievements.txt";

// The request, sent; its answer read by `read`. False: no answer (then `problem` says why).
template <class Read>
bool ask(rc_api_request_t& r, std::string& problem, Read read) {
    std::string body;
    const int status = http_request(r.url, r.post_data ? r.post_data : "", retro_user_agent(), body);
    rc_api_destroy_request(&r);
    if (!status) {
        SDL_Log("RetroAchievements: no answer: %s", body.c_str());
        problem = "RetroAchievements can't be reached. Is this PC online?";
        return false;
    }
    rc_api_server_response_t a{};
    a.body = body.c_str();
    a.body_length = body.size();
    a.http_status_code = status;
    return read(a);
}
}  // namespace

std::string retro_user_agent() {
    return std::string("TheLastStory-Native/") + kVersion + " (" + http_os_name() + ")";
}

void RetroAccount::load() {
    user.clear();
    token.clear();
    std::ifstream f(kFile);
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.starts_with("USER=")) user = l.substr(5);
        if (l.starts_with("TOKEN=")) token = l.substr(6);
    }
}
bool RetroAccount::save() const {
    std::error_code e;
    if (!signed_in()) { fs::remove(kFile, e); return true; }
    {
        std::ofstream f("retroachievements.new", std::ios::binary);
        f << "; Your RetroAchievements sign-in, for The Last Story Launcher: keep this file to yourself.\r\n"
          << "; It holds a login token, not your password. Signing out in the launcher removes it.\r\n"
          << "USER=" << user << "\r\nTOKEN=" << token << "\r\n";
        if (!f.flush()) return false;
    }
    fs::rename("retroachievements.new", kFile, e);
    return !e;
}

void RetroAsk::sign_in(const std::string& name, const std::string& password) {
    if (thread.joinable()) thread.join();
    state = Busy;
    ok = false;
    problem.clear();
    thread = std::thread([this, name, password] {
        rc_api_login_request_t p{};
        p.username = name.c_str();
        p.password = password.c_str();
        rc_api_request_t r{};
        if (rc_api_init_login_request(&r, &p) != RC_OK) problem = "The name or password is missing.";
        else
            ask(r, problem, [&](const rc_api_server_response_t& a) {
                rc_api_login_response_t l{};
                const int result = rc_api_process_login_server_response(&l, &a);
                if (result == RC_OK && l.response.succeeded && l.api_token && *l.api_token) {
                    user = l.username ? l.username : name;
                    token = l.api_token;
                    ok = true;
                } else if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || (l.response.error_message && *l.response.error_message)) {
                    problem = l.response.error_message && *l.response.error_message ? l.response.error_message : "The name or the password is not right.";
                } else {
                    problem = std::string("RetroAchievements gave an answer that could not be read (") + rc_error_str(result) + ").";
                }
                rc_api_destroy_login_response(&l);
                return ok;
            });
        state = Done;
    });
}

void RetroAsk::look_up(const std::string& hash) {
    if (thread.joinable()) thread.join();
    state = Busy;
    ok = false;
    game_id = 0;
    problem.clear();
    thread = std::thread([this, hash] {
        rc_api_resolve_hash_request_t p{};
        p.game_hash = hash.c_str();
        rc_api_request_t r{};
        if (rc_api_init_resolve_hash_request(&r, &p) == RC_OK)
            ask(r, problem, [&](const rc_api_server_response_t& a) {
                rc_api_resolve_hash_response_t g{};
                if (rc_api_process_resolve_hash_server_response(&g, &a) == RC_OK && g.response.succeeded) { ok = true; game_id = g.game_id; }
                else problem = "RetroAchievements gave an answer that could not be read.";
                rc_api_destroy_resolve_hash_response(&g);
                return ok;
            });
        state = Done;
    });
}
