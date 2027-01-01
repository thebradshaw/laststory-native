// SETUP: RetroAchievements (retro.cpp). The account the player signed in with, whether RetroAchievements knows their
// disc, and what the game is handed to take part (casual mode only: RetroAchievements' rule for ports).
#pragma once
#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

// retroachievements.txt, beside settings.txt but kept apart from it (that one gets sent with bug reports): the name
// and the login token RetroAchievements gave. Never the password.
struct RetroAccount {
    std::string user, token;
    void load();
    bool save() const;
    bool signed_in() const { return !user.empty() && !token.empty(); }
};

// The disc's RetroAchievements hash (tools/rahash): made when the disc is unpacked, kept in game/../disc-hash.txt.
std::string disc_hash();                             // empty: none yet (unpacked by an older version)
std::string hash_disc(const std::filesystem::path& image, std::string& problem);     // runs tools/rahash, and keeps it

// One question to RetroAchievements at a time, on a thread of its own. Read `state` and the rest once it is Done.
struct RetroAsk {
    enum State { Idle, Busy, Done };
    std::atomic<int> state{Idle};
    bool ok = false;
    std::string problem;                             // why not, for the player
    std::string user, token;                         // signing in: the name as the site writes it, and the token
    unsigned game_id = 0;                            // naming the disc: its game on the site, 0 if it knows none
    std::thread thread;
    void sign_in(const std::string& name, const std::string& password);
    void look_up(const std::string& hash);
    ~RetroAsk() { if (thread.joinable()) thread.join(); }
};

// The User-Agent RetroAchievements sees from this port (the game's is the same, with rcheevos' version after it)
std::string retro_user_agent();
extern const char* const kVersion;                   // this version of the port (main.cpp)
