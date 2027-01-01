// The launcher without its window, for programs that bring their own (RecompLauncher):
//   --prepare [--game IMAGE] [--undub PATCH] [--textures PACK]    what the pages do up to Play, told in lines of
//             "progress 0.4 What"; what is there already is kept, and without an image the unpacked disc is used
//   --play    the game at once, from settings.txt
// Both with --data FOLDER, where all that is written goes.
#include "work.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <functional>
#include <memory>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
namespace fs = std::filesystem;

namespace {
constexpr int kNotSetUp = 21;                        // (told to players by exit_codes in recomplauncher.json)
const char* const kMade = "prepared.txt";            // what the last --prepare was given, NAME=VALUE

// A line on stdout, in UTF-8 also where it comes from Windows. The launcher is no console program: a pipe is there
// if it was given one.
void line(std::string s) {
    s += "\n";
#ifdef _WIN32
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), -1, nullptr, 0)) {     // (the system's messages)
        std::wstring w((size_t)MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0), 0);
        MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, w.data(), (int)w.size());
        s.resize((size_t)WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr));
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), (int)s.size(), nullptr, nullptr);
        s.pop_back();                                // (the 0 at its end)
    }
    DWORD n;
    if (const HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE); h && h != INVALID_HANDLE_VALUE) WriteFile(h, s.data(), (DWORD)s.size(), &n, nullptr);
#else
    std::fputs(s.c_str(), stdout);
    std::fflush(stdout);
#endif
}

// What this program starts ends with it, also when it is killed.
struct Together {
#ifndef _WIN32
    pid_t one = 0;
    ~Together() { if (one > 0) { kill(one, SIGKILL); waitpid(one, nullptr, 0); } }      // (an ordinary end leaves nothing running)
#endif
    Together();
};
Together::Together() {
#ifdef _WIN32
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);      // (never closed: the system does, at this program's end)
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION l{};
    l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &l, sizeof l)) AssignProcessToJobObject(job, GetCurrentProcess());
#else
    // A small process waits on a pipe that only this one holds open, and then ends the group they are all in
    if (getpgrp() != getpid() && setpgid(0, 0)) return;
    int p[2];
    if (pipe(p)) return;
    if (one = fork(); one == 0) {
        for (int s : {SIGHUP, SIGINT, SIGTERM}) std::signal(s, SIG_IGN);
        const int none = open("/dev/null", O_RDWR);
        for (int f = 0; f < 3; ++f) dup2(none, f);   // (nobody is to wait for this one's output)
        close(p[1]);
        char c;
        while (read(p[0], &c, 1) < 0) {}
        kill(0, SIGKILL);
        _exit(0);
    }
    close(p[0]);
    fcntl(p[1], F_SETFD, FD_CLOEXEC);
#endif
}

// Held until this program ends, however it does
bool only_one() {
#ifdef _WIN32
    return CreateFileW(L"prepare.lock", GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) != INVALID_HANDLE_VALUE;
#else
    const int f = open("prepare.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    return f >= 0 && flock(f, LOCK_EX | LOCK_NB) == 0;
#endif
}

fs::path path(const std::string& s) { return fs::path((const char8_t*)s.c_str()); }
// By which a file is known again, also after it was moved; a folder by where it is
std::string mark(const std::string& file) {
    std::error_code e;
    if (fs::is_directory(path(file), e)) return file;
    const auto size = fs::file_size(path(file), e);
    const auto when = fs::last_write_time(path(file), e).time_since_epoch().count();
    const auto name = path(file).filename().u8string();
    return std::string(name.begin(), name.end()) + "|" + std::to_string(size) + "|" + std::to_string(when);
}
using Marks = std::map<std::string, std::string>;
Marks read_marks() {
    Marks m;
    std::ifstream f(kMade, std::ios::binary);
    for (std::string l; std::getline(f, l);) if (const size_t eq = l.find('='); eq != l.npos) m[l.substr(0, eq)] = l.substr(eq + 1);
    return m;
}
void write_marks(const Marks& m) {
    { std::ofstream f("prepared.new", std::ios::binary); for (const auto& [k, v] : m) f << k << "=" << v << "\n"; }
    std::error_code e;
    fs::rename("prepared.new", kMade, e);
}

struct Step {
    std::string input, what;                         // the input it reads, for "wrong-input"
    float part;                                      // of the whole, against the others
    std::function<void(Job&)> start;
    std::function<void()> then;
};

void last_lines(const char* file) {                  // of a log, for the one who reads what a failure printed
    std::ifstream f(file, std::ios::binary);
    std::vector<std::string> all;
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && l.back() == '\r') l.pop_back();
        if (!l.empty() && l.find('\t') != 6) all.push_back(l.substr(0, 300));
        if (all.size() > 6) all.erase(all.begin());
    }
    for (const auto& l : all) line(l);
}
}  // namespace

