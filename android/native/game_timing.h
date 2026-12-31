#pragma once

// Call before wiikit_main, while the game thread and retrace callbacks are
// still stopped. The generated code is required for the engine-speed edits.
void tls_android_timing(bool native60);
