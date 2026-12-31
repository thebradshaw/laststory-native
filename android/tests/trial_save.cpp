// Run with a fresh temporary root. Never pass a real game's save folder.
#include "trial_save.h"
#include <cassert>
#include <cstdio>
#include <fstream>
namespace fs = std::filesystem;
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    assert(in);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
int main(int argc, char** argv) {
    assert(argc == 2);
    const auto root = fs::path(argv[1]) / "test-files";
    assert(fs::create_directory(root));
    const auto live = root / "nand";
    fs::create_directory(live);
    const auto trial = tls_trial_save(root);
    assert(trial != live && fs::is_empty(trial));
    const fs::path slot = "title/first/data/slot";
    fs::create_directories((live / slot).parent_path());
    fs::create_directories(live / "empty");
    std::ofstream(live / slot).write("A\0BC", 4);
    std::ofstream(live / "zero");
    assert(tls_trial_save(root) == trial && !fs::equivalent(trial / slot, live / slot));
    assert(read(trial / slot) == std::string("A\0BC", 4));
    assert(fs::is_directory(trial / "empty") && read(trial / "zero").empty());
    std::ofstream(trial / slot) << "trial autosave";
    assert(read(live / slot) == std::string("A\0BC", 4));
    std::ofstream(trial / "extra") << "new";
    std::ofstream(live / slot) << "later normal progress";
    assert(tls_trial_save(root) == trial);
    assert(read(trial / slot) == "later normal progress" && !fs::exists(trial / "extra"));
    fs::remove_all(trial);
    fs::create_directory_symlink(live, trial);
    tls_trial_save(root);
    assert(!fs::equivalent(trial, live) && !fs::equivalent(trial / slot, live / slot));
    fs::create_symlink(live / slot, live / "unexpected");
    bool failed = false;
    try { tls_trial_save(root); } catch (const std::runtime_error&) { failed = true; }
    assert(failed && read(live / slot) == "later normal progress");
    fs::remove_all(root);
    std::puts("PASS   Native trial starts from the latest live save and isolates all writes");
}
