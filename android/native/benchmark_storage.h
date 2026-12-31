#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>

namespace tls_bench {
// The low bit is the route speed. Slots 6 and 7 are never scored or exported.
inline bool warming(int id) { return id % 10 == 6 || id % 10 == 7; }
inline std::filesystem::path snapshot(const std::filesystem::path& suite) {
    return suite / "preparation";
}

// The launcher creates the suite folder. Require a completely new child so
// a retry, stale intent or failed setup can never reuse an old save.
inline std::filesystem::path prepare(const std::filesystem::path& files, int id) {
    namespace fs = std::filesystem;
    const auto root = files / "benchmark20";
    const auto suite = root / std::to_string(id / 10);
    const auto dir = warming(id) ? snapshot(suite) : suite / ("pass" + std::to_string(id % 10));
    if (id < 10 || id % 10 > 7 || !fs::is_directory(fs::symlink_status(root)) ||
        !fs::is_directory(fs::symlink_status(suite)) || !fs::create_directory(dir))
        throw std::runtime_error("Benchmark folder missing or already in use");
    return dir;
}
// Each measured pass reads from the same finished, unscored route. No
// measured pass seeds a subsequent one or changes the normal game cache.
inline void seed(const std::filesystem::path& cache, const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    const auto prepared = snapshot(dir.parent_path());
    const bool first = dir == prepared;
    if (!first && !fs::is_directory(fs::symlink_status(prepared)))
        throw std::runtime_error("Missing benchmark preparation");
    const auto src = (first ? cache : prepared) / "gx-es-v2";
    const auto dst = dir / "gx-es-v2";
    if (first && !fs::exists(fs::symlink_status(src))) return;
    if (!fs::is_directory(fs::symlink_status(src)) || !fs::create_directory(dst))
        throw std::runtime_error("Invalid shader cache");
    for (const auto& item : fs::recursive_directory_iterator(src)) {
        const auto to = dst / item.path().lexically_relative(src);
        const auto status = item.symlink_status();
        if (fs::is_directory(status)) fs::create_directory(to);
        else if (fs::is_regular_file(status)) fs::copy_file(item.path(), to);
        else throw std::runtime_error("Unexpected cache entry");
    }
}
inline bool preset(int id, int perf, int graphics) {
    if (warming(id)) return id >= 10 && perf == (3 | 32) && graphics == 12;
    const int profile = (id % 10) / 2;
    return id >= 10 && id % 10 < 6 && perf == (profile == 1 ? 3 | 131072 : 3) &&
        graphics == (profile == 2 ? 12 | 32 | 512 : 12);
}
} // namespace tls_bench
