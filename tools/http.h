// The Last Story — one HTTPS request to RetroAchievements, for the game (achievements.cpp) and the launcher
// (setup/main.cpp's sign-in). On Windows with WinHTTP, elsewhere with the system's libcurl, opened when first
// needed: without it there are no achievements, and nothing else changes.
#pragma once
#include <string>

// POST when `post` is not empty (as a form), GET otherwise. Waits for the answer. Returns the HTTP status
// (200...), or 0 when no answer came (then `body` says why).
int http_request(const std::string& url, const std::string& post, const std::string& user_agent, std::string& body);

// The operating system, as RetroAchievements' User-Agent wants it between its brackets: "Windows 11", "Linux"...
std::string http_os_name();
