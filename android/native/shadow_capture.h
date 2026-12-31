#pragma once
// Version 1. One private, preallocated ring. A slot holds a self-contained
// pair of adjacent updates even if earlier slots have wrapped or gone idle.
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
namespace tls_shadow_capture {
constexpr unsigned slots = 48, stride = 131072;
struct Header {
    char magic[8];
    uint32_t version, capacity, size, flags;
    uint64_t session, written, skipped, reserved[2];
};
struct Slot {
    uint64_t sequence;
    uint32_t used, flags;
    uint8_t data[stride-16];
};
struct File { Header header; Slot slot[slots]; };
static_assert(sizeof(Header)==64 && sizeof(Slot)==stride && sizeof(File)==64+slots*stride);
static_assert(std::endian::native == std::endian::little);
inline File* file{};
inline int fd=-1;
inline bool active() { return file!=nullptr; }
inline void finish() {
    if (!file) return;
    ::munmap(file,sizeof(File));
    ::close(fd);
    file=nullptr;
    fd=-1;
}
inline bool start(const std::string& root) {
    if (file) return false;
    int h=::open((root+"/shadow492.bin").c_str(),O_RDWR|O_CLOEXEC|O_CREAT|O_NOFOLLOW,0600);
    if (h<0) return false;
    struct flock lock{};
    lock.l_type=F_WRLCK;
    lock.l_whence=SEEK_SET;
    struct stat st{};
    if (::fstat(h,&st) || !S_ISREG(st.st_mode) || st.st_nlink!=1 || st.st_uid!=::geteuid() ||
        ::fcntl(h,F_SETLK,&lock) || ::fchmod(h,0600) || ::ftruncate(h,0) || ::posix_fallocate(h,0,sizeof(File))) {
        ::close(h);
        return false;
    }
    auto mem=::mmap(nullptr,sizeof(File),PROT_READ|PROT_WRITE,MAP_SHARED,h,0);
    if (mem==MAP_FAILED) { ::close(h); return false; }
    // The truncated, reallocated file reads as zero, including every unused slot.
    auto* f=static_cast<File*>(mem);
    auto session=uint64_t(std::chrono::steady_clock::now().time_since_epoch().count())|1;
    f->header={{'T','L','S','H','4','9','2',0},1,slots,stride,0,session,0,0,{}};
    fd=h;
    file=f;
    return true;
}
struct Packet {
    uint8_t data[stride-16];
    unsigned next{};
    bool failed{};
    void bytes(const void* p,size_t n) {
        if (n>sizeof(data)-next) { failed=true; return; }
        if (n) std::memcpy(data+next,p,n);
        next+=unsigned(n);
    }
    void word(uint32_t w) { bytes(&w,4); }
    void wide(uint64_t w) { bytes(&w,8); }
    void save(unsigned flags) {
        auto& h=file->header;
        if (failed) { ++h.skipped; return; }
        auto& s=file->slot[h.written%slots];
        __atomic_store_n(&s.sequence,uint64_t(0),__ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_RELEASE);
        // Never export stale data from the previous occupant.
        const unsigned old=s.used;
        s.used=next+16;
        s.flags=flags;
        std::memcpy(s.data,data,next);
        if (old>s.used && old<=stride) std::memset(s.data+next,0,old-s.used);
        const uint64_t seq=h.written+1;
        __atomic_store_n(&s.sequence,seq,__ATOMIC_RELEASE);
        __atomic_store_n(&h.written,seq,__ATOMIC_RELEASE);
    }
};
}
