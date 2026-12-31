#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>

// The caller verifies the US DOL revision before applying its manual addresses.
// Malformed input throws std::runtime_error. Unknown hooks stay unbound.
std::unordered_map<std::string, uint32_t> tls_symbols(const std::filesystem::path& game);
