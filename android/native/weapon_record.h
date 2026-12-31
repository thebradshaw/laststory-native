#pragma once
#include "weapon_trace.h"
#include <memory>
#include <new>

namespace tls_weapon {
struct Recording {
    int fd=-1;
    Header* file=nullptr;
    Frame frame{};
    Load commands[4096];
    Part parts[1638];
    uint32_t source[64];
    unsigned generic=0, cursor=0, tail=0;
    uint64_t sequence=0;
    Recording() { clear(); }
    ~Recording() {
        if(file) ::munmap(file,bytes);
        if(fd!=-1) ::close(fd);
    }
    void clear() {
        frame={}; cursor=generic=0;
        std::fill_n(source,64,invalid);
    }
    void matrix(uint32_t tag,uint32_t owner,unsigned row,const float* root,const void* m) {
        if(frame.loads>=4096) { ++frame.dropped_loads; return; }
        Load value{tag,owner,row,frame.views+unsigned(!tag),{},{}};
        std::memcpy(value.matrix,m,48);
        if(owner) std::memcpy(value.root,root,12);
        for(float v:value.matrix) if(!std::isfinite(v)) { ++frame.dropped_loads; return; }
        for(float v:value.root) if(!std::isfinite(v)) { ++frame.dropped_loads; return; }
        if(!tag) ++frame.views;
        else source[row]=frame.loads;
        commands[frame.loads++]=value;
    }
    void load(uint32_t tag,unsigned a,unsigned n,bool perspective,uint32_t model,
              const float* root,const uint32_t* m) {
        // Overwriting any row invalidates the entire earlier load.
        for(unsigned r=a/4>2?a/4-2:0;r<std::min(64u,(a+n+3)/4);++r) source[r]=invalid;
        if(!perspective || !tag || n!=12 || a%4 || a>244 || (tag&3)==3) return;
        matrix(tag,model,a/4,root,m);
    }
    // Always prefer model-owned parts when a frame has to be truncated.
    void append(const Part& p) {
        if(frame.parts>=1638 || (!p.owner && (p.tag&3)==1 && generic>=200)) { ++frame.skipped; return; }
        if(!p.owner && (p.tag&3)==1) ++generic;
        parts[frame.parts++]=p;
    }
    bool publish(uint64_t tick,bool mid,bool reset,bool marked) {
        if(!tick) { clear(); return false; }
        frame.frame=tick;
        frame.flags=unsigned(mid)+2*unsigned(reset);
        auto* out=reinterpret_cast<uint8_t*>(file)+offset(++sequence);
        auto* marker=reinterpret_cast<uint64_t*>(out);
        __atomic_store_n(marker,0,__ATOMIC_RELEASE);
        const uint32_t max_parts=(stride-sizeof(Frame)-frame.loads*sizeof(Load))/sizeof(Part);
        if(frame.parts>max_parts) {
            for(unsigned n=frame.parts,i=0;i<max_parts;++i) {
                if(parts[i].owner) continue;
                while(n>max_parts && !parts[n-1].owner) --n;
                if(n<=max_parts) break;
                parts[i]=parts[--n];
            }
            frame.skipped+=frame.parts-max_parts;
            frame.parts=max_parts;
        }
        // Scrub unused tails on wrap. A ZIP must never include data from
        // before the marked window in the unused portion of a slot.
        std::memcpy(out+8,reinterpret_cast<const uint8_t*>(&frame)+8,sizeof(Frame)-8);
        std::memcpy(out+sizeof(Frame),commands,frame.loads*sizeof(Load));
        std::memcpy(out+sizeof(Frame)+frame.loads*sizeof(Load),parts,frame.parts*sizeof(Part));
        if(sequence>capacity) std::memset(out+used(frame),0,stride-used(frame));
        __atomic_store_n(marker,sequence,__ATOMIC_RELEASE);
        __atomic_store_n(&file->last,sequence,__ATOMIC_RELEASE);
        clear();
        if(marked && !tail) tail=16;
        return tail && !--tail;
    }
};
inline std::unique_ptr<Recording> storage;
inline Recording* writer=nullptr;
inline void finish() { writer=nullptr; storage.reset(); }
inline bool start(const std::string& directory,uint64_t session) {
    if(storage || !session) return false;
    std::unique_ptr<Recording> p(new(std::nothrow) Recording);
    if(!p) return false;
    int dir=::open(directory.c_str(),O_DIRECTORY|O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(dir<0) return false;
    int fd=p->fd=::openat(dir,"weapon.bin",O_CREAT|O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0600);
    ::close(dir);
    struct stat st{}; struct flock lock{}; lock.l_type=F_WRLCK; lock.l_whence=SEEK_SET;
    if(fd<0 || ::fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_nlink!=1 ||
       st.st_uid!=::geteuid() || ::fcntl(fd,F_SETLK,&lock) || ::fchmod(fd,0600) ||
       ::ftruncate(fd,0) || ::posix_fallocate(fd,0,bytes)) return false;
    void* mem=::mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(mem==MAP_FAILED) return false;
    p->file=static_cast<Header*>(mem);
    *p->file={{'T','L','S','W','P','N','4','0'},1,stride,capacity,0,session,0,{}};
    storage=std::move(p); writer=storage.get();
    return true;
}
} // namespace tls_weapon
