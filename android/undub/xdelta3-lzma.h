// Android decoder backend for xdelta3's LZMA secondary compressor. Each
// section type keeps its own XZ stream across VCDIFF window boundaries.
// xdelta3 uses SYNC_FLUSH, so a section can end without an XZ footer.
#include "xz.h"

static xd3_sec_stream *xd3_lzma_alloc(xd3_stream *stream) {
    (void)stream;
    return (xd3_sec_stream *)xz_dec_init(XZ_DYNALLOC, 64U << 20);
}

static void xd3_lzma_destroy(xd3_stream *stream, xd3_sec_stream *sec) {
    (void)stream;
    xz_dec_end((struct xz_dec *)sec);
}

static int xd3_lzma_init(xd3_stream *stream, xd3_sec_stream *sec, int encode) {
    (void)stream;
    (void)sec;
    return encode ? XD3_INVALID : 0;
}

static int xd3_decode_lzma(xd3_stream *stream, xd3_sec_stream *sec,
                            const uint8_t **in, const uint8_t *in_end,
                            uint8_t **out, const uint8_t *out_end) {
    struct xz_buf b = {*in, 0, (size_t)(in_end - *in), *out, 0, (size_t)(out_end - *out)};
    enum xz_ret rc = xz_dec_run((struct xz_dec *)sec, &b);
    if ((rc != XZ_OK && rc != XZ_STREAM_END) || b.out_pos != b.out_size || b.in_pos != b.in_size) {
        stream->msg = "Invalid compressed xdelta section";
        return XD3_INVALID_INPUT;
    }
    *in = in_end;
    *out += b.out_pos;
    return 0;
}
