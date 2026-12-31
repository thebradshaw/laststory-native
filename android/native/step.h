#pragma once
#include <cstdint>

struct PPCContext;

// Execute a decoded big-endian guest word, without advancing the PC.
// The caller owns control flow, interrupt polling at back edges and reporting
// unsupported instructions. A false return leaves the guest state untouched.
bool tls_step(PPCContext& c, uint32_t pc, uint32_t word);
