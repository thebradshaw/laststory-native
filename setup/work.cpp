// SETUP: checking and unpacking the disc image, the undub patch, settings.txt, and starting the game.
#include "work.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace fs = std::filesystem;

namespace {
const fs::path kGame = "game", kPart = "game.unpacking", kOld = "game.replaced";
const fs::path kOwnPack = "texture-pack.txt";          // names the folder of the player's own textures (UTF-8)
const fs::path kUndub = "undub", kReady = "title.ready";
constexpr uint64_t kGameBytes = 5043092217ull;       // the unpacked disc's files, together
// sys/main.dol's SHA-1 on the discs the port knows: the American one it was made from, and the European one, the
// same build but for six online functions (tools/region.py moves the port's few addresses for it)
constexpr const char* kPrograms[][2] = {{"ed4f97b86dcca0634e9b6ff33e8648f2a779f1c5", "SLSEXJ"},
                                        {"d4275869483fbc681f2ce6eddfbd9742e40c6b64", "SLSP01"}};
constexpr const char* kBuildLog = "build-log.txt";
fs::path home;                                       // set_folders: where the download is; empty: here
constexpr const char* kExe =
#ifdef _WIN32
    ".exe";
#else
    "";
#endif

std::string utf8(const fs::path& p) { auto s = p.u8string(); return {s.begin(), s.end()}; }
// The logs are beside the launcher, or with a data folder in its logs/ and named .log.
std::string log_name(std::string name) { return home.empty() ? name : "logs/" + name.substr(0, name.rfind('.')) + ".log"; }

// A file for a program's output. On Windows, SDL's own would let nobody read it while the program runs.
SDL_IOStream* log_file(const char* name) {
#ifdef _WIN32
    const HANDLE h = CreateFileA(log_name(name).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    SDL_IOStreamInterface io;
    SDL_INIT_INTERFACE(&io);
    io.close = [](void* u) -> bool { return CloseHandle((HANDLE)u); };
    SDL_IOStream* s = SDL_OpenIO(&io, h);
    if (!s) { CloseHandle(h); return nullptr; }
    SDL_SetPointerProperty(SDL_GetIOProperties(s), SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, h);
    return s;
#else
    return SDL_IOFromFile(log_name(name).c_str(), "w");
#endif
}

// Starts a program without a window of its own. SDL then calls every end of it a success (exit code 0), so on
// Windows a handle is kept to ask the system; elsewhere no window would open anyway.
#ifdef _WIN32
std::map<SDL_Process*, HANDLE> handles;
#endif
SDL_Process* start(SDL_PropertiesID p) {
#ifdef _WIN32
    SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process* proc = SDL_CreateProcessWithProperties(p);
    if (proc) handles[proc] = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)SDL_GetNumberProperty(SDL_GetProcessProperties(proc), SDL_PROP_PROCESS_PID_NUMBER, 0));
    return proc;
#else
    return SDL_CreateProcessWithProperties(p);
#endif
}

std::string sha1_of(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
    const uint64_t bits = (uint64_t)b.size() * 8;
    b.push_back(0x80);
    while (b.size() % 64 != 56) b.push_back(0);
    for (int i = 7; i >= 0; --i) b.push_back((uint8_t)(bits >> (8 * i)));
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    auto rol = [](uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
    for (size_t at = 0; at < b.size(); at += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t)b[at + 4 * i] << 24 | b[at + 4 * i + 1] << 16 | b[at + 4 * i + 2] << 8 | b[at + 4 * i + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            const uint32_t f = i < 20 ? (bb & c) | (~bb & d) : i < 40 ? bb ^ c ^ d : i < 60 ? (bb & c) | (bb & d) | (c & d) : bb ^ c ^ d;
            const uint32_t k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
            const uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d, d = c, c = rol(bb, 30), bb = a, a = t;
        }
        h[0] += a, h[1] += bb, h[2] += c, h[3] += d, h[4] += e;
    }
    char out[41];
    for (int i = 0; i < 5; ++i) SDL_snprintf(out + 8 * i, 9, "%08x", h[i]);
    return out;
}
// which of the discs the port knows this unpacked program is ("" if none)
std::string program_of(const fs::path& dol) {
    const std::string h = sha1_of(dol);
    for (const auto& k : kPrograms) if (h == k[0]) return k[1];
    return {};
}
uint64_t bytes_in(const fs::path& dir) {
    uint64_t n = 0;
    std::error_code e;
    for (fs::recursive_directory_iterator i(dir, e), end; !e && i != end; i.increment(e)) {
        std::error_code x;
        if (i->is_regular_file(x)) { const auto k = i->file_size(x); if (!x) n += k; }
    }
    return n;
}

// Runs a program without a window of its own; `while_running` is asked every so often. Its exit code, or -1.
int run(const std::vector<std::string>& args, Job& job, void (*watch)(Job&), std::string* said = nullptr, const char* log_name = "setup-log.txt") {
    std::vector<const char*> a;
    for (const auto& s : args) a.push_back(s.c_str());
    a.push_back(nullptr);
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)a.data());
    SDL_IOStream* log = log_file(log_name);
    if (log) {
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
        SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, log);
        SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    }
    SDL_Process* proc = start(p);
    SDL_DestroyProperties(p);
    int code = -1;
    if (!proc) {
        if (said) *said = SDL_GetError();
    } else {
        for (int tick = 0; !has_ended(proc, code); ++tick) {
            if (job.stop) { stop_program(proc); if (log) SDL_CloseIO(log); return -1; }
            if (watch && tick % 10 == 0) watch(job);
            SDL_Delay(50);
        }
        forget(proc);
    }
    if (log) SDL_CloseIO(log);
    return code;
}
bool room_for(uint64_t bytes) {
    std::error_code e;
    const auto s = fs::space(".", e);
    return e || s.available >= bytes;
}
void unpack(Job& job, const fs::path& image) {
    std::error_code e;
    fs::remove_all(kPart, e);                        // left by an unpacking that was cut off
    if (!room_for(kGameBytes + (200u << 20))) { job.problem = "There is not enough room on this drive. Unpacking the disc takes about 5 GB."; return; }
    std::string said;
    const fs::path tool = home / "tools" / (std::string("nodtool") + kExe);
    const int code = run({utf8(tool), "extract", utf8(image), utf8(kPart)}, job, [](Job& j) {
        j.done = std::min(0.99f, (float)((double)bytes_in(kPart) / (double)kGameBytes));
    }, &said);
    if (job.stop) { fs::remove_all(kPart, e); return; }
    if (code != 0 || !fs::exists(kPart / "sys" / "main.dol", e)) {
        job.problem = said.empty() ? "The disc image could not be unpacked. It may be damaged. What the unpacker said is in setup-log.txt."
                                   : "The unpacker could not be started: " + said;
    } else if (program_of(kPart / "sys" / "main.dol").empty()) {
        job.problem = "This disc's program is not one the port knows. It needs an unchanged USA or European disc.";
    }
    if (!job.problem.empty()) { fs::remove_all(kPart, e); return; }
    if (fs::exists(kGame / "sys" / "main.dol", e) && program_of(kGame / "sys" / "main.dol") != program_of(kPart / "sys" / "main.dol")) {
        fs::remove(fs::path("bin") / "built.txt", e);           // another region's disc: its program is built anew,
        fs::remove(kUndub / "ready.txt", e);                    // and the Japanese voices made again for its files
    }
    fs::remove_all(kOld, e);
    if (fs::exists(kGame, e)) fs::rename(kGame, kOld, e);
    fs::rename(kPart, kGame, e);
    if (e) { job.problem = "The unpacked files could not be moved into place: " + e.message(); return; }
    fs::remove_all(kOld, e);
    job.done = 1;
}

