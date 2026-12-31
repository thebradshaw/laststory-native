#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

// Renderer scratch storage. Keep one dense array of counters or occurrence
// lists across replays. Only the small, one-based index is cleared wholesale.
// A new key may invalidate pointers. Never retain them across insertion.
template<class T>
class TlsDrawMap {
    struct Entry {
        uint64_t first;
        T second{};
        explicit Entry(uint64_t key) : first(key) {}
    };
    std::vector<Entry> entries;
    std::vector<uint32_t> slots;
    std::size_t used = 0;

    std::size_t locate(uint64_t key) const {
        // Vertex counts and aligned addresses can differ only in high bits.
        uint64_t h = (key ^ (key >> 33)) * 0xff51afd7ed558ccdULL;
        const auto mask = slots.size() - 1;
        std::size_t i = (h ^ (h >> 33)) & mask;
        while (slots[i] && entries[slots[i] - 1].first != key) i = (i + 1) & mask;
        return i;
    }

    void grow() {
        // Linear probing at <= 50% load. Rebuild indices for this frame only.
        const std::size_t n = slots.empty() ? 64 : slots.size() * 2;
        entries.reserve(n / 2);
        slots.assign(n, 0);
        for (std::size_t i = 0; i < used; ++i)
            slots[locate(entries[i].first)] = static_cast<uint32_t>(i + 1);
    }

public:
    void clear() {
        // A pathological scene must not set the memory cost for the session.
        if (slots.size() > 16384) {
            std::vector<Entry>().swap(entries);
            std::vector<uint32_t>().swap(slots);
        } else {
            std::fill(slots.begin(), slots.end(), 0);
            if constexpr (!std::is_integral_v<T>) {
                for (std::size_t i = 0; i < used; ++i) {
                    auto& list = entries[i].second;
                    if (list.capacity() > 128) T().swap(list);
                    else list.clear();
                }
            }
        }
        used = 0;
    }

    T& operator[](uint64_t key) {
        if (slots.empty()) grow();
        auto i = locate(key);
        if (slots[i]) return entries[slots[i] - 1].second;
        if (used == slots.size() / 2) {
            grow();
            i = locate(key);
        }
        if (used == entries.size()) entries.emplace_back(key);
        else {
            entries[used].first = key;
            if constexpr (std::is_integral_v<T>) entries[used].second = 0;
        }
        slots[i] = static_cast<uint32_t>(++used);
        return entries[used - 1].second;
    }

    const Entry* find(uint64_t key) const {
        if (!used) return nullptr;
        auto id = slots[locate(key)];
        return id ? &entries[id - 1] : nullptr;
    }
    const Entry* end() const { return nullptr; }
    std::size_t count(uint64_t key) const { return find(key) != nullptr; }
};
