// Standalone Linux host test for the renderer's bounded capture file.
#include "motion_log.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <sys/wait.h>
#include <vector>

namespace logbook = tls_motion_log;
namespace fs = std::filesystem;
using logbook::Sample;
constexpr uint64_t session = 0x0123456789abcdefULL;

static Sample make(uint32_t n) {
    Sample s{};
    s.frame = 1 + n / 7;
    s.key = 0xFFEEDDCC00000000ULL | n;
    s.draw = n; s.owner = 7; s.view = 9; s.tag = 123;
    s.row = 3; s.vertex = 52; s.count = 62;
    s.flags = (n % 3 ? 0 : n % 2 ? 1 : 3) | 0x80;
    // A large early outlier and later weaker draws, with distinct scores.
    s.score = (n % 2 ? n : 500000 - n) * .0001f;
    s.limit = 40.f; s.width = 1920.f; s.height = 1344.f;
    for (unsigned i = 0; i < 112; ++i) s.payload[i] = float(n) - i;
    return s;
}

static std::vector<unsigned char> read_file(const fs::path& path) {
    struct stat st{};
    assert(!::stat(path.c_str(), &st) && (st.st_mode & 0777) == 0600);
    assert(st.st_size == 64 + 256 * 512);
    std::vector<unsigned char> data(st.st_size);
    std::ifstream input(path, std::ios::binary);
    assert(input.read(reinterpret_cast<char*>(data.data()), data.size()));
    return data;
}

static void verify(const fs::path& path, uint32_t draws, uint64_t id) {
    const auto data = read_file(path);
    auto get = [&](unsigned offset, unsigned bytes = 4) {
        uint64_t n = 0;
        for (unsigned i = 0; i < bytes; ++i) n |= uint64_t(data.at(offset+i)) << (8*i);
        return n;
    };
    assert(!std::memcmp(data.data(), "TLSMOT38", 8));
    assert(get(8) == 1 && get(12) == 512 && get(16) == 256 && get(20) == 0);
    assert(get(24, 8) == id && get(36) == 0);
    unsigned used = get(32);
    assert(used == std::min(draws, 256u));
    assert(get(40, 8) == draws && get(48, 8) == draws / 3 && get(56, 8) == draws / 6);
    std::set<uint32_t> found;
    for (unsigned i = 0; i < used; ++i) {
        const unsigned offset = 64 + i * 512;
        const uint32_t n = get(offset + 16);
        assert(n && n <= draws && found.insert(n).second);
        const Sample s = make(n);
        assert(get(offset, 8) == s.frame && get(offset + 8, 8) == s.key);
        assert(get(offset + 40) == s.flags && get(offset + 44) == s.count);
        assert(get(offset + 48) == std::bit_cast<uint32_t>(s.score));
        assert(get(offset + 64) == std::bit_cast<uint32_t>(s.payload[0]));
        assert(get(offset + 508) == std::bit_cast<uint32_t>(s.payload[111]));
        assert(!std::memcmp(data.data() + offset, &s, 512));
    }
    // No older session data in the unused tail after a restart.
    for (size_t i = 64 + 512 * used; i < data.size(); ++i) assert(!data[i]);
    if (draws < 1000) return;
    // The highest scores for each category are the earliest even draws.
    // Check those, the exact flagged tail and the baseline sample count.
    unsigned peaks = 0, recent = 0, near = 0, controls = 0;
    for (uint32_t n : found) {
        if (n % 3 == 0) {
            if (n > draws - 144) ++recent;
            else if (n % 6 == 0 && n <= 128 * 6) ++peaks;
        } else if (n % 2 == 0 && n <= 72 * 2) ++near;
        else ++controls;
    }
    assert(peaks == 128 && recent == 48 && near == 48 && controls == 32);
}

static void wait_ok(pid_t child) {
    int status;
    assert(child > 0 && waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

// Every incoming draw beats the current minimum. Check both heaps when
// all replacement paths execute, including promotion of an existing slot.
static void rising_scores(const fs::path& dir) {
    constexpr uint32_t last = 30000;
    assert(logbook::start(dir, session + 4));
    for (uint32_t n = 1; n <= last; ++n) {
        auto s = make(n);
        s.score = float(n);
        logbook::submit(s);
    }
    logbook::finish();
    const auto data = read_file(dir / "motion.bin");
    std::set<uint32_t> found;
    for (unsigned i = 0; i < 256; ++i) {
        Sample s;
        std::memcpy(&s, data.data() + 64 + i * 512, 512);
        assert(s.draw && s.draw <= last && found.insert(s.draw).second);
        auto expected = make(s.draw);
        expected.score = float(s.draw);
        assert(!std::memcmp(&s, &expected, 512));
    }
    for (unsigned i = 0; i < 176; ++i) assert(found.count(last - 3*i));
    for (unsigned i = 0; i < 72; ++i) assert(found.count(last - i));
    assert(*found.begin() < last / 2);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const fs::path root(argv[1]), dir = root / "private", path = dir / "motion.bin";
    assert(!logbook::active() && !logbook::start(dir, session));
    logbook::submit(make(1));
    fs::create_directory(dir);
    fs::create_directory_symlink(dir, root / "alias");
    assert(!logbook::start(root / "alias", session));
    const auto other = root / "other";
    std::ofstream(other) << "keep";
    fs::create_symlink(other, path);
    assert(!logbook::start(dir, session));
    fs::remove(path);
    fs::create_hard_link(other, path);
    assert(!logbook::start(dir, session) && fs::file_size(other) == 4);
    fs::remove(path);
    assert(!mkfifo(path.c_str(), 0600));
    assert(!logbook::start(dir, session));
    fs::remove(path);

    assert(logbook::start(dir, session) && logbook::active());
    assert(!logbook::start(dir, session + 1));
    const pid_t contender = fork();
    if (!contender) {
        logbook::finish();
        _exit(logbook::start(dir, session + 1) ? 1 : 0);
    }
    wait_ok(contender);
    logbook::submit({});
    for (unsigned n = 1; n <= 210000; ++n) logbook::submit(make(n));
    logbook::finish();
    logbook::finish();
    assert(!logbook::active());
    verify(path, 210000, session);
    rising_scores(dir);
    std::puts("PASS 210000 draws, bounded unique peak/recent/near-miss/control selection and counters");

    assert(logbook::start(dir, session + 1));
    for (unsigned n = 1; n <= 11; ++n) logbook::submit(make(n));
    logbook::finish();
    verify(path, 11, session + 1);
    std::puts("PASS little-endian wire format, session reset, private file, links, FIFO and writer exclusion");

    const pid_t renderer = fork();
    if (!renderer) {
        assert(logbook::start(dir, session + 2));
        for (unsigned n = 1; n <= 4200; ++n) logbook::submit(make(n));
        _exit(0); // No explicit finish or flush.
    }
    wait_ok(renderer);
    verify(path, 4200, session + 2);
    assert(logbook::start(dir, session + 3));
    Sample invalid = make(3);
    invalid.score = std::numeric_limits<float>::quiet_NaN();
    logbook::submit(invalid);
    logbook::finish();
    auto data = read_file(path);
    assert(!data[32] && data[40] == 1 && data[48] == 1 && !data[64]);
    std::puts("PASS mapped capture after renderer exit without shutdown and invalid score handling");
}