// The game's program: kit/build-game.py translates the disc's to C++ and compiles that, and tells how far it is in
// lines of "0 to 1, a tab, what". What was done is kept if it is stopped.
void build(Job& job) {
    if (!room_for(700u << 20)) { job.problem = "There is not enough room on this drive. Building the game takes about 700 MB for a while."; return; }
#ifdef _WIN32
    const fs::path python = home / "kit" / "py" / "python.exe";
#else
    const fs::path python = home / "kit" / "py" / "bin" / "python3";
#endif
    std::string said;
    std::vector<std::string> args = {utf8(python), "-I", "-B", utf8(home / "kit/build-game.py"), utf8(kGame)};
    if (!home.empty()) args.insert(args.end(), {"--out", "."});
    const int code = run(args, job, [](Job& j) {
        std::ifstream f(log_name(kBuildLog), std::ios::binary | std::ios::ate);
        const auto end = (std::streamoff)f.tellg();
        f.seekg(std::max<std::streamoff>(0, end - 4096));
        for (std::string l; std::getline(f, l);)
            if (l.size() > 6 && (l[0] == '0' || l[0] == '1') && l[1] == '.' && l.find('\t') == 6) j.done = std::clamp((float)SDL_atof(l.c_str()), j.done.load(), 1.0f);
    }, &said, kBuildLog);
    if (job.stop) return;
    if (!said.empty()) job.problem = "The build could not be started: " + said;
    else if (code != 0 || !program_ready())
        job.problem = "The game could not be built. If your virus scanner stepped in, allow this folder and try again. What went wrong is in build-log.txt, next to this program.";
    else if (!bring_libraries()) job.problem = "The files of the bin folder could not be copied beside the game's program.";
    else job.done = 1;
}

// The patch's folder: the one given, or one just inside it.
fs::path patch_in(const fs::path& dir) {
    const fs::path mark = fs::path("data") / "UNDUB" / "files" / "sound" / "lastworld.brsar";
    std::error_code e;
    if (fs::exists(dir / mark, e)) return dir;
    for (fs::directory_iterator i(dir, e), end; !e && i != end; i.increment(e))
        if (fs::exists(i->path() / mark, e)) return i->path();
    return {};
}
// ---- archives: the 7zr that comes with SETUP reads .7z, Windows' own tar .zip (and .rar in newer versions)
std::string lower(std::string s) { for (char& c : s) c = (char)SDL_tolower((unsigned char)c); return s; }
bool ends(const std::string& s, const char* with) { return s.ends_with(with); }
bool seven(const fs::path& archive) { const std::string n = lower(utf8(archive.filename())); return ends(n, ".7z") || ends(n, ".7z.001"); }
bool is_archive(const fs::path& f) { const std::string n = lower(utf8(f.filename())); return seven(f) || ends(n, ".zip") || ends(n, ".rar"); }
std::string seven_tool() { return utf8(home / "tools" / (std::string("7zr") + kExe)); }
std::string tar_tool() {
#ifdef _WIN32
    const char* root = SDL_getenv("SystemRoot");
    return std::string(root ? root : "C:\\Windows") + "\\System32\\tar.exe";
#else
    return "bsdtar";
#endif
}

