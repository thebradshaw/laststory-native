#pragma once
#include <SDL3/SDL.h>
#include "rt.h"

// The source rate is the Wii AI rate. Only the physical playback request
// and the mixer's deadline change between profiles.
namespace tls_audio {
struct Profile {
    const char* label;
    const char* driver;
    const char* frames;
    int device_rate;
    bool low_latency;
};
inline constexpr Profile balanced{"Balanced", "AAudio", "768", 48000, false};
inline constexpr Profile compatibility{"Compatibility", "openslES", "1024", 48000, false};
inline constexpr Profile original{"Original", "AAudio", "256", 32000, true};
inline int mode = 0;  // set once on SDL_main before diagnostics or WiiKit
inline const Profile& selected() {
    return mode == 1 ? compatibility : mode == 2 ? original : balanced;
}

// SDL_OpenAudioDeviceStream starts paused. Request the output device first,
// then describe the actual input before allowing any samples into the stream.
inline SDL_AudioStream* try_open(const Profile& profile) {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, profile.driver);
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, profile.frames);
    SDL_SetHint(SDL_HINT_ANDROID_LOW_LATENCY_AUDIO, profile.low_latency ? "1" : "0");
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        rt_log("audio: %s initialization failed: %s", profile.label, SDL_GetError());
        return nullptr;
    }
    const SDL_AudioSpec device{SDL_AUDIO_S16, 2, profile.device_rate};
    const SDL_AudioSpec input{SDL_AUDIO_S16, 2, 32000};
    auto* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, nullptr, nullptr);
    if (!stream || (input.freq != device.freq && !SDL_SetAudioStreamFormat(stream, &input, nullptr))) {
        rt_log("audio: %s open failed: %s", profile.label, SDL_GetError());
        if (stream) SDL_DestroyAudioStream(stream);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return nullptr;
    }
    SDL_AudioSpec actual{};
    int frames = 0;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream), &actual, &frames))
        rt_log("audio: output %s %s %d Hz %d frames", profile.label, SDL_GetCurrentAudioDriver(),
               actual.freq, frames);
    return stream;
}

inline SDL_AudioStream* open() {
    if (auto* stream = try_open(selected())) return stream;
    // Driver selection alone does not retry an error opening the device.
    return try_open(mode == 1 ? balanced : compatibility);
}
} // namespace tls_audio
