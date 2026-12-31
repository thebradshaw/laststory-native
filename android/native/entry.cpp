#include <SDL3/SDL.h>
#include "mem.h"
#include "rt.h"
#ifdef TLS_DEVICE_WIIKIT
#include "play_pause.h"
#include "audio_output.h"
#endif
#include "graphics_options.h"
#include "game_language.h"
#include "motion.h"
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#ifdef __ANDROID__
#include <jni.h>
#include <unistd.h>
#endif
#ifdef TLS_PORTABLE
#include "portable.h"
#include "arm64.h"
#include "perf.h"
#include "gameplay_trace.h"
#include "motion_log.h"
#include "weapon_record.h"
#include "shadow_capture.h"
#include "pixel_trace.h"
#include "shaders.h"
#include "gles.h"
#include "symbols.h"
#ifndef __ANDROID__
void test_portable();
void test_step();
void test_symbols();
void test_touch();
void test_performance(bool);
#endif
#endif
#ifdef TLS_PROBE
#include "probe_triangle.h"
std::string tls_probe_renderer();
#endif
#ifdef TLS_STATIC_GAME
#include "game_timing.h"
#include "trial_save.h"
#include "benchmark.h"
#include "benchmark_storage.h"
#include "shader_bootstrap.h"
extern const size_t g_ppc_nfuncs;
#endif
#if !defined(TLS_PROBE) || defined(TLS_PORTABLE)
int wiikit_main(int argc, char** argv);
#endif

namespace fs = std::filesystem;
namespace {
#ifdef __ANDROID__
// SDL_main runs on SDL's thread. The activity handles UI updates on Android's.
#ifdef TLS_PORTABLE
int activity_options(const char* name, int fallback) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->PushLocalFrame(4) < 0) return fallback;
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    auto cls = activity ? env->GetObjectClass(activity) : nullptr;
    auto method = cls ? env->GetMethodID(cls, name, "()I") : nullptr;
    int options = method ? env->CallIntMethod(activity, method) : fallback;
    if (env->ExceptionCheck()) { env->ExceptionClear(); options = fallback; }
    env->PopLocalFrame(nullptr);
    return options;
}

bool diagnostic_requested() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return true;
    auto cls = env->GetObjectClass(activity);
    auto method = env->GetMethodID(cls, "isDiagnostic", "()Z");
    const bool result = !method || env->CallBooleanMethod(activity, method);
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    return result;
}
#endif
void post(const char* method, const std::string& text) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    auto cls = env->GetObjectClass(activity);
    auto id = env->GetMethodID(cls, method, "(Ljava/lang/String;)V");
    auto value = env->NewStringUTF(text.c_str());
    if (id && value) env->CallVoidMethod(activity, id, value);
    env->DeleteLocalRef(value);
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}

int report(const std::string& text, int status, SDL_Window* window = nullptr) {
    rt_log("%s", text.c_str());
    std::ofstream("report.txt") << "API " << SDL_GetAndroidSDKVersion() << " / pages " << sysconf(_SC_PAGESIZE) << "\n" << text << '\n';
    post("showReport", text);
    SDL_Gamepad* pad = nullptr;
    auto update = [&]() {
        if (!pad) {
            int count = 0;
            auto ids = SDL_GetGamepads(&count);
            for (int i = 0; i < count && !pad; ++i) pad = SDL_OpenGamepad(ids[i]);
            SDL_free(ids);
        }
        const char* name = pad ? SDL_GetGamepadName(pad) : nullptr;
        post("showPad", name ? std::string("Connected   /   ") + name : "Waiting for a controller");
    };
    update();
    bool done = false;
    while (!done) {
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 250)) continue;
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_TERMINATING:
            done = true;
            break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.scancode == SDL_SCANCODE_AC_BACK || e.key.scancode == SDL_SCANCODE_ESCAPE) done = true;
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (pad && !SDL_GamepadConnected(pad)) { SDL_CloseGamepad(pad); pad = nullptr; }
            update();
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            if (auto name = SDL_GetGamepadStringForButton((SDL_GamepadButton)e.gbutton.button)) {
                post("showPad", std::string("Button   /   ") + name);
                rt_log("Controller button: %s", name);
            }
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (std::abs((int)e.gaxis.value) > 18000) {
                auto name = SDL_GetGamepadStringForAxis((SDL_GamepadAxis)e.gaxis.axis);
                if (name) post("showPad", std::string("Axis   /   ") + name + (e.gaxis.value > 0 ? "  +" : "  -"));
            }
            break;
        }
    }
    if (pad) SDL_CloseGamepad(pad);
    if (window) {
        if (auto ctx = SDL_GL_GetCurrentContext()) SDL_GL_DestroyContext(ctx);
        SDL_DestroyWindow(window);
    }
    SDL_Quit();
    return status;
}
#else
int report(const std::string& text, int status, SDL_Window* window = nullptr) {
    rt_log("%s", text.c_str());
    if (window) {
        if (auto ctx = SDL_GL_GetCurrentContext()) SDL_GL_DestroyContext(ctx);
        SDL_DestroyWindow(window);
    }
    SDL_Quit();
    return status;
}
#endif

