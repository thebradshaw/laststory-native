// Read Dolphin RVZ's native payload groups directly. Based on WiiKit's
// rvz.py and the Dolphin format document (docs/WiaAndRvz.md). Only app
// files are materialised. The source is never written or mapped wholesale.
#include "rvz.h"
#include "rvz_codecs.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_set>
#include <vector>
#include <zlib.h>

namespace rvz {
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
using View = std::span<const uint8_t>;
constexpr uint32_t sector = 0x8000, payload = 0x7c00, MiB = 1024 * 1024;
constexpr uint64_t maxDisc = 10ull * 1024 * MiB;
constexpr size_t maxBlock = 32u * MiB, maxTable = 16u * MiB;
constexpr const char* bad = "Invalid or incomplete RVZ. Check the local file and try again.";

void require(bool ok, const char* message = bad) {
    if (!ok) throw std::runtime_error(message);
}
void bounds(uint64_t offset, uint64_t size, uint64_t limit) {
    require(offset <= limit && size <= limit - offset);
}
uint16_t be16(View s, size_t i) {
    bounds(i, 2, s.size());
    return uint16_t(s[i] << 8 | s[i + 1]);
}
uint32_t be32(View s, size_t i) {
    return (uint32_t(be16(s, i)) << 16) | be16(s, i + 2);
}
uint64_t be64(View s, size_t i) {
    return (uint64_t(be32(s, i)) << 32) | be32(s, i + 4);
}
uint64_t offset4(View s, size_t i) { return uint64_t(be32(s, i)) * 4; }

void verify_game(View header) {
    require(header.size() >= 0x20 && be32(header, 0x18) == 0x5d1c9ea3,
            "Choose a Wii RVZ containing the US release.");
    require(std::memcmp(header.data(), "SLSEXJ", 6) == 0,
            "This RVZ is for a different game or region. The US release (SLSEXJ) is required.");
}

// The RVZ filler sequence is relative to the uncompressed partition offset.
// Some files cross these packed areas. Recreate padding byte for byte.
void filler(View seed, uint64_t position, std::span<uint8_t> out) {
    std::array<uint32_t, 521> b{};
    for (size_t i = 0; i < 17; ++i) b[i] = be32(seed, 4 * i);
    for (size_t i = 17; i < b.size(); ++i)
        b[i] = (b[i-17] << 23) ^ (b[i-16] >> 9) ^ b[i-1];
    auto advance = [&] {
        for (size_t i = 0; i < 32; ++i) b[i] ^= b[i + b.size() - 32];
        for (size_t i = 32; i < b.size(); ++i) b[i] ^= b[i - 32];
    };
    for (int i = 0; i < 4; ++i) advance();
    size_t index = position % sector;
    constexpr unsigned shift[] = {24, 18, 8, 0};
    for (auto& byte : out) {
        while (index >= 4 * b.size()) { advance(); index -= 4 * b.size(); }
        byte = uint8_t(b[index / 4] >> shift[index & 3]);
        ++index;
    }
}

Bytes unpack(View input, uint64_t position, size_t expected) {
    Bytes result(expected);
    size_t written = 0;
    while (!input.empty()) {
        const uint32_t tag = be32(input, 0);
        input = input.subspan(4);
        const size_t n = tag & 0x7fffffffu;
        bounds(written, n, expected);
        if (tag >> 31) {
            require(input.size() >= 68);
            filler(input.first(68), position + written, std::span(result).subspan(written, n));
            input = input.subspan(68);
        } else {
            require(input.size() >= n);
            if (n) std::memcpy(result.data() + written, input.data(), n);
            input = input.subspan(n);
        }
        written += n;
    }
    require(written == expected);
    return result;
}

struct Region {
    uint64_t start, length;
    uint32_t first, count;
};
struct Group {
    uint64_t offset;
    uint32_t size, packed;
};

class Reader {
    int fd;
    uint64_t fileBytes{}, discBytes{};
    uint32_t chunk{}, codec{};
    Bytes discHeader, props, partTable;
    uint32_t partCount{}, partSize{};
    std::vector<Region> raw, data;
    std::vector<Group> groups;
    // File extraction proceeds in disc order. A single decoded group is
    // enough for successive small files and partial reads of a large file.
    uint32_t cachedIndex = UINT32_MAX;
    uint64_t cachedBase{};
    bool cachedPartition{};
    Bytes cache;

