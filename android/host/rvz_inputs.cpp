// Local compiler inputs only. Leave the full RVZ import to the Android app.
#include "rvz.h"
#include <cstdio>
#include <exception>
#include <fcntl.h>
#include <unistd.h>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fputs("Usage: rvz-inputs FILE.rvz EMPTY_DIR\n", stderr);
        return 2;
    }
    const int fd = open(argv[1], O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        std::perror("Could not open the RVZ");
        return 1;
    }
    int status = 0;
    try {
        constexpr uint32_t usaRevision = 0x4eea8b72;
        rvz::extract(fd, argv[2], [](uint64_t, uint64_t) {}, usaRevision);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        status = 1;
    }
    close(fd);
    return status;
}
