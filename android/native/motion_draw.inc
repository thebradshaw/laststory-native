// Included inside video.cpp. The ordinary matcher has already selected a
// pose. This independent check sees the position palette about to be used.
// No screen capture, GPU readback, GL query or per-vertex logging.
static TlsDrawMap<std::vector<uint32_t>> spatial_previous;
static std::vector<uint32_t> spatial_tags;
static TlsDrawMap<std::vector<uint32_t>> spatial_meshes;
static tls_guard::SharedDecisions spatial_shared;
static unsigned long long guard_checked, guard_flagged, guard_carried;

static void spatial_index(DrawRec& d, uint8_t primitive, uint32_t n, uint32_t pieces) {
    if (!d.rows || d.rows == ~0ull || primitive >= 0xa8 || !(d.kind & 8) || (d.kind & 1)) return;
    const unsigned first = std::countr_zero(d.rows);
    const bool multi = std::popcount(d.rows) > 3;
    // Include single-matrix parts of an indexed actor, mixed named and
    // unnamed skeletons and batches which have no owner metadata at all.
    if (!multi && !row_owner[first]) return;
    d.actor = multi ? d.owner : row_owner[first];
    // Include rigid attachments for measurement, without admitting
    // ordinary room transforms to the indexed joint policy.
    d.primitive = primitive;
    if(d.owner) {
        spatial_meshes[tls_pose_key(d.owner,d.view)].push_back(uint32_t(&d-fr_cur.draws.data()));
        d.tag_start=uint32_t(spatial_tags.size());
        d.vertices=n;
        for(auto rows=d.rows;rows;rows&=rows-1)
            spatial_tags.push_back(row_tag[std::countr_zero(rows)]);
    }
    uint64_t key = mix64(primitive, (uint64_t(d.actor)<<32) | d.view);
    key = mix64(key, (uint64_t(n)<<32) | pieces);
    d.spatial = mix64(key, d.kind & 0x19) | 1;
}

struct TlsSpatialGuard {
    using P = tls_guard::Point;
    struct Corner { P local, now, mid; uint32_t index, row; };
    struct Witness { Corner a{}, b{}; bool seam=false; };
    struct Camera {
        float prev[12], now[12], step[3]{};
        void transform(const uint32_t* from, bool old, float* out) const {
            float v[12];
            std::memcpy(v, from, 48);
            aff_mul(old ? prev : now, v, out);
            for (int i=0;i<3;++i) out[4*i+3] += old ? step[i] : -step[i];
        }
    };
    uint32_t* changed = nullptr;
    uint32_t saved[XI_POS];
    uint64_t restore = 0;

    // Compare the full geometry in submission order. Position indices may
    // have been reassigned. Do not let a recycled tag choose the old point.
    static bool correspond(const DrawRec& d,const DrawRec& prior,const Witness& w,
                           P& a, P& b, unsigned& r0, unsigned& r1) {
        if (d.actor!=prior.actor || d.view!=prior.view || d.primitive!=prior.primitive ||
            d.vtx_len!=prior.vtx_len || ((d.kind ^ prior.kind)&0x19)) return false;
        auto p=d.vtx, q=prior.vtx;
        size_t left=d.vtx_len;
        unsigned index=0;
        P translation{};
        bool small=true, translated=true;
        while (left) {
            if (left<4 || std::memcmp(p,q,4)) return false;
            uint32_t n;
            std::memcpy(&n,p,4);
            p+=4; q+=4; left-=4;
            if (n>left/sizeof(GVtx)) return false;
            left-=n*sizeof(GVtx);
            for(unsigned j=0; j<n; ++j,++index,p+=sizeof(GVtx),q+=sizeof(GVtx)) {
                P x,y;
                std::memcpy(&x,p+offsetof(GVtx,pos),12);
                std::memcpy(&y,q+offsetof(GVtx,pos),12);
                // Some CPU-animated meshes vary slightly even between two
                // otherwise equal draws. Require close agreement everywhere.
                const P delta=x-y;
                if (!index) translation=delta;
                small &= delta.norm2() <= 1.e-6f*(1.f+x.norm2());
                // A small uniform origin shift is harmless. Require an
                // unchanged shape across the entire draw in that case.
                translated &= translation.norm2() <= 1.e-4f &&
                              (delta-translation).norm2() <= 1.e-10f*(1.f+x.norm2());
                if (!small && !translated) return false;
                const unsigned r=q[offsetof(GVtx,mtx)];
                if (r>61 || ((prior.rows>>r)&7)!=7) return false;
                if (index==w.a.index) { a=y; r0=r; }
                if (index==w.b.index) { b=y; r1=r; }
            }
        }
        return true;
    }
    static bool previous(const DrawRec& d, const Camera& cam, const Witness& w, tls_guard::Sample& s) {
        const auto* list=spatial_previous.find(d.spatial);
        if (!list || list->second.size()>32) return false;
        bool found=false;
        for (auto i : list->second) {
            P a{},b{};
            unsigned r=0,t=0;
            if (!correspond(d,fr_prev.draws[i],w,a,b,r,t)) continue;
            const uint32_t* old=fr_prev.xfs.data()+size_t(i)*XI_WORDS;
            float m[12], q[12];
            cam.transform(old+4*r,true,m);
            cam.transform(old+4*t,true,q);
            const auto pa=tls_guard::apply(m,a), pb=tls_guard::apply(q,b);
            if (!(pa.z < -1.e-4f && std::isfinite(pa.norm2()+pb.norm2()))) return false;
            if (found) {
                s.flags |= tls_guard::Duplicate;
                const auto ref=tls_guard::apply(s.payload,tls_guard::unpack(s.payload+48));
                if ((pa-ref).norm2()>1.e-8f ||
                    (w.seam && (pb-tls_guard::unpack(s.payload+54)).norm2()>1.e-8f)) return false;
                continue;
            }
            std::memcpy(s.payload,m,48);
            std::memcpy(s.payload+92,old+4*r,48);
            tls_guard::pack(s.payload+48,a);
            tls_guard::pack(s.payload+54,pb);
            if (r!=w.a.row || (w.seam && t!=w.b.row)) s.flags|=tls_guard::Remapped;
            s.payload[108]=float(r);
            found=true;
        }
        return found;
    }

