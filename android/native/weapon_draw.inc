// Included in video.cpp. Sample the six local extrema of each named
// position group. No full mesh, texture, unrelated frame memory or GPU
// readback is needed to follow a point through both position palettes.
static bool weapon_finite(const float* x,unsigned n) {
    for(unsigned j=0;j<n;++j) if(!std::isfinite(x[j])) return false;
    return true;
}
static void weapon_lens(float* dest,const uint32_t* from) {
    std::memcpy(dest,from,16);
    if(fx(0x101A)<0) { dest[0]=-dest[0]; dest[1]=-dest[1]; }
    if(fx(0x101B)<0) { dest[2]=-dest[2]; dest[3]=-dest[3]; }
}
static void weapon_parts(const DrawRec& d,unsigned n,unsigned prim,const DrawState& state) {
    auto& rec=*tls_weapon::writer;
    if(!n || !(state.cmask&1) || prim>=0xa8 || !d.rows || d.rows==~0ull || !(d.rows&row_named)
       || !d.view || d.view!=rec.frame.views || !weapon_finite(state.vp,4)) return;
    if(rec.frame.parts>=1638) { ++rec.frame.skipped; return; }
    if(rec.generic>=200 && !d.actor && (row_tag[std::countr_zero(d.rows)]&3)==1) { ++rec.frame.skipped; return; }
    int slots[64];
    std::fill_n(slots,64,-1);
    tls_weapon::Part group[22];
    unsigned groups=0;
    const auto* p=d.vtx;
    size_t left=d.vtx_len;
    while(left) {
        uint32_t count;
        if(left<4) return;
        std::memcpy(&count,p,4); p+=4; left-=4;
        if(count>left/sizeof(GVtx)) return;
        left-=count*sizeof(GVtx);
        for(unsigned i=0;i<count;++i,p+=sizeof(GVtx)) {
            unsigned row=p[offsetof(GVtx,mtx)];
            if(row>61 || !row_tag[row] || ((row_named>>row)&7)!=7 || ((d.rows>>row)&7)!=7) continue;
            float x[3]; std::memcpy(x,p+offsetof(GVtx,pos),12);
            if(!weapon_finite(x,3)) continue;
            if(slots[row]<0) {
                if(groups>=22) { ++rec.frame.skipped; return; }
                unsigned src=rec.source[row];
                if(src!=tls_weapon::invalid && (rec.commands[src].tag!=row_tag[row] ||
                   rec.commands[src].view!=d.view || std::memcmp(rec.commands[src].matrix,xf+row*4,48)))
                    src=tls_weapon::invalid;
                slots[row]=int(groups);
                auto& part=group[groups++];
                part={};
                part.key=d.key; part.mesh=uint64_t(prim)+1;
                part.draw=uint32_t(&d-fr_cur.draws.data());
                part.owner=row_owner[row]; part.tag=row_tag[row]; part.row=row;
                part.view=d.view; part.load=src; part.vertices=n;
                part.material=uint32_t(map_src[0]);
                std::memcpy(part.raw,xf+4*row,48);
                std::memcpy(part.vp,state.vp,16);
                weapon_lens(part.lens,xf+0x1020);
                for(auto& pt:part.point) std::memcpy(pt,x,12);
            }
            auto& part=group[slots[row]];
            ++part.count;
            // Do not include joint names, palette offsets, or material in
            // the geometry signature. All can change within a single walk.
            for(unsigned axis=0;axis<3;++axis) {
                part.mesh=mix64(part.mesh,u32(x[axis]));
                auto* lo=part.point[2*axis];
                auto* hi=part.point[2*axis+1];
                if(x[axis]<lo[axis]) std::memcpy(lo,x,12);
                if(x[axis]>hi[axis]) std::memcpy(hi,x,12);
            }
        }
    }
    for(unsigned j=0;j<groups;++j) {
        auto& part=group[j];
        if(weapon_finite(part.raw,12) && weapon_finite(part.lens,4)) rec.append(part);
    }
}
// Part indices stay in submission order until publish. Never substitute a
// different piece or an unrelated draw if a pass disappeared on replay.
static void weapon_mid(const DrawRec& d,const uint32_t* pos,const uint32_t* lens) {
    auto& rec=*tls_weapon::writer;
    unsigned draw=uint32_t(&d-fr_cur.draws.data());
    while(rec.cursor<rec.frame.parts && rec.parts[rec.cursor].draw<draw) ++rec.cursor;
    for(unsigned k=rec.cursor;k<rec.frame.parts && rec.parts[k].draw==draw;++k) {
        auto& part=rec.parts[k];
        if(!(draw_rows&(1ull<<part.row)) || row_tag[part.row]!=part.tag || part.view!=view_idx) continue;
        if(!pos) {
            std::memcpy(part.pre,xf+4*part.row,48);
            continue;
        }
        std::memcpy(part.middle,pos+4*part.row,48);
        weapon_lens(part.mid_lens,lens);
        if(weapon_finite(part.pre,12) && weapon_finite(part.middle,12) && weapon_finite(part.mid_lens,4))
            part.flags=1u | (std::memcmp(part.pre,part.middle,48)?2u:0u);
        else {
            std::memset(part.pre,0,48); std::memset(part.middle,0,48); std::memset(part.mid_lens,0,16);
        }
    }
}
