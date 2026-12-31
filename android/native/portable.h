#pragma once

#include "ppc.h"
#include <string>
#include <unordered_map>

// Set once before WiiKit installs its hooks or starts the CPU thread.
// Until then the built-in diagnostic can still call its compiled test function.
extern bool tls_portable;
void tls_prepare(std::unordered_map<std::string, uint32_t> addresses);
void tls_call(PPCContext& c, uint32_t address);
PPCFunc tls_hook(const char* name, PPCFunc replacement);
uint32_t tls_symbol(const char* name);

// Configure before starting the guest CPU. False selects the reference interpreter.
bool tls_accelerate(bool enabled);
