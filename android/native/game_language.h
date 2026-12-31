#pragma once

// ImportActivity's three US text choices. Explicitly select English too,
// since the previous launch's language persists in the Wii SYSCONF.
inline constexpr const char* tls_game_language(int selection) {
    return selection == 1 ? "fr" : selection == 2 ? "es" : "en";
}
