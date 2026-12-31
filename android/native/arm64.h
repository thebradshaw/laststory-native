#pragma once
#include <cstdint>
struct PPCContext;

// WiiKit runs one guest CPU at a time. Only the holder of the OS baton
// looks up, publishes or executes translated blocks.
bool tls_arm64_start(bool enable);
uint32_t tls_arm64_run(PPCContext& c, uint32_t pc);
uint64_t tls_arm64_blocks();