    Bytes fetch(uint64_t pos, size_t n) const {
        bounds(pos, n, fileBytes);
        Bytes bytes(n);
        size_t got = 0;
        while (got < n) {
            auto r = pread(fd, bytes.data() + got, n - got, static_cast<off_t>(pos + got));
            if (r < 0 && errno == EINTR) continue;
            require(r > 0, "Could not read this RVZ. Choose a complete local file on the device or SD card.");
            got += size_t(r);
        }
        return bytes;
    }
    Bytes table(View d, size_t field, size_t stride) const {
        const uint64_t expected = uint64_t(be32(d, field)) * stride;
        const uint32_t stored = be32(d, field + 12);
        require(expected > 0 && expected <= maxTable && stored && stored <= 2 * maxTable);
        auto bytes = fetch(be64(d, field + 4), stored);
        if (codec != 0) bytes = rvz_decompress(codec, props, bytes, size_t(expected));
        require(bytes.size() == expected);
        return bytes;
    }
    void check_region(const Region& r, uint64_t stride) const {
        bounds(r.first, r.count, groups.size());
        require(r.length && r.count == (r.length + stride - 1) / stride);
    }
    View decode(uint32_t index, bool partition, uint64_t base, size_t expected) {
        if (index == cachedIndex && base == cachedBase && partition == cachedPartition &&
                cache.size() == expected) return cache;
        const Group g = groups.at(index);
        const auto size = g.size & 0x7fffffffu;
        const bool compressed = (g.size >> 31) && codec;
        const uint32_t lists = partition ? std::max(1u, chunk / (2 * MiB)) : 0;
        // RVZ permits one exception list per 2 MiB. The list is metadata
        // and does not contribute to the bytes the disc runtime consumes.
        const size_t maximum = chunk + chunk / 4 + (2u + 22u * 3328u) * lists + 4;
        require(size <= maximum && g.packed <= maximum);
        cachedIndex = UINT32_MAX;
        cache.clear();
        if (!size) {
            cache.resize(expected);
        } else {
            auto bytes = fetch(g.offset, size);
            if (compressed) bytes = rvz_decompress(codec, props, bytes, maximum);
            size_t skip = 0;
            for (uint32_t i = 0; i < lists; ++i) {
                skip += 2 + 22u * be16(bytes, skip);
                require(skip <= bytes.size());
            }
            if (!compressed) skip = (skip + 3u) & ~size_t(3);
            require(skip <= bytes.size());
            View body = View(bytes).subspan(skip);
            if (g.packed) {
                require(body.size() == g.packed);
                cache = unpack(body, base, expected);
            } else {
                require(body.size() == expected);
                if (skip) bytes.erase(bytes.begin(), bytes.begin() + skip);
                cache = std::move(bytes);
            }
        }
        cachedIndex = index;
        cachedBase = base;
        cachedPartition = partition;
        return cache;
    }
    Bytes read(bool partition, uint64_t pos, size_t n) {
        require(n <= 64 * MiB);
        bounds(pos, n, partition ? dataLength : discBytes);
        Bytes result(n);
        const auto& ranges = partition ? data : raw;
        const uint64_t stride = partition ? (chunk / sector) * payload : chunk;
        size_t done = 0;
        while (done < n) {
            if (!partition && pos < discHeader.size()) {
                auto len = std::min(n - done, discHeader.size() - size_t(pos));
                std::memcpy(result.data() + done, discHeader.data() + pos, len);
                done += len;
                pos += len;
                continue;
            }
            auto it = std::find_if(ranges.begin(), ranges.end(), [pos](const Region& r) {
                return pos >= r.start && pos - r.start < r.length;
            });
            require(it != ranges.end(), "The RVZ does not contain the required Wii partition data.");
            const auto group = (pos - it->start) / stride;
            const auto within = (pos - it->start) % stride;
            const auto length = std::min(stride, it->length - group * stride);
            View span = decode(it->first + uint32_t(group), partition, pos - within, size_t(length));
            const auto take = std::min<size_t>(n - done, span.size() - within);
            std::memcpy(result.data() + done, span.data() + within, take);
            done += take;
            pos += take;
        }
        return result;
    }
public:
    uint64_t dataLength{};
    explicit Reader(int input) : fd(input) {
        static_assert(sizeof(off_t) >= 8);
        struct stat st{};
        require(fstat(fd, &st) == 0 && st.st_size > 0 && S_ISREG(st.st_mode),
                "Choose a local RVZ on your device or SD card. Streaming sources cannot be read.");
        fileBytes = uint64_t(st.st_size);
        auto header = fetch(0, 0x48);
        require(be32(header, 0) == 0x52565a01, "Not an RVZ disc image. Choose the original .rvz file.");
        discBytes = be64(header, 0x24);
        require(discBytes >= 0x50000 && discBytes <= maxDisc && be64(header, 0x2c) == fileBytes);
        auto dsize = be32(header, 0x0c);
        require(dsize >= 0xd5 && dsize <= 4096);
        auto d = fetch(0x48, dsize);
        require(be32(d, 0) == 2, "Choose a Wii RVZ for the US release.");
        codec = be32(d, 4);
        require(codec == 0 || (codec >= 2 && codec <= 5), "Unsupported RVZ compression method.");
        chunk = be32(d, 12);
        require(chunk >= sector && chunk <= maxBlock &&
                (chunk < 2 * MiB ? std::has_single_bit(chunk) : chunk % (2 * MiB) == 0),
                "Unsupported RVZ block size. Use 32 KiB through 32 MiB.");
        discHeader.assign(d.begin() + 0x10, d.begin() + 0x90);
        verify_game(discHeader);
        require(d[0xd4] <= 7 && dsize >= 0xd5u + d[0xd4]);
        props.assign(d.begin() + 0xd5, d.begin() + 0xd5 + d[0xd4]);
        partCount = be32(d, 0x90);
        partSize = be32(d, 0x94);
        require(partCount && partCount <= 1024 && partSize >= 32 && partSize <= 4096,
                "This RVZ has no supported Wii payload partitions.");
        partTable = fetch(be64(d, 0x98), partCount * partSize);
        auto gt = table(d, 0xc4, 12);
        for (size_t i = 0; i < gt.size(); i += 12)
            groups.push_back({offset4(gt, i), be32(gt, i + 4), be32(gt, i + 8)});
        auto rt = table(d, 0xb4, 24);
        require(rt.size() <= 4096 * 24);
        for (size_t i = 0; i < rt.size(); i += 24) {
            const auto start = be64(rt, i), length = be64(rt, i + 8);
            if (!length) continue;
            bounds(start, length, discBytes);
            const auto prefix = start % sector;
            Region r{start - prefix, length + prefix, be32(rt, i + 16), be32(rt, i + 20)};
            check_region(r, chunk);
            raw.push_back(r);
        }
    }
    Bytes metadata(uint64_t at, size_t n) { return read(false, at, n); }
    Bytes game(uint64_t at, size_t n) { return read(true, at, n); }
    uint64_t find_game() {
        auto directory = metadata(0x40000, 32);
        for (size_t i = 0; i < 32; i += 8) {
            uint32_t count = be32(directory, i);
            if (!count) continue;
            require(count <= 1024);
            auto entries = metadata(offset4(directory, i + 4), 8 * count);
            for (size_t j = 0; j < entries.size(); j += 8)
                if (be32(entries, j + 4) == 0) return offset4(entries, j);
        }
        throw std::runtime_error("No DATA partition in this Wii RVZ.");
    }
    void select(uint64_t start) {
        require(start % sector == 0);
        for (size_t i = 0; i < partCount; ++i) {
            size_t p = i * partSize + 16;
            if (uint64_t(be32(partTable, p)) * sector != start) continue;
            for (size_t k = 0; k < 2 && (k + 2) * 16 <= partSize; ++k, p += 16) {
                const uint64_t off = uint64_t(be32(partTable, p)) * sector;
                const uint32_t count = be32(partTable, p + 4);
                if (!count) continue;
                bounds(off, uint64_t(count) * sector, discBytes);
                require(off >= start);
                Region r{(off - start) / sector * payload, uint64_t(count) * payload,
                         be32(partTable, p + 8), be32(partTable, p + 12)};
                require(r.start == dataLength);
                check_region(r, chunk / sector * payload);
                dataLength += r.length;
                data.push_back(r);
            }
            if (dataLength) return;
        }
        throw std::runtime_error("RVZ is missing the game's data groups.");
    }
};

struct File {
    std::string path;
    uint64_t offset, bytes;
};

// Use the same Latin-1 mapping as WiiKit's extractor and GameFiles.java.
std::string component(View table, size_t start) {
    std::string name;
    while (start < table.size() && table[start]) {
        const uint8_t ch = table[start++];
        require(ch != '/' && ch != '\\', "Unsafe name in the disc file list.");
        if (ch < 128) name.push_back(char(ch));
        else {
            name.push_back(char(0xc0u | ch >> 6));
            name.push_back(char(0x80u | (ch & 63)));
        }
        require(name.size() <= 255);
    }
    require(start < table.size() && !name.empty() && name != "." && name != "..",
            "Invalid name in the disc file list.");
    return name;
}

std::vector<File> file_list(View table, uint64_t limit) {
    const uint32_t count = be32(table, 8);
    require(count > 1 && count <= 150000 && count <= table.size()/12 && table[0] == 1,
            "The RVZ has an invalid disc file table.");
    std::vector<std::pair<uint32_t, std::string>> stack{{count, "files/"}};
    std::vector<File> files;
    std::unordered_set<std::string> paths;
    size_t pathBytes = 0;
    bool exports = false;
    for (size_t i = 1; i < count; ++i) {
        while (i >= stack.back().first) stack.pop_back();
        const size_t at = i * 12;
        const auto value = be32(table, at + 8);
        auto path = stack.back().second + component(table, count * 12 + (be32(table, at) & 0xffffffu));
        pathBytes += path.size();
        require(pathBytes <= 32 * MiB && path.size() <= 3500);
        require(paths.insert(path).second, "Duplicate file in the RVZ file list.");
        if (table[at] == 1) {
            require(stack.size() < 49 && value > i && value <= stack.back().first);
            stack.emplace_back(value, path + "/");
        } else {
            require(table[at] == 0);
            uint64_t offset = offset4(table, at + 4);
            if (value) bounds(offset, value, limit);
            if (path == "files/LastWorld.sel" && value) exports = true;
            files.push_back({std::move(path), offset, value});
        }
    }
    require(exports, "The game partition is missing LastWorld.sel.");
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.offset < b.offset; });
    return files;
}