// What an archive holds. Of one that is not whole yet, `read` stays false: both kinds have their list at the end.
struct Contents { bool read = false, link = false; size_t dds = 0, png = 0; uint64_t bytes = 0; };
void count_name(const std::string& path, uint64_t size, Contents& c) {
    const std::string n = path.substr(path.find_last_of("/\\") + 1), l = lower(n);
    if (!n.starts_with("tex1_")) return;
    c.dds += ends(l, ".dds") && l.find("_mip") == l.npos;
    c.png += ends(l, ".png");
    c.bytes += size;
}
Contents look_into(const fs::path& archive) {
    const bool z = seven(archive);
    const std::string file = utf8(archive), tool = z ? seven_tool() : tar_tool();
    const char* a7[] = {tool.c_str(), "l", "-slt", "-ba", "-sccUTF-8", "--", file.c_str(), nullptr};
    const char* at[] = {tool.c_str(), "-tvf", file.c_str(), nullptr};
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)(z ? a7 : at));
    SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process* proc = SDL_CreateProcessWithProperties(p);
    SDL_DestroyProperties(p);
    Contents c;
    if (!proc) return c;
    size_t n = 0;
    char* text = (char*)SDL_ReadProcess(proc, &n, nullptr);
    SDL_DestroyProcess(proc);
    if (!text) return c;
    std::istringstream all(std::string(text, n));
    SDL_free(text);
    std::string path;
    for (std::string l; std::getline(all, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (z) {
            if (l.starts_with("Path = ")) { path = l.substr(7); c.read = true; }
            else if (l.starts_with("Size = ")) count_name(path, SDL_strtoull(l.c_str() + 7, nullptr, 10), c);
            else if (l.starts_with("Attributes = ")) c.link |= l.find('L', 13) != l.npos || l.find(" l") != l.npos;
        } else {                                     // -rw-r--r--  0 user group SIZE Mon DD HH:MM NAME
            std::istringstream w(l);
            std::string mode, x, size, name;
            if (!(w >> mode >> x >> x >> x >> size >> x >> x >> x) || mode.size() != 10) continue;
            std::getline(w, name);
            c.read = true;
            c.link |= mode[0] == 'l';
            count_name(name, SDL_strtoull(size.c_str(), nullptr, 10), c);
        }
    }
    return c;
}
// `only`: a pattern for the names wanted, or null for all
fs::path unpacking_to;                               // (one job at a time)
uint64_t unpacking_bytes;
bool unpack_archive(Job& job, const fs::path& archive, const fs::path& to, const char* only = nullptr, uint64_t bytes = 0) {
    std::error_code e;
    fs::create_directories(to, e);
    std::vector<std::string> a;
    if (seven(archive)) {
        a = {seven_tool(), "x", "-y", "-bso0", "-bsp0", "-o" + utf8(to), utf8(archive)};
        if (only) a.insert(a.end(), {"-r", only});
    } else {
        a = {tar_tool(), "-xf", utf8(archive), "-C", utf8(to)};
        if (only) a.insert(a.end(), {"--include", std::string("*") + only});
    }
    unpacking_to = to;
    unpacking_bytes = bytes;
    if (run(a, job, !bytes ? nullptr : [](Job& j) { j.done = std::min(0.99f, (float)((double)bytes_in(unpacking_to) / (double)unpacking_bytes)); }) == 0) return true;
    if (!job.stop) job.problem = "This file could not be unpacked. It may be damaged, or packed in a way SETUP can't read. Unpack it with 7-Zip, then choose the folder it makes.";
    return false;
}
void texture_pack(Job& job, const fs::path& given) {
    static const char* kPng = "This pack has PNG pictures. The port reads the DDS version, which most packs offer as well.";
    static const char* kNone = "There are no Dolphin textures in here (files named tex1_... .dds). If it holds a .7z or .zip file, unpack that first.";
    std::error_code e;
    fs::path from = fs::absolute(given, e);
    struct Cleaner { fs::path p; ~Cleaner() { std::error_code e; if (!p.empty()) fs::remove_all(p, e); } } cleaner;
    size_t dds = 0, png = 0;
    if (!fs::is_directory(given, e)) {               // an archive: its textures go to a folder next to SETUP
        if (!is_archive(given)) { job.problem = "This is not a folder, nor a .7z or .zip file."; return; }
        const Contents c = look_into(given);
        if (!c.read) { job.problem = "This file could not be read. The download may not be complete, or parts of it are missing. If it opens in 7-Zip, unpack it there, then choose the folder it makes."; return; }
        if (!c.dds) { job.problem = c.png ? kPng : kNone; return; }
        if (c.link) { job.problem = "This archive holds links to other files, which a texture pack has no need of. SETUP does not unpack it."; return; }
        if (!room_for(c.bytes + (200u << 20))) { job.problem = "There is not enough room on this drive. The unpacked pack takes " + size_text(c.bytes) + "."; return; }
        std::string name = utf8(given.filename());
        name.resize(name.size() - (ends(lower(name), ".7z.001") ? 7 : ends(lower(name), ".7z") ? 3 : 4));
        while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();    // (Windows drops these)
        if (name.empty()) name = "pack";
        const fs::path all = "texture-packs", part = all / "unpacking";
        fs::remove_all(part, e);                     // left by an unpacking that was cut off
        cleaner.p = part;
        if (!unpack_archive(job, given, part, "tex1_*", c.bytes)) return;
        from = all / fs::path((const char8_t*)name.c_str());
        for (int i = 2; fs::exists(from, e); ++i) from = all / fs::path((const char8_t*)(name + " " + std::to_string(i)).c_str());
        fs::rename(part, from, e);
        if (e) { job.problem = "The unpacked files could not be moved into place: " + e.message(); return; }
        cleaner.p = from;
        job.unpacked = true;
    }
    for (fs::recursive_directory_iterator i(from, fs::directory_options::skip_permission_denied | fs::directory_options::follow_directory_symlink, e), end; !e && i != end && !job.stop; i.increment(e)) {
        Contents c;
        count_name(utf8(i->path().filename()), 0, c);
        dds += c.dds;
        png += c.png;
    }
    if (job.stop) return;
    if (!dds) { job.problem = png ? kPng : kNone; return; }
    std::ofstream f(kOwnPack, std::ios::binary);
    f << utf8(from) << "\n";
    if (!f.flush()) { job.problem = "texture-pack.txt could not be written. Is this folder read-only?"; return; }
    cleaner.p.clear();
    job.count = dds;
    job.done = 1;
}
void undub(Job& job, const fs::path& given) {
    std::error_code e;
    const fs::path temp = "undub-temp";
    struct Cleaner { fs::path p; ~Cleaner() { std::error_code e; fs::remove_all(p, e); } } cleaner{temp};
    fs::path from = given;
    if (!fs::is_directory(given, e)) {               // a .7z: the tar of newer Windows can read it
        if (!unpack_archive(job, given, temp)) return;
        from = temp;
    }
    job.done = 0.05f;
    const fs::path patch = patch_in(from);
    if (patch.empty()) { job.problem = "This is not the undub patch: there is no data\\UNDUB in it. If it holds a .7z file, unpack that too."; return; }
#ifdef _WIN32
    const fs::path tool = patch / "tools" / "xdelta3.exe";
    if (!fs::exists(tool, e)) { job.problem = "The patch's own tools\\xdelta3.exe is missing."; return; }
#else
    const fs::path tool = home / "tools" / "xdelta3";       // (the patch brings one for Windows only)
#endif
    if (!room_for(2600ull << 20)) { job.problem = "There is not enough room on this drive. The Japanese voices take about 2.5 GB."; return; }

    // (the patch has the packs' changes for each region's disc, NA and EU)
    const char* const region = program_of(kGame / "sys" / "main.dol") == "SLSP01" ? "EU" : "NA";
    struct Step { fs::path from, to, base; uint64_t size; };
    std::vector<Step> steps;
    uint64_t total = 0;
    auto add = [&](Step s) { total += s.size; steps.push_back(std::move(s)); };
    const fs::path files = patch / "data" / "UNDUB" / "files";
    for (const auto& f : fs::recursive_directory_iterator(files, e))
        if (f.is_regular_file()) add({f.path(), kUndub / "files" / f.path().lexically_relative(files), {}, f.file_size()});
    const std::pair<const char*, fs::path> deltas[] = {
        {"movie", patch / "data" / "movie_xdelta"}, {"pack", patch / "data" / "pack_xdelta" / region}, {"preload", patch / "data" / "preload_xdelta" / region}};
    for (const auto& [dir, at] : deltas)
        for (const auto& f : fs::directory_iterator(at, e)) {
            if (f.path().extension() != ".xdelta") continue;
            const fs::path base = kGame / "files" / dir / f.path().stem();
            std::error_code x;
            const auto size = fs::file_size(base, x);
            if (x) { job.problem = "The patch changes " + utf8(f.path().stem()) + ", which is not in the unpacked game."; return; }
            add({f.path(), kUndub / "files" / dir / f.path().stem(), base, size});
        }
    fs::remove(kUndub / "ready.txt", e);
    uint64_t done = 0;
    for (const Step& s : steps) {
        if (job.stop) return;
        fs::create_directories(s.to.parent_path(), e);
        if (s.base.empty()) {
            fs::copy_file(s.from, s.to, fs::copy_options::overwrite_existing, e);
            if (e) { job.problem = "Copying " + utf8(s.from.filename()) + " failed: " + e.message(); return; }
        } else if (run({utf8(tool), "-d", "-f", "-s", utf8(s.base), utf8(s.from), utf8(s.to)}, job, nullptr) != 0) {
            if (!job.stop) job.problem = "Patching " + utf8(s.to.filename()) + " failed. What the patcher said is in setup-log.txt.";
            return;
        }
        done += s.size;
        job.done = 0.05f + 0.94f * (float)((double)done / (double)total);
    }
    if (!fs::exists(kUndub / "files" / "pack" / "filesystem.pk", e) || !fs::exists(kUndub / "files" / "preload" / "boot.pk", e)) {
        job.problem = "The patch is not complete: its texts are missing.";
        return;
    }
    std::ofstream(kUndub / "ready.txt") << "complete\n";
    job.done = 1;
}
}  // namespace

