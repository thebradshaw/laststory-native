// Exercise the staged WiiKit producer against SDL's real converter and a dummy sink.
#include "audio.cpp"
#include <cassert>
#include <thread>

void rt_log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

static void block(int rate, int n) {
    const int frames = rate * 3 / 1000;
    uint8_t data[144 * 4]{};
    for (int i = 0; i < frames; ++i) {
        // Distinguishable channels, in the Wii's right/left big endian order.
        for (int c = 0; c < 2; ++c) {
            double phase = (n * frames + i) * (c ? 500 : 1000) * 6.283185307179586 / rate;
            auto v = (uint16_t)(int16_t)std::lround(std::sin(phase) * 10000);
            data[4*i + 2*c] = v >> 8;
            data[4*i + 2*c + 1] = (uint8_t)v;
        }
    }
    audio_play(data, frames, rate);
}

static void check_signal(int rate, int output_rate) {
    // While still priming, consume 80 ms directly so timing is deterministic.
    for (int n = 0; n < 32; ++n) block(rate, n);
    SDL_AudioSpec in{}, out{};
    assert(SDL_GetAudioStreamFormat(stream, &in, &out));
    assert(in.freq == rate && out.freq == output_rate);
    assert(in.channels == 2 && out.channels == 2);
    assert(in.format == SDL_AUDIO_S16 && out.format == SDL_AUDIO_S16);
    assert(!playing && SDL_AudioStreamDevicePaused(stream));
    const int frames = 80 * output_rate / 1000;
    std::vector<int16_t> pcm(frames * 2);
    assert(SDL_GetAudioStreamData(stream, pcm.data(), frames * 4) == frames * 4);
    assert(!ran_dry);
    for (int c = 0; c < 2; ++c) {
        int crossings = 0;
        double power = 0;
        for (int i = frames / 4; i < frames; ++i) {
            const int v = pcm[i*2+c];
            crossings += v > 0 && pcm[i*2-2+c] <= 0;
            power += v * v;
        }
        double rms = std::sqrt(power / (frames - frames / 4));
        assert(rms > 6900 && rms < 7200);
        assert(std::abs(crossings - (c ? 60 : 30)) <= 1);
    }
    assert(SDL_ClearAudioStream(stream));
}

int main(int argc, char** argv) {
    assert(argc == 2);
    tls_audio::mode = std::atoi(argv[1]);
    const auto& p = tls_audio::selected();
    int frames_expected[] = {768, 1024, 256};
    int freq = tls_audio::mode == 2 ? 44100 : 48000;
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    audio_init(true);
    assert(stream);
    assert(SDL_GetHintBoolean(SDL_HINT_ANDROID_LOW_LATENCY_AUDIO, true) == (tls_audio::mode == 2));
    assert(!SDL_strcmp(p.driver, tls_audio::mode == 1 ? "openslES" : "AAudio"));
    SDL_AudioSpec spec{};
    int frames = 0;
    assert(SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream), &spec, &frames));
    assert(spec.freq == freq && frames == frames_expected[tls_audio::mode]);
    check_signal(32000, freq);
    check_signal(48000, freq);
    check_signal(32000, freq);
    for (int n = 0; n < 44; ++n) block(32000, n);
    assert(playing && !SDL_AudioStreamDevicePaused(stream));
    tls_audio_freeze(true);
    const int queued = SDL_GetAudioStreamQueued(stream);
    SDL_Delay(55);
    assert(SDL_AudioStreamDevicePaused(stream) && SDL_GetAudioStreamQueued(stream) == queued);
    tls_audio_freeze(false);
    // Simulate a starved producer, then check that playback re-primes exactly once.
    for (int i = 0; !ran_dry && i < 400; ++i) SDL_Delay(5);
    assert(ran_dry);
    block(32000, 0);
    assert(underruns == 1 && !playing);
    for (int n = 1; n <= 60; ++n) block(32000, n);
    assert(playing && !ran_dry && !dropped && underruns == 1);
    SDL_DestroyAudioStream(stream);
    SDL_Quit();
    std::printf("PASS %s: %d Hz, %d frames, stereo, sample rates, pause, underrun recovery\n",
                p.label, spec.freq, frames);
}
