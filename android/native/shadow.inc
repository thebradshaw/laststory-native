// The real frame is complete by the time its midpoint is replayed. Identify
// orthographic draws whose EFB copy reaches a perspective material. Follow
// intermediate filters, preserving which write each read saw when the game
// recycles a texture address. No extra render pass or pixel readback.
struct TlsShadowPass {
    uint32_t dest;
    size_t first, end, input, limit;
    bool sampled = false, models = false;
};
static std::vector<TlsShadowPass> shadow_passes;
static std::vector<size_t> shadow_inputs;
static size_t shadow_first, shadow_input;
static struct { unsigned long long offscreen, owned, paired, blended; } shadow_counts;

// Some simplified meshes are submitted only to the light. Keep the minimum
// identity needed to pair those draws. Positions and vertices already live
// in fr_cur / fr_prev. Never index across an empty real frame.
struct ShadowPart {
    uint32_t draw, pass;
    TlsRoot root;
    uint32_t tags[21]{};
    uint8_t primitive;
};
struct ShadowLightPair {
    bool tried{}, valid{}, body_ok{};
    uint32_t single{}, checked_body{};
    size_t view{}, old_pass{};
    float before[12]{}, now[12]{};
};
static std::vector<ShadowPart> shadow_parts, shadow_old;
static std::vector<ShadowLightPair> shadow_lights;
static TlsRoot shadow_root[64];
// Cap fresh local geometry comparisons across the whole update. Static
// display lists normally share the same vertex pointer and cost no bytes.
static constexpr size_t shadow_limit=4u<<20;
static size_t shadow_budget=shadow_limit;
// Upper bound on camera-bone / caster-row comparisons across all passes.
static constexpr unsigned shadow_witness_limit=32768;
static unsigned shadow_witness_budget=shadow_witness_limit;
static struct {
    unsigned long long indexed, proxies, no_pose, no_joints, rejected_light,
                       no_anchor, no_history, receivers;
} shadow_detail;

#include "shadow_observation.inc"

static void shadow_record(DrawRec& d, uint8_t primitive) {
    if (!d.rows || d.rows==~0ull || !(d.kind&2) || primitive>=0xa8 || shadow_parts.size()>=256) return;
    const auto& root=shadow_root[std::countr_zero(d.rows)];
    if (!root.model) return;
    ShadowPart part{uint32_t(fr_cur.draws.size()-1),uint32_t(shadow_passes.size()),root,{},primitive};
    unsigned slot=0;
    for (uint64_t rows=d.rows; rows;) {
        const unsigned r=std::countr_zero(rows);
        if (r>61 || (rows>>r&7)!=7 || shadow_root[r]!=root || !row_tag[r]) return;
        for (unsigned k=r; k<r+3; ++k)
            if (row_owner[k]!=root.model || row_tag[k]!=row_tag[r]) return;
        part.tags[slot++]=row_tag[r];
        rows &= ~(7ull<<r);
    }
    shadow_anchor_reason[shadow_parts.size()]=Anchor::none;
    shadow_parts.push_back(part);
    d.shadow_slot=uint32_t(shadow_parts.size());
}

