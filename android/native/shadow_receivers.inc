// Single renderer writer, no readback. Words are little-endian uint32_t on
// Android. Float fields preserve IEEE-754 bits. The reader is in
// android/tools/shadow_receivers.py. All draw/pass indices are zero-based
// within the real frame. View numbers follow DrawRec (one-based, 0 absent).
//
// Header (8 words): 'SRX1', pass count, receiver count, omitted passes,
// omitted receiver draws (including partial draws), reserved[3]. Then
// interleaved pass and receiver records in real draw order. Absent if empty.
// Pass (32): 1,index,dest,first,end,flags, BP49/4A/52/43, scale,
// upstream count, up to four upstream indices, first caster draw,
// caster viewport[4], projection[7], scissor[4]. Flags bit 0 = caster
// state present, 1 = multiple viewports/projections, 2 = truncated inputs.
// BP crop is unscaled. Viewports and scissors are in scaled EFB pixels.
// Receiver (120): 2,draw,view,pass,dest,map,coord,first stage (16+ indirect),
// flags,n,position row,texture row,position tag,texture tag,texgen,dual reg,
// pos mask lo/hi,position owner,texgen count,texture owner,scale,mid dest,
// mid view,rows of the first midpoint vertex packed as pos | tex<<8, reserved.
// Flags: bit 0 = dual texgen; 1/2 = valid position/texture row; 3 = valid
// texgen; 4 = midpoint recorded; 5 = midpoint used rebuilt EFB; 6 = used
// start-of-frame EFB; 7 = mid EFB binding; 8 = midpoint private-row rewrite;
// 9 = midpoint view valid; 10 = real draw has multiple position matrices.
// Offsets 26 and 73 contain real and actual midpoint uniform snapshots,
// respectively: viewport[4], projection[7] (6 floats + projection type),
// position, texture and post matrices (12 floats each, row major). Matrices
// refer to the first vertex, not a claim that every strip uses these rows.
namespace shadow_rx {
constexpr unsigned head=8, pass_words=32, receiver_words=120, passes=22, receivers=28;
constexpr size_t capacity=head+passes*pass_words+receivers*receiver_words;
static_assert(capacity*sizeof(uint32_t)<=16*1024);
static uint32_t words[capacity]={0x31585253u}; // SRX1
static unsigned offsets[receivers], cursor;
static struct {
    uint32_t state[16]; // draw, viewport, projection, scissor
    bool present, varied;
} caster;

static size_t count() { return head + words[1]*pass_words + words[2]*receiver_words; }
static uint32_t* append(unsigned n) {
    auto* p=words+count();
    std::fill_n(p,n,0u);
    return p;
}
static void observe(const DrawRec& own,const DrawState& d,const uint8_t* vertices,
                    uint32_t n,const uint32_t* pos,const uint32_t* xb,bool rewritten) {
    const auto draw=uint32_t(&own-fr_cur.draws.data());
    if (!mid_mode && own.shadow_slot) {
        if (!caster.present) {
            caster.present=true;
            caster.state[0]=draw;
            std::memcpy(caster.state+1,d.vp,16);
            std::memcpy(caster.state+5,xf+0x1020,28);
            std::memcpy(caster.state+12,d.sc,16);
        } else if (std::memcmp(caster.state+1,d.vp,16) ||
                   std::memcmp(caster.state+5,xf+0x1020,28)) caster.varied=true;
        return;
    }
    if (!own.shadow_textures) return;
    const uint8_t* m=vertices+offsetof(GVtx,mtx);
    auto snapshot=[&](uint32_t* p,unsigned tc) {
        std::memcpy(p,d.vp,16);
        std::memcpy(p+4,mid_mode ? xb+0x180+0x20 : xf+0x1020,28);
        if (m[0]<=61) std::memcpy(p+11,pos+4*m[0],48);
        if (m[1+tc]<=61) std::memcpy(p+23,pos+4*m[1+tc],48);
        const unsigned pm=xf[0x1050+tc]&63;
        std::memcpy(p+35,(mid_mode ? xb : xf+0x500)+4*pm,48);
    };
    if (mid_mode) {
        while (cursor<words[2]) {
            auto* p=words+offsets[cursor];
            if (p[1]>draw) break;
            ++cursor;
            if (p[1]!=draw) continue;
            const uint64_t src=map_src[p[5]];
            const uint32_t dest=uint32_t(src);
            p[8]|=16u | (rewritten ? 256u : 0u) | (view_ok ? 512u : 0u);
            if (src>>32) {
                p[8]|=128u;
                if (mid_copies_made.count(dest)) p[8]|=32u;
                else if (start_copies_kept.count(dest)) p[8]|=64u;
            }
            p[22]=dest; p[23]=view_idx; p[24]=m[0]|(uint32_t(m[1+p[6]])<<8);
            snapshot(p+73,p[6]);
        }
        return;
    }
    if (words[2]>=receivers) { ++words[4]; return; }
    uint64_t seen=0;
    bool omitted=false;
    auto sample=[&](unsigned stage,unsigned map,unsigned tc) {
        if (!(own.shadow_textures&(1u<<map))) return;
        const uint64_t key=1ull<<(map*8+tc);
        if (seen&key) return;
        seen|=key;
        if (words[2]>=receivers) { omitted=true; return; }
        const auto dest=uint32_t(map_src[map]);
        size_t pass=shadow_passes.size();
        while (pass && shadow_passes[pass-1].dest!=dest) --pass;
        if (!pass) { omitted=true; return; }
        auto* p=append(receiver_words);
        offsets[words[2]++]=unsigned(p-words);
        p[0]=2; p[1]=draw; p[2]=own.view; p[3]=uint32_t(pass-1); p[4]=dest;
        p[5]=map; p[6]=tc; p[7]=stage; p[9]=n; p[10]=m[0]; p[11]=m[1+tc];
        p[19]=xf[0x103f]&15;
        p[8]=(xf[0x1012]&1) | (p[10]<=61 ? 2u : 0u) | (p[11]<=61 ? 4u : 0u)
             | (tc<p[19] ? 8u : 0u) | (std::popcount(own.rows)>3 ? 1024u : 0u);
        if (p[10]<=61) { p[12]=row_tag[p[10]]; p[18]=row_owner[p[10]]; }
        if (p[11]<=61) { p[13]=row_tag[p[11]]; p[20]=row_owner[p[11]]; }
        p[14]=xf[0x1040+tc]; p[15]=xf[0x1050+tc];
        p[16]=uint32_t(own.rows); p[17]=uint32_t(own.rows>>32); p[21]=u32(S);
        snapshot(p+26,tc);
    };
    for (unsigned k=0;k<=((bp[0]>>10)&15);++k) {
        const unsigned t=bp[0x28+k/2]>>(12*(k&1));
        if (t&0x40) sample(k,t&7,(t>>3)&7);
    }
    for (unsigned k=0;k<4 && k<((bp[0]>>16)&7);++k) {
        const unsigned t=bp[0x27]>>(6*k);
        sample(16+k,t&7,(t>>3)&7);
    }
    if (omitted || !seen) ++words[4];
}
} // namespace shadow_rx

