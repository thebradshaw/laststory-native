// A host-only entry point lets synthetic fixtures supply their own CRC.
// The Android import uses the fixed US revision in rvz_jni.cpp.
#include "rvz.h"
#include <fcntl.h>
#include <unistd.h>
#include <cstdio>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
    if (argc != 4 && argc != 5) return 2;
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) return 3;
    int result = 0;
    try {
        const auto revision = uint32_t(std::stoul(argv[3], nullptr, 16));
        const auto cancel = argc == 5 ? std::stoull(argv[4]) : UINT64_MAX;
        uint64_t count = 0, size = 0;
        auto update = [&](uint64_t done, uint64_t total) {
            if (done < count || done > total || (size && size != total) || (!size && done))
                throw std::runtime_error("Invalid progress");
            count = done;
            size = total;
            if (count >= cancel) throw std::runtime_error("Import cancelled.");
        };
        rvz::extract(fd, argv[2], update, revision);
        if (count != size || !size) throw std::runtime_error("Extraction incomplete");
        std::printf("Imported %llu bytes\n", static_cast<unsigned long long>(size));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        result = 1;
    }
    close(fd);
    return result;
}
