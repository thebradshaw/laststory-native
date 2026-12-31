#include "rvz_codecs.h"

#include <bzlib.h>
#include <Lzma2Dec.h>
#include <zstd.h>

#include <cstdlib>
#include <stdexcept>

namespace {
constexpr size_t max_block = 256u << 20;

// The one-shot LZMA decoders use the caller's output buffer as the dictionary.
// Only the probability model is allocated via this interface.
const ISzAlloc allocator = {
    [](ISzAllocPtr, size_t bytes) -> void* { return std::malloc(bytes); },
    [](ISzAllocPtr, void* address) { std::free(address); },
};
} // namespace

std::vector<uint8_t> rvz_decompress(unsigned codec, std::span<const uint8_t> props,
                                    std::span<const uint8_t> data, size_t limit) {
    if (limit > max_block || data.empty() || data.size() > max_block)
        throw std::runtime_error("Invalid RVZ compressed block size.");
    if (codec == 5) {
        // RVZ can also contain streaming frames with no embedded length.
        auto size = ZSTD_getFrameContentSize(data.data(), data.size());
        if (size != ZSTD_CONTENTSIZE_UNKNOWN && size > limit)
            throw std::runtime_error("Invalid RVZ Zstandard frame size.");
        if (size != ZSTD_CONTENTSIZE_UNKNOWN) limit = static_cast<size_t>(size);
    }
    std::vector<uint8_t> out(limit ? limit : 1);
    size_t written = limit;
    if (codec == 5) {
        written = ZSTD_decompress(out.data(), limit, data.data(), data.size());
        if (ZSTD_isError(written))
            throw std::runtime_error("Cannot decompress RVZ Zstandard data.");
    } else if (codec == 3 || codec == 4) {
        if (props.size() != (codec == 3 ? LZMA_PROPS_SIZE : 1u))
            throw std::runtime_error("Invalid RVZ LZMA properties.");
        SizeT consumed = data.size();
        ELzmaStatus status;
        SRes result = codec == 3
            ? LzmaDecode(out.data(), &written, data.data(), &consumed, props.data(),
                         LZMA_PROPS_SIZE, LZMA_FINISH_END, &status, &allocator)
            : Lzma2Decode(out.data(), &written, data.data(), &consumed, props[0],
                          LZMA_FINISH_END, &status, &allocator);
        if (result != SZ_OK || consumed != data.size() ||
            (status != LZMA_STATUS_FINISHED_WITH_MARK &&
             !(codec == 3 && status == LZMA_STATUS_MAYBE_FINISHED_WITHOUT_MARK && written == limit)))
            throw std::runtime_error("Cannot decompress RVZ LZMA data.");
    } else if (codec == 2) {
        bz_stream stream{};
        stream.next_in = reinterpret_cast<char*>(const_cast<uint8_t*>(data.data()));
        stream.avail_in = static_cast<unsigned>(data.size());
        stream.next_out = reinterpret_cast<char*>(out.data());
        stream.avail_out = static_cast<unsigned>(limit);
        if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK)
            throw std::runtime_error("Cannot start the RVZ bzip2 decoder.");
        const auto result = BZ2_bzDecompress(&stream);
        BZ2_bzDecompressEnd(&stream);
        if (result != BZ_STREAM_END || stream.avail_in)
            throw std::runtime_error("Cannot decompress RVZ bzip2 data.");
        written -= stream.avail_out;
    } else {
        throw std::runtime_error("Unsupported RVZ compression type.");
    }
    out.resize(written);
    return out;
}
