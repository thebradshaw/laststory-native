// Button icons as on an Xbox pad (icons.cpp).
#pragma once
#include <cstdint>
#include <string>
enum class Icons {
    Original,                                        // the Classic Controller's, as on the disc
    XboxLabel,                                       // Xbox, A confirms (config/keys-confirm-a.txt)
    XboxPosition,                                    // Xbox, B confirms (config/keys-confirm-b.txt)
};
// what the port writes to XF 0x1110 while a crossbow is aimed: the A of its prompt is ZR
constexpr uint32_t kIconsAiming = 1;
void icons_install(Icons m, bool shoot_r);
// a text of the game with the buttons it names put right: true if it changed (never longer than it was)
bool icons_text(uint32_t id, std::u16string& t);
void padfilm_ready();                                // its drawing made (35 ms) before a film needs it
// the Xbox pad over the Wii Remote painted into a tutorial film's decoded frame (padfilm.cpp)
void padfilm_draw(int frames, int frame, int w, int h, uint8_t* y, uint8_t* u, uint8_t* v, bool a_is_right);