int prepare(const std::string& game, const std::string& undub, const std::string& textures) {
    headless = true;
    const Together together;
    if (!only_one()) { line("The game is being set up already, by another program."); return 1; }
    line("progress 0.01 Checking what is there");
    std::error_code e;
    if (!fs::exists("game", e) && fs::exists("game.replaced", e)) fs::rename("game.replaced", "game", e);      // cut off between two renames
    fs::remove_all("undub-temp", e);

    Marks made = read_marks();
    // An input that is not given says nothing: its file may just be gone. What was made from it stays.
    const bool unpack = !game.empty() && (!game_ready() || made["game"] != mark(game));
    if (game.empty() && !game_ready()) { line("Choose your disc image of The Last Story first."); return 1; }
    if (unpack)
        if (const std::string why = disc_problem(path(game)); !why.empty()) { line("wrong-input game " + why); return 1; }
    const bool voices = !undub.empty() && (unpack || !undub_ready() || made["undub"] != mark(undub));
    const bool pack = !textures.empty() && (own_pack().empty() || made["textures"] != mark(textures));
    const bool build = unpack || !program_ready();
    if (unpack && !room_to_set_up()) { line("There is not enough room on this drive. Setting up the game takes 7 GB. Free some up, then try again."); return 1; }

    Settings settings;
    settings.load();
    auto use = [&](const char* name, const char* value) { settings.load(); settings.values[name] = value; settings.save(); };
    auto remember = [&](const char* name, const std::string& file) { made[name] = mark(file); write_marks(made); };
    std::vector<Step> steps;
    if (unpack) {
        made.erase("game");
        made.erase("effects");
        write_marks(made);
        fs::remove_all("build-temp", e);             // (it may hold the half of another disc's)
        steps.push_back({"game", "Unpacking your disc", 5, [&](Job& j) { unpack_disc(j, path(game)); }, [&] { remember("game", game); }});
    }
    if (voices) steps.push_back({"undub", "Adding the Japanese voices", 3, [&](Job& j) { build_undub(j, path(undub)); }, [&] { remember("undub", undub); use("UNDUB", "1"); }});
    if (pack) steps.push_back({"textures", "Adding the texture pack", 2, [&](Job& j) { add_pack(j, path(textures)); }, [&] { remember("textures", textures); use("HDTEX", "own"); }});
    if (build) steps.push_back({"", "Building the game", 8, [](Job& j) { build_program(j); }, [] {}});
    const bool effects = build || made["effects"] != kit_version();
    if (steps.empty() && !effects) { line("progress 1 Already built"); return 0; }

    float whole = effects ? 1.0f : 0.0f, before = 0;
    for (const Step& s : steps) whole += s.part;
    float told = -1;
    Uint64 when = 0;
    auto tell = [&](float done, const std::string& what) {
        const float k = std::clamp(0.01f + 0.98f * done / whole, 0.011f, 0.99f);
        if (k < told + 0.002f && SDL_GetTicks() - when < 30000) return;
        told = std::max(told, k);
        when = SDL_GetTicks();
        char n[16];
        SDL_snprintf(n, sizeof n, "%.3f", told);
        line("progress " + std::string(n) + " " + what);
    };
    for (const Step& s : steps) {
        told -= 0.002f;                              // (its name at once)
        const auto log = with_log_names(s.input.empty() ? " build-log.txt" : " setup-log.txt").substr(1);
        const auto said = fs::last_write_time(log, e);
        Job job;
        s.start(job);
        while (!job.finished) { tell(before + s.part * job.done, s.what); SDL_Delay(100); }
        job.thread.join();
        if (!job.problem.empty()) {
            const std::string why = with_log_names(job.problem);
            const bool room = why.find("enough room") != why.npos, moved = why.find("moved into place") != why.npos || why.find("could not be started") != why.npos || why.find("could not be written") != why.npos;
            if (fs::last_write_time(log, e) != said) last_lines(log.c_str());      // (what this step wrote)
            line(s.input.empty() || room || moved ? why : "wrong-input " + s.input + " " + why);
            return 1;
        }
        s.then();
        before += s.part;
    }
    if (effects) {                                   // (where they can't be built here, the game does it at its first start)
        told -= 0.002f;
        Effects all;
        all.start_building(settings);
        const Uint64 t0 = SDL_GetTicks();
        while (all.building() && SDL_GetTicks() - t0 < 600000) {
            tell(before + (all.begun && all.total ? std::min(1.0f, (float)all.done / (float)all.total) : 0.0f), "Preparing the picture for this PC");
            SDL_Delay(100);
        }
        all.stop();
        made["effects"] = kit_version();
        write_marks(made);
    }
    line("progress 1 Ready to play");
    return 0;
}

int play() {
    headless = true;
    if (!game_ready() || !program_ready()) { line("The game is not set up yet."); return kNotSetUp; }
    const Together together;
    Settings settings;
    settings.load();
    ::Window at{0, 0, 1280, 720, settings.get("FULLSCREEN") == "1", false};
    if (SDL_Init(SDL_INIT_VIDEO)) {                  // what the pages ask of the screen they are on
        const SDL_DisplayID d = SDL_GetPrimaryDisplay();
        if (const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(d)) at.fast = m->refresh_rate >= 115;
        if (SDL_Rect r; SDL_GetDisplayUsableBounds(d, &r)) { at.x = r.x + std::max(0, (r.w - at.w) / 2); at.y = r.y + std::max(40, (r.h - at.h) / 2); }
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
#ifdef _WIN32
    AllowSetForegroundWindow(ASFW_ANY);              // the game's window is to come to the front, in this one's place
#endif
    for (int starts = 1;; ++starts) {
        std::string why;
        SDL_Process* game = start_game(settings, at, why);
        if (!game) { line(why); return 1; }
        // As the pages do: a game that stops dead in its first frames, so that its log goes quiet, is started again
        uint64_t size = 0;
        Uint64 heard = SDL_GetTicks();
        bool up = false, again = false;
        for (int code = 0; !again; SDL_Delay(100)) {
            if (has_ended(game, code)) {
                forget(game);
#ifndef _WIN32
                if (code < 0) code = 128 - code;     // (a signal, as a shell says it)
#endif
                return code;
            }
            if (up || (up = game_showing() || starts > 3)) continue;
            if (const uint64_t n = game_said(); n != size) { size = n; heard = SDL_GetTicks(); }
            again = SDL_GetTicks() - heard > 45000;
        }
        stop_program(game);
        keep_log(starts);
    }
}
