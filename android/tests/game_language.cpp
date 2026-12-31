// Run the staged WiiKit argument parser and SYSCONF writer. Stop before
// loading a disc, using only a temporary NAND and a synthetic save.
#include "game_language.h"
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

struct BeforeBoot {};
[[noreturn]] uint32_t boot_disc(const char*, bool) { throw BeforeBoot{}; }
#include "wiiboot.cpp"

bool g_mmio_log = false;
size_t mem_large_code() { return 0; }
int video_link_helper() { std::abort(); }
int video_prepare_shaders(const char*, int, int) { std::abort(); }
bool mem_init() { return true; }
bool disc_open(const char*) { return true; }
bool disc_is_gamecube() { return false; }
void rt_load_symbols(const char*) { std::abort(); }
void rt_die(const char*, ...) { std::abort(); }
void rt_log(const char*, ...) {}

static std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    assert(in);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int main(int argc, char** argv) {
    assert(argc == 2);
    namespace fs = std::filesystem;
    const auto nand = fs::path(argv[1]) / "language-nand";
    const auto save = nand / "title/00010000/534c5345/data/save01.dat";
    assert(fs::create_directory(nand));
    fs::create_directories(save.parent_path());
    std::ofstream(save) << "existing save";
    std::string original;
    auto launch = [&](int choice, char expected) {
        std::vector<std::string> args{"wiiboot", "synthetic", "--nand", nand.string(),
                                      "--aspect", "16:9", "--language", tls_game_language(choice)};
        std::vector<char*> raw;
        for (auto& arg : args) raw.push_back(arg.data());
        raw.push_back(nullptr);
        try {
            wiikit_main(static_cast<int>(args.size()), raw.data());
            std::abort();
        } catch (BeforeBoot&) {}
        auto config = read_file(nand / "shared2/sys/SYSCONF");
        const auto pos = config.find("IPL.LNG");
        assert(config.size() == 0x4000 && pos != std::string::npos);
        assert(config.at(pos + 7) == expected);
        config[pos + 7] = 0;
        if (original.empty()) original = config;
        assert(config == original && read_file(save) == "existing save");
    };
    launch(0, 1);  // English
    launch(1, 3);  // Français
    launch(2, 4);  // Español
    launch(2, 4);
    launch(0, 1);
    launch(2, 4);
    launch(-1, 1);
    launch(1, 3);
    launch(3, 1);
    std::puts("PASS   US language switching, English fallback, preserved Wii settings and saves");
}
