// Standalone x86_64 Android smoke test. Never linked to the game.
#include <SDL3/SDL.h>
#include <android/log.h>
#include <jni.h>
#include <fstream>
#include "benchmark_fixture.h"

extern "C" JNIEXPORT jint JNICALL
Java_org_laststory_nativeport_MainActivity_nativeBenchmarkPhase(JNIEnv*, jclass) {
    return progress.load();
}

extern "C" JNIEXPORT int SDL_main(int, char**) {
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "1");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return 1;
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto app = static_cast<jobject>(SDL_GetAndroidActivity());
    auto get = [&](const char* name) {
        return env->CallIntMethod(app, env->GetMethodID(env->GetObjectClass(app), name, "()I"));
    };
    int id = get("benchmarkId"), perf = get("performanceOptions"), graphics = get("graphicsOptions");
    __android_log_print(ANDROID_LOG_INFO, "TLSBench", "starting %d flags %d %d", id, perf, graphics);
    assert(preset(id, perf, graphics));
    auto dir = prepare(SDL_GetAndroidInternalStoragePath(), id);
    seed(SDL_GetAndroidCachePath(), dir);
    if (warming(id)) {
        fs::create_directories(dir / "gx-es-v2/sources2");
        for (int n = 0; n < 64; ++n) {
            char name[32];
            std::snprintf(name, sizeof name, "%016x.src", unsigned(n));
            std::ofstream(dir / "gx-es-v2/sources2" / name) << "fixture";
        }
    }
    fs::create_directory(dir / "trace15");
    assert(tls_trace::start((dir / "trace15").string(), perf, graphics));
    Game game(std::fopen((dir / "events.tsv").c_str(), "wx"), id & 1);
    game.start();
    progress.store(game.r.phase);
    SDL_Delay(300);
    game.play(true);
    progress.store(game.r.phase);
    SDL_Delay(300);
    game.resume();
    game.panel(tls_trace::ring);
    progress.store(game.r.phase);
    __android_log_print(ANDROID_LOG_INFO, "TLSBench", "done %d", id);
    SDL_Event e;
    for (int i = 0; i < 400; ++i) {
        if (SDL_WaitEventTimeout(&e, 100) && e.type == SDL_EVENT_QUIT) break;
    }
    tls_trace::finish();
    SDL_Quit();
    return 0;
}
