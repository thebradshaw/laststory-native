// A shadow replay is a numerical slice of the midpoint pass. Inputs are
// gathered after the real frame is complete. No command buffers, vertex
// payloads, pointers, disc reads, texture data or pixels leave the renderer.
static uint32_t shadow_untracked;
static void shadow_observe(uint32_t* out,const DrawRec* d,uint8_t prim,uint32_t n,uint32_t pieces) {
    if (mid_again || !tls_shadow_capture::active()) return shadow_midpoint(out,d,prim,n,pieces);
    if (!d->shadow_slot || shadow_snapshot.count>=256) {
        ++shadow_untracked;
        return shadow_midpoint(out,d,prim,n,pieces);
    }
    const auto index=d->shadow_slot-1;
    shadow_snapshot.order[shadow_snapshot.count++]=index;
    auto& x=shadow_snapshot.draws[index];
    x.corrected=x.conflicts=0;
    x.named=row_named;
    x.vertices=n;
    x.pieces=pieces;
    std::memcpy(x.names,row_tag,sizeof x.names);
    std::memcpy(x.owners,row_owner,sizeof x.owners);
    std::memcpy(x.real,xf_real,sizeof x.real);
    const auto c=shadow_counts;
    const auto s=shadow_detail;
    shadow_midpoint(out,d,prim,n,pieces);
    std::memcpy(x.out,out,sizeof x.out);
    x.flags=(shadow_counts.owned!=c.owned) | ((shadow_counts.paired!=c.paired)<<1) |
        ((shadow_counts.blended!=c.blended)<<2) | ((shadow_detail.indexed!=s.indexed)<<3) |
        ((shadow_detail.proxies!=s.proxies)<<4) | ((shadow_detail.no_pose!=s.no_pose)<<5) |
        ((shadow_detail.no_joints!=s.no_joints)<<6) | ((shadow_detail.rejected_light!=s.rejected_light)<<7) |
        ((shadow_detail.no_anchor!=s.no_anchor)<<8) | ((shadow_detail.no_history!=s.no_history)<<9);
}
static void shadow_publish(uint64_t frame,bool had_mids,bool cut) {
    using namespace tls_shadow_capture;
    auto& snap=shadow_snapshot;
    unsigned missed=std::exchange(shadow_untracked,0u);
    if (!snap.count || !had_mids || cut) return;
    if (snap.overflow || views_prev.size()>256 || views_cur.size()>256 || shadow_passes.size()>4096) {
        ++file->header.skipped;
        return;
    }
    // Keep consecutive moving updates. Once full, thin idle ticks so that
    // stopping to reach the menu retains the run. Both endpoints are in
    // each packet even when an actor is stationary or its ID changed.
    bool moving=false, body=false, other=false;
    uint32_t owners[256], owner_count=0;
    for (const auto& a:shadow_parts) {
        if (!fr_cur.draws[a.draw].shadow_source) continue;
        if (std::find(owners,owners+owner_count,a.root.model)==owners+owner_count)
            owners[owner_count++]=a.root.model;
        if (moving) continue;
        const bool indexed=!(a.tags[0]&3);
        body|=indexed;
        for (auto& b:shadow_old) if (b.root.model==a.root.model) {
            float d2=0;
            for (int k=0;k<3;++k) {
                const float d=a.root.xyz[k]-b.root.xyz[k];
                d2+=d*d;
            }
            // Breathing and the wrist moving at rest can keep replacing a
            // whole bridge run while the player reaches the pause button.
            if (d2>1.e-4f && d2<400.f) {
                if (indexed) moving=true;
                else other=true;
            }
            break;
        }
    }
    if (!body && other) moving=true;
    if (!moving && file->header.written>=slots && frame%8) return;
    static Packet w;
    w.next=0;
    w.failed=false;
    w.wide(frame);
    w.word(missed);
    w.word(uint32_t(views_prev.size()));
    w.word(uint32_t(views_cur.size()));
    w.word(uint32_t(shadow_passes.size()));
    w.word(uint32_t(shadow_old.size()));
    w.word(uint32_t(shadow_parts.size()));
    w.word(snap.comparisons);
    w.word(snap.count);
    w.word(uint32_t(shadow_receiver_count()));
    w.bytes(shadow_receiver_words(),shadow_receiver_count()*4);
    w.bytes(views_prev.data(),views_prev.size()*48);
    w.bytes(views_cur.data(),views_cur.size()*48);
    for (const auto& pass:shadow_passes) { w.word(pass.dest); w.word(pass.sampled); }
    auto root=[&](const TlsRoot& r) { w.word(r.model); w.bytes(r.xyz,12); };
    auto parts=[&](const auto& list,const FrameRec& f) {
        for (const auto& a:list) {
            const auto& d=f.draws[a.draw];
            w.word(a.draw);
            w.word(a.pass);
            root(a.root);
            w.word(a.primitive|(d.kind<<8)|(d.shadow_source<<16));
            w.wide(d.key);
            w.wide(d.rows);
            w.wide(d.vtx_len);
            unsigned i=0;
            for (auto rows=d.rows;rows;) {
                const unsigned r=std::countr_zero(rows);
                w.word(a.tags[i++]);
                w.bytes(f.xfs.data()+a.draw*XI_WORDS+4*r,48);
                rows&=~(7ull<<r);
            }
        }
    };
    parts(shadow_old,fr_prev);
    parts(shadow_parts,fr_cur);
    w.bytes(snap.pairs,4*snap.comparisons);
    for (unsigned j=0;j<snap.count;++j) {
        const auto i=snap.order[j];
        const auto& x=snap.draws[i];
        w.word(i);
        w.word(x.flags);
        w.word(x.vertices);
        w.word(x.pieces);
        w.wide(x.named);
        w.wide(x.corrected);
        w.wide(x.conflicts);
        for (auto rows=fr_cur.draws[shadow_parts[i].draw].rows;rows;) {
            const unsigned r=std::countr_zero(rows);
            w.bytes(x.names+r,12);
            w.bytes(x.owners+r,12);
            w.bytes(x.real+4*r,48);
            w.bytes(x.out+4*r,48);
            if ((x.corrected>>r)&1) w.bytes(x.prior+4*r,48);
            rows&=~(7ull<<r);
        }
    }
    for (size_t i=0;i<shadow_parts.size();++i) w.word(unsigned(shadow_anchor_reason[i]));
    auto bone=[&](const TlsPose::Bone& b) {
        w.word(b.seen|(b.paired<<1)|(b.conflict<<2));
        w.bytes(b.last.data(),48);
        w.bytes(b.now.data(),48);
    };
    // Keep all matching tags, then use remaining space for extra camera
    // joints. This supports offline evaluation of alternative joint mappings.
    for (unsigned pass=0;pass<2;++pass) {
        const auto before=w.next;
        for (unsigned i=0;i<owner_count;++i) for (unsigned v=1;v<=views_cur.size();++v) {
            const auto key=tls_pose_key(owners[i],v);
            auto it=tls_poses.find(key);
            if (it==tls_poses.end() || !it->second.seen) continue;
            const TlsPose& p=it->second;
            w.wide(key);
            if (!pass) {
                w.word(p.indexed|(p.last_indexed<<1)|(p.conflict<<2)|(p.was_attached<<3));
                root(p.last); root(p.now); bone(p.single_rigid);
            }
            for (const auto& [tag,b]:p.bones) {
                if (!tag) continue;
                bool needed=false;
                for (const auto& a:shadow_parts) if (a.root.model==owners[i] &&
                    std::find(std::begin(a.tags),std::end(a.tags),tag)!=std::end(a.tags)) { needed=true; break; }
                if (needed!=bool(pass)) { w.word(tag); bone(b); }
                if (w.failed) break;
            }
            w.word(0);
        }
        w.wide(0);
        if (w.failed) {
            if (!pass) { ++file->header.skipped; return; }
            w.next=before; w.failed=false;
            w.wide(0);
            w.save(2|unsigned(moving));
            return;
        }
    }
    w.save(unsigned(moving));
}