#ifdef TLS_PROBE
int probe() {
    std::string out;
    auto fail = [&](const std::string& error, SDL_Window* window = nullptr) {
        return report(out + "FAIL   " + error, 1, window);
    };
    if (!mem_init()) return fail("4 GiB address reservation");
    PPCContext c{};
    c.r[3] = 0x80008000;
    c.r[4] = 0x90008000;
#ifdef TLS_STATIC_GAME
    // In this APK the compiled function at the fixture address belongs
    // to the game. Inspect its table but never enter it from diagnostics.
    if (!g_ppc_nfuncs) return fail("Empty static function table");
    out += "INFO   " + std::to_string(g_ppc_nfuncs) + " static entries linked (game not run)\n";
#else
    st32(c.r[3], 0x123456fe);
    ppc_call_indirect(c, 0x80004000);
    if (ld32(c.r[4]) != 0x123456ff || ld8(c.r[4]) != 0x12 || ld8(c.r[4] + 3) != 0xff)
        return fail("PowerPC dispatch or byte order");
    out += "PASS   PowerPC dispatch, MEM1 and MEM2\n";
#endif
#ifdef TLS_PORTABLE
    // Select the portable dispatcher before invoking the synthetic fixture.
    tls_prepare({});
    uint32_t at = 0x80004000;
    for (auto word : {0x80a30000u, 0x38a50001u, 0x90a40000u, 0x4e800020u}) {
        st32(at, word);
        at += 4;
    }
    st32(c.r[3], 0x123456ff);
    ppc_call_indirect(c, 0x80004000);
    if (ld32(c.r[4]) != 0x12345700 || ld8(c.r[4]) != 0x12 || ld8(c.r[4] + 2) != 0x57)
        return fail("On-device PowerPC interpreter or byte order");
    out += "PASS   On-device interpreter\n";
#if defined(__ANDROID__) && defined(__aarch64__)
    if (activity_options("performanceOptions", 7) & 1) {
        if (tls_accelerate(true)) {
            // Reuse the synthetic words above. Confirm that the translated
            // path really ran, including the store, after warming the cache.
            for (unsigned i = 0; i < 64; ++i) {
                st32(c.r[3], i);
                tls_call(c, 0x80004000);
                if (ld32(c.r[4]) != i + 1) return fail("ARM64 CPU dispatch");
            }
            st32(c.r[3], 100);
            if (!tls_arm64_blocks() || tls_arm64_run(c, 0x80004000) != 0x8000400c ||
                ld32(c.r[4]) != 101) return fail("ARM64 block execution");
            tls_accelerate(false);
            out += "PASS   ARM64 block execution\n";
        } else out += "WARN   ARM64 unavailable, using interpreter\n";
    }
#endif
#ifndef __ANDROID__
    test_portable();
    test_step();
    test_symbols();
    test_touch();
    test_performance(false);
#endif
#endif
#ifdef TLS_DEVICE_WIIKIT
    if (auto* stream = tls_audio::open()) {
        out += std::string("PASS   Stereo output opened with ") + SDL_GetCurrentAudioDriver() + "\n";
        SDL_DestroyAudioStream(stream);
    } else out += std::string("WARN   Audio: ") + SDL_GetError() + "\n";
#else
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 32000};
        auto* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (stream) {
            out += "PASS   Stereo output stream opened\n";
            SDL_DestroyAudioStream(stream);
        } else out += std::string("WARN   Audio stream: ") + SDL_GetError() + "\n";
    } else out += std::string("WARN   Audio: ") + SDL_GetError() + "\n";