// ---- a folder of its own for all that is written ------------------------------------------------
bool headless = false;
bool set_folders(const std::string& data) {
    std::error_code e;
    const char* base = SDL_GetBasePath();
    const fs::path here = base ? fs::path((const char8_t*)base) : fs::current_path(e);
    if (data.empty()) { fs::current_path(here, e); return true; }
    const fs::path to = fs::absolute(fs::path((const char8_t*)data.c_str()), e);
    fs::create_directories(to / "logs", e);
    fs::current_path(to, e);
    if (e) return false;
    home = fs::relative(here, to, e);                // (relative where it can be: the game opens its files by narrow names)
    if (e || home.empty()) home = here;
    return true;
}
fs::path shipped(const char* name) { return home / name; }
bool room_to_set_up() { return room_for(kGameBytes + (900u << 20)); }
bool has_own_folder() { return !home.empty(); }
// The game's program is not beside the download's bin/ then: what it loads from there (SDL3.dll) goes with it
bool bring_libraries() {
    std::error_code e;
    if (home.empty()) return true;
    fs::create_directories("bin", e);
    for (fs::directory_iterator i(home / "bin", e), end; !e && i != end; i.increment(e))
        if (i->is_regular_file()) { fs::copy_file(i->path(), fs::path("bin") / i->path().filename(), fs::copy_options::overwrite_existing, e); if (e) break; }
    return !e;
}
std::string with_log_names(std::string what) {
    if (!home.empty())
        for (const char* n : {"setup-log.txt", "build-log.txt", "log.txt"})
            if (const size_t at = what.find(std::string(" ") + n); at != what.npos) what.replace(at + 1, std::strlen(n), log_name(n));
    if (const size_t at = what.find(", next to this program"); !home.empty() && at != what.npos) what.erase(at, 22);
    return what;
}

