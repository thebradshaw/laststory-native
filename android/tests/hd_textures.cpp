// Host-only synthetic DDS files exercise WiiKit's actual loader and mip handling.
#include "hdtex.cpp"
#include <cassert>

void rt_log(const char*, ...) {}

namespace fs = std::filesystem;

static void dds(const fs::path& path, int w, int h, const char* fourcc, Rgba pixels,
                int dxgi = 0, int levels = 1) {
    Rgba header(dxgi ? 148 : 128);
    auto word = [&](size_t pos, uint32_t value) { std::memcpy(&header[pos], &value, 4); };
    std::memcpy(&header[0], "DDS ", 4);
    word(4, 124);
    word(8, 0x1007);
    word(12, h);
    word(16, w);
    word(28, levels);
    word(76, 32);
    word(80, 4);
    std::memcpy(&header[84], fourcc, 4);
    word(108, 0x1000);
    if (dxgi) { word(128, dxgi); word(132, 3); word(140, 1); }
    std::ofstream f(path, std::ios::binary);
    f.write((const char*)header.data(), header.size());
    if (!pixels.empty()) f.write((const char*)pixels.data(), pixels.size());
    assert(f);
}

static void solid(const HdPicture& p, int level, const Rgba& rgba) {
    assert(!p.blocks() && p.at.size() == (size_t)p.levels + 1);
    assert(p.at.back() == p.data.size() && p.at[level+1] - p.at[level] == p.bytes(level));
    for (size_t i = p.at[level]; i < p.at[level+1]; i += 4)
        assert(std::memcmp(&p.data[i], rgba.data(), 4) == 0);
}

static HdPicture take() {
    HdPicture out;
    while (!hdtex_take(out)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return out;
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const fs::path root = argv[1], tmp = root / "fixture.dds";
    const Rgba red{0,248,0,0,0,0,0,0}, blue{31,0,0,0,0,0,0,0};
    const Rgba r{255,0,0,255}, b{0,0,255,255};
    pack.push_back({tmp,4,4,6,0,{}});
    auto read = [&] { HdPicture p; assert(load(0, p)); return p; };
    auto reject = [&] { HdPicture p; assert(!load(0, p)); };
    dds(tmp, 4, 4, "DXT1", {0,0,0,0,255,255,255,255});
    solid(read(), 0, {0,0,0,0});
    Rgba dxt3(8, 0xaa);
    dxt3.insert(dxt3.end(), red.begin(), red.end());
    dds(tmp, 3, 2, "DXT3", dxt3);
    auto small = read();
    solid(small, 0, {255,0,0,170});
    solid(small, 1, {255,0,0,170});
    Rgba dxt5(8);
    dxt5[0] = 173;
    dxt5.insert(dxt5.end(), blue.begin(), blue.end());
    dds(tmp, 4, 4, "DXT5", dxt5);
    solid(read(), 0, {0,0,255,173});
    Rgba bc7(16, 255);
    bc7[0] = 0xc0; // Mode 6, white endpoints.
    dds(tmp, 4, 4, "DX10", bc7, 98);
    solid(read(), 0, {255,255,255,255});
    dds(tmp, 2, 1, "DX10", {0,0,255,255,255,0,0,0}, 87);
    solid(read(), 1, {254,0,1,128}); // Alpha-weighted downsampling.
    dds(tmp, 1, 1, "DX10", r, 28);
    solid(read(), 0, r);
    dds(tmp, 1, 1, "DX10", r, 10); reject();
    dds(tmp, 4, 4, "DXT3", red); reject(); // Truncated first level.
    dds(tmp, 4097, 1, "DXT1", Rgba(16384)); reject();
    dds(tmp, 4, 4, "DXT1", red);
    fs::resize_file(tmp, (96u << 20) + 1); reject();
    fs::remove(tmp);
    pack.clear();

    // Two block rows with cropped edges, an embedded mip and a separate
    // _mip2. Only the 1x1 tail should be generated.
    Rgba pixels;
    for (int i = 0; i < 6; ++i) pixels.insert(pixels.end(), red.begin(), red.end());
    pixels.insert(pixels.end(), blue.begin(), blue.end());
    const uint8_t original[] = {1,2,3,4};
    char stem[96];
    std::snprintf(stem, sizeof(stem), "tex1_4x4_m_%016llx_6",
                  (unsigned long long)xxh64(original, sizeof(original)));
    const fs::path dir = root / "nested";
    fs::create_directory(dir);
    dds(dir / (std::string(stem)+".DDS"), 9, 5, "DX10", pixels, 71, 2);
    dds(dir / (std::string(stem)+"_mip2.dds"), 2, 1, "DXT1", red);
    dds(dir / "tex1_4x4_abcdef1234567890_6.dds", 1, 1, "DXT1", blue);
    hdtex_open(root);
    assert(hdtex_count() == 2);
    assert(hdtex_find(6, 2, 2, original, sizeof(original), nullptr, 0) < 0);
    int i = hdtex_find(6, 4, 4, original, sizeof(original), nullptr, 0);
    assert(i >= 0);
    hdtex_want(i); // A repeated GX lookup before video startup queues only once.
    assert(wanted.size() == 1);
    hdtex_start(256u << 20, (root / "seen").string());
    assert(!whole && early.empty() && seen_file.empty());
    auto p = take();
    assert(p.index == i && p.levels == 4);
    solid(p, 0, r);
    solid(p, 1, b);
    solid(p, 2, r);
    solid(p, 3, r);
    hdtex_forget(i);
    hdtex_want(i);
    assert(take().index == i);
    std::puts("HD texture tests passed");
}
