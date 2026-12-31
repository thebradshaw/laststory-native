#pragma once

// Configured once before starting the game and renderer. Leave older
// preferences at the new default. Normal launches can compare both replay
// policies with the same compiled library and shader cache.
inline bool tls_refine_motion = true;
inline constexpr unsigned TLS_MOTION_CLASSIC = 1u << 19;
// Independent of the game's HQ shadow setting. Only affects midpoint poses.
inline bool tls_shadow_motion = true;
inline constexpr unsigned TLS_DISABLE_SHADOW_MOTION = 1u << 22;
// Leave the independent 0.48 shadow option alone when comparing motion.
inline bool tls_smooth49 = true;
inline constexpr unsigned TLS_DISABLE_SMOOTH49 = 1u << 23;
// Smooth 60 with the original matching policy. The 0.30 intermediate
// policy remains available to the desktop regression harness only.
inline bool tls_classic_motion = false;
