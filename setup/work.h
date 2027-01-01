// SETUP: what it does behind its screens. Nothing here holds anything of the game's.
#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
struct SDL_Process;

// ---- folders. Without set_folders' argument all is beside the launcher. With one, all that is written goes there (and
// the process works there), while the download's own files stay where they are.
bool set_folders(const std::string& data);
bool has_own_folder();
std::filesystem::path shipped(const char* name);     // a file of the download
bool bring_libraries();
void bring_effects(const std::filesystem::path& to);
std::string with_log_names(std::string what);        // a message, with the logs' names in such a folder
std::string kit_version();
bool room_to_set_up();                               // for the unpacked disc and the build together

// ---- without a window (headless.cpp)
extern bool headless;
int prepare(const std::string& game, const std::string& undub, const std::string& textures);
int play();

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
    bool pad = false;                                // its value is buttons held together on the pad (main.cpp records them)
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
bool game_ready();                                   // the disc is unpacked
bool program_ready();                                // and its program built, by this version of the kit
bool undub_ready();
bool hd_ready();                                     // the HD texture pack that comes with the port is there
std::string own_pack();                              // the player's own texture pack's folder; empty: none, or it is gone
std::string disc_problem(const std::filesystem::path& image);    // empty: this is the right disc

struct Job {
    std::atomic<float> done{0};                      // 0 to 1
    std::atomic<bool> finished{false}, stop{false};
    size_t count = 0;                                // how many pictures a texture pack has
    bool unpacked = false;                           // it was an archive, which is not needed any more
    std::string problem;                             // read it once finished; empty: it worked
    std::thread thread;
    ~Job() { stop = true; if (thread.joinable()) thread.join(); }
};
void unpack_disc(Job& job, const std::filesystem::path& image);
void build_program(Job& job);                        // from the unpacked disc, with what is in kit/
void add_pack(Job& job, const std::filesystem::path& pack);      // a folder, or a .7z or .zip file
void build_undub(Job& job, const std::filesystem::path& patch);

// The game's graphics effects are built for this PC's driver while SETUP shows (wiiboot --prepare-shaders), so that
// the first load does not have to do it: some hundred on a new PC or driver, none after that.
struct Effects {
    std::string where;                                   // the folder they go to
    std::vector<SDL_Process*> at_work;
    size_t total = 0, done = 0;
    std::atomic<bool> begun{false};                  // until then they are the thread's
    std::thread thread;
    void start_building(const Settings& s);
    void begin();
    bool building();                                 // ask now and then: it takes in how far they are
    void stop();
    ~Effects() { stop(); }
};

std::string size_text(uint64_t bytes);

// ---- a texture pack's download: the browser fetches it, this sees it arrive
struct Watch {
    std::atomic<bool> stop{false}, looked{false};    // looked: once round, so what was there before is known
    std::atomic<bool> png{false};                    // a pack came in that has PNG pictures only
    std::atomic<bool> stuck{false};                  // one has stopped growing, but can't be read
    std::atomic<uint64_t> coming{0};                 // how much of one that is under way is there
    std::mutex lock;
    std::string found;                               // a whole pack; `before`: it was there from the start
    bool before = false;
    std::thread thread;
    ~Watch() { stop = true; if (thread.joinable()) thread.join(); }
};
void watch_downloads(Watch& w);

// ---- the game
struct Window { int x, y, w, h; bool fullscreen; bool fast; };      // fast: on a screen of 120 Hz or more
SDL_Process* start_game(const Settings& s, const Window& at, std::string& problem);
uint64_t game_said();                                // how much is in its log.txt
void keep_log(int start);                            // as log-stuck-N.txt, before another start
bool game_showing();                                 // its title screen has come up