static void shadow_reset() {
    shadow_budget=shadow_limit;
    shadow_witness_budget=shadow_witness_limit;
    shadow_old.swap(shadow_parts);
    shadow_parts.clear();
    shadow_lights.clear();
    std::fill_n(shadow_root,64,TlsRoot{});
    shadow_passes.clear();
    shadow_inputs.clear();
    shadow_first = shadow_input = 0;
}
static void shadow_copy(uint32_t dest, bool screen) {
    if (!screen) {
        // Compute provenance in write order. A filter can feed multiple
        // later writes, even after one of those has already been sampled.
        bool models=!shadow_parts.empty() && shadow_parts.back().draw>=shadow_first;
        for (size_t i=shadow_input; i<shadow_inputs.size() && !models; ++i)
            models=shadow_passes[shadow_inputs[i]].models;
        shadow_passes.push_back({dest, shadow_first, fr_cur.draws.size(), shadow_input,
                                 shadow_inputs.size(), false, models});
    }
    shadow_first = fr_cur.draws.size();
    shadow_input = shadow_inputs.size();
}
static bool shadow_sample(uint32_t dest, bool perspective) {
    size_t i = shadow_passes.size();
    while (i && shadow_passes[i-1].dest != dest) --i;
    if (!i) return false;
    const size_t target=--i;
    if (!perspective) {
        if (shadow_input == shadow_inputs.size() || shadow_inputs.back() != i)
            shadow_inputs.push_back(i);
        return false;
    }
    if (shadow_passes[i].sampled) return shadow_passes[i].models;
    // Reuse the tail as a temporary work list. Edges always point backwards.
    const size_t start = shadow_inputs.size();
    shadow_inputs.push_back(i);
    while (shadow_inputs.size() > start) {
        auto& p = shadow_passes[shadow_inputs.back()];
        shadow_inputs.pop_back();
        if (p.sampled) continue;
        p.sampled = true;
        for (size_t j=p.first; j<p.end; ++j) {
            auto& d = fr_cur.draws[j];
            if (d.kind & 1) d.shadow_source = true;
        }
        for (size_t j=p.input; j<p.limit; ++j) {
            const size_t source = shadow_inputs[j];
            if (!shadow_passes[source].sampled) shadow_inputs.push_back(source);
        }
    }
    return shadow_passes[target].models;
}

// Require an unambiguous occurrence in the preceding real frame, including
// every active joint and the local position stream. A recycled map address
// or a draw number alone says nothing about which actor wrote the map.
static const ShadowPart* shadow_history(const ShadowPart& a) {
    const auto& d=fr_cur.draws[a.draw];
    const ShadowPart* found=nullptr;
    for (const auto& b:shadow_old) {
        if (b.root.model!=a.root.model || b.primitive!=a.primitive ||
            std::memcmp(a.tags,b.tags,sizeof a.tags)) continue;
        const auto& prev=fr_prev.draws[b.draw];
        if (!prev.shadow_source || prev.rows!=d.rows || prev.vtx_len!=d.vtx_len ||
            prev.kind!=d.kind || prev.key!=d.key) continue;
        bool exhausted=false;
        if (!shadow_geometry(a,b,exhausted)) {
            if (exhausted) return nullptr;
            continue;
        }
        if (found) return nullptr;
        found=&b;
    }
    return found;
}
static bool shadow_basis(float* light, const uint32_t* caster, const Mtx12& camera,
                         const float* eye) {
    float w[12],b[12],inv[12],s[12];
    std::memcpy(b,camera.data(),48);
    std::memcpy(s,caster,48);
    aff_mul(eye,b,w);
    if (!aff_inv(w,inv)) return false;
    aff_mul(s,inv,light);
    for(int j=0;j<12;++j) if (!(std::fabs(light[j])<1.e7f)) return false;
    for(int i=0;i<3;++i) for(int j=i;j<3;++j) {
        float dot=0;
        for(int k=0;k<3;++k) dot+=light[4*i+k]*light[4*j+k];
        if (!(std::fabs(dot-(i==j ? 1.f : 0.f))<.002f)) return false;
    }
    return true;
}
// Solve S = L * W separately on each tick. Independent rigid attachments
// must agree at BOTH endpoints. This is lazy and cached per offscreen pass,
// so the body can precede the anchors, including before the first VC_VIEW.
static void shadow_solve(ShadowLightPair& l, const ShadowPart& target, const ShadowPart& old) {
    l.tried=true;
    l.old_pass=old.pass;
    if (views_cur.empty() || views_cur.size()!=views_prev.size() || views_cur.size()>32) return;
    unsigned first=0;
    bool independent=false;
    for (const auto& a:shadow_parts) {
        if (a.pass!=target.pass || (a.tags[0]&3)!=2 || fr_cur.draws[a.draw].rows!=7) continue;
        const auto* b=shadow_history(a);
        if (!b) { shadow_note(a,Anchor::history); continue; }
        if (b->pass!=old.pass) { shadow_note(a,Anchor::pass); continue; }
        const TlsPose* pose=nullptr;
        size_t view=0;
        for (size_t v=0;v<views_cur.size();++v) {
            auto it=tls_poses.find(tls_pose_key(a.root.model,v+1));
            if (it==tls_poses.end() || !it->second.seen) continue;
            if (pose) { pose=nullptr; break; }
            pose=&it->second; view=v;
        }
        if (!pose) { shadow_note(a,Anchor::camera); continue; }
        if (pose->last!=b->root || pose->now!=a.root) { shadow_note(a,Anchor::root); continue; }
        float e0[12],e1[12],h[12],step[3];
        if (!view_pair(view,e0,e1,h)) { shadow_note(a,Anchor::view); continue; }
        if (!pose->attachment_valid(e0,e1)) { shadow_note(a,Anchor::attachment); continue; }
        if (pose->jump(views_prev[view].data(),views_cur[view].data(),step)) { shadow_note(a,Anchor::jump); continue; }
        auto it=pose->bones.find(a.tags[0]);
        if (it==pose->bones.end() || !it->second.seen || it->second.conflict) { shadow_note(a,Anchor::tag); continue; }
        float prev[12],cur[12];
        if (!shadow_basis(prev,fr_prev.xfs.data()+b->draw*XI_WORDS,pose->single_rigid.last,e0) ||
            !shadow_basis(cur,fr_cur.xfs.data()+a.draw*XI_WORDS,pose->single_rigid.now,e1)) { shadow_note(a,Anchor::basis); continue; }
        if (!first) {
            shadow_note(a,Anchor::first);
            first=a.root.model;
            l.view=view;
            std::memcpy(l.before,prev,48); std::memcpy(l.now,cur,48);
        } else {
            if (l.view!=view) { shadow_note(a,Anchor::different_view); return; }
            for(int k=0;k<12;++k) {
                const float eps=k%4==3 ? .01f+16*tls_position_noise(std::max(std::fabs(prev[k]),std::fabs(cur[k]))) : .002f;
                if (std::fabs(l.before[k]-prev[k])>eps || std::fabs(l.now[k]-cur[k])>eps) { shadow_note(a,Anchor::disagreement); return; }
            }
            shadow_note(a,Anchor::agree);
            independent |= first!=a.root.model;
        }
    }
    l.valid=independent;
    // Set this only after checking the entire pass. A conflicting light
    // above must veto recovery even if one earlier reference looked sound.
    if (!independent) l.single=first;
}

