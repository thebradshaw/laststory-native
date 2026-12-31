#pragma once
#include "presenter.h"
#include <SDL3/SDL.h>

// SDL 3.2 Android sends lifecycle events directly to event watchers during
// the event pump. It does not queue these events for SDL_PollEvent. Hand
// the window back before SDL backs up the context. Delay any restart until
// the pump has restored EGL and reported a possible device reset.
class TlsPresentationLifecycle {
    TlsPresenter& presenter;
    const std::thread::id owner = std::this_thread::get_id();
    bool watching = false, paused = false, restart = false;

    static bool SDLCALL event(void* user, SDL_Event* e) {
        auto& life = *static_cast<TlsPresentationLifecycle*>(user);
        if (std::this_thread::get_id() != life.owner) return true;
        switch (e->type) {
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        case SDL_EVENT_WILL_ENTER_FOREGROUND:
            if (life.presenter.active()) life.presenter.stop();
            life.paused = true;
            life.restart = false;
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            life.paused = false;
            life.restart = true;
            break;
        }
        return true;
    }

public:
    explicit TlsPresentationLifecycle(TlsPresenter& p) : presenter(p) {
        watching = SDL_AddEventWatch(event, this);
    }
    TlsPresentationLifecycle(const TlsPresentationLifecycle&) = delete;
    TlsPresentationLifecycle& operator=(const TlsPresentationLifecycle&) = delete;
    ~TlsPresentationLifecycle() { close(); }

    bool installed() const { return watching; }
    bool suspended() const { return paused; }
    bool resumed() { return std::exchange(restart, false); }
    void close() {
        if (watching) SDL_RemoveEventWatch(event, this);
        watching = false;
        if (presenter.active()) presenter.stop();
    }
};
