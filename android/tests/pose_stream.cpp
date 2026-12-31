// Exercise the actual big-endian FIFO parser before the renderer tests.
#include "gx.cpp"
#include <cassert>

int main() {
    video = true;
    auto send = [](unsigned addr, const std::vector<uint32_t>& words) {
        std::vector<uint8_t> bytes{0x10};
        auto word = [&](uint32_t w) {
            for (int i = 24; i >= 0; i -= 8) bytes.push_back(uint8_t(w >> i));
        };
        word(((words.size() - 1) << 16) | addr);
        for (auto w : words) word(w);
        const size_t prior = rec.size();
        for (size_t n=1; n<bytes.size(); ++n) {
            assert(parse(bytes.data(), n, false) == 0);
            assert(rec.size() == prior);
        }
        assert(parse(bytes.data(), bytes.size(), false) == bytes.size());
    };
    const std::vector<uint32_t> pose{0x14c, 0x81000100, 0xc0800000, 0x40500000, 0xbf800000};
    const std::vector<uint32_t> mtx(12, 0x3f800000);
    send(0x1100, pose);
    send(0x1101, mtx);
    send(12, mtx);
    assert(rec.size() == 49+21+53 && rec[0] == VC_VIEW && rec[49] == VC_XFPOSE);
    assert(!std::memcmp(rec.data()+50, pose.data(), 20));
    assert(rec[70] == VC_XF && rec[71] == 12 && !std::memcmp(rec.data()+75, mtx.data(), 48));
    rec.clear();
    send(12, mtx);
    assert(rec.size() == 53 && rec[0] == VC_XF);
    rec.clear();
    send(0x1100, pose);
    send(0x1100, {0x101});
    send(0, mtx);
    assert(rec.size() == 5+53 && rec[0] == VC_XFTAG && rec[5] == VC_XF);
    rec.clear();
    send(0x1100, pose);
    send(0x400, {0});
    send(0, mtx);
    assert(rec.size() == 9+53 && rec[0] == VC_XF && rec[9] == VC_XF);
    std::puts("PASS   Model identity and signed coordinates through fragmented GX loads, camera and legacy tags");
}
