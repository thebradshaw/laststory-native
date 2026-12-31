#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>

namespace rvz {
using Progress = std::function<void(uint64_t done, uint64_t total)>;
// Borrows a seekable file descriptor. The caller owns the empty staging
// directory, handles cancellation via Progress and publishes only on success.
void extract(int fd, const std::filesystem::path& staging, const Progress& progress,
             uint32_t expected_dol_crc);
}
