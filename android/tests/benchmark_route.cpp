#include "benchmark_fixture.h"
#include "shader_bootstrap.h"
#include <fstream>
#include <memory>

template<typename F> void reject(F attempt) {
    try { attempt(); assert(false); } catch (const std::exception&) {}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const fs::path files = argv[1], suite = files / "benchmark20/123";
    fs::create_directories(suite);
    fs::create_directories(files / "nand");
    std::ofstream(files / "nand/save") << "untouched";
    fs::create_directories(files / "cache/gx-es-v2/sources2");
    std::ofstream(files / "cache/gx-es-v2/sources2/shader") << "original";
    reject([&]{ prepare(files, 1238); });
    assert(preset(1236, 35, 12) && preset(1237, 35, 12));
    assert(!preset(1236, 3, 12) && !preset(1237, 35, 556));
    assert(!preset(1231, 35, 12));
    reject([&]{ seed(files / "cache", suite / "pass0"); });
    auto prep = prepare(files, 1237);
    reject([&]{ prepare(files, 1236); });
    seed(files / "cache", prep);
    auto sources = prep / "gx-es-v2/sources2";
    assert(!tls_shader_cache_ready(prep));
    std::ofstream(sources / "shader") << "seed";
    for (int i = 0; i < 63; ++i) {
        char name[48];
        std::snprintf(name, sizeof name, "%016x.src", i);
        std::ofstream(sources / name) << "sample";
    }
    std::ofstream(sources / "00000000000000af.src.part") << "unfinished";
    assert(!tls_shader_cache_ready(prep));
    std::ofstream(sources / "00000000000000af.src") << "ready";
    assert(tls_shader_cache_ready(prep));
    assert(!tls_shader_cache_ready(files / "cache"));
    reject([&]{ prepare(files, 1000); });
    fs::create_directory_symlink(files / "nand", files / "benchmark20/124");
    reject([&]{ prepare(files, 1240); });

    for (int pass = 0; pass < 6; ++pass) {
        int perf = pass/2 == 1 ? 131075 : 3, graphics = pass/2 == 2 ? 556 : 12;
        int id = 1230 + pass;
        assert(preset(id, perf, graphics));
        assert(!preset(id, perf | 8, graphics) && !preset(id, perf, graphics | 1024));
        auto dir = prepare(files, id);
        assert(dir.parent_path() == suite && !fs::exists(dir / "nand"));
        reject([&]{ prepare(files, id); });
        seed(files / "cache", dir);
        assert(fs::file_size(dir / "gx-es-v2/sources2/shader") == 4);
        std::ofstream(dir / "gx-es-v2/sources2/shader") << "changed";
        fs::create_directory(dir / "nand");
        std::ofstream(dir / "nand/save") << "temporary";
        fs::create_directory(dir / "trace15");
        Game game(std::fopen((dir / "events.tsv").c_str(), "wx"), pass % 2);
        game.start();
        game.play(true);
        game.resume();

        auto ring = std::make_unique<tls_trace::Ring>();
        ring->header = {{'T','L','S','F','R','M','1','5'}, 2, 128, 256, 16384, 0,
                        unsigned(perf), unsigned(graphics), unsigned(id), {}};
        game.panel(ring.get());
        std::ofstream(dir / "trace15/frames.bin", std::ios::binary).write(
                reinterpret_cast<const char*>(ring.get()), sizeof(*ring));
    }
    std::string original;
    std::ifstream(files / "nand/save") >> original;
    assert(original == "untouched");
    Game stalled(std::tmpfile(), true);
    stalled.r.step({}, 181'000'000'000ULL);
    assert(stalled.r.phase == Failed);
    Game refused(std::tmpfile(), true);
    refused.start(); refused.play(false); refused.resume();
    Game interrupted(std::tmpfile(), false);
    interrupted.start();
    interrupted.r.step({}, interrupted.now + 241'000'000'000ULL);
    assert(interrupted.r.phase == Failed);
}
