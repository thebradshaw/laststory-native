#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>

// OS clock reads this *period*, never a flip count. A blocked presenter
// cannot suspend game retraces. No replacement for PAL, original mode or
// large frequency changes. The only current disc uses the NTSC field rate.
namespace tls_vi {
using Ns = std::chrono::nanoseconds;
inline constexpr Ns ntsc{16'683'333};
inline constexpr Ns tolerance{50'000}; // < 0.3%
inline std::atomic<int32_t> requested_ns{0};

inline bool near_ntsc(Ns t) {
    return t >= ntsc - tolerance && t <= ntsc + tolerance;
}
inline void publish(Ns t) {
    requested_ns.store(near_ntsc(t) ? static_cast<int32_t>(t.count()) : 0, std::memory_order_relaxed);
}
inline Ns period(Ns programmed) {
    const Ns t{requested_ns.load(std::memory_order_relaxed)};
    return t.count() && programmed >= ntsc - Ns(1) && programmed <= ntsc + Ns(1) ? t : programmed;
}
} // namespace tls_vi

namespace tls_vi {
// A timebase estimate from complete single output intervals. Repeated or
// missing frames never lengthen the VI period. A 90/144 Hz panel uses the
// original fractional scheduler even if a particular interval looks right.
class PanelPeriod {
    Ns advertised{}, measured{}, sum{};
    unsigned samples = 0;
public:
    void set_refresh(Ns step) {
        const Ns cycle = step < Ns{12'000'000} ? step * 2 : step;
        if (!near_ntsc(cycle)) {
            *this = {};
            return;
        }
        advertised = cycle;
    }
    void observe(Ns delivery) {
        if (!advertised.count() || delivery < Ns{16'400'000} || delivery > Ns{16'960'000}) return;
        sum += delivery;
        if (++samples != 32) return;
        const Ns average = sum / 32;
        // Cap any adjustment to the measured display, even if an Android
        // driver reports an unreliable nominal refresh rate.
        if (near_ntsc(average)) measured = average;
        else measured = {};
        samples = 0;
        sum = {};
    }
    Ns matched() const { return measured.count() ? measured : advertised; }
};
} // namespace tls_vi