// ---- settings ----------------------------------------------------------------------------------
const std::vector<const char*> kPages = {"Picture", "Effects", "Controls", "Extras", "Testing", "Cheats"};
const std::vector<Setting> kSettings = {
    {"FPS", "Frame rate", "How smooth the picture moves. The game plays at the same speed with each. Automatic goes by your screen. 120 is experimental: it needs a 120 Hz screen, and drops to 60 where the PC falls behind.", {{"auto", "Automatic"}, {"60", "60"}, {"120", "120 (experimental)"}, {"30", "30, as on the Wii"}, {"native", "60 by the game (experimental)"}}, 0},
    {"SCALE", "Resolution", "Automatic matches your screen, up to 4K, and gives way in small steps while playing where the graphics card can't keep up. The others stay as they are.", {{"0", "Automatic"}, {"1", "Wii"}, {"1.75", "900p"}, {"2", "1080p"}, {"3", "1440p"}, {"4", "4K"}}, 0},
    {"HDTEX", "HD textures (Beta)", "Still being tried out. Sharpens menus, text, maps, skies and more with a pack made for Dolphin, such as Matrix2525's HD GUI+ or the UHD pack. Add one under Texture pack in the menu.", {{"0", "Off"}, {"1", "Matrix2525's pack"}, {"own", "Your own pack"}}, 0},
    {"FULLSCREEN", "Full screen", "For SETUP and the game. F11 also switches it while playing.", {{"1", "On"}, {"0", "Off"}}, 0},
    {"SHOWFPS", "Frame rate in the title bar", "Shows the frames per second in the window's title bar. F10 also switches it while playing.", {{"0", "Off"}, {"1", "On"}}, 0},
    {"VSYNC", "Wait for the screen", "Holds each frame for the screen's refresh. Leave it off if the game slows down.", {{"0", "Off"}, {"1", "On"}}, 0},
#ifdef _WIN32
    {"HDR", "HDR (experimental)", "For an HDR screen: lamps, sun and glow shine brighter than white. Switch HDR on in Windows' display settings first; otherwise this changes nothing.", {{"0", "Off"}, {"2", "Soft"}, {"4", "Bright"}}, 0},
#endif

    {"EDGES", "Smooth edges", "Takes the jagged look off edges when the game draws fewer lines than your screen has. Costs next to nothing.", {{"1", "On"}, {"0", "Off"}}, 1},
    {"BLOOM", "Bloom", "The glow around bright things.", {{"100", "100%, as on the Wii"}, {"75", "75%"}, {"50", "50%"}, {"25", "25%"}, {"0", "Off"}}, 1},
    {"SHADOWS", "Shadows", "High always uses the detailed shadows, never the blocky simple ones.", {{"0", "As on the Wii"}, {"1", "High"}}, 1},
    {"DOF", "Depth of field", "How blurred the distance is.", {{"1", "As on the Wii"}, {"soft", "A quarter"}}, 1},
    {"GODRAYS", "Light shafts", "The rays through windows and cracks.", {{"1", "As on the Wii"}, {"half", "Half"}}, 1},
    {"GRADING", "Color grading", "Off gives a less tinted picture.", {{"1", "As on the Wii"}, {"0", "Off"}}, 1},

    {"CONFIRM", "Confirm button", "Bottom: the bottom button confirms (A on Xbox, the cross on PlayStation). Right: the right button does (B, the circle), as on the Wii.", {{"A", "Bottom (A, cross)"}, {"B", "Right (B, circle)"}}, 2},
    {"ICONS", "Button pictures", "Which buttons the game's prompts, tutorials and these pages show.", {{"xbox", "Xbox"}, {"playstation", "PlayStation"}, {"original", "Wii"}}, 2},
    {"CROSSBOW", "Crossbow", "Which button fires while aiming. The other one looks closer.", {{"R", "RT fires"}, {"A", "A fires, as on the Wii"}}, 2},
    {"AIM", "Aiming camera", "Smooth eases the camera into and out of aiming.", {{"smooth", "Smooth"}, {"original", "As on the Wii"}}, 2},
    {"SAVE_PAD", "Save state on the controller", "A save state keeps the game exactly where it is. F5 on the keyboard takes one. For the controller, choose this and hold the buttons you want for it, two or three together.", {{"off", "Off"}}, 2, true},
    {"LOAD_PAD", "Load state on the controller", "Goes back to the last save state, also after closing the game. F8 on the keyboard does it; Shift and F8 go to the one before.", {{"off", "Off"}}, 2, true},

    {"UNDUB", "Japanese voices", "Needs the undub patch: choose Japanese voices in the menu first.", {{"0", "Off"}, {"1", "On"}}, 3},
    {"SETUP_MUSIC", "Music in SETUP", "The music of these pages. The note in the corner switches it too.", {{"1", "On"}, {"0", "Off"}}, 3},
    {"COPYRIGHT", "Title's copyright line", "Its size on the title screen.", {{"60", "Small"}, {"100", "As on the Wii"}, {"0", "Hidden"}}, 3},
    {"BATTLESTART", "BATTLE START label", "Its size over the button.", {{"70", "Small"}, {"100", "As on the Wii"}}, 3},
    {"LANGUAGE", "Game language", "The language of the game's texts, menus and their pictures: all six are on the disc. The voices stay as they are (Japanese voices are a choice of their own), and so does this program.", {{"en", "English"}, {"fr", "Français"}, {"es", "Español"}, {"de", "Deutsch"}, {"it", "Italiano"}, {"ja", "Japanese"}}, 3},
    {"HINTS", "Spoken battle hints", "Some hints are said over and over until you act on them. Once per battle: after the first time, that hint stays quiet until the next battle.", {{"repeat", "Repeated, as on the Wii"}, {"once", "Once per battle"}}, 3},
    {"STRAP", "Wrist strap screen", "The Wii's reminder before the title.", {{"0", "Off"}, {"1", "On"}}, 3},
    {"LOADING", "Loading notice", "The notice while the game changes scenes.", {{"0", "Off"}, {"1", "On"}}, 3},

    {"SHADERS", "Effects kept", "The picture effects built for this PC's graphics card, about 100 MB. Beside the game: in its own folder, for a system drive that is slow or full. SETUP builds them anew there at its next start.", {{"user", "In your user folder"}, {"here", "Beside the game"}}, 4},
    {"PROFILE", "Busy code in log.txt", "Lists what the game is busy with every 10 seconds. For finding slow spots.", {{"0", "Off"}, {"1", "On"}}, 4},
    {"PRESENT", "Frame timing", "Old: the game's own timer, as in build 27.", {{"new", "New"}, {"old", "Old"}}, 4},
    {"CAMERA", "In-between camera", "Old: as in build 36.", {{"game", "The game's"}, {"old", "Old"}}, 4},
    {"PROJFIX", "Moving floor light", "Old: as in build 29.", {{"new", "New"}, {"old", "Old"}}, 4},
    {"FLASHGUARD", "Hold back flashes", "Leaves out an in-between frame that flashes. Costs smoothness.", {{"0", "Off"}, {"1", "On"}}, 4},
    {"STRIPS", "Join drawing calls", "Gives the graphics card many short strips of triangles in one go. May help where there is much to draw; the picture stays the same.", {{"0", "Off"}, {"1", "On"}}, 4},
    {"FLASHFIX", "Repair flashes", "Build 45's repair. Dulls bright areas.", {{"0", "Off"}, {"1", "On"}}, 4},

    // The Gecko codes posted for the USA disc, made into switches (tools/cheats.py)
    {"CHEAT_HEALTH", "Full health", "Your party's health stays full, whatever hits them.", {{"0", "Off"}, {"1", "On"}}, 5},
    {"CHEAT_LIVES", "Endless lives", "A fallen party member never uses up a life, so a battle can't be lost to running out of them.", {{"0", "Off"}, {"1", "On"}}, 5},
    {"CHEAT_SKILL", "Skill gauge fills at once", "The skill gauge goes straight to full as soon as it starts to fill, so Arts and commands are ready.", {{"0", "Off"}, {"1", "On"}}, 5},
    {"CHEAT_ARROWS", "Endless arrows", "The crossbow never runs out of arrows.", {{"0", "Off"}, {"1", "On"}}, 5},
    {"CHEAT_EXP", "Experience", "How much experience battles give.", {{"1", "As on the Wii"}, {"2", "Double"}, {"4", "Four times"}, {"10", "Ten times"}}, 5},
    {"CHEAT_GOLD", "Full purse", "Any money you get, from a chest, a sale or a battle, fills your purse to 999,999.", {{"0", "Off"}, {"1", "On"}}, 5},
    {"CHEAT_SPELLS", "Fast spells", "Spells are cast about four times as fast. Enemies' spells may be quicker too.", {{"0", "Off"}, {"1", "On"}}, 5},
    {"CHEAT_RUN", "Run faster", "Your party moves about twice as fast.", {{"0", "Off"}, {"1", "On"}}, 5},
    {"CHEAT_STEAL", "Steal with every attack", "Each attack can take an item from the enemy, as the steal skill does.", {{"0", "Off"}, {"1", "On"}}, 5},
};

