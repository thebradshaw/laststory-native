// The actual SDL event loop, an SDL virtual gamepad, and a simulated JNI
// callback. freeze.cpp exercises the time and audio side of the same gate.
#include "video.cpp"
#include <cassert>
#include <atomic>
#include <thread>
#include <chrono>
using namespace std::chrono_literals;

std::atomic<int> menus{0};
std::atomic<bool> frozen{false};
void tls_freeze_time(bool value) { assert(frozen.exchange(value) != value); }
void tls_play::open_menu() {
    if (!requested) {
        set(true);
        ++menus;
    }
}
template<class F> void until(F predicate) {
    const auto end = Clock::now()+5s;
    while (!predicate()) {
        assert(Clock::now() < end);
        std::this_thread::sleep_for(1ms);
    }
}

int main() {
    assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD));
    SDL_VirtualJoystickDesc desc{};
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.name = "TLS test controller";
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    SDL_Joystick* pad = SDL_OpenJoystick(id);
    assert(id && pad && SDL_IsGamepad(id));
    VideoOptions opt{};
    opt.scale = 3;
    opt.interpolate = opt.widescreen = true;
    opt.input = INPUT_MODE_PAD;
    opt.window_w = 1920;
    opt.window_h = 1080;
    video_configure(opt);
    std::thread([] {
        for (;;) {
            tls_play::checkpoint();
            std::this_thread::sleep_for(1ms);
        }
    }).detach();
    std::thread([pad] {
        auto state = [] { return video_classic(0, false); };
        auto key = [pad](SDL_GamepadButton b, bool pressed) {
            assert(SDL_SetJoystickVirtualButton(pad, b, pressed));
        };
        auto stick = [pad](int v) { assert(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, v)); };
        until([&] { return state().connected; });
        key(SDL_GAMEPAD_BUTTON_SOUTH, true);
        key(SDL_GAMEPAD_BUTTON_NORTH, true);
        until([&] { return state().buttons == (CL_A | CL_X); });
        key(SDL_GAMEPAD_BUTTON_SOUTH, false);
        key(SDL_GAMEPAD_BUTTON_START, true);
        key(SDL_GAMEPAD_BUTTON_BACK, true);
        stick(26000);
        until([&] { return (state().buttons & (CL_PLUS|CL_MINUS)) == (CL_PLUS|CL_MINUS) && state().lx > .5; });
        assert(!menus);
        key(SDL_GAMEPAD_BUTTON_LEFT_STICK, true);
        key(SDL_GAMEPAD_BUTTON_RIGHT_STICK, true);
        until([&] { return tls_play::parked && !state().buttons && !state().lx; });
        assert(menus == 1 && frozen);
        tls_set_controller_swaps(true, true); // The held top button stays suppressed until release.
        key(SDL_GAMEPAD_BUTTON_LEFT_STICK, false);
        key(SDL_GAMEPAD_BUTTON_RIGHT_STICK, false);
        std::this_thread::sleep_for(45ms);
        tls_play::set(false);
        until([] { return !frozen; });
        std::this_thread::sleep_for(30ms);
        assert(!state().buttons && !state().lx);
        key(SDL_GAMEPAD_BUTTON_NORTH, false);
        key(SDL_GAMEPAD_BUTTON_WEST, true);
        until([&] { return state().buttons == CL_X; });
        key(SDL_GAMEPAD_BUTTON_WEST, false);
        key(SDL_GAMEPAD_BUTTON_NORTH, true);
        key(SDL_GAMEPAD_BUTTON_EAST, true);
        until([&] { return state().buttons == (CL_Y | CL_A); });
        key(SDL_GAMEPAD_BUTTON_NORTH, false);
        key(SDL_GAMEPAD_BUTTON_EAST, false);
        key(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
        until([&] { return state().buttons == CL_L && state().lt == 1; });
        key(SDL_GAMEPAD_BUTTON_START, false);
        key(SDL_GAMEPAD_BUTTON_BACK, false);
        key(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
        stick(0);
        until([&] { return !state().buttons; });
        std::this_thread::sleep_for(25ms);
        stick(-26000);
        key(SDL_GAMEPAD_BUTTON_START, true);
        until([&] { return state().buttons == CL_PLUS && state().lx < -.5; });
        key(SDL_GAMEPAD_BUTTON_GUIDE, true);
        until([] { return menus == 2 && tls_play::parked; });
        key(SDL_GAMEPAD_BUTTON_GUIDE, false);
        std::this_thread::sleep_for(40ms);
        tls_play::set(false);
        until([] { return !frozen; });
        SDL_Event esc{};
        esc.type = SDL_EVENT_KEY_DOWN;
        esc.key.scancode = SDL_SCANCODE_ESCAPE;
        assert(SDL_PushEvent(&esc));
        until([] { return menus == 3 && tls_play::parked; });
        assert(frozen);
        std::puts("PASS SDL pad, L3 + R3, Guide, Escape, independent input release, quitting while parked");
        std::fflush(stdout);
        SDL_Event e{};
        e.type = SDL_EVENT_QUIT;
        assert(SDL_PushEvent(&e));
    }).detach();
    video_run("Pause test"); // Exits the process from the SDL thread when quit arrives.
    std::abort();
}
