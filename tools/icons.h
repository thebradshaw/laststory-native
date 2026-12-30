// Button icons as on an Xbox or a PlayStation (DualSense) pad (icons.cpp).
#pragma once
#include <cstdint>
#include <string>
enum class Icons {
    Original,                                        // the Classic Controller's, as on the disc
    XboxLabel,                                       // Xbox, A confirms (config/keys-confirm-a.txt)
    XboxPosition,                                    // Xbox, B confirms (config/keys-confirm-b.txt)
    PlayLabel,                                       // PlayStation, the cross confirms (where Xbox's A is)
    PlayPosition,                                    // PlayStation, the circle confirms (where Xbox's B is)
};
// what the port writes to XF 0x1110 while a crossbow is aimed: the A of its prompt is ZR
constexpr uint32_t kIconsAiming = 1;
void icons_install(Icons m, bool shoot_r);
// a text of the game with the buttons it names put right: true if it changed (never longer than it was)
// A cell of the prompts' sheet (ui_font_con, 4 x 4 cells) that shows a shoulder button, and the shape for its circle.
struct IconShape {
    bool trigger, left;
    float high;                                      // of its middle over the letters', in half heights
    float wide, tall;                                // against the circle it takes the place of
    float line[4], body[4];                          // where on that sheet: u0, v0, u1, v1 (for the left button)
};
bool icons_shape(int col, int row, IconShape& s, uint32_t variant);
bool icons_text(uint32_t id, std::u16string& t);
void padfilm_ready(bool play);                       // its drawing made (35 ms) before a film needs it
// the Xbox or DualSense pad over the Wii Remote painted into a tutorial film's decoded frame (padfilm.cpp)
void padfilm_draw(int frames, int frame, int w, int h, uint8_t* y, uint8_t* u, uint8_t* v, bool a_is_right, bool play);
// TLS_ICONS: a, b (Xbox, A or B confirms), p, q (PlayStation, the cross or the circle confirms)
Icons icons_mode(const char* env);
