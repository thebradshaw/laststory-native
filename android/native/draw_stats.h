#pragma once
#include <cstdint>

// Monotonic multi-piece GX counters. "legacyCalls" models the same work
// through 0.46, including any EXT, quad and list merges it already made.
struct TlsDrawStats {
    uint64_t pieces = 0, calls = 0, groups = 0, legacyCalls = 0;
    uint64_t restartGroups = 0, restartPieces = 0, restartCalls = 0, restartIndices = 0;
    uint64_t fallbackGroups = 0, fallbackCalls = 0, stripPieces = 0, fanPieces = 0;
};
