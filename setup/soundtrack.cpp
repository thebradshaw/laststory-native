// SETUP's Soundtrack page, behind the screen: which pieces the disc has, their decoding, and their playing.
// The disc's music is in BRSTM files: a header, then the DSP-ADPCM sound of each channel in blocks, one after the
// other. A piece is decoded whole, on a thread of its own, before it plays (a few tens of MB at the most).
#include "soundtrack.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <thread>
namespace fs = std::filesystem;

namespace soundtrack {
namespace {
const fs::path kStream = fs::path("game") / "files" / "sound" / "stream";

// The pieces by their names on the disc, in the order of the page. The titles are the port's own, read from those
// names (and the characters' names in the English version); they are not the soundtrack album's.
struct Known { const char *file, *title, *group; };
constexpr Known kKnown[] = {
    {"BGM_SYST001_TITLE", "Title", "Title"},
    {"BGM_EVNT001_Prologue", "Prologue", "Story"},
    {"BGM_EVNT001_2_Theme", "Main theme", "Story"},
    {"BGM_EVNT001_3_Calm", "Main theme, calm", "Story"},
    {"BGM_EVNT002_Heavy", "Heavy", "Story"},
    {"BGM_EVNT002_2", "Heavy II", "Story"},
    {"BGM_EVNT002_3", "Heavy III", "Story"},
    {"BGM_EVNT003", "Scene 3", "Story"},
    {"BGM_EVNT003_2", "Scene 3 II", "Story"},
    {"BGM_EVNT003_3", "Scene 3 III", "Story"},
    {"BGM_EVNT004_escape", "Escape", "Story"},
    {"BGM_EVNT004_2_escape2", "Escape II", "Story"},
    {"BGM_EVNT004_Shock1", "Shock", "Story"},
    {"BGM_EVNT005_crisis", "Crisis", "Story"},
    {"BGM_EVNT005_2_morecrisis", "Deeper crisis", "Story"},
    {"BGM_EVNT005_Shock2", "Shock II", "Story"},
    {"BGM_EVNT006_destroy", "Destruction", "Story"},
    {"BGM_EVNT007_fragment-piano", "Fragment, piano", "Story"},
    {"BGM_EVNT007_fragment-depth", "Fragment, depths", "Story"},
    {"BGM_EVNT008_tension", "Tension", "Story"},
    {"BGM_EVNT008_2_suspicious", "Suspicion", "Story"},
    {"BGM_EVNT009_Sneak", "Sneaking", "Story"},
    {"BGM_EVNT010_Sad", "Sadness", "Story"},
    {"BGM_EVNT011_Hesitation", "Hesitation", "Story"},
    {"BGM_EVNT011_2_Memories", "Memories", "Story"},
    {"BGM_EVNT012_Seiren", "Syrenne", "Story"},
    {"BGM_EVNT013_warm", "Warmth", "Story"},
    {"BGM_EVNT014_Brave", "Courage", "Story"},
    {"BGM_EVNT016_oparts", "The relic", "Story"},
    {"BGM_EVNT016_2_holy", "Holy", "Story"},
    {"BGM_EVNT016_3_opartscannon", "The relic cannon", "Story"},
    {"BGM_EVNT017_military", "Military", "Story"},
    {"BGM_EVNT017_military-drum", "Military, drums", "Story"},
    {"BGM_EVNT020_1_Canan", "Calista I", "Story"},
    {"BGM_EVNT020_2_Canan", "Calista II", "Story"},
    {"BGM_EVNT020_3_Canan", "Calista III", "Story"},
    {"BGM_EVNT021_1_Quark", "Dagran", "Story"},
    {"BGM_EVNT021_2_QuarkCountry", "Dagran, homeland", "Story"},
    {"BGM_EVNT021_3_QuarkElegy", "Dagran, elegy", "Story"},
    {"BGM_EVNT022_darkruri", "Dark Lazulis", "Story"},
    {"BGM_EVNT022_2_arganan", "Arganan", "Story"},
    {"BGM_EVNT023_Zangulge", "Zangurak", "Story"},
    {"BGM_EVNT026_danceparty", "Dance party", "Story"},
    {"BGM_EVNT026_2_Villedge", "Village", "Story"},
    {"BGM_EVNT027_ForLastBattle", "Before the last battle", "Story"},
    {"BGM_EVNT027_2_area2", "Before the last battle II", "Story"},
    {"BGM_EVNT031_2_CananOrgel", "Calista, music box", "Story"},
    {"BGM_EVNT032_Manamia", "Mirania", "Story"},
    {"BGM_EVNT033_1_Zill", "Jirall", "Story"},
    {"BGM_EVNT033_2_ZillDark", "Jirall, dark", "Story"},
    {"BGM_EVNT034_runaway", "Runaway", "Story"},
    {"BGM_EVNT034_2_nosafety", "Nowhere safe", "Story"},
    {"BGM_EVNT035_trista", "Therius", "Story"},
    {"BGM_EVNT035_2_voyage", "Voyage", "Story"},
    {"BGM_TOWN001", "Lazulis City", "Places"},
    {"BGM_FILD011_ArielBar", "The tavern", "Places"},
    {"BGM_FILD012_RuriCastle", "Lazulis Castle", "Places"},
    {"BGM_SYST007_Tutorial", "Training", "Places"},
    {"BGM_BATT101_BatTactics", "Tactics", "Battle"},
    {"BGM_BATT102_BatNormal", "Battle", "Battle"},
    {"BGM_BATT107_BatHard", "Hard battle", "Battle"},
    {"BGM_BATT109_BatHero", "Heroes", "Battle"},
    {"BGM_BATT202_BatEvent", "Battle in the story", "Battle"},
    {"BGM_BATT201_BatBoss", "Boss", "Battle"},
    {"BGM_BATT203_2_for1stZang", "Zangurak, first battle", "Battle"},
    {"BGM_BATT203_BatZangulge", "Zangurak, battle", "Battle"},
    {"BGM_BATT204_BatZill", "Jirall, battle", "Battle"},
    {"BGM_BATT205_BatTrista", "Therius, battle", "Battle"},
    {"BGM_BATT401_Arena", "The arena", "Battle"},
    {"BGM_BATT301_BatLast", "The last battle", "Battle"},
    {"BGM_BATT103_BatWin", "Victory", "Battle"},
    {"BGM_EVNT030_Canan300", "Calista, at the end", "Ending"},
    {"BGM_EVNT030_Ending", "Ending", "Ending"},
};

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }

// What a BRSTM's header says. False: not one this reads (DSP-ADPCM, one or two channels).
struct Head {
    int channels, rate;
    bool loops;
    uint32_t loop_start, samples, data, blocks, block_bytes, block_samples, last_padded;
    int16_t coef[2][16];
};
bool head(const std::vector<uint8_t>& d, Head& h) {
    if (d.size() < 0x60 || std::memcmp(d.data(), "RSTM", 4) || be16(&d[4]) != 0xFEFF) return false;
    const uint32_t ho = be32(&d[0x10]), b = ho + 8;
    if (ho + 0x20 > d.size() || std::memcmp(&d[ho], "HEAD", 4)) return false;
    const uint32_t si = b + be32(&d[b + 4]), ct = b + be32(&d[b + 0x14]);
    if (si + 0x34 > d.size() || ct + 4 > d.size()) return false;
    if (d[si] != 2) return false;                    // 2: DSP-ADPCM, as all the disc's music is
    h.loops = d[si + 1];
    h.channels = d[si + 2];
    h.rate = be16(&d[si + 4]);
    h.loop_start = be32(&d[si + 8]);
    h.samples = be32(&d[si + 0x0C]);
    h.data = be32(&d[si + 0x10]);
    h.blocks = be32(&d[si + 0x14]);
    h.block_bytes = be32(&d[si + 0x18]);
    h.block_samples = be32(&d[si + 0x1C]);
    h.last_padded = be32(&d[si + 0x28]);
    if (h.channels < 1 || h.channels > 2 || d[ct] < h.channels || h.rate < 8000 || !h.samples || !h.block_bytes || !h.block_samples) return false;
    if (h.loop_start >= h.samples) h.loops = false;
    for (int c = 0; c < h.channels; ++c) {
        if (ct + 12 + c * 8 > d.size()) return false;
        const uint32_t ci = b + be32(&d[ct + 8 + c * 8]);
        if (ci + 8 > d.size()) return false;
        const uint32_t ai = b + be32(&d[ci + 4]);
        if (ai + 32 > d.size()) return false;
        for (int k = 0; k < 16; ++k) h.coef[c][k] = (int16_t)be16(&d[ai + k * 2]);
    }
    return true;
}
// How long it plays here: a piece that goes round plays through twice (short ones more, to a minute and a half),
// then fades out over its last seconds, as on a soundtrack album.
constexpr float kFade = 8;
uint64_t plays_for(const Head& h) {
    if (!h.loops) return h.samples;
    const uint64_t round = h.samples - h.loop_start;
    uint64_t n = h.samples + round;
    while (n < (uint64_t)h.rate * 90 && n + round <= (uint64_t)h.rate * 240) n += round;
    return n + (uint64_t)(h.rate * kFade / 2);       // (the fade is half past the end of the last round)
}

// The sound, 16-bit, the channels one after the other per sample.
struct Pcm {
    Head h{};
    std::vector<int16_t> s;
    uint64_t length = 0;                             // samples played in all (plays_for)
};
std::shared_ptr<Pcm> decode(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto p = std::make_shared<Pcm>();
    Head& h = p->h;
    if (!head(d, h)) return nullptr;
    p->s.assign((size_t)h.samples * h.channels, 0);
    for (int c = 0; c < h.channels; ++c) {
        int h1 = 0, h2 = 0;
        uint32_t at = 0;                             // samples done
        for (uint32_t blk = 0; blk < h.blocks && at < h.samples; ++blk) {
            const uint32_t bytes = blk + 1 == h.blocks ? h.last_padded : h.block_bytes;
            const uint64_t from = (uint64_t)h.data + (uint64_t)blk * h.block_bytes * h.channels + (uint64_t)c * bytes;
            for (uint32_t f = 0; f * 8 < bytes && at < h.samples; ++f) {             // frames of 8 bytes, 14 samples
                const uint64_t o = from + f * 8;
                if (o + 8 > d.size()) return nullptr;
                const int ps = d[o], scale = 1 << (ps & 15), k = (ps >> 4) & 7;
                const int c1 = h.coef[c][k * 2], c2 = h.coef[c][k * 2 + 1];
                for (int n = 0; n < 14 && at < h.samples; ++n, ++at) {
                    int nib = n & 1 ? d[o + 1 + n / 2] & 15 : d[o + 1 + n / 2] >> 4;
                    if (nib >= 8) nib -= 16;
                    int v = ((nib * scale) << 11) + 1024 + c1 * h1 + c2 * h2;
                    v = std::clamp(v >> 11, -32768, 32767);
                    h2 = h1; h1 = v;
                    p->s[(size_t)at * h.channels + c] = (int16_t)v;
                }
            }
        }
    }
    p->length = plays_for(h);
    return p;
}

std::vector<Track> list;
SDL_AudioStream* out;
// The sound and where it is in it are the device's thread's too: they are kept under the stream's own lock, which
// SDL holds while it asks for more (a lock of our own beside it would deadlock against SDL's calls).
struct Locked {
    Locked();
    ~Locked();
};
std::shared_ptr<Pcm> now;
uint64_t at = 0;                                     // samples of it played
bool ended = false;                                  // played to its end: the next one follows
int current = -1, asked = -1;                        // playing; wanted
bool held = false, going = false;                    // paused; fading out to stop
float loud = 0;                                      // 0 to 1
std::thread worker;                                  // decoding job_for
int job_for = -1;
std::atomic<bool> job_finished{false};
std::shared_ptr<Pcm> job_done, ready;                // decoded; waiting for the old one to fade out
int ready_for = -1;

void SDLCALL more(void*, SDL_AudioStream* to, int need, int) {
    float b[2048];                                   // (SDL holds the stream's lock here)
    if (!now) return;
    const Head& h = now->h;
    const uint64_t round = h.samples - h.loop_start, fade_from = now->length - (uint64_t)(h.rate * kFade);
    while (need > 0 && !ended) {
        int n = 0;
        for (; n < 1024 && at < now->length; ++n, ++at) {
            uint64_t i = at;
            if (i >= h.samples) i = h.loops ? h.loop_start + (i - h.samples) % round : h.samples - 1;
            float g = 1.0f / 32768;
            if (h.loops && at > fade_from) { const float t = (float)(now->length - at) / (h.rate * kFade); g *= t * t; }
            const int16_t* s = &now->s[(size_t)i * h.channels];
            b[n * 2] = s[0] * g;
            b[n * 2 + 1] = s[h.channels - 1] * g;
        }
        if (n == 0) { ended = true; break; }
        SDL_PutAudioStreamData(to, b, n * 2 * (int)sizeof(float));
        need -= n * 2 * (int)sizeof(float);
    }
}
Locked::Locked() { SDL_LockAudioStream(out); }
Locked::~Locked() { SDL_UnlockAudioStream(out); }
void set_gain() { if (out) SDL_SetAudioStreamGain(out, 0.5f * loud * loud); }
}  // namespace