    // Most frames never enter here. A small piece may be submitted before
    // the larger mesh which exposes its bad transform. Look only at later
    // colour meshes in this same view sharing the exact indexed joint.
    // Predict the other verified joints in CPU scratch storage. No second
    // GX replay, GPU work, mutation of the live palette or trace samples.
    static void look_ahead(const tls_guard::Sample& point,const DrawState& state,
                           const uint32_t* lens, const uint32_t* raw) {
        const auto group=tls_poses.find(tls_pose_key(point.owner, point.view));
        if(group==tls_poses.end() || !view_ok) return;
        const TlsPose& model=group->second;
        if(!model.checked || model.snap || model.conflict) return;
        const auto* meshes=spatial_meshes.find(tls_pose_key(point.owner,point.view));
        if(!meshes) return;
        unsigned remaining=32768;
        for(uint32_t i : meshes->second) {
            if(i<=point.draw) continue;
            const DrawRec& d=fr_cur.draws[i];
            if(!d.spatial || d.owner!=point.owner || d.view!=point.view || !(d.kind&2)) continue;
            const auto* xf0=fr_cur.xfs.data()+i*XI_WORDS;
            const auto* from=fr_cur.xfs.data()+size_t(point.draw)*XI_WORDS;
            if(std::memcmp(xf0+XI_POS+XI_NRM,from+XI_POS+XI_NRM,XI_PRJ*4)) continue;
            uint32_t tags[64]{};
            unsigned t=d.tag_start;
            bool related=false;
            for(auto rows=d.rows; rows; rows&=rows-1) {
                const unsigned r=std::countr_zero(rows);
                tags[r]=spatial_tags[t++];
                if(tags[r]==point.tag && r<=61 && !std::memcmp(raw,xf0+4*r,48)) related=true;
            }
            if(!related) continue;
            if(d.vertices>remaining) break;
            remaining-=d.vertices;
            uint32_t predicted[XI_POS];
            bool valid=true;
            for(auto rows=d.rows;rows;) {
                const unsigned r=std::countr_zero(rows), tag=tags[r], at=4*r;
                if(r>61 || ((rows>>r)&7)!=7 || !tag || (tag&3)) { valid=false; break; }
                rows&=~(7ull<<r);
                const auto it=model.bones.find(tag);
                if(it==model.bones.end() || !it->second.seen || it->second.conflict ||
                   std::memcmp(it->second.now.data(),xf0+at,48)) { valid=false; break; }
                if(tag==point.tag) {
                    std::memcpy(predicted+at,point.payload+24,48);
                    continue;
                }
                float m[12], a[12], b[12], half[12], eye[12];
                std::memcpy(m,xf0+at,48);
                aff_mul(view_inv_cur,m,b);
                if(!it->second.paired) {
                    std::memcpy(half,b,48);
                    for(int j=0;j<3;++j) half[4*j+3]-=.5f*model.step[j];
                } else {
                    std::memcpy(m,it->second.last.data(),48);
                    aff_mul(view_inv_prev,m,a);
                    Mtx12 p,q,h;
                    std::memcpy(p.data(),a,48);
                    std::memcpy(q.data(),b,48);
                    if(mtx_halfway(p.data(),q.data(),h.data(),true,tag,model.step))
                        std::memcpy(half,h.data(),48);
                    else for(int j=0;j<12;++j) half[j]=between(a[j],b[j]);
                }
                aff_mul(view_half,half,eye);
                std::memcpy(predicted+at,eye,48);
            }
            if(!valid) continue;
            TlsSpatialGuard probe;
            probe.check(d,predicted,d.vertices,state,lens,tags,&point);
            if(spatial_shared.contains(point)) return;
        }
    }