// A light pass can contain just one rigid owner. Four material draws of
// its sword still provide one reference. For a second owner, verify two
// distinct transforms in the body's own camera palette on BOTH ticks.
// Simplified shadow skins can reuse the same names for unrelated joints.
// The camera matrices below are witnesses only. Never transfer their
// animation to the caster or use them to replace a missing body history.
static bool shadow_body_witness(const ShadowPart& a,const ShadowPart& b,
                                const TlsPose& pose,const float* from0,const float* from1) {
    const auto& d=fr_cur.draws[a.draw];
    if (std::popcount(d.rows)<6 || !d.shadow_source) return false;
    const uint32_t* src0=fr_prev.xfs.data()+size_t(b.draw)*XI_WORDS;
    const uint32_t* src1=fr_cur.xfs.data()+size_t(a.draw)*XI_WORDS;
    unsigned row[21],n=0;
    for (auto mask=d.rows;mask;) {
        const auto r=std::countr_zero(mask);
        if (!(a.tags[n]&3)) row[n++]=r;
        else return false;
        mask&=~(7ull<<r);
    }
    if (n<2 || pose.bones.size()>shadow_witness_budget/n) return false;
    shadow_witness_budget-=unsigned(pose.bones.size())*n;
    auto matches=[](const float* expected,const uint32_t* actual) {
        if (!(std::fabs(expected[3]-f32(actual[3]))<.002f)) return false;
        for (unsigned i=0;i<12;++i)
            if (!(std::fabs(expected[i]-f32(actual[i]))<.002f)) return false;
        return true;
    };
    // A bone can have multiple names in the camera palette. Collapse
    // bit-identical aliases. Discard a row with two different candidates.
    const TlsPose::Bone* hit[21]{};
    bool ambiguous[21]{};
    for (const auto& [tag,bone]:pose.bones) {
        if (!bone.seen || !bone.paired || bone.conflict) continue;
        float c[12],s1[12],s0[12];
        std::memcpy(c,bone.now.data(),48);
        aff_mul(from1,c,s1);
        bool have_old=false;
        for (unsigned i=0;i<n;++i) {
            const unsigned at=row[i]*4;
            if (ambiguous[i] || !matches(s1,src1+at)) continue;
            if (!have_old) {
                std::memcpy(c,bone.last.data(),48);
                aff_mul(from0,c,s0);
                have_old=true;
            }
            if (!matches(s0,src0+at)) continue;
            if (hit[i] && (hit[i]->now!=bone.now || hit[i]->last!=bone.last)) ambiguous[i]=true;
            hit[i]=&bone;
        }
    }
    auto different=[](const Mtx12& x,const Mtx12& y) {
        for (unsigned j=0;j<12;++j) if (std::fabs(f32(x[j])-f32(y[j]))>.01f) return true;
        return false;
    };
    for (unsigned i=0;i<n;++i) if (hit[i] && !ambiguous[i])
        for (unsigned j=0;j<i;++j) if (hit[j] && !ambiguous[j] &&
            different(hit[i]->last,hit[j]->last) && different(hit[i]->now,hit[j]->now)) return true;
    return false;
}