class Output {
    int fd = -1;
public:
    explicit Output(const fs::path& path) {
        fs::create_directories(path.parent_path());
        fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        require(fd >= 0, "Could not create a private game file. Check free storage.");
    }
    Output(const Output&) = delete;
    ~Output() { if (fd >= 0) close(fd); }
    void append(View data) {
        while (!data.empty()) {
            const auto n = write(fd, data.data(), data.size());
            if (n < 0 && errno == EINTR) continue;
            require(n > 0, "Could not write game files. Check free storage.");
            data = data.subspan(size_t(n));
        }
    }
    void finish() {
        int status = close(fd);
        fd = -1;
        require(status == 0, "Error completing a game file. Check free storage.");
    }
};
}  // namespace

void extract(int fd, const fs::path& staging, const Progress& progress, uint32_t expected_dol_crc) {
    require(!fs::is_symlink(staging) && fs::is_directory(staging) && fs::is_empty(staging),
#ifdef TLS_RVZ_INPUTS_ONLY
            "Expected an existing empty output directory, not a symlink.");
#else
            "Private import folder unavailable. Reopen the launcher.");
#endif
    Reader reader(fd);
    const auto game = reader.find_game();
    auto header = reader.metadata(game, 0x2c0);
    const uint64_t dataOffset = offset4(header, 0x2b8);
    const uint64_t tmdOffset = offset4(header, 0x2a8);
    const uint32_t tmdSize = be32(header, 0x2a4);
    require(tmdSize >= 0x1e4 && tmdSize <= 4 * MiB && tmdOffset >= 0x2c0);
    bounds(tmdOffset, tmdSize, dataOffset);
    reader.select(game + dataOffset);
    auto boot = reader.game(0, 0x440);
    verify_game(boot);
    const uint64_t dolOffset = offset4(boot, 0x420);
    const uint64_t fstOffset = offset4(boot, 0x424);
    const uint64_t fstSize = offset4(boot, 0x428);
    require(fstSize >= 12 && fstSize <= maxTable);
    auto dolHeader = reader.game(dolOffset, 0x100);
    uint64_t dolSize = 0;
    for (size_t i = 0; i < 18; ++i) {
        const uint32_t size = be32(dolHeader, 0x90 + 4 * i);
        if (size) dolSize = std::max(dolSize, uint64_t(be32(dolHeader, 4 * i)) + size);
    }
    require(dolSize > 0x100 && dolSize <= 64 * MiB, "Invalid main.dol size in RVZ.");
    auto dol = reader.game(dolOffset, size_t(dolSize));
    require(crc32(0, dol.data(), static_cast<uInt>(dol.size())) == expected_dol_crc,
            "Unexpected main.dol revision. Choose an unmodified US release (SLSEXJ).");
    auto fst = reader.game(fstOffset, size_t(fstSize));
    auto files = file_list(fst, reader.dataLength);