    void check(const DrawRec& d,uint32_t* positions,uint32_t n,const DrawState& state,
               const uint32_t* lens, const uint32_t* names=row_tag,
               const tls_guard::Sample* probe=nullptr) {
        if (!d.spatial || !n || (!probe && d.rows!=draw_rows) || !(state.cmask&1) ||
            d.view!=view_idx || mid_t!=.5f || !(state.vp[2]>0 && state.vp[3]>0)) return;
        Camera cam;
        const bool rigid=(names[std::countr_zero(d.rows)]&3u)==2u;
        unsigned flags=(d.actor?tls_guard::Indexed:0u) | ((d.kind&2)?0u:tls_guard::Untagged) |
                       (kept_part?tls_guard::Kept:0u);
        if (view_ok) {
            aff_mul(view_half,view_inv_prev,cam.prev);
            aff_mul(view_half,view_inv_cur,cam.now);
            if (d.actor) {
                auto it=tls_poses.find(tls_pose_key(d.actor,d.view));
                if (it!=tls_poses.end() && it->second.checked) {
                    const auto& model=it->second;
                    if (model.snap) return;
                    for (int j=0;j<3;++j) {
                        const float* a=view_half+4*j;
                        cam.step[j]=.5f*(a[0]*model.step[0]+a[1]*model.step[1]+a[2]*model.step[2]);
                    }
                    flags|=tls_guard::Anchored;
                }
            }
        } else if(cam_ok) {
            std::memcpy(cam.now,cam_half,48);
            aff_mul(cam_half,cam_inv,cam.prev);
        } else {
            static const float eye[]={1,0,0,0,0,1,0,0,0,0,1,0};
            std::memcpy(cam.now,eye,48); std::memcpy(cam.prev,eye,48);
            flags|=tls_guard::NoCamera;
        }
        if(rigid) {
            if(!(flags & tls_guard::Anchored)) return;
            flags |= tls_guard::Rigid;
        }
        const uint32_t* current=fr_cur.xfs.data()+size_t(&d-fr_cur.draws.data())*XI_WORDS;
        float carry[XI_POS], proposal[XI_POS];
        uint64_t valid=0;
        for(auto rows=d.rows;rows;) {
            const unsigned r=std::countr_zero(rows);
            if (r>61 || ((rows>>r)&7)!=7) return;
            cam.transform(current+4*r,false,carry+4*r);
            std::memcpy(proposal+4*r,positions+4*r,48);
            for(int k=0;k<12;++k) if(!std::isfinite(carry[4*r+k])) return;
            valid|=1ull<<r;
            rows&=~(7ull<<r);
        }
        // Rank displacements in eye space. Normally there is no need to
        // search previous meshes. Never connect strips across a count word.
        Witness motion{},stretch{};
        float far2=-1, strain2=0;
        auto p=d.vtx;
        size_t left=d.vtx_len;
        unsigned ix=0;
        while(left) {
            uint32_t count;
            if(left<4) return;
            std::memcpy(&count,p,4); p+=4; left-=4;
            if(count>left/sizeof(GVtx))return;
            left-=count*sizeof(GVtx);
            Corner last{},first{},penultimate{};
            for(unsigned j=0;j<count;++j,++ix,p+=sizeof(GVtx)) {
                unsigned r=p[offsetof(GVtx,mtx)];
                if (r>61 || !(valid&(1ull<<r))) return;
                P x;
                std::memcpy(&x,p+offsetof(GVtx,pos),12);
                Corner c{x,tls_guard::apply(carry+4*r,x),tls_guard::apply(proposal+4*r,x),ix,r};
                if (!(c.now.z < -1.e-4f && c.mid.z < -1.e-4f)) return;
                const float z2=c.now.z*c.now.z;
                const float diff=(c.mid-c.now).norm2();
                if (diff>far2*z2) { motion.a=c; motion.b=c; far2=diff/z2; }
                auto edge=[&](const Corner& other) {
                    if (r==other.row) return;
                    const float pull=(other.mid-c.mid).norm2()-3.5f*(other.now-c.now).norm2();
                    if (pull>strain2*z2) {
                        strain2=pull/z2;
                        bool main=diff >= (other.mid-other.now).norm2();
                        stretch={main?c:other,main?other:c,true};
                    }
                };
                if (!j || (d.primitive==0x90 && j%3==0) || (d.primitive<0x90 && j%4==0)) first=c;
                else {
                    edge(last);
                    if(d.primitive==0x98 && j>1) edge(penultimate);
                    else if(first.index!=last.index && (d.primitive==0xa0 || d.primitive==0x90 ||
                            (d.primitive<0x90 && j%4==3))) edge(first);
                }
                penultimate=last; last=c;
            }
        }
        if(ix!=n || !(far2>=0 && std::isfinite(far2))) return;
        const bool log=tls_motion_log::active() && !mid_again;
        const float fy=std::abs(f32(lens[2]));
        const bool check_old=std::max(far2,strain2)*fy*fy > .0004f;
        if(!log && !check_old) return;
        const auto measure=[&](const Witness& w,tls_guard::Sample& s) {
            const auto& c=w.a;
            s.frame=cnt.frames; s.key=d.key; s.draw=uint32_t(&d-fr_cur.draws.data());
            s.owner=d.actor; s.view=d.view; s.tag=names[c.row]; s.row=c.row; s.vertex=c.index;
            s.flags=flags|(w.seam?tls_guard::Seam:0u); s.count=n;
            s.width=state.vp[2]; s.height=state.vp[3];
            auto* v=s.payload;
            if(check_old && previous(d,cam,w,s)) s.flags|=tls_guard::Previous;
            std::memcpy(v+12,carry+4*c.row,48);
            std::memcpy(v+24,proposal+4*c.row,48);
            tls_guard::pack(v+51,c.local);
            tls_guard::pack(v+57,w.b.now);
            tls_guard::pack(v+60,w.b.mid);
            std::memcpy(v+66,lens,16);
            auto decision=tls_guard::evaluate(s);
            s.score=decision.score; s.limit=decision.limit;
        };
        tls_guard::Sample pick{};
        measure(motion,pick);
        if(stretch.seam && check_old) {
            tls_guard::Sample other{};
            measure(stretch,other);
            if(other.score-other.limit > pick.score-pick.limit) pick=other;
        }
        const bool suspect=pick.score>pick.limit;
        // Require one camera or a real matched pose. With no reference
        // view, only a torn seam is safe to repair. Never change the real
        // frame or the shared palette used by a subsequent material.
        const bool direct=suspect && (!(flags&tls_guard::NoCamera) || (pick.flags&tls_guard::Seam));
        if (probe) {
            if (direct && (pick.flags&tls_guard::Seam) && pick.tag==probe->tag &&
                !std::memcmp(pick.payload+12,probe->payload+12,96))
                spatial_shared.add(pick);
            return;
        }
        bool shared=false;
        if(direct) spatial_shared.add(pick);
        else if(check_old && tls_guard::SharedDecisions::eligible(pick)) {
            shared=spatial_shared.contains(pick);
            // Limit extra work to large unexplained displacement. A
            // supported earlier pose always takes precedence.
            if(!shared && pick.score > .0375f*pick.height) {
                look_ahead(pick,state,lens,current+4*pick.row);
                shared=spatial_shared.contains(pick);
            }
        }
        const bool repair=direct || shared;
        if (repair) {
            changed=positions;
            std::memcpy(saved,positions,sizeof saved);
            restore=row_prev_ok;
            row_prev_ok&=~(shared ? 7ull<<pick.row : draw_rows);
            for (auto rows=shared ? (1ull<<pick.row) : valid;rows;rows&=rows-1) {
                const unsigned offset=4*std::countr_zero(rows);
                std::memcpy(positions+offset,carry+offset,48);
            }
        }
        if (!mid_again) {
            ++guard_checked;
            if(suspect) ++guard_flagged;
            if(repair) ++guard_carried;
        }
        if(log) {
            if (suspect) pick.flags|=tls_guard::Suspect;
            if (repair) pick.flags|=tls_guard::Repaired;
            if (shared) pick.flags|=tls_guard::Shared;
            auto* v=pick.payload;
            std::memcpy(v+36,positions+4*pick.row,48);
            std::memcpy(v+63,v+(direct?57:60),12);
            std::memcpy(v+70,state.vp,16);
            std::memcpy(v+74,cam.step,12);
            std::memcpy(v+80,current+4*pick.row,48);
            for(int j=0;j<4;++j) v[104+j]=float(state.sc[j]);
            v[109]=float(d.primitive); v[110]=float(d.kind); v[111]=float(mid_t);
            tls_motion_log::submit(pick);
        }
    }
    ~TlsSpatialGuard() {
        if (changed) {
            std::memcpy(changed,saved,sizeof saved);
            row_prev_ok=restore;
        }
    }
};