static bool shadow_verify_body(ShadowLightPair& l,const ShadowPart& a,const ShadowPart& b) {
    if (!l.single || l.single==a.root.model || (a.tags[0]&3)) return false;
    const auto it=tls_poses.find(tls_pose_key(a.root.model,l.view+1));
    if (it==tls_poses.end()) return false;
    const auto& p=it->second;
    if (!p.seen || p.conflict || !p.indexed || !p.last_indexed || p.now!=a.root || p.last!=b.root) return false;
    // shadow_midpoint already rejects an owner seen from two views.
    // Keep this decision local to this body and this pair of map writes.
    if (l.checked_body==a.root.model) return l.body_ok;
    l.checked_body=a.root.model;
    l.body_ok=false;
    float e0[12],e1[12],from0[12],from1[12],step[3];
    if (p.jump(views_prev[l.view].data(),views_cur[l.view].data(),step) ||
        !aff_inv(views_prev[l.view].data(),e0) || !aff_inv(views_cur[l.view].data(),e1)) return false;
    aff_mul(l.before,e0,from0); aff_mul(l.now,e1,from1);
    l.body_ok=shadow_body_witness(a,b,p,from0,from1);
    // A leg or cloth draw can precede the matching upper body. Require
    // unique geometry history for any sibling used to establish the light.
    if (!l.body_ok) for (const auto& s:shadow_parts) {
        if (&s==&a || s.pass!=a.pass || s.root!=a.root || (s.tags[0]&3) ||
            !fr_cur.draws[s.draw].shadow_source || std::popcount(fr_cur.draws[s.draw].rows)<6) continue;
        const auto* h=shadow_history(s);
        if (h && h->pass==b.pass && h->root==b.root && shadow_body_witness(s,*h,p,from0,from1)) {
            l.body_ok=true;
            break;
        }
    }
    return l.body_ok;
}