#endif
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_Window* window = SDL_CreateWindow("TLS runtime check", 960, 540, SDL_WINDOW_OPENGL);
    if (!window) return fail(std::string("Window: ") + SDL_GetError());
    auto ctx = SDL_GL_CreateContext(window);
    if (!ctx) return fail(std::string("ES 3.2 context: ") + SDL_GetError(), window);
    auto gpu = [](GLenum name) {
        auto str = reinterpret_cast<const char*>(glGetString(name));
        return str ? std::string(str) : std::string("Unknown");
    };
    out += "GPU     " + gpu(GL_RENDERER) + "\n         " + gpu(GL_VERSION) + "\n";
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < 3 || (major == 3 && minor < 2))
        return fail("OpenGL ES 3.2 required", window);
    if (auto err = tls_probe_triangle(); !err.empty()) return fail(err, window);
    out += "PASS   GX triangle colour and depth\n";
    if (auto err = tls_probe_renderer(); !err.empty()) return fail(err, window);
    out += "PASS   GX indexed draw and EFB readback";
    glClearColor(0.04f, 0.08f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!SDL_GL_SwapWindow(window)) return fail(std::string("\nSwap: ") + SDL_GetError(), window);
    return report(out, 0, window);
}
#endif
#if !defined(TLS_PROBE) || defined(TLS_PORTABLE)
bool valid_disc(const fs::path& root) {
    char id[6];
    if (!std::ifstream(root / "sys/boot.bin", std::ios::binary).read(id, 6) ||
        std::string(id, 6) != "SLSEXJ" || !fs::is_regular_file(root / "files/LastWorld.sel")) return false;
    for (auto f : {"sys/boot.bin", "sys/bi2.bin", "sys/apploader.img", "sys/fst.bin", "sys/main.dol"})
        if (!fs::is_regular_file(root / f) || !fs::file_size(root / f)) return false;
    // Match SETUP's executable revision before dispatching translated code.
    std::ifstream dol(root / "sys/main.dol", std::ios::binary);
    uint32_t crc = 0;
    char chunk[65536];
    while (dol.read(chunk, sizeof chunk) || dol.gcount())
        crc = SDL_crc32(crc, chunk, (size_t)dol.gcount());
    return dol.eof() && crc == 0x4eea8b72u;
}

