#pragma once
#include <filesystem>
#include <stdexcept>

// Never point the timing experiment at the live NAND. Each trial starts
// with a fresh byte copy in its own directory. On failure, abort before
// wiikit_main (whose default NAND is the live one).
inline std::filesystem::path tls_trial_save(const std::filesystem::path& files) {
    namespace fs = std::filesystem;
    const auto live = files / "nand";
    const auto trial = files / "native60-trial";
    if (!fs::is_directory(fs::symlink_status(live)))
        throw std::runtime_error("Expected a local save directory");
    // remove_all removes a symlink itself without traversing its target.
    fs::remove_all(trial);
    if (!fs::create_directory(trial))
        throw std::runtime_error("Could not create the test save directory");
    for (const auto& item : fs::recursive_directory_iterator(live)) {
        const auto dst = trial / item.path().lexically_relative(live);
        const auto status = item.symlink_status();
        if (fs::is_directory(status)) {
            fs::create_directory(dst);
        } else if (fs::is_regular_file(status)) {
            fs::copy_file(item.path(), dst);
        } else {
            throw std::runtime_error("Unexpected file in the save directory");
        }
    }
    return trial;
}
