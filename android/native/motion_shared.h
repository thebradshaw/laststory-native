#pragma once
#include "motion_guard.h"
#include <cstdint>
#include <cstring>
#include <vector>

namespace tls_guard {
// A rejected joint can be used in more than one draw, including a rigid
// part in a different palette slot. Reuse that decision only for an exact
// copy of both transforms in the same model, view and game frame.
class SharedDecisions {
    struct Entry {
        uint64_t frame;
        uint32_t owner, view, tag;
        float transforms[24];
    };
    std::vector<Entry> entries;

public:
    static bool eligible(const Sample& s) {
        return s.owner && s.tag && !(s.tag & 3u) &&
               (s.flags & (Anchored | Indexed | Previous | NoCamera)) == (Anchored | Indexed);
    }
    void clear() { entries.clear(); }
    bool contains(const Sample& s) const {
        if (entries.empty() || !eligible(s)) return false;
        for (const auto& e : entries)
            if (e.frame == s.frame && e.owner == s.owner && e.view == s.view && e.tag == s.tag &&
                !std::memcmp(e.transforms, s.payload + 12, sizeof e.transforms)) return true;
        return false;
    }
    // The caller establishes that this joint failed its own check first.
    void add(const Sample& s) {
        if (!eligible(s) || contains(s)) return;
        auto& e = entries.emplace_back();
        e.frame = s.frame;
        e.owner = s.owner;
        e.view = s.view;
        e.tag = s.tag;
        std::memcpy(e.transforms, s.payload + 12, sizeof e.transforms);
    }
};
} // namespace tls_guard