int run(const fs::path& data, const fs::path& private_dir, const fs::path& cache, int benchmark = 0) {
    const auto game = data / "game";
    fs::create_directories(game);
    fs::create_directories(data / "fonts");
    auto nand = private_dir / "nand";
    fs::create_directories(nand);
    if (!valid_disc(game))
#ifdef TLS_PORTABLE
        return report("FAIL   Incomplete or incompatible US extraction. Close and choose the game folder again.", 2);
#else
        return report("FAIL   Missing or incompatible USA extraction (SLSEXJ).\nCopy sys/ and files/ into\n" +
                      game.string() + "\nThen restart the app.", 2);
#endif
#if defined(TLS_PORTABLE) && defined(__ANDROID__)
    const int options = activity_options("performanceOptions", -1);
    const int requested = activity_options("graphicsOptions", -1);
    if (options < 0 || requested < 0)
        return report("FAIL   Could not read launch options. Return to the launcher and retry.", 2);
    const auto graphics = TlsGraphicsOptions::decode(requested);
#ifdef TLS_STATIC_GAME
    if (benchmark && !tls_bench::preset(benchmark, options, requested))
        return report("FAIL   Invalid benchmark preset.", 2);
    const bool hybrid = options & 8;
#else
    constexpr bool hybrid = true;
#endif
    if (graphics.native_trial && hybrid)
        return report("FAIL   Native 60 needs static code. Disable hybrid mode to test.", 2);
#ifdef TLS_STATIC_GAME
    if (graphics.native_trial) {
        try {
            nand = tls_trial_save(private_dir);
        } catch (const std::exception& ex) {
            rt_log("native trial: %s", ex.what());
            return report("FAIL   Could not copy the saves. Check storage. The game was not started.", 2);
        }
    }
    tls_android_timing(graphics.native_trial);
#endif
#ifdef TLS_DEVICE_WIIKIT
    // The bundled diagnostic uses the same entry points as the linked game.
    // Reject it here if the loader supplied it for a regular play session.
    if (hybrid || g_ppc_nfuncs != 18414)
        return report("FAIL   Expected the linked WiiKit game library. Reopen the launcher.", 2);
    tls_portable = false;
    const char* cpu = "on-device WiiKit C++ / Clang 21";
    rt_log("AOT: %zu WiiKit entries, linked runtime", g_ppc_nfuncs);
#else
    const char* cpu = "static NDK translation";
    if (hybrid) {
        auto symbols = tls_symbols(game);
        for (auto name : {"OSLoadContext", "OSSaveContext", "OSCreateThread", "RealMode",
                          "__VIRetraceHandler", "atnGfx_SwapFrame", "WPADProbe", "KPADRead"})
            if (!symbols.contains(name)) return report(std::string("FAIL   Missing runtime hook: ") + name, 2);
        if (!symbols.contains("DVDReadAsync")) {
            // These two hooks need DVDReadAsync to reset the completion flag.
            symbols.erase("DiscRead_Done");
            symbols.erase("DiscWait_Turn");
            rt_log("PPC: using original disc wait callbacks");
        }
        tls_prepare(std::move(symbols));
        cpu = tls_accelerate(options & 1) ? "ARM64 hot blocks" :
              (options & 1 ? "interpreter (translation unavailable)" : "interpreter");
    } else {
        // Use WiiKit's linked table for calls, hooks and symbol lookup.
        tls_portable = false;
    }
#endif
    tls_refine_motion = graphics.smooth && !(options & TLS_MOTION_CLASSIC);
    tls_shadow_motion = tls_refine_motion && !(options & TLS_DISABLE_SHADOW_MOTION);
    tls_smooth49 = tls_refine_motion && !(options & TLS_DISABLE_SMOOTH49);
    tls_classic_motion = graphics.smooth && !tls_refine_motion;
    tls_gles_stream(options & 2);
    tls_gles_batch(!(options & 16));
    tls_gles_restart(!(options & (1 << 21)));
    tls_perf_overlay(options & 4, graphics.native_trial);
    const bool background = !(options & 262144);
    if (!background) setenv("TLS_NO_ASYNC_SHADERS", "1", 1);
    else unsetenv("TLS_NO_ASYNC_SHADERS");
    unsetenv("TLS_BOOTSTRAP_SHADERS");
    bool synchronous = options & 32;
#ifdef TLS_STATIC_GAME
    if (!benchmark && !hybrid && !synchronous && !tls_shader_cache_ready(cache)) {
        synchronous = true;
        if (background) setenv("TLS_BOOTSTRAP_SHADERS", "1", 1);
        rt_log("shaders: building first-use programs during play");
    }
#endif
    if (synchronous) setenv("TLS_SYNC_SHADERS", "1", 1);
    else unsetenv("TLS_SYNC_SHADERS");
    if (options & 64) setenv("TLS_LEGACY_PACING", "1", 1);
    else unsetenv("TLS_LEGACY_PACING");
    if (options & 128) setenv("TLS_NO_PRESENTER", "1", 1);
    else unsetenv("TLS_NO_PRESENTER");
    if (options & 256) setenv("TLS_FIXED_PRESENTER", "1", 1);
    else unsetenv("TLS_FIXED_PRESENTER");
    if (options & 2048) setenv("TLS_015_TIMING", "1", 1);
    else unsetenv("TLS_015_TIMING");
    if (options & 4096) setenv("TLS_016_GPU", "1", 1);
    else unsetenv("TLS_016_GPU");
    if (options & 8192) setenv("TLS_017_PACING", "1", 1);
    else unsetenv("TLS_017_PACING");
    if (options & 16384) setenv("TLS_018_PACING", "1", 1);
    else unsetenv("TLS_018_PACING");
    if (options & 65536) setenv("TLS_020_TARGETS", "1", 1);
    else unsetenv("TLS_020_TARGETS");
    if (options & 131072) setenv("TLS_021_UPLOADS", "1", 1);
    else unsetenv("TLS_021_UPLOADS");
    // This option is set for one explicit launch only, never by a benchmark.
    if (!benchmark && tls_refine_motion && (options & (1 << 20)))
        setenv("TLS_WEAPON_TRACE", "1", 1);
    else unsetenv("TLS_WEAPON_TRACE");
    rt_log("Android 0.5.2: %s, direct uploads %s, FPS display %s, batching %s", cpu,
           options & 2 ? "requested" : "off", options & 4 ? "on" : "off", options & 16 ? "off" : "on");
#endif
    // Always pass the selected NAND explicitly, including in a timing trial.
    std::vector<std::string> args = {"wiiboot", game.string(), "--nand", nand.string(),
        "--fonts", (data / "fonts").string(), "--shader-cache", (cache / "gx-es-v2").string(),
        "--keys", (data / "keys.txt").string(), "--input", "pad",
        "--fullscreen", "--aspect", "16:9", "--vsync"};
#if defined(TLS_PORTABLE) && defined(__ANDROID__)
    // Benchmarks use a separate NAND and a repeatable English preset.
    const int language = benchmark ? 0 : activity_options("gameLanguage", 0);
    args.insert(args.end(), {"--language", tls_game_language(language)});
    graphics.configure(args);
    rt_log("graphics: %sx, %s, bloom %s%%, HQ shadows %d, grading %d, soft DOF %d, half rays %d%s%s%s",
           graphics.scale, graphics.mode(), graphics.bloom,
           graphics.shadows, !graphics.no_grading, graphics.soft_dof, graphics.half_rays,
           !graphics.smooth ? "" : tls_refine_motion ? ", motion 0.41" : ", motion 0.23",
           !graphics.smooth ? "" : tls_shadow_motion ? ", shadow motion on" : ", shadow motion off",
           !graphics.smooth ? "" : tls_smooth49 ? ", refinements on" : ", refinements off");
#else
    args.insert(args.end(), {"--scale", "1"});
#endif
    if (fs::is_regular_file(data / "symbols.tsv")) {
        args.emplace_back("--symbols");
        args.push_back((data / "symbols.tsv").string());
    }
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
#if defined(TLS_PORTABLE) && defined(__ANDROID__)
    if (!benchmark && tls_shadow_motion && tls_smooth49 && activity_options("recordShadows", 0) == 1)
        rt_log("shadow replay: %s", tls_shadow_capture::start(private_dir.string()) ? "armed" : "unavailable");
    if (graphics.smooth && !(options & (64 | 128 | 512))) {
        const auto dir = private_dir / "trace15";
        std::error_code error;
        fs::create_directories(dir, error);
        if (!error && tls_trace::start(dir.string(), options, requested)) {
            rt_log("trace: rolling frame timings%s", tls_trace::visuals() ? " + game thumbnails" : "");
            if (!tls_trace::draw_trace.start(dir.c_str(), tls_trace::ring->header.session))
                rt_log("trace: draw counters unavailable, keeping frame timings");
            if (!benchmark && tls_refine_motion &&
                tls_motion_log::start(dir.string(), tls_trace::ring->header.session))
                rt_log("trace: collecting motion samples");
            if (!benchmark && tls_refine_motion && std::getenv("TLS_WEAPON_TRACE"))
                rt_log("trace: weapon recording %s", tls_weapon::start(dir.string(), tls_trace::ring->header.session) ? "armed" : "unavailable");
        } else rt_log("trace: unavailable, continuing without recording");
    }
#endif
#ifdef TLS_STATIC_GAME
    if (benchmark && (!tls_trace::active() ||
            !tls_bench::begin((private_dir / "events.tsv").c_str(), benchmark & 1)))
        return report("FAIL   Cannot record benchmark.", 2);
#endif
    const int result = wiikit_main((int)args.size(), argv.data());
#if defined(TLS_PORTABLE) && defined(__ANDROID__)
    tls_shadow_capture::finish();
    tls_weapon::finish();
    tls_motion_log::finish();
    tls_trace::finish();
#endif
    return result;
}
#endif
} // namespace

