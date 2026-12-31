// Replay captured camera, joint and light matrices through the staged
// renderer. Geometry comparisons and skin remaps are inputs, never meshes.
// The capture cannot supply opcodes, pointers or raw commands to the host.
#define TLS_SHADOW_REPLAY 1
#include "video.cpp"
#include <fstream>
#include <memory>
#include <stdexcept>

namespace {
using namespace tls_shadow_capture;
void insist(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
struct Reader {
    const uint8_t* p;
    size_t left;
    void get(void* dst,size_t n) {
        insist(n<=left,"Short packet");
        if (dst && n) std::memcpy(dst,p,n);
        left-=n; p+=n;
    }
    uint32_t word() { uint32_t x; get(&x,4); return x; }
    uint64_t wide() { uint64_t x; get(&x,8); return x; }
    unsigned count(unsigned max) { auto n=word(); insist(n<=max,"Out of range count"); return n; }
    TlsRoot root() {
        TlsRoot x;
        x.model=word(); get(x.xyz,12);
        return x;
    }
    void bone(TlsPose::Bone& b) {
        unsigned f=count(7);
        b.seen=f&1; b.paired=f&2; b.conflict=f&4;
        get(b.last.data(),48); get(b.now.data(),48);
    }
};
template<class Fun> void visit_rows(uint64_t rows,Fun fn) {
    insist(rows && rows!=~0ull,"Invalid row set");
    while (rows) {
        unsigned r=std::countr_zero(rows);
        insist(r<=61 && ((rows>>r)&7)==7,"Invalid row");
        fn(r);
        rows&=~(7ull<<r);
    }
}
unsigned mismatch_count{},draw_count{},bad_anchors{},skips{},extra_missing{};
const char* anchor_text[]={"unused","history","other_pass","camera","root","view","attachment","jump","tag",
                           "basis","first","agrees","different_view","disagrees"};
const char* result_name(unsigned f) {
    if (f&8) return "indexed";
    if (f&16) return "proxy";
    if (f&4) return "attachment";
    if (f&256) return "no_anchor";
    if (f&512) return "no_history";
    if (f&128) return "rejected_light";
    if (f&64) return "missing_joint";
    if (f&32) return "missing_pose";
    return "unchanged";
}
void replay(const Slot& slot) {
    insist(slot.used>=60 && slot.used<=stride && !(slot.flags&~3u),"Invalid slot");
    Reader s{slot.data,slot.used-16u};
    auto frame=s.wide();
    skips+=s.word();
    extra_missing+=(slot.flags&2)!=0;
    views_prev.resize(s.count(256));
    views_cur.resize(s.count(256));
    shadow_passes.clear();
    shadow_passes.resize(s.count(4096));
    const auto previous=s.count(256),current=s.count(256);
    auto& snap=shadow_snapshot;
    snap.reset();
    snap.comparisons=s.count(2048);
    snap.count=s.count(256);
    insist(snap.count && snap.count<=current,"Missing caster draws");
    s.get(nullptr,s.count(4096)*4);
    s.get(views_prev.data(),48*views_prev.size()); s.get(views_cur.data(),48*views_cur.size());
    for (auto& p:shadow_passes) { p.dest=s.word(); p.sampled=s.count(1); }
    shadow_budget=shadow_limit;
    shadow_witness_budget=shadow_witness_limit;
    shadow_lights.clear();
    tls_poses.clear();
    mid_at(.5f);
    std::fill_n(shadow_anchor_reason,256,Anchor::none);
    unsigned draw_id[256]{},expected_anchor[256]{};
    auto parts=[&](unsigned n,auto& list,FrameRec& f,bool now) {
        list.clear(); list.resize(n);
        f.draws.clear(); f.draws.resize(n);
        f.xfs.assign(size_t(n)*XI_WORDS,0);
        for (unsigned i=0;i<n;++i) {
            auto& a=list[i]; auto& d=f.draws[i];
            auto original=s.word();
            if (now) draw_id[i]=original;
            a.draw=i; a.pass=s.word(); a.root=s.root();
            insist(a.root.model!=0,"Missing model");
            const auto meta=s.word();
            a.primitive=meta&255; d.kind=(meta>>8)&255;
            d.shadow_source=(meta>>16)&1;
            d.shadow_slot=i+1; d.key=s.wide(); d.rows=s.wide(); d.vtx_len=s.wide();
            unsigned k=0;
            visit_rows(d.rows,[&](unsigned r){
                auto tag=s.word();
                insist(tag && k<21,"Invalid caster tag");
                a.tags[k++]=tag;
                s.get(f.xfs.data()+size_t(i)*XI_WORDS+4*r,48);
            });
        }
    };
    parts(previous,shadow_old,fr_prev,false);
    parts(current,shadow_parts,fr_cur,true);
    for (unsigned i=0;i<snap.comparisons;++i) {
        unsigned v=s.word();
        insist((v&255)<current && ((v>>8)&255)<previous && (v>>16)>=1 && (v>>16)<=4,"Bad geometry ID");
        snap.pairs[i]=v;
    }
    bool used[256]{};
    for (unsigned k=0;k<snap.count;++k) {
        auto i=s.count(current-1);
        insist(!used[i],"Repeated caster");
        used[i]=true; snap.order[k]=i;
        auto& x=snap.draws[i];
        x={};
        x.flags=s.count(1023); x.vertices=s.word(); x.pieces=s.word();
        x.named=s.wide(); x.corrected=s.wide(); x.conflicts=s.wide();
        visit_rows(fr_cur.draws[i].rows,[&](unsigned r){
            s.get(x.names+r,12); s.get(x.owners+r,12);
            s.get(x.real+4*r,48); s.get(x.out+4*r,48);
            if ((x.corrected>>r)&1) s.get(x.prior+4*r,48);
        });
    }
    for (unsigned i=0;i<current;++i) expected_anchor[i]=s.count(std::size(anchor_text)-1);
    for (unsigned pass=0;pass<2;++pass) while (const auto key=s.wide()) {
        insist((key>>32)>0 && (key>>32)<=views_cur.size() && uint32_t(key),"Invalid camera ID");
        auto& p=tls_poses[key];
        insist(p.seen==bool(pass),"Bad camera record");
        if (!pass) {
            auto f=s.count(15);
            p.seen=true; p.indexed=f&1; p.last_indexed=f&2; p.conflict=f&4; p.was_attached=f&8;
            p.last=s.root(); p.now=s.root(); s.bone(p.single_rigid);
        }
        while (const auto tag=s.word()) {
            insist(!p.bones.contains(tag),"Duplicate camera tag");
            s.bone(p.bones[tag]);
        }
    }
    insist(!s.left,"Trailing frame data");
    struct Result { unsigned flags; float delta,error; bool differs; };
    Result result[256]{};
    for (unsigned k=0;k<snap.count;++k) {
        const auto i=snap.order[k];
        const auto& x=snap.draws[i];
        const auto& d=fr_cur.draws[i];
        auto& r=result[i];
        draw_rows=d.rows; row_named=x.named;
        std::memcpy(row_tag,x.names,sizeof row_tag); std::memcpy(row_owner,x.owners,sizeof row_owner);
        std::memcpy(xf_real,x.real,sizeof xf_real);
        uint32_t out[XI_POS];
        std::memcpy(out,xf_real,sizeof out);
        shadow_counts={}; shadow_detail={};
        shadow_midpoint(out,&d,shadow_parts[i].primitive,x.vertices,x.pieces);
        r.flags=shadow_counts.owned|(shadow_counts.paired<<1)|(shadow_counts.blended<<2)|
            (shadow_detail.indexed<<3)|(shadow_detail.proxies<<4)|(shadow_detail.no_pose<<5)|
            (shadow_detail.no_joints<<6)|(shadow_detail.rejected_light<<7)|
            (shadow_detail.no_anchor<<8)|(shadow_detail.no_history<<9);
        r.differs=r.flags!=x.flags;
        visit_rows(d.rows,[&](unsigned row){
            for (unsigned j=row*4;j<row*4+12;++j) {
                const float a=f32(out[j]),b=f32(x.out[j]);
                r.delta=std::max(r.delta,std::fabs(b-f32(x.real[j])));
                if (out[j]==x.out[j]) continue;
                r.error=std::max(r.error,std::fabs(a-b));
                if (!(std::fabs(a-b)<=2.e-5f+4.e-6f*std::fabs(b))) r.differs=true;
            }
        });
        mismatch_count+=r.differs;
        ++draw_count;
    }
    for (unsigned i=0;i<current;++i) {
        const auto anchor=unsigned(shadow_anchor_reason[i]);
        bad_anchors+=anchor!=expected_anchor[i];
        if (!used[i] && !anchor) continue;
        const auto& a=shadow_parts[i]; const auto& r=result[i];
        const auto& x=snap.draws[i];
        const float* v=views_cur.empty() ? nullptr : views_cur.front().data();
        auto camera=[&](unsigned j) {
            if (!v) return 0.f;
            return v[j]*a.root.xyz[0]+v[j+1]*a.root.xyz[1]+v[j+2]*a.root.xyz[2]+v[j+3];
        };
        std::printf("%llu,%u,%u,%08x,%08x,%d,%.6g,%.6g,%.6g,%s,%s,%s,%s,%.8g,%.8g,%u\n",
            (unsigned long long)frame,draw_id[i],a.pass,a.root.model,a.tags[0],std::popcount(fr_cur.draws[i].rows)/3,
            camera(0),camera(4),camera(8),used[i] ? result_name(x.flags) : "not_drawn",
            used[i] ? result_name(r.flags) : "not_drawn",anchor_text[anchor],
            !used[i] ? "-" : x.flags&128 ? "light" : x.flags&64 ? "joint" : x.flags&32 ? "pose" : "-",
            r.delta,r.error,unsigned(r.differs || anchor!=expected_anchor[i]));
    }
}
}
int main(int argc,char** argv) try {
    using namespace tls_shadow_capture;
    insist(argc==2,"Usage: shadow-replay shadow.bin");
    auto f=std::make_unique<tls_shadow_capture::File>();
    std::ifstream input(argv[1],std::ios::binary);
    input.read(reinterpret_cast<char*>(f.get()),sizeof(*f));
    insist(input && input.peek()==EOF,"Wrong input size");
    const auto& h=f->header;
    insist(!std::memcmp(h.magic,"TLSH492",8) && h.version==1 && h.capacity==slots && h.size==stride &&
           !h.flags && h.session,"Unknown format");
    std::vector<const Slot*> data;
    for (unsigned i=0;i<slots;++i) {
        const auto& s=f->slot[i];
        if (!s.sequence) continue;
        insist((s.sequence-1)%slots==i && (s.sequence==h.written+1 ||
               (s.sequence<=h.written && h.written-s.sequence<slots)),"Out-of-range sequence");
        data.push_back(&s);
    }
    insist(!data.empty(),"No complete updates");
    std::sort(data.begin(),data.end(),[](auto* a,auto* b){return a->sequence<b->sequence;});
    std::puts("frame,draw,pass,model,tag,joints,cam0_x,cam0_y,cam0_z,recorded,replayed,anchor,fallback,max_change,max_error,mismatch");
    for (const auto* s:data) replay(*s);
    std::fprintf(stderr,"%zu updates, %u casters, %u decision/matrix mismatches, %u anchor mismatches, %u untracked, %llu oversize, %u partial camera palettes\n",
        data.size(),draw_count,mismatch_count,bad_anchors,skips,(unsigned long long)h.skipped,extra_missing);
    return mismatch_count || bad_anchors ? 1 : 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"Replay error: %s\n",e.what());
    return 2;
}
