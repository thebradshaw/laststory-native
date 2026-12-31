#pragma once
#include "draw_stats.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tls_trace {
// Keep frames.bin and all of its existing readers unchanged. This optional
// ring shares its session, picture IDs, slot numbers and exclusive file lock.
// Java exports only validated rows as decimal numbers in draws.csv.
struct DrawTrace {
    struct Header {
        char magic[8];
        uint32_t version, stride, slots, reserved;
        uint64_t session;
        uint8_t pad[32];
    };
    struct Record {
        uint64_t id, game;
        uint32_t pieces, groups, legacy, actual, restartGroups, restartPieces, restartCalls,
                 restartIndices, fallbackGroups, fallbackCalls, stripPieces, fanPieces;
    };
    static constexpr uint32_t slots = 16384;
    struct Data { Header header; Record records[slots]; };
    static_assert(sizeof(Record) == 64 && sizeof(Header) == 64);
    Data* data = nullptr;

    void finish() {
        if (data) munmap(data, sizeof(Data));
        data = nullptr;
    }
    bool start(const char* directory, uint64_t session) {
        finish();
        int root = open(directory, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (root < 0) return false;
        const int file = openat(root, "drawcalls.bin",
            O_RDWR | O_NONBLOCK | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        close(root);
        if (file < 0) return false;
        struct stat st{};
        if (!fstat(file, &st) && S_ISREG(st.st_mode) && st.st_nlink == 1 &&
            !ftruncate(file, 0) && !posix_fallocate(file, 0, sizeof(Data))) {
            void* block = mmap(nullptr, sizeof(Data), PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
            if (block != MAP_FAILED) {
                std::memset(block, 0, sizeof(Data));
                data = static_cast<Data*>(block);
                data->header = {{'T','L','S','D','R','W','4','7'}, 1, sizeof(Record), slots, 0, session, {}};
            }
        }
        close(file);
        return data != nullptr;
    }
    void record(uint64_t id, uint64_t game, const TlsDrawStats& prev, const TlsDrawStats& now) {
        if (!data) return;
        auto difference = [&](uint64_t TlsDrawStats::*member) {
            const uint64_t a = prev.*member, b = now.*member;
            return uint32_t(std::min<uint64_t>(b >= a ? b-a : b, UINT32_MAX));
        };
        data->records[(id-1) % slots] = {id, game,
            difference(&TlsDrawStats::pieces), difference(&TlsDrawStats::groups),
            difference(&TlsDrawStats::legacyCalls), difference(&TlsDrawStats::calls),
            difference(&TlsDrawStats::restartGroups), difference(&TlsDrawStats::restartPieces),
            difference(&TlsDrawStats::restartCalls), difference(&TlsDrawStats::restartIndices),
            difference(&TlsDrawStats::fallbackGroups), difference(&TlsDrawStats::fallbackCalls),
            difference(&TlsDrawStats::stripPieces), difference(&TlsDrawStats::fanPieces)};
    }
};
inline DrawTrace draw_trace;
}