// Called immediately after the write was added to shadow_passes. Sampling
// can be discovered later, so include model-bearing filter writes too.
static void shadow_receiver_copy(uint32_t v) {
    using namespace shadow_rx;
    if (!tls_smooth49 || !tls_shadow_motion || !tls_shadow_capture::active()) return;
    if (!(v&(1u<<14)) && !shadow_passes.empty() && shadow_passes.back().models) {
        const auto& a=shadow_passes.back();
        if (words[1]>=passes) ++words[3];
        else {
            auto* p=append(pass_words);
            ++words[1];
            p[0]=1; p[1]=uint32_t(shadow_passes.size()-1); p[2]=a.dest;
            p[3]=uint32_t(a.first); p[4]=uint32_t(a.end);
            p[5]=uint32_t(caster.present) | (caster.varied ? 2u : 0u);
            p[6]=bp[0x49]; p[7]=bp[0x4a]; p[8]=v; p[9]=bp[0x43]; p[10]=u32(S);
            for (size_t i=a.input;i<a.limit;++i) {
                const size_t source=shadow_inputs[i];
                if (!shadow_passes[source].models) continue;
                if (p[11]<4) p[12+p[11]]=uint32_t(source);
                else p[5]|=4;
                ++p[11];
            }
            if (caster.present) std::memcpy(p+16,caster.state,sizeof caster.state);
        }
    }
    caster.present=caster.varied=false;
}
static void shadow_receivers_reset() {
    std::fill_n(shadow_rx::words+1,shadow_rx::head-1,0u);
    shadow_rx::cursor=0;
    shadow_rx::caster.present=shadow_rx::caster.varied=false;
}
static const uint32_t* shadow_receiver_words() { return shadow_rx::words; }
static size_t shadow_receiver_count() {
    return shadow_rx::words[1] || shadow_rx::words[2] || shadow_rx::words[3] || shadow_rx::words[4]
        ? shadow_rx::count() : 0;
}
