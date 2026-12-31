#pragma once
#include <bit>
#include <cstdint>

// Include after the runtime's big-endian ld32. Sample only on the game
// thread, with the EventManager singleton (SLSEXJ 8047E508).
namespace tls_bench {
struct Event {
    uint32_t id = 0;
    bool active = false, eligible = false, accelerated = false;
};

inline Event read_event(uint32_t manager) {
    // Check each entire range before adding offsets. Only the cached MEM1
    // and MEM2 mappings can contain these objects.
    auto mapped = [](uint32_t base, uint32_t bytes) {
        return !(base & 3) && ((base >= 0x80000000u && base <= 0x81800000u - bytes) ||
                               (base >= 0x90000000u && base <= 0x94000000u - bytes));
    };
    if (!mapped(manager, 0xc8)) return {};
    const uint32_t seq = ld32(manager + 0x70);
    if (!mapped(seq, 0x1a4)) return {};

    // Foreground sequence types at 8047EAB8. Treat loading and settling as
    // active, excluding idle and the two terminal states (8047F3C8).
    const uint32_t kind = ld32(seq + 0x50), state = ld32(seq + 0x194);
    if ((kind != 1 && kind != 3) || state == 0 || state >= 13) return {};
    Event event;
    event.id = ld32(seq + 0x190);
    event.active = true;
    // Observe the game's actual fast-forward flag and live speed, set at
    // 8047FB28 and restored at 8047FECC. Holding a button alone proves neither.
    event.accelerated = ld32(manager + 0xc4) == 1 && std::bit_cast<float>(ld32(manager + 0xb4)) > 1.f;

    // Match the game's dispatch at 8047FD68 and cut lookup at 80541214.
    // Only mode 3 starts fast-forward. Other modes can skip a cut entirely.
    if (kind != 1 || state != 10) return event;
    const uint32_t index = ld32(seq + 0x1a0), count = ld32(seq + 0xbc) & 0xffffu;
    if (count > 0x7fff || index >= count) return event;
    const uint32_t cuts = ld32(seq + 0xb8);
    if (!mapped(cuts, (index + 1) * 8)) return event;
    const uint32_t cut = ld32(cuts + index * 8);
    event.eligible = mapped(cut, 0x14) && ld32(cut + 0x10) == 3;
    return event;
}
} // namespace tls_bench
