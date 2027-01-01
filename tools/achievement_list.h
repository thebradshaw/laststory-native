// The Last Story — the port's own achievements: the list, shared by the game (local_achievements.cpp) and the
// launcher's Achievements page. The names and conditions are this project's own (not RetroAchievements' set,
// whose conditions may not be copied).
//
// What each kind watches, in the game's memory as the USA and European discs have it:
//   Story   the story's point: the progress object (at -0x6290(r13)) +0x10d0, as 101000 for Act 1's first chapter.
//           The points are the game's own save-screen story log (database/saveload/story_log_message_*.u16):
//           reached once the number is at least the one here, so loading a later save counts the earlier ones.
//   Gold    the gold carried: the inventory (at -0x61d0(r13)) +0x6000, 999999 at most.
//   Count   how many times one of the game's on-screen animations came up (each time it shows after a pause):
//           ui_result_exp_op the battle results, ui_headshot, ui_steal, ui_gameover, ui_upgrade00/01 (a smith's
//           upgrade), ui_player_lvup (Zael's level going up).
//   Hours   hours played with these achievements on (counted by the port, in a game started or loaded).
#pragma once
#include <cstdint>

enum class AchKind : uint8_t { Story, Gold, Count, Hours };

struct Achievement {
    const char* id;          // kept in achievements.txt: never change one
    const char* name;
    const char* how;         // what to do, as the launcher's page says it
    AchKind kind;
    uint32_t value;          // the story point, the gold, the count or the hours
    const char* counter;     // Count: which counter (kAchCounters)
};

// The counters: the animations each one counts.
struct AchCounter { const char* id; const char* names[3]; };
inline constexpr AchCounter kAchCounters[] = {
    {"battles", {"ui_result_exp_op.d2a"}},
    {"headshots", {"ui_headshot.d2a"}},
    {"steals", {"ui_steal.d2a"}},
    {"gameovers", {"ui_gameover.d2a"}},
    {"upgrades", {"ui_upgrade00.d2a", "ui_upgrade01.d2a"}},
    {"levels", {"ui_player_lvup.d2a"}},
};

inline constexpr Achievement kAchievements[] = {
    // the story, act by act
    {"story_cave", "Out of the Dark", "Make it out of the Reptids' Cave.", AchKind::Story, 102000, nullptr},
    {"story_city", "City of Stone", "Reach Lazulis City.", AchKind::Story, 103000, nullptr},
    {"story_tower", "Under the Stars", "Visit Stargazers' Tower.", AchKind::Story, 106000, nullptr},
    {"story_ball", "Night Watch", "Stand guard at the castle ball.", AchKind::Story, 108000, nullptr},
    {"story_act1", "Act One", "Finish the first act.", AchKind::Story, 201000, nullptr},
    {"story_ship", "New Captains", "Take control of the Gurak ship.", AchKind::Story, 203000, nullptr},
    {"story_base", "Behind Enemy Lines", "Bring down the Gurak front-line base.", AchKind::Story, 205000, nullptr},
    {"story_act2", "Act Two", "Finish the second act.", AchKind::Story, 301000, nullptr},
    {"story_free", "Free to Go", "Get out of the castle cells.", AchKind::Story, 303000, nullptr},
    {"story_realm", "Island Adrift", "Come back from the Realm of Ascendancy.", AchKind::Story, 306000, nullptr},
    {"story_act3", "Act Three", "Finish the third act.", AchKind::Story, 401000, nullptr},
    {"story_trials", "Tower Climber", "Come out of the Tower of Trials.", AchKind::Story, 403200, nullptr},
    {"story_name", "Good Name", "Clear your name.", AchKind::Story, 407000, nullptr},
    {"story_continent", "Landfall", "Take the Gurak castle.", AchKind::Story, 409000, nullptr},
    {"story_act4", "Act Four", "Finish the fourth act.", AchKind::Story, 501000, nullptr},
    {"story_fortress", "Storm the Fortress", "Fight your way through Fortress Island.", AchKind::Story, 506000, nullptr},
    {"story_depths", "Into the Deep", "Follow Zangurak below the island.", AchKind::Story, 508000, nullptr},
    {"story_end", "The Last Story", "Finish the story.", AchKind::Story, 600500, nullptr},
    {"story_after", "A New Dawn", "See the island after the story, all the way to its last chapter.", AchKind::Story, 604000, nullptr},
    // battle
    {"battle_1", "First Victory", "Win a battle.", AchKind::Count, 1, "battles"},
    {"battle_50", "Sellsword", "Win 50 battles.", AchKind::Count, 50, "battles"},
    {"battle_250", "Veteran Mercenary", "Win 250 battles.", AchKind::Count, 250, "battles"},
    {"headshot_1", "Bullseye", "Land a headshot with the crossbow.", AchKind::Count, 1, "headshots"},
    {"headshot_25", "Sharpshooter", "Land 25 headshots.", AchKind::Count, 25, "headshots"},
    {"steal_1", "Light Fingers", "Steal from an enemy.", AchKind::Count, 1, "steals"},
    {"steal_20", "Pickpocket", "Steal 20 times.", AchKind::Count, 20, "steals"},
    {"level_10", "Growing Stronger", "Level up 10 times.", AchKind::Count, 10, "levels"},
    {"level_40", "Seasoned", "Level up 40 times.", AchKind::Count, 40, "levels"},
    {"gameover_1", "Not the End", "See the Game Over screen.", AchKind::Count, 1, "gameovers"},
    // gold and gear
    {"upgrade_1", "Sharper Steel", "Have a weapon or armour upgraded at a shop.", AchKind::Count, 1, "upgrades"},
    {"upgrade_20", "Regular Customer", "Have 20 upgrades done.", AchKind::Count, 20, "upgrades"},
    {"gold_10k", "Coin Purse", "Carry 10,000 gold.", AchKind::Gold, 10000, nullptr},
    {"gold_100k", "Treasure Chest", "Carry 100,000 gold.", AchKind::Gold, 100000, nullptr},
    {"gold_max", "Filthy Rich", "Carry 999,999 gold, as much as you can hold.", AchKind::Gold, 999999, nullptr},
    // time
    {"hours_1", "Settling In", "Play for an hour.", AchKind::Hours, 1, nullptr},
    {"hours_10", "Regular at the Tavern", "Play for 10 hours.", AchKind::Hours, 10, nullptr},
    {"hours_40", "Lazulis Local", "Play for 40 hours.", AchKind::Hours, 40, nullptr},
};
inline constexpr int kAchievementCount = (int)(sizeof kAchievements / sizeof kAchievements[0]);