void look() {
    list.clear();
    std::error_code e;
    if (!fs::is_directory(kStream, e)) return;
    auto add = [&](const std::string& name, const char* title, const char* group) {
        const fs::path f = kStream / (name + ".brstm");
        std::ifstream in(f, std::ios::binary);
        std::vector<uint8_t> d(0x400);
        in.read((char*)d.data(), (std::streamsize)d.size());
        d.resize((size_t)in.gcount());
        Head h;
        if (!head(d, h)) return;
        list.push_back({name + ".brstm", title, group, h.rate, (float)plays_for(h) / (float)h.rate, h.loops});
    };
    for (const Known& k : kKnown) add(k.file, k.title, k.group);
}
const std::vector<Track>& tracks() { return list; }

bool start() {
    if (out) return true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, 32000};
    out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, more, nullptr);
    if (!out) { SDL_Log("no soundtrack: %s", SDL_GetError()); return false; }
    set_gain();
    return true;
}

void play(int track) {
    if (track < 0 || track >= (int)list.size() || !start()) return;
    asked = track;
    held = going = false;
    if (job_for == track || ready_for == track) return;
    if (track == current) { seek(-1e9f); return; }   // from the start again
    if (worker.joinable()) worker.join();
    job_for = track;
    job_finished = false;
    worker = std::thread([f = kStream / list[(size_t)track].file] {
        auto p = decode(f);
        if (!p) SDL_Log("soundtrack: %s could not be read", f.string().c_str());
        job_done = p;
        job_finished = true;
    });
}
void stop() { going = true; asked = -1; }
void pause(bool p) { if (current >= 0) held = p; }
bool paused() { return held; }
void seek(float seconds) {
    if (!out) return;
    Locked l;
    if (!now) return;
    at = (uint64_t)std::clamp((double)at + (double)seconds * now->h.rate, 0.0, (double)now->length - 1);
    SDL_ClearAudioStream(out);
}
int playing() { return current; }
float position() {
    if (!out) return 0;
    Locked l;
    if (!now) return 0;
    const int queued = SDL_GetAudioStreamQueued(out) / (int)(2 * sizeof(float));
    return (float)std::max<int64_t>(0, (int64_t)at - queued) / (float)now->h.rate;
}
bool sounding() { return current >= 0 || asked >= 0 || loud > 0; }

