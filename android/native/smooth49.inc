// Midpoint-only refinements. The draw record and its vertices live until
// the next real frame completes. Use indices so a growing frame never
// leaves stale pointers. Multiple hits make the entire key ambiguous.
static TlsDrawMap<uint32_t> smooth_now, smooth_before;
// One unambiguous distant diffuse source per draw. A slot reused with
// different light data in the same camera invalidates the whole pair.
// Preserve spot lights, specular terms, material changes and alpha.
struct SmoothLight {
    uint32_t color{}, control{}, pos[3]{};
    bool seen{}, conflict{};
    void observe(const uint32_t* slot, uint32_t c) {
        if (seen) {
            if (color!=slot[3] || control!=c || std::memcmp(pos,slot+10,12)) conflict=true;
            return;
        }
        seen=true;
        color=slot[3];
        control=c;
        std::memcpy(pos,slot+10,12);
    }
};
using SmoothLights = std::array<SmoothLight,8>;
static std::vector<SmoothLights> lights_now,lights_before;
static void smooth_record_light(DrawRec& d) {
    if (!d.view || d.view>32 || (xf[0x1009]&3)!=1) return;
    const uint32_t c=xf[0x100e], mask=((c>>2)&15)|(((c>>11)&15)<<4);
    if (!(c&2) || !std::has_single_bit(mask) || !((c>>7)&3) || (c&512) || (xf[0x1010]&2)) return;
    const unsigned i=std::countr_zero(mask);
    if (lights_now.size()<d.view) lights_now.resize(d.view);
    lights_now[d.view-1][i].observe(xf+0x600+16*i,c);
    d.light_slot=i+1;
}

static void smooth_light(const DrawRec& d, uint32_t* block) {
    if (!d.light_slot || !view_ok || !d.view || d.view!=view_idx ||
        d.view>lights_now.size() || d.view>lights_before.size()) return;
    const unsigned i=d.light_slot-1;
    const auto& a=lights_before[d.view-1][i];
    const auto& b=lights_now[d.view-1][i];
    uint32_t* pos=block+0x100+16*i+10;
    if (!a.seen || !b.seen || a.conflict || b.conflict || a.control!=b.control ||
        a.color!=b.color || !std::memcmp(a.pos,b.pos,12) || std::memcmp(pos,b.pos,12)) return;
    // GX diffuse lighting takes the vector from the eye-space vertex to
    // the +10 position, even when this is effectively a direction.
    float x[3], y[3], v[3];
    auto direction=[](const uint32_t* src, const float* eye, float* out) {
        const float x=f32(src[0]), y=f32(src[1]), z=f32(src[2]);
        const float len=std::sqrt(x*x+y*y+z*z);
        if (!(len>=1000.f && len<1.e12f)) return 0.f;
        for (int j=0; j<3; ++j)
            out[j]=(eye[4*j]*x+eye[4*j+1]*y+eye[4*j+2]*z)/len;
        return len;
    };
    const float ra=direction(a.pos,view_inv_prev,x), rb=direction(b.pos,view_inv_cur,y);
    if (!ra || !rb || std::fabs(ra-rb)>.01f*ra) return;
    float norm=0, dot=0;
    for (int k=0; k<3; ++k) {
        dot+=x[k]*y[k];
        v[k]=x[k]+y[k];
        norm+=v[k]*v[k];
    }
    if (!(dot>=.49f && dot<=1.001f && norm>2.97f && norm<4.01f)) return;
    const float scale=(ra+rb)*.5f/std::sqrt(norm);
    float eye[3];
    for (int k=0;k<3;++k) {
        eye[k]=scale*(view_half[4*k]*v[0]+view_half[4*k+1]*v[1]+view_half[4*k+2]*v[2]);
        if (!std::isfinite(eye[k])) return;
    }
    std::memcpy(pos,eye,12);
    if (!mid_again) ++smooth_stats.lights;
}

static void smooth_advance() {
    std::swap(smooth_now,smooth_before);
    smooth_now.clear();
    lights_now.swap(lights_before);
    lights_now.clear();
}

static bool smooth_additive() {
    return (bp[0x41] & 1) && !(bp[0x41] & (1u<<11)) && ((bp[0x41]>>5)&7)==1;
}

static void smooth_record(DrawRec& d, uint8_t prim, uint32_t n, uint32_t pieces) {
    smooth_record_light(d);
    const bool additive=smooth_additive();
    // A single untranslated sprite shape can be followed. Recycled
    // particle batches, strips and cross-fades must stay on the real tick.
    if (additive && (prim!=0x80 || n!=4 || pieces!=1)) return;
    if (kept_part || !d.view || !(d.kind&8) || prim>=0xa8 || n<3 || n>4096 ||
        !d.rows || std::popcount(d.rows)!=3 || !pieces) return;
    const unsigned r=std::countr_zero(d.rows);
    if (r>61 || d.rows!=(7ull<<r)) return;
    const bool named=d.kind&2;
    if (named && (!row_tag[r] || row_tag[r]!=row_tag[r+1] || row_tag[r]!=row_tag[r+2] ||
        row_owner[r]!=row_owner[r+1] || row_owner[r]!=row_owner[r+2])) return;
    // The ordinary key includes both endpoint positions. A tracked
    // deforming draw needs a name independent of either endpoint.
    uint64_t id=mix64((named || additive) ? d.loose : d.key, d.rows);
    id=mix64(id,fr_cur.copies.size());
    id=mix64(id,(uint64_t(d.view)<<32) | d.kind);
    id=mix64(id,(uint64_t(bp[0x40])<<32) | bp[0x41]);
    id=mix64(id,(uint64_t(bp[0x00])<<32) | bp[0xf3]);
    id=mix64(id,(uint64_t(bp[0xc0])<<32) | bp[0xc1]);
    if (named) id=mix64(id,(uint64_t(row_owner[r])<<32) | row_tag[r]);
    d.motion_id=id|1;
    auto& slot=smooth_now[d.motion_id];
    slot=slot ? UINT32_MAX : uint32_t(fr_cur.draws.size());
}