void Settings::load() {
    values.clear();
    std::ifstream f("settings.txt");
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (const size_t eq = l.find('='); eq != std::string::npos && eq > 0 && l[0] != ';' && l[0] != '#') values[l.substr(0, eq)] = l.substr(eq + 1);
    }
}
std::string Settings::get(const char* name) const {
    if (auto i = values.find(name); i != values.end() && !i->second.empty()) return i->second;
    for (const Setting& s : kSettings) if (!std::strcmp(s.name, name)) return s.choices[0].value;
    return {};
}
void Settings::reset(int page) {
    for (const Setting& s : kSettings) if (s.page == page) values[s.name] = s.choices[0].value;
}
bool Settings::save() const {
    std::vector<std::string> lines;
    auto left = values;
    {
        std::ifstream f("settings.txt");
        for (std::string l; std::getline(f, l);) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            const size_t eq = l.find('=');
            if (auto i = eq == std::string::npos ? left.end() : left.find(l.substr(0, eq)); i != left.end()) {
                l = i->first + "=" + i->second;
                left.erase(i);
            }
            lines.push_back(l);
        }
    }
    for (const auto& [k, v] : left) lines.push_back(k + "=" + v);
    {
        std::ofstream f("settings.new", std::ios::binary);
        for (const auto& l : lines) f << l << "\r\n";
        if (!f.flush()) return false;
    }
    std::error_code e;
    fs::rename("settings.new", "settings.txt", e);   // whole or not at all
    return !e;
}

// ---- the disc ----------------------------------------------------------------------------------
bool game_ready() { std::error_code e; return fs::exists(kGame / "sys" / "main.dol", e); }
bool program_ready() {
    std::error_code e;
    if (!fs::exists(fs::path("bin") / (std::string("wiiboot") + kExe), e)) return false;
    auto first = [](const fs::path& p) { std::ifstream f(p); std::string l; std::getline(f, l); while (!l.empty() && l.back() == '\r') l.pop_back(); return l; };
    const std::string kit = first(home / "kit" / "version.txt");
    return kit.empty() || first(fs::path("bin") / "built.txt") == kit;      // (a copy without a kit has its program built already)
}
std::string kit_version() { std::ifstream f(home / "kit" / "version.txt"); std::string l; std::getline(f, l); return l; }
bool undub_ready() { std::error_code e; return fs::exists(kUndub / "ready.txt", e); }
bool hd_ready() { std::error_code e; return fs::is_directory("hdtextures", e); }
std::string own_pack() {
    std::ifstream f(kOwnPack);
    std::string l;
    std::getline(f, l);
    if (l.starts_with("\xEF\xBB\xBF")) l.erase(0, 3);          // (saved by Notepad)
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    std::error_code e;
    return !l.empty() && fs::is_directory(fs::path((const char8_t*)l.c_str()), e) ? l : std::string();
}

std::string size_text(uint64_t bytes) {
    char b[32];
    if (bytes < 1000000000) SDL_snprintf(b, sizeof b, "%d MB", (int)(bytes / 1000000));
    else SDL_snprintf(b, sizeof b, "%.1f GB", (double)bytes / 1e9);
    return b;
}

// Looks into the Downloads folder every second. A download is whole once its size holds still and its list, at its
// end, can be read; browsers give an unfinished one another ending (.crdownload, .part).
void watch_downloads(Watch& w) {
    w.thread = std::thread([&w] {
        const char* there = SDL_getenv("SETUP_DOWNLOADS");      // (for trying it)
        if (!there) there = SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS);
        struct Seen { uint64_t size = 0; int unread = 0; bool before = false, judged = false; };
        std::map<fs::path, Seen> seen;
        for (bool first = true; !w.stop && there; first = false) {
            std::error_code e;
            uint64_t coming = 0;
            bool stuck = false;
            for (fs::directory_iterator i(fs::path((const char8_t*)there), e), end; !e && i != end && !w.stop; i.increment(e)) {
                std::error_code x;
                const fs::path& f = i->path();
                const std::string n = lower(utf8(f.filename()));
                const bool whole = is_archive(f), part = ends(n, ".crdownload") || ends(n, ".part") || ends(n, ".download");
                if ((!whole && !part) || !i->is_regular_file(x)) continue;
                const uint64_t size = i->file_size(x);
                if (x) continue;
                Seen& s = seen[f];
                const bool still = s.size == size;
                s.size = size;
                if (first) s.before = true;
                if (!still) { s.judged = false; s.unread = 0; }
                if (!still && !first) s.before = false;             // (it grows: a download that was under way)
                if (part) { if (!s.before) coming = std::max(coming, size); continue; }
                // Of what was there before, only what may well be it is looked into, and it is offered, not taken.
                if (s.before && n.find("story") == n.npos && n.find("texture") == n.npos && n.find("uhd") == n.npos && n.find("tls") == n.npos) continue;
                if ((!still && !s.before) || s.judged || size < 100000) { if (!still && !s.before) coming = std::max(coming, size); continue; }
                const Contents c = look_into(f);
                if (!c.read) { stuck |= ++s.unread > 6 && !s.before; continue; }    // (looked into again in a second)
                s.judged = true;
                const std::lock_guard<std::mutex> l(w.lock);
                if (c.dds && (w.found.empty() || (w.before && !s.before))) { w.found = utf8(f); w.before = s.before; }
                else if (c.png && !c.dds && !s.before) w.png = true;
            }
            w.stuck = stuck;
            w.coming = coming;
            w.looked = true;
            for (int k = 0; k < 10 && !w.stop; ++k) SDL_Delay(100);
        }
        w.looked = true;
    });
}

std::string disc_problem(const fs::path& image) {
    std::ifstream f(image, std::ios::binary);
    unsigned char h[0x60] = {};
    if (!f || !f.read((char*)h, sizeof h)) return "This file could not be read.";
    auto is = [&](const char* m, size_t n) { return !std::memcmp(h, m, n); };
    if (is("PK", 2) || is("7z\xBC\xAF", 4) || is("Rar!", 4)) return "This is a compressed archive. Unpack it first, then choose the disc image inside.";
    if (is("\x01\xC0\x0B\xB1", 4)) return {};        // .gcz keeps the disc compressed from its first byte: unpack() checks it
    uint64_t at = 0;                                 // where the disc's own first bytes are
    if (is("WBFS", 4)) at = 1ull << (h[8] & 31);
    else if (is("RVZ\1", 4) || is("WIA\1", 4)) at = 0x58;
    else if (is("CISO", 4)) at = 0x8000;
    unsigned char d[0x20] = {};
    f.seekg((std::streamoff)at);
    if (!f.read((char*)d, sizeof d) || std::memcmp(d + 0x18, "\x5D\x1C\x9E\xA3", 4)) return "This is not a Wii disc image. It should be a .wbfs, .iso, .rvz or .gcz file.";
    const std::string id((const char*)d, 6);
    if (id == "SLSEXJ" || id == "SLSP01") return {};
    if (id == "SLSJ01")
        return "This is the Japanese disc (SLSJ01). The port can't use it yet: its program is an older build. The USA and European discs have the Japanese text too: choose Japanese under Game language.";
    if (id.starts_with("SLS")) return "This is The Last Story from another region (" + id + "). The port needs the USA disc (SLSEXJ) or the European one (SLSP01).";
    return "This is a different game's disc. The port needs The Last Story, USA (SLSEXJ) or Europe (SLSP01).";
}
void unpack_disc(Job& job, const fs::path& image) {
    job.thread = std::thread([&job, image] {
        try { unpack(job, image); } catch (const std::exception& x) { job.problem = x.what(); }
        job.finished = true;
    });
}
void build_program(Job& job) {
    job.thread = std::thread([&job] {
        try { build(job); } catch (const std::exception& x) { job.problem = x.what(); }
        job.finished = true;
    });
}
void add_pack(Job& job, const fs::path& pack) {
    job.thread = std::thread([&job, pack] {
        try { texture_pack(job, pack); } catch (const std::exception& x) { job.problem = x.what(); }
        job.finished = true;
    });
}
void build_undub(Job& job, const fs::path& patch) {
    job.thread = std::thread([&job, patch] {
        try { undub(job, patch); } catch (const std::exception& x) { job.problem = x.what(); }
        job.finished = true;
    });
}

