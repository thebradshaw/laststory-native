#pragma once
#include <cstdint>

// Sample on the game thread, after including the big-endian ld32 accessor.
// These offsets and the vtable belong to the supported US SLSEXJ executable.
namespace tls_bench {
struct Field {
    bool cutscene = false, normal = false, can_press = false;
};

inline Field read_field() {
    auto mapped = [](uint32_t base, uint32_t bytes) {
        return !(base & 3) && ((base >= 0x80000000u && base <= 0x81800000u - bytes) ||
                               (base >= 0x90000000u && base <= 0x94000000u - bytes));
    };
    // GameTask (r13 - 0x6290), constructor at 803658B8. Its update runs
    // the load state machine first, then dispatches by mode at 8036A444.
    const uint32_t game = ld32(0x8087f430u);
    if (!mapped(game, 0x5654) || ld32(game) != 0x8078a3d0u || ld32(game + 0x5538) != 0)
        return {};
    const uint32_t mode = ld32(game + 0x54e4);
    Field field;
    field.normal = mode == 0;  // also require a recent PlayerTask update
    field.cutscene = mode == 8;  // enter 80371354, leave 80371690
    if (!field.cutscene) return field;

    // Respect the game's skip setting (80123750) and initial delay
    // (8036AB0C). The caller must also check the current segment's
    // eligibility before generating a new A press.
    const uint32_t options = ld32(0x8087f9c0u);
    if (mapped(options, 0x84)) {
        const uint32_t setting = ld32(options + 0x80);
        field.can_press = setting == 2 ||
            (setting == 1 && static_cast<int32_t>(ld32(game + 0x5650)) > 90);
    }
    return field;
}
} // namespace tls_bench