#if defined(__ANDROID__) && defined(TLS_PORTABLE)
#ifdef TLS_DEVICE_WIIKIT
void tls_play::open_menu() {
    if (!requested.load()) post("showPauseMenu", "");
}
extern "C" JNIEXPORT void JNICALL
Java_org_laststory_nativeport_MainActivity_nativePlayPaused(JNIEnv*, jclass, jboolean paused) {
    tls_play::set(paused);
    if (paused) os_raise(); // also wakes a guest waiting in ppc_idle
}
#endif
// Native startup runs on SDL's thread. Only the Activity touches its surface.
void tls_shader_progress(int ready, bool warming) {
    std::string text;
    if (ready >= 0) {
        text = warming ? "Warming up graphics" : "Preparing shaders";
        if (ready) text += "  ·  " + std::to_string(ready) + " ready";
    }
    post("showShaderProgress", text);
}
extern "C" JNIEXPORT jint JNICALL
Java_org_laststory_nativeport_MainActivity_nativeBenchmarkPhase(JNIEnv*, jclass) {
#ifdef TLS_STATIC_GAME
    return tls_bench::progress.load(std::memory_order_relaxed);
#else
    return 8;
#endif
}
void tls_trace_picture(float x, float y);

extern "C" JNIEXPORT void JNICALL
Java_org_laststory_nativeport_MainActivity_nativeCadenceVote(JNIEnv*, jclass, jfloat hz) {
    // A successful API call records the request, not the chosen mode.
    tls_trace::high_rate_hint.store(hz >= 119.f && hz <= 122.f, std::memory_order_relaxed);
    rt_log("perf: surface request %.3f Hz", double(hz));
}
extern "C" JNIEXPORT void JNICALL
Java_org_laststory_nativeport_MainActivity_nativeTraceMark(JNIEnv*, jclass) {
    tls_trace::bookmark.store(true, std::memory_order_relaxed);
}
extern "C" JNIEXPORT jint JNICALL
Java_org_laststory_nativeport_MainActivity_nativeColorMode(JNIEnv*, jclass, jint mode) {
    return tls_color_mode(mode);
}
extern "C" JNIEXPORT void JNICALL
Java_org_laststory_nativeport_MainActivity_nativeTracePoint(JNIEnv*, jclass, jfloat x, jfloat y) {
    tls_trace_picture(x, y);
}
extern "C" JNIEXPORT jstring JNICALL
Java_org_laststory_nativeport_MainActivity_nativeTraceReport(JNIEnv* env, jclass) {
    const auto report = tls_trace_report();
    return env->NewStringUTF(report.c_str());
}
#endif

