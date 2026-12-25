// SETUP: what it does behind its screens. Nothing here holds anything of the game's.
#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <vector>
struct SDL_Process;

// ---- the programs it starts
bool has_ended(SDL_Process* p, int& code);           // and with which exit code
void forget(SDL_Process* p);                         // it may go on
void stop_program(SDL_Process* p);

// ---- settings.txt: NAME=VALUE lines, which 2-play.bat reads too. Lines not known here stay as they are.
struct Choice { const char *value, *shown; };
struct Setting {
    const char *name, *title, *help;
    std::vector<Choice> choices;                     // the first is what a new settings.txt has
    int page;
};
extern const std::vector<const char*> kPages;
extern const std::vector<Setting> kSettings;
struct Settings {
    std::map<std::string, std::string> values;
    void load();
    bool save() const;
    std::string get(const char* name) const;         // the value, or the default
    void reset(int page);
};

// ---- the disc image and the undub patch: long jobs on a thread of their own
bool game_ready();
bool undub_ready();
bool hd_ready();                                     // the HD texture pack that comes with the port is there
std::string own_pack();                              // the player's own texture pack's folder; empty: none, or it is gone
std::string disc_problem(const std::filesystem::path& image);    // empty: this is the right disc

struct Job {
    std::atomic<float> done{0};                      // 0 to 1
    std::atomic<bool> finished{false}, stop{false};
    size_t count = 0;                                // how many pictures a texture pack has
    std::string problem;                             // read it once finished; empty: it worked
    std::thread thread;
    ~Job() { stop = true; if (thread.joinable()) thread.join(); }
};
void unpack_disc(Job& job, const std::filesystem::path& image);
void add_pack(Job& job, const std::filesystem::path& pack);      // a folder, or an archive Windows can unpack
void build_undub(Job& job, const std::filesystem::path& patch);

// ---- the game
struct Window { int x, y, w, h; bool fullscreen; };
SDL_Process* start_game(const Settings& s, const Window& at, std::string& problem);
uint64_t game_said();                                // how much is in its log.txt
void keep_log(int start);                            // as log-stuck-N.txt, before another start
bool game_showing();                                 // its title screen has come up