#ifdef TLS_RVZ_INPUTS_ONLY
    // The host builder needs only these two files. Decode both before opening
    // any output, and never use a disc-provided name as an output path here.
    auto sel = std::find_if(files.begin(), files.end(), [](const File& f) {
        return f.path == "files/LastWorld.sel";
    });
    require(sel != files.end() && sel->bytes >= 0x58 && sel->bytes <= 8 * MiB,
            "Invalid LastWorld.sel size in RVZ.");
    std::vector<std::pair<std::string, Bytes>> metadata;
    metadata.emplace_back("sys/main.dol", std::move(dol));
    metadata.emplace_back("files/LastWorld.sel", reader.game(sel->offset, size_t(sel->bytes)));
    files.clear();
#else
    auto app = reader.game(0x2440, 0x20);
    uint64_t appLength = 0x20ull + be32(app, 0x14) + be32(app, 0x18);
    require(appLength <= 16 * MiB);
    header.resize(0x2a4);
    std::vector<std::pair<std::string, Bytes>> metadata;
    metadata.emplace_back("ticket.bin", std::move(header));
    metadata.emplace_back("tmd.bin", reader.metadata(game + tmdOffset, tmdSize));
    metadata.emplace_back("disc/header.bin", reader.metadata(0, 0x100));
    metadata.emplace_back("disc/region.bin", reader.metadata(0x4e000, 0x20));
    metadata.emplace_back("sys/boot.bin", std::move(boot));
    metadata.emplace_back("sys/bi2.bin", reader.game(0x440, 0x2000));
    metadata.emplace_back("sys/apploader.img", reader.game(0x2440, size_t(appLength)));
    metadata.emplace_back("sys/main.dol", std::move(dol));
    metadata.emplace_back("sys/fst.bin", std::move(fst));
#endif

    uint64_t total = 0, done = 0;
    for (auto& item : metadata) total += item.second.size();
    for (auto& f : files) total += f.bytes;
    require(total <= maxDisc, "The disc file list is too large for a Wii image.");
    progress(0, total);
    for (auto& [name, bytes] : metadata) {
        Output out(staging / name);
        out.append(bytes);
        out.finish();
        done += bytes.size();
        progress(done, total);
        Bytes().swap(bytes);
    }
    for (const auto& f : files) {
        Output out(staging / f.path);
        for (uint64_t offset = 0; offset < f.bytes;) {
            const size_t size = size_t(std::min<uint64_t>(f.bytes - offset, MiB));
            out.append(reader.game(f.offset + offset, size));
            offset += size;
            done += size;
            progress(done, total);
        }
        out.finish();
    }
}
} // namespace rvz