// Reconstruct each joint from the shadow model's own adjacent draws. The
// attachments establish the two light coordinate systems only. Do not give
// the body the movement of a weapon or average different lights together.
static void shadow_proxy(uint32_t* out,const DrawRec* d,bool paired=false) {
    if (!tls_smooth49 || !d || !d->shadow_slot || d->shadow_slot>shadow_parts.size()) return;
    const auto& a=shadow_parts[d->shadow_slot-1];
    if (a.pass>=shadow_passes.size() || !shadow_passes[a.pass].sampled) return;
    const auto* b=shadow_history(a);
    if (!b) { ++shadow_detail.no_history; return; }
    if (shadow_lights.size()<shadow_passes.size()) shadow_lights.resize(shadow_passes.size());
    auto& light=shadow_lights[a.pass];
    if (!light.tried) shadow_solve(light,a,*b);
    if (light.old_pass!=b->pass || (!light.valid && !shadow_verify_body(light,a,*b))) {
        ++shadow_detail.no_anchor;
        return;
    }
    TlsPose pose;
    pose.last=b->root; pose.now=a.root;
    float step[3],inv0[12],inv1[12];
    if (pose.jump(views_prev[light.view].data(),views_cur[light.view].data(),step) ||
        !aff_inv(light.before,inv0) || !aff_inv(light.now,inv1)) return;
    const auto* old=fr_prev.xfs.data()+b->draw*XI_WORDS;
    uint32_t pending[XI_POS];
    unsigned n=0;
    bool moved=false;
    for (uint64_t rows=d->rows;rows;) {
        const unsigned r=std::countr_zero(rows);
        const uint32_t tag=a.tags[n++];
        if (row_tag[r]!=tag || row_owner[r]!=a.root.model) return;
        float prev[12],cur[12],p[12],q[12];
        std::memcpy(prev,old+4*r,48); std::memcpy(cur,xf_real+4*r,48);
        aff_mul(inv0,prev,p); aff_mul(inv1,cur,q);
        Mtx12 u,v,h;
        std::memcpy(u.data(),p,48); std::memcpy(v.data(),q,48);
        if (!mtx_halfway(u.data(),v.data(),h.data(),true,tag&~3u,step)) return;
        for (int i=0;i<12;i+=4) for(int j=0;j<4;++j) {
            float x=cur[i+j];
            for(int k=0;k<3;++k) x+=light.now[i+k]*(f32(h[4*k+j])-q[4*k+j]);
            if (!(std::fabs(x)<1.e7f)) return;
            moved |= std::fabs(x-cur[i+j])>1.e-6f;
            pending[4*r+i+j]=u32(x);
        }
        rows&=~(7ull<<r);
    }
    if (!moved) return;
    for (auto rows=d->rows;rows;rows&=rows-1) {
        const unsigned at=4*std::countr_zero(rows);
        std::memcpy(out+at,pending+at,16);
    }
    if (!mid_again) {
        ++shadow_detail.proxies;
        if (!paired) ++shadow_counts.paired;
        ++shadow_counts.blended;
    }
}