#ifdef __ANDROID__
extern "C" JNIEXPORT int SDL_main(int, char**) {
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "1");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#else
int main() {
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        rt_log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    try {
#ifdef __ANDROID__
        const char* priv = SDL_GetAndroidInternalStoragePath();
#ifdef TLS_PORTABLE
        const bool diagnostic = diagnostic_requested();
#ifdef TLS_DEVICE_WIIKIT
        tls_audio::mode = activity_options("audioMode", 0);
#endif
#ifdef TLS_STATIC_GAME
        const int bench = activity_options("benchmarkId", -1);
        if (bench < 0 || !priv || (bench && diagnostic))
            return report("FAIL   Invalid launch session.", 1);
        fs::path isolated;
        if (bench) isolated = tls_bench::prepare(priv, bench);
#endif
        // SAF imports live entirely under getFilesDir(). No shared storage
        // access, persistable URI or user-selected code library is needed.
        const char* shared = priv;
#else
        const char* shared = SDL_GetAndroidExternalStoragePath();
#endif
        // The diagnostic can run before emulated storage is mounted. The
        // game and its isolated trial saves both use app-private storage.
        std::error_code ec;
        auto log_dir = [&](const char* root) {
            if (!root) return false;
#ifdef TLS_PORTABLE
            const auto path = fs::path(root) / (diagnostic ? "diagnostics" : "logs");
#else
            const auto path = fs::path(root) / "logs";
#endif
            fs::create_directories(path, ec);
            if (!ec) fs::current_path(path, ec);
            return !ec;
        };
#ifdef TLS_STATIC_GAME
        const bool have_logs = bench ? log_dir(isolated.c_str()) : log_dir(shared);
        if (bench && !have_logs) return report("FAIL   Cannot open benchmark log.", 1);
#else
        const bool have_logs = log_dir(shared) || log_dir(priv);
#endif
        if (FILE* log = have_logs ? std::fopen("latest.log", "w") : nullptr) {
            dup2(fileno(log), STDERR_FILENO);
            std::fclose(log);
            std::setvbuf(stderr, nullptr, _IONBF, 0);
        }
        rt_log("Android API %d, page size %ld", SDL_GetAndroidSDKVersion(), sysconf(_SC_PAGESIZE));
#endif
#if defined(TLS_PORTABLE) && defined(__ANDROID__)
        if (diagnostic) return probe();
#elif defined(TLS_PROBE)
        return probe();
#endif
#if defined(__ANDROID__) && (!defined(TLS_PROBE) || defined(TLS_PORTABLE))
        const char* cache = SDL_GetAndroidCachePath();
        if (!shared) return report("FAIL   Game folder unavailable. Mount device storage and reopen.", 1);
        if (!priv || !cache) return report("FAIL   App-private storage unavailable.", 1);
#ifdef TLS_STATIC_GAME
        if (bench) {
            tls_bench::seed(cache, isolated);
            return run(shared, isolated, isolated, bench);
        }
#endif
        return run(shared, priv, cache);
#endif
    } catch (const std::exception& error) {
        return report(std::string("FAIL   ") + error.what(), 1);
    }
}