// ---- the graphics effects, built for this PC's driver before the game needs them
// Shaders are kept per user, so a new copy of this folder keeps them. The sources that came with it are put there.
// Or beside the game (SHADERS=here), for a system drive that is slow or full.
void bring_effects(const fs::path& to) {
    std::error_code e;
    for (fs::directory_iterator i(home / "shadercache" / "sources2", e), end; !e && i != end; i.increment(e))
        if (i->path().extension() == ".src") { std::error_code x; fs::copy_file(i->path(), to / i->path().filename(), fs::copy_options::update_existing, x); }
}
std::string shader_cache(const Settings& s) {
    std::error_code e;
    if (!home.empty()) {                             // (relative, as all the game is given: its folder may have any name)
        fs::create_directories(fs::path("cache/shadercache/sources2"), e);
        bring_effects("cache/shadercache/sources2");
        return "cache/shadercache";
    }
    if (s.get("SHADERS") == "here") {
        fs::create_directories(fs::path("shadercache") / "sources2", e);
        return "shadercache";
    }
#ifdef _WIN32
    const char* local = SDL_getenv("LOCALAPPDATA");
    const std::string cache = std::string(local ? local : ".") + "\\TheLastStoryNative\\shadercache";
#else
    const char *own = SDL_getenv("XDG_CACHE_HOME"), *user = SDL_getenv("HOME");
    const std::string home = own && *own == '/' ? own : user && *user ? std::string(user) + "/.cache" : fs::current_path(e).string();
    const std::string cache = home + "/TheLastStoryNative/shadercache";
#endif
    const fs::path sources = fs::path((const char8_t*)cache.c_str()) / "sources2";
    fs::create_directories(sources, e);
    bring_effects(sources);
    return cache;
}

void Effects::start_building(const Settings& s) {    // (copying the sources can take a while: not in the pages' way)
    if (!thread.joinable()) thread = std::thread([this, s] { where = shader_cache(s); begin(); begun = true; });
}
void Effects::begin() {
    const std::string cache = where, exe = utf8(fs::path("bin") / (std::string("wiiboot") + kExe));
    std::error_code e;
    total = done = 0;
    if (!program_ready()) return;
    for (fs::directory_iterator i(fs::path((const char8_t*)cache.c_str()) / "sources2", e), end; !e && i != end; i.increment(e)) total += i->path().extension() == ".src";
    const int parts = std::clamp(SDL_GetNumLogicalCPUCores() / 2, 1, 6);
    for (int k = 0; k < parts; ++k) {
        const std::string part = std::to_string(k), of = std::to_string(parts);
        const char* args[] = {exe.c_str(), "--prepare-shaders", cache.c_str(), part.c_str(), of.c_str(), nullptr};
        const SDL_PropertiesID p = SDL_CreateProperties();
        SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)args);
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
#ifndef _WIN32
        if (!headless)                                // (a session of its own there, which would outlive this program)
#endif
        SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);      // (no console window)
        if (SDL_Process* one = SDL_CreateProcessWithProperties(p)) at_work.push_back(one);
        SDL_DestroyProperties(p);
    }
}
bool Effects::building() {
    if (!thread.joinable()) return false;
    if (!begun) return true;
    for (size_t i = 0; i < at_work.size();) {
        char dots[256];
        size_t n = 0;
        SDL_IOStream* out = SDL_GetProcessOutput(at_work[i]);
        while (out && (n = SDL_ReadIO(out, dots, sizeof dots)) > 0) done += n;
        if (out && SDL_GetIOStatus(out) == SDL_IO_STATUS_NOT_READY) { ++i; continue; }
        SDL_DestroyProcess(at_work[i]);                  // (its output has ended: so has it)
        at_work.erase(at_work.begin() + (ptrdiff_t)i);
    }
    return !at_work.empty();
}
void Effects::stop() {
    if (thread.joinable()) thread.join();
    for (SDL_Process* p : at_work) { SDL_KillProcess(p, true); SDL_DestroyProcess(p); }
    at_work.clear();
}

