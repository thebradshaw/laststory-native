// Exercise the real guest interrupt checkpoint, device deadlines and SDL
// stream without an image or Android VM. No guest functions are executed.
#include <cassert>
#include "os.cpp"
#include "hw.cpp"
#include "audio.cpp"
using namespace std::chrono_literals;

uint32_t g_bus_mhz = 243;
bool g_gamecube = false;
thread_local PPCContext* t_ppc = nullptr;
uint8_t* g_mem = nullptr;
ClassicState video_classic(int, bool) { return {}; }
void wpad_filter_classic(int, ClassicState&) {}
void rt_backtrace(const PPCContext&, FILE*, int) {}
void rt_log(const char*, ...) {}
[[noreturn]] void rt_die(const char*, ...) { std::abort(); }
size_t disc_read(uint64_t, void*, size_t) { std::abort(); }
void ppc_call_indirect(PPCContext&, uint32_t) { std::abort(); }
uint32_t ppc_io_read(uint32_t, int) { std::abort(); }
void ppc_io_write(uint32_t, uint32_t, int) { std::abort(); }
void gx_submit_pending() {}
uint32_t gx_irq() { return 0; }
uint32_t ios_irq_flags() { return 0; }
uint32_t ios_irq_mask() { return 0; }
std::atomic<int> ticks{0}, fields{0};
Clock::time_point ios_tick() {
    ++ticks;
    return Clock::now() + 1ms;
}
void video_retrace() { ++fields; }

int main() {
    g_t0 = Clock::now();
    audio_init(true);
    assert(stream && SDL_AudioStreamDevicePaused(stream));
    tls_freeze_time(true);
    tls_freeze_time(false);
    assert(SDL_AudioStreamDevicePaused(stream)); // prefill must be retained

    const auto deadline = Clock::now() + 8s;
    ar_busy = di_busy = ai_dma_on = true;
    ar_done = di_done = ai_dma_next = deadline;
    ai_dma_block_start = ai_wait_from = aid_acked = deadline - 8s;
    const auto initial = g_suspended;
    std::thread(clock_main).detach();
    while (!fields.load()) std::this_thread::yield();

    uint8_t silence[4 * 8000]{};
    audio_play(silence, 8000, 32000);
    assert(playing && !SDL_AudioStreamDevicePaused(stream));
    ppc_mttb(1, 7);                              // independent guest TB origin
    ppc_mtdec(uint32_t(8 * tb_hz()));
    tls_play::set(true);
    os_raise();
    std::thread guest([] {
        PPCContext cpu{};
        PPC_POLL(cpu);                            // interrupts masked
        assert(!tls_play::parked && g_ppc_pending.load());
        cpu.msr = MSR_EE;
        PPC_POLL(cpu);                            // actual suspension point
    });
    while (!tls_play::parked.load()) std::this_thread::yield();
    assert(tls_time_frozen() && SDL_AudioStreamDevicePaused(stream));
    const auto tb = ppc_timebase();
    const auto dec = ppc_mfdec();
    const auto n = ticks.load(), v = fields.load();
    const int queued = SDL_GetAudioStreamQueued(stream);
    assert(queued > 0);
    tls_play::set(true);
    tls_freeze_time(true);                        // duplicate requests
    for (int i = 0; i < 16; ++i) {
        hw_vi_retrace();                          // drained display flips
        std::this_thread::sleep_for(10ms);
        assert(ppc_timebase() == tb && ppc_mfdec() == dec);
        assert(fields.load() == v && ticks.load() == n);
        assert(SDL_GetAudioStreamQueued(stream) == queued);
    }
    tls_play::set(false);
    guest.join();
    assert(!tls_play::parked && !tls_time_frozen() && tls_play::resumes == 1);
    assert(!SDL_AudioStreamDevicePaused(stream));
    assert(ppc_timebase() >= tb && ppc_mfdec() <= dec);
    assert((ppc_timebase() >> 32) == 7);
    while (fields.load() == v || ticks.load() == n) std::this_thread::yield();

    // More transitions than one timer wake interval, including idle calls
    // to resume. Deadlines must slide exactly once per parked interval.
    for (int i = 0; i < 1000; ++i) {
        tls_freeze_time(true);
        const auto t = ppc_timebase();
        assert(t == ppc_timebase());
        tls_freeze_time(false);
        tls_freeze_time(false);
    }
    {
        std::lock_guard lock(hw_lock());
        const auto delta = g_suspended - initial;
        assert(delta >= 160ms && !tls_time_frozen());
        assert(ar_done == deadline + delta && di_done == ar_done && ai_dma_next == ar_done);
        assert(ai_dma_block_start == deadline - 8s + delta);
        assert(ai_wait_from == ai_dma_block_start && aid_acked == ai_wait_from);
    }
    const auto after = fields.load();
    while (fields.load() == after) std::this_thread::yield();
    std::puts("Guest pause, TB, DEC, VI, DMA deadlines, SDL queue and 1000 rapid resumes passed.");
    std::fflush(stdout);
    std::_Exit(0);                               // runtime clock is detached
}