static const DrawRec* smooth_unique(const DrawRec& cur) {
    if (!cur.motion_id) return nullptr;
    const auto* now=smooth_now.find(cur.motion_id);
    if (!now || now->second!=uint32_t(&cur-fr_cur.draws.data())+1) return nullptr;
    const auto* old=smooth_before.find(cur.motion_id);
    if (!old || !old->second || old->second>fr_prev.draws.size()) return nullptr;
    const DrawRec& p=fr_prev.draws[old->second-1];
    return p.kind==cur.kind && p.rows==cur.rows && p.view==cur.view && p.loose==cur.loose &&
        p.vtx_len==cur.vtx_len && p.motion_id==cur.motion_id ? &p : nullptr;
}

// The general matcher already handles ordinary moving, untagged meshes.
// Cover two bypasses here: fully named transforms, and an otherwise
// stationary draw whose first and last vertices hide interior motion.
static const uint8_t* smooth_vertices(const DrawRec& cur, const DrawRec* generic,
                                     uint32_t n, uint32_t pieces) {
    if (!cur.motion_id || !n || !pieces || cur.rows!=draw_rows) return nullptr;
    const bool named=cur.kind&2;
    if (!named && !generic) return nullptr;
    const DrawRec* old=smooth_unique(cur);
    if (!old || old->vtx==cur.vtx || (!named && old!=generic)) return nullptr;
    const unsigned r=std::countr_zero(cur.rows);
    const size_t at=size_t(old-fr_prev.draws.data())*XI_WORDS+4*r;
    if (named && ((cur.rows&row_prev_ok)!=cur.rows ||
        std::memcmp(row_prev+4*r,fr_prev.xfs.data()+at,48))) return nullptr;
    if (!std::memcmp(cur.vtx,old->vtx,cur.vtx_len)) return nullptr;
    float lo[3]={1.e30f,1.e30f,1.e30f}, hi[3]={-1.e30f,-1.e30f,-1.e30f};
    float travel=0, strain=0;
    size_t left=cur.vtx_len;
    const uint8_t *a=old->vtx, *b=cur.vtx;
    for (uint32_t piece=0; piece<pieces; ++piece) {
        uint32_t count;
        if (left<4 || std::memcmp(a,b,4)) return nullptr;
        std::memcpy(&count,a,4);
        a+=4; b+=4; left-=4;
        if (count<3 || count>left/sizeof(GVtx)) return nullptr;
        left-=count*sizeof(GVtx);
        float prior[3]{};
        for (uint32_t j=0; j<count; ++j,a+=sizeof(GVtx),b+=sizeof(GVtx)) {
            // Copy out unaligned record data. Keep texture cells, colours,
            // tangent frames and matrix selectors independent of motion.
            GVtx va,vb;
            std::memcpy(&va,a,sizeof va);
            std::memcpy(&vb,b,sizeof vb);
            if (va.mtx[0]!=r || std::memcmp(a+offsetof(GVtx,bin),b+offsetof(GVtx,bin),
                                           sizeof(GVtx)-offsetof(GVtx,bin))) return nullptr;
            for (unsigned k=0; k<3; ++k) {
                if (!(std::fabs(va.pos[k])<1.e12f && std::fabs(vb.pos[k])<1.e12f &&
                      std::fabs(va.nrm[k])<1.e12f && std::fabs(vb.nrm[k])<1.e12f)) return nullptr;
                lo[k]=std::min(lo[k],vb.pos[k]); hi[k]=std::max(hi[k],vb.pos[k]);
                const float step=vb.pos[k]-va.pos[k];
                travel=std::max(travel,std::fabs(step));
                if (j) strain=std::max(strain,std::fabs(step-prior[k]));
                prior[k]=step;
            }
        }
    }
    const float size=std::max({hi[0]-lo[0],hi[1]-lo[1],hi[2]-lo[2]});
    if (left || !travel || travel>.5f*size || strain>.35f*size) return nullptr;
    const bool additive=smooth_additive();
    if (additive && (strain>1.e-5f*size || travel>.35f*size ||
        (!named && std::memcmp(fr_prev.xfs.data()+at,xf_real+4*r,48)))) return nullptr;
    static std::vector<uint8_t> tmp;
    if (!mid_vertices(old->vtx,cur.vtx,pieces,cur.vtx_len,tmp)) return nullptr;
    if (!mid_again) ++(additive ? smooth_stats.additive : smooth_stats.meshes);
    return tmp.data();
}