// ---- starting the game: the same as without-setup/2-play.bat -------------------------------------------------
SDL_Process* start_game(const Settings& s, const Window& at, std::string& problem) {
    std::error_code e;
    fs::create_directories("nand", e);
    fs::remove(kReady, e);
    const std::string cache = shader_cache(s);

    SDL_Environment* env = SDL_CreateEnvironment(true);
    auto set = [&](const char* k, const std::string& v) { SDL_SetEnvironmentVariable(env, k, v.c_str(), true); };
    auto is = [&](const char* k, const char* v) { return !SDL_strcasecmp(s.get(k).c_str(), v); };
    set("TLS_FPSLOG", "1");
    set("WIIKIT_PERF", "1");
    set("WIIKIT_TITLE", "The Last Story");
#ifndef _WIN32
    set("WIIKIT_ICON", utf8(shipped("bin/icon.bmp")));
    set("SDL_APP_ID", "laststory-native");           // the menu entry of add-to-menu.sh is found by it
#endif
    if (is("SHOWFPS", "1")) set("WIIKIT_TITLE_FPS", "1");
    if (is("STRAP", "1")) set("TLS_STRAP", "1");
    if (is("LOADING", "1")) set("TLS_LOADING", "1");
    if (is("PRESENT", "old")) set("WIIKIT_OLD_PRESENT", "1");
    if (is("PROJFIX", "old")) set("WIIKIT_PROJFIX_OLD", "1");
    if (is("CAMERA", "old")) set("WIIKIT_NOVIEW", "1");
    if (!is("FLASHGUARD", "1")) set("WIIKIT_FLASHGUARD", "0");
    if (is("FLASHFIX", "1")) set("WIIKIT_FLASHFIX", "1");
    if (is("STRIPS", "1")) set("WIIKIT_STRIPS", "1");
    if (is("PROFILE", "1")) set("WIIKIT_PROFILE", "1");
    if (is("AIM", "original")) set("TLS_AIM_RAW", "1");
    if (is("ICONS", "xbox")) set("TLS_ICONS", is("CONFIRM", "B") ? "b" : "a");
    if (is("ICONS", "playstation")) set("TLS_ICONS", is("CONFIRM", "B") ? "q" : "p");
    if (is("CROSSBOW", "A")) set("TLS_CROSSBOW_A", "1");
    if (is("SLOWMO", "1")) set("TLS_SLOWMO60", "1");
    if (is("SHADOWS", "1")) set("TLS_SHADOWS_HQ", "1");
    if (is("GRADING", "0")) set("TLS_NO_GRADING", "1");
    if (is("DOF", "soft")) set("TLS_DOF_SOFT", "1");
    if (is("GODRAYS", "half")) set("TLS_GODRAYS_HALF", "1");
    if (is("EDGES", "0")) set("WIIKIT_EDGES", "0");
#ifdef _WIN32
    if (!is("HDR", "0")) set("WIIKIT_HDR", s.get("HDR"));
#endif
    if (!is("BLOOM", "100")) set("TLS_BLOOM", s.get("BLOOM"));
    set("TLS_STATES", utf8(fs::path("states")));
    if (!is("SAVE_PAD", "off")) set("WIIKIT_STATE_SAVE_PAD", s.get("SAVE_PAD"));
    if (!is("LOAD_PAD", "off")) set("WIIKIT_STATE_LOAD_PAD", s.get("LOAD_PAD"));
    set("TLS_COPYRIGHT", s.get("COPYRIGHT"));
    set("TLS_BATTLESTART", s.get("BATTLESTART"));
    if (is("HINTS", "once")) set("TLS_HINTS", "once");
    set("TLS_LANGUAGE", s.get("LANGUAGE"));
    {
        std::string on;                              // the Cheats page (tools/cheats.cpp)
        for (const char* c : {"health", "lives", "skill", "arrows", "gold", "spells", "run", "steal"}) {
            std::string k = std::string("CHEAT_") + c;
            for (char& x : k) x = (char)SDL_toupper(x);
            if (is(k.c_str(), "1")) on += (on.empty() ? "" : ",") + std::string(c);
        }
        if (!is("CHEAT_EXP", "1")) on += (on.empty() ? "exp=" : ",exp=") + s.get("CHEAT_EXP");
        if (!on.empty()) set("TLS_CHEATS", on);
    }
    if (is("UNDUB", "1") && undub_ready()) set("WIIKIT_OVERLAY", "undub");
    if (!is("HDTEX", "0") && hd_ready()) set("WIIKIT_HDTEX", "hdtextures");
    if (is("HDTEX", "own") && !own_pack().empty()) set("WIIKIT_HDTEX_OWN", utf8(kOwnPack));
    if (is("FPS", "native")) {
        set("TLS_SLOWMO60", "1");
        set("TLS_COUNTERS60", utf8(shipped("config/counters60.txt")));
        set("TLS_COUNTSURVEY", "survey.tsv");
    }
    set("WIIKIT_READY_FILE", utf8(kReady));          // the game makes it when its title screen is up

    std::vector<std::string> a = {utf8(fs::path("bin") / (std::string("wiiboot") + kExe)), "game", "--symbols", utf8(fs::path("bin") / "symbols.tsv"),
                                  "--nand", "nand", "--fonts", utf8(shipped("fonts")), "--keys", utf8(shipped(is("CONFIRM", "B") ? "config/keys-confirm-b.txt" : "config/keys-confirm-a.txt")),
                                  "--scale", s.get("SCALE"), "--shader-cache", cache, "--language", s.get("LANGUAGE")};
    if (at.fullscreen) a.push_back("--fullscreen");
    else {
        set("WIIKIT_WINDOW_AT", std::to_string(at.x) + "," + std::to_string(at.y));
        a.push_back("--window");
        a.push_back(std::to_string(at.w) + "x" + std::to_string(at.h));
    }
    if (is("FPS", "60") || (is("FPS", "auto") && !at.fast)) a.push_back("--interpolate");
    if (is("FPS", "120") || (is("FPS", "auto") && at.fast)) a.push_back("--hfr");
    if (is("VSYNC", "1")) a.push_back("--vsync");
    std::vector<const char*> args;
    for (const auto& x : a) args.push_back(x.c_str());
    args.push_back(nullptr);

    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)args.data());
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
    SDL_IOStream* log = log_file("log.txt");
    if (log) {
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
        SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_POINTER, log);
    }
    SDL_Process* proc = start(p);
    if (!proc) problem = std::string("The game could not be started: ") + SDL_GetError();
    SDL_DestroyProperties(p);
    SDL_DestroyEnvironment(env);
    if (log) SDL_CloseIO(log);                       // the game has its own hold on it
    return proc;
}
bool game_showing() {
    std::error_code e;
    if (!fs::exists(kReady, e)) return false;
    fs::remove(kReady, e);
    return true;
}
bool has_ended(SDL_Process* p, int& code) {
    if (!SDL_WaitProcess(p, false, &code)) return false;
#ifdef _WIN32
    DWORD c = 0;
    if (const HANDLE h = handles[p]; h && GetExitCodeProcess(h, &c)) code = (int)c;
#endif
    return true;
}
void forget(SDL_Process* p) {
#ifdef _WIN32
    if (const HANDLE h = handles[p]) CloseHandle(h);
    handles.erase(p);
#endif
    SDL_DestroyProcess(p);
}
void stop_program(SDL_Process* p) {
    SDL_KillProcess(p, true);
    SDL_WaitProcess(p, true, nullptr);
    forget(p);
}
uint64_t game_said() {
    std::ifstream f(log_name("log.txt"), std::ios::binary | std::ios::ate);      // (its size in the folder lags while it is open)
    return f ? (uint64_t)f.tellg() : 0;
}
void keep_log(int start) {
    std::error_code e;
    fs::copy_file(log_name("log.txt"), log_name("log-stuck-" + std::to_string(start) + ".txt"), fs::copy_options::overwrite_existing, e);
}