void tick(float dt) {
    if (!out) return;
    if (job_for >= 0 && job_finished) {              // decoded
        worker.join();
        if (job_done && job_for == asked) { ready = job_done; ready_for = job_for; }
        else if (job_for == asked) asked = current;  // unreadable: the old one goes on
        job_done = nullptr;
        job_for = -1;
    }
    if (ready && asked != ready_for) { ready = nullptr; ready_for = -1; }
    if (ready && (current < 0 || loud <= 0)) {       // in place of the old one, once that has faded out
        Locked l;
        SDL_ClearAudioStream(out);
        const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, ready->h.rate};
        SDL_SetAudioStreamFormat(out, &spec, nullptr);
        now = ready;
        at = 0;
        ended = false;
        current = ready_for;
        ready = nullptr;
        ready_for = -1;
        loud = 1;
    }
    bool done;
    { Locked l; done = ended; }
    const bool fade = going || held || ready;
    loud = fade ? std::max(0.0f, loud - dt / (going ? 1.2f : 0.3f)) : current >= 0 ? std::min(1.0f, loud + dt / 0.3f) : loud;
    set_gain();
    if (loud > 0 && current >= 0) SDL_ResumeAudioStreamDevice(out);
    else SDL_PauseAudioStreamDevice(out);
    if (going && loud <= 0) {
        Locked l;
        now = nullptr;
        current = -1;
        going = false;
        SDL_ClearAudioStream(out);
    }
    if (done && current >= 0 && !going && !ready && job_for < 0) {   // on to the next piece; after the last, silence
        if (current + 1 < (int)list.size()) play(current + 1); else stop();
    }
}
}  // namespace soundtrack
