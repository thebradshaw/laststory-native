#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// One RVZ table or compressed group. The caller bounds the output using the
// table count or chunk size, including space for any packed data and metadata.
std::vector<uint8_t> rvz_decompress(unsigned codec, std::span<const uint8_t> properties,
                                    std::span<const uint8_t> data, size_t limit);