// The ground projects using the current tick's light. Apply the same
// world-space pose change as the camera draw, in that light's basis.
// Never average the light matrices or write to the live XF palette.
static void shadow_midpoint(uint32_t* out, const DrawRec* caster=nullptr, uint8_t primitive=0,
                            uint32_t vertices=0, uint32_t pieces=0) {
    if (!mid_again) ++shadow_counts.offscreen;
    if (!draw_rows || draw_rows == ~0ull || (draw_rows & ~row_named)) return;
    const uint32_t owner = row_owner[std::countr_zero(draw_rows)];
    if (!owner) return;
    if (!mid_again) ++shadow_counts.owned;
    // Casters may precede the first camera command. Use the completed
    // real pass, rejecting models seen in more than one camera.
    const TlsPose* pose = nullptr;
    size_t view = 0;
    for (size_t k=0; k<views_cur.size(); ++k) {
        auto it = tls_poses.find(tls_pose_key(owner, k+1));
        if (it == tls_poses.end() || !it->second.seen) continue;
        if (pose) return;
        pose = &it->second;
        view = k;
    }
    if (!pose) {
        if (!mid_again) ++shadow_detail.no_pose;
        return shadow_proxy(out,caster);
    }
    if (pose->conflict || pose->last.model != owner || pose->now.model != owner) return;
    auto missing_joint=[&] {
        if (!mid_again) ++shadow_detail.no_joints;
        shadow_proxy(out,caster);
    };
    const bool rigid = tls_smooth49 && draw_rows==7 && (row_tag[0]&3)==2;
    if (!rigid && (!pose->indexed || !pose->last_indexed)) return missing_joint();
    float eye0[12], eye1[12], vh[12], step[3];
    if (!view_pair(view, eye0, eye1, vh) ||
        pose->jump(views_prev[view].data(), views_cur[view].data(), step)) return;
    // A rigid attachment may alternate shape names. Require a common
    // transform across all passes and a consistent pivot at both endpoints.
    if (rigid && !pose->attachment_valid(eye0,eye1)) return missing_joint();
    struct Joint { unsigned row; const TlsPose::Bone* bone; };
    Joint joints[64/3];
    unsigned count = 0;
    for (uint64_t rows = draw_rows; rows;) {
        const unsigned r = std::countr_zero(rows);
        const uint32_t tag = row_tag[r];
        if (r > 61 || ((rows >> r) & 7) != 7 || !tag || (!rigid && (tag & 3))) return;
        for (unsigned i=r; i<r+3; ++i)
            if (row_tag[i] != tag || row_owner[i] != owner) return;
        auto it = pose->bones.find(tag);
        if (it == pose->bones.end() || !it->second.seen) return missing_joint();
        if (it->second.conflict) return;
        const auto& bone = rigid ? pose->single_rigid : it->second;
        if (bone.conflict) return;
        if (!bone.paired || !bone.seen) return missing_joint();
        joints[count++] = {r, &bone};
        rows &= ~(7ull << r);
    }
    if (!mid_again) ++shadow_counts.paired;
    uint32_t result[XI_POS];
    const uint32_t* prior=nullptr;
    uint64_t unsupported=0, conflicts=0;
    if (tls_smooth49 && caster && count>1 && vertices && pieces) {
#ifdef TLS_SHADOW_REPLAY
        const auto& obs=shadow_snapshot.draws[caster->shadow_slot-1];
        unsupported=obs.corrected; conflicts=obs.conflicts;
        if (unsupported) prior=obs.prior;
#else
        DrawRec mesh=*caster;
        mesh.primitive=primitive;
        mesh.owner=owner;
        mesh.view=uint32_t(view+1);
        mesh.skin_key=tls_skin_key(mesh,vertices,pieces);
        // Scratch contains just the draw's active rows. Overwrite all
        // of them with light-space results before publishing the palette.
        for (unsigned i=0;i<count;++i)
            std::memcpy(result+4*joints[i].row,joints[i].bone->last.data(),48);
        if (tls_skin_history(mesh,result,prior,unsupported,conflicts)) {
            // Confirm this caster is drawn by the same joints this tick.
            // Lower-detail or differently slotted casters retain 0.48's
            // verified tag pairing instead of borrowing another mesh.
            bool match=false;
            const auto* list=spatial_meshes.find(tls_pose_key(owner,mesh.view));
            if (list && list->second.size()<=256) for (uint32_t index:list->second) {
                const DrawRec& d=fr_cur.draws[index];
                if (d.skin_key!=mesh.skin_key || d.rows!=draw_rows || d.vtx_len!=mesh.vtx_len ||
                    d.primitive!=primitive || !(d.kind&2)) continue;
                const uint32_t* actual=fr_cur.xfs.data()+size_t(index)*XI_WORDS;
                bool same=true;
                for (unsigned i=0;i<count && same;++i) {
                    const auto r=joints[i].row;
                    same=spatial_tags[d.tag_start+3*i]==row_tag[r] &&
                        !std::memcmp(actual+4*r,joints[i].bone->now.data(),48);
                }
                if (same && tls_same_skin(d,mesh)) { match=true; break; }
            }
            if (!match) unsupported=0;
        } else unsupported=0;
        if (unsupported && caster->shadow_slot && tls_shadow_capture::active()) {
            auto& obs=shadow_snapshot.draws[caster->shadow_slot-1];
            obs.corrected=unsupported;
            obs.conflicts=conflicts;
            std::memcpy(obs.prior,prior,XI_POS*4);
        }
#endif
    }
    auto bad_light=[&] {
        if (!mid_again) ++shadow_detail.rejected_light;
        // A simplified skin can reuse names yet differ geometrically
        // from the camera model. Ignore that evidence entirely here.
        // Recovery requires independent, verified light-space evidence.
        if (!rigid) shadow_proxy(out,caster,true);
    };
    float light[12];
    bool moving = false;
    for (unsigned i=0; i<count; ++i) {
        const auto& bone = *joints[i].bone;
        const unsigned r = joints[i].row, at = 4*r;
        const bool corrected=(unsupported>>r)&1;
        const bool carry=corrected && ((conflicts>>r)&1);
        float prev[12], cur[12], caster[12], a[12], b[12];
        for (int j=0; j<12; ++j) {
            prev[j] = f32(corrected ? prior[at+j] : bone.last[j]);
            cur[j] = f32(bone.now[j]);
            caster[j] = f32(xf_real[at+j]);
        }
        aff_mul(eye0, prev, a);
        aff_mul(eye1, cur, b);
        float mag = 1.f;
        for (int j=0; j<12; ++j) {
            if (!(std::fabs(a[j]) < 1.e30f && std::fabs(b[j]) < 1.e30f && std::fabs(caster[j]) < 1.e30f)) return;
            mag = std::max(mag, std::fabs(b[j]));
        }
        if (!i) {
            // S1 = L1 * W1. A view must preserve lengths and angles.
            float inv[12];
            if (!aff_inv(b, inv)) return bad_light();
            aff_mul(caster, inv, light);
            for (int u=0; u<3; ++u) for (int v=u; v<3; ++v) {
                float dot = 0;
                for (int k=0; k<3; ++k) dot += light[4*u+k]*light[4*v+k];
                if (!(std::fabs(dot - (u==v ? 1.f : 0.f)) < .002f)) return bad_light();
            }
        }
        // All joints must predict the same light. Reject the entire draw
        // on a mismatch, including stale rows left by another model.
        float predicted[12];
        aff_mul(light, b, predicted);
        for (int j=0; j<12; ++j) {
            const float eps = j%4 == 3 ? .002f + 16.f*tls_position_noise(mag) : .002f;
            if (!(std::fabs(predicted[j]-caster[j]) < eps)) return bad_light();
        }
        if (!carry && tls_world_still(a, b, mag)) {
            std::memcpy(result+at, xf_real+at, 48);
            continue;
        }
        Mtx12 p, q, h;
        for (int j=0; j<12; ++j) { p[j] = u32(a[j]); q[j] = u32(b[j]); }
        const bool ok = !carry && mtx_halfway(p.data(), q.data(), h.data(), true, row_tag[r]&~3u, step);
        float change[12]{};
        if (carry) {
            for (int j=0;j<3;++j) change[4*j+3]=-.5f*step[j];
        } else {
            for (int j=0; j<12; ++j) change[j] = (ok ? f32(h[j]) : between(a[j],b[j])) - b[j];
        }
        // S_half = S1 + linear(L1) * (W_half - W1). Avoid subtracting
        // large world translations again on the way back to light space.
        for (int k=0; k<12; k+=4) for (int j=0; j<4; ++j) {
            const float delta = light[k]*change[j] + light[k+1]*change[4+j] + light[k+2]*change[8+j];
            const float value = caster[k+j] + delta;
            if (!(std::fabs(value) < 1.e30f)) return;
            result[at+k+j] = u32(value);
        }
        moving = true;
    }
    if (!moving) return;
    for (unsigned i=0; i<count; ++i) {
        const unsigned at = 4*joints[i].row;
        std::memcpy(out+at, result+at, 48);
    }
    if (!mid_again) {
        ++shadow_counts.blended;
        smooth_stats.attachments+=rigid;
        shadow_detail.indexed+=!rigid;
        smooth_stats.skin_shadows+=unsupported!=0;
    }
}
