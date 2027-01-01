// The Last Story — achievements: RetroAchievements in casual mode (achievements.cpp) and the port's own
// (local_achievements.cpp, list in achievement_list.h).
#pragma once
#include <cstdint>
#include <string>
void achievements_start(const char* version);       // at start-up: signs in and loads the set, if the launcher said to
void achievements_frame();                           // at each of the console's retraces (60 a second)
void achievements_state_loaded();                    // a save state was loaded
void achievements_say(const std::string& text, double seconds);   // a message in the strip, after those before it

void local_achievements_start();                     // the port's own: at start-up, if the launcher said to
void local_achievements_frame();                     // at each retrace
void local_achievements_seen(const char* d2a, uint32_t update);   // an animation drawn (tls.cpp's d2a_draw), at that game update
