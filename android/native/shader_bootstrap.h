#pragma once
#include <filesystem>

// A new install otherwise uses the general GX shader for every draw until
// the next launch. Keep linking on first use while the cache is sparse.
// The opening route recorded 95–107 unique sources. A 64-file floor lets a
// partial cache graduate without treating a short title visit as gameplay.
// The renderer validates contents and recompiles invalid entries at preload.
inline bool tls_shader_cache_ready(const std::filesystem::path& cache) {
    namespace fs = std::filesystem;
    std::error_code ec;
    unsigned count = 0;
    const auto dir = cache / "gx-es-v2" / "sources2";
    if (!fs::is_directory(fs::symlink_status(dir, ec))) return false;
    for (fs::directory_iterator i(dir, ec), end; !ec && i != end; i.increment(ec)) {
        const auto name = i->path().filename().string();
        if (name.size() != 20 || name.substr(16) != ".src" ||
            name.find_first_not_of("0123456789abcdef") != 16) continue;
        if (!fs::is_regular_file(i->symlink_status(ec)) || ec) continue;
        auto size = i->file_size(ec);
        if (!ec && size > 2 && ++count >= 64) return true;
    }
    return false;
}
