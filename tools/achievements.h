// The Last Story — RetroAchievements, casual mode (achievements.cpp).
#pragma once
void achievements_start(const char* version);       // at start-up: signs in and loads the set, if the launcher said to
void achievements_frame();                           // at each of the console's retraces (60 a second)
void achievements_state_loaded();                    // a save state was loaded
