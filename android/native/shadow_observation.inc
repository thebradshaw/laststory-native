// Geometry stays on-device. Record the outcome of every geometry comparison
// the production history search actually made and its pointer reuse branch.
// The offline reader runs the same search, including ambiguity and budget.
struct ShadowObservation {
    struct Draw {
        uint32_t flags, vertices, pieces;
        uint64_t named, corrected, conflicts;
        uint32_t names[64], owners[64], real[XI_POS], out[XI_POS], prior[XI_POS];
    };
    Draw draws[256];
    uint32_t order[256], pairs[2048];
    uint32_t count{}, comparisons{};
    bool overflow{};
    void reset() { count=comparisons=0; overflow=false; }
    void geometry(uint32_t i,uint32_t j,unsigned code) {
        if (comparisons<std::size(pairs)) pairs[comparisons++]=i|(j<<8)|(code<<16);
        else overflow=true;
    }
};
static ShadowObservation shadow_snapshot;
static bool shadow_geometry(const ShadowPart& a,const ShadowPart& b, bool& exhausted) {
    const auto& d=fr_cur.draws[a.draw];
    const auto& prev=fr_prev.draws[b.draw];
    const auto i=uint32_t(&a-shadow_parts.data()), j=uint32_t(&b-shadow_old.data());
#ifdef TLS_SHADOW_REPLAY
    unsigned code=0;
    for (unsigned k=0;k<shadow_snapshot.comparisons;++k) {
        auto p=shadow_snapshot.pairs[k];
        if ((p&65535u)==(i|(j<<8))) { code=p>>16; break; }
    }
    if (!code) throw std::runtime_error("Unobserved geometry comparison");
    const bool shared=code==1;
#else
    const bool shared=d.vtx==prev.vtx;
#endif
    if (!shared) {
        if (d.vtx_len>shadow_budget) {
            exhausted=true;
#ifndef TLS_SHADOW_REPLAY
            if (tls_shadow_capture::active()) shadow_snapshot.geometry(i,j,4);
#endif
            return false;
        }
        shadow_budget-=d.vtx_len;
    }
#ifdef TLS_SHADOW_REPLAY
    if (code==4) throw std::runtime_error("Missing comparison after budget limit");
    return code==1 || code==2;
#else
    const bool same=shared || tls_same_skin(d,prev);
    if (tls_shadow_capture::active()) shadow_snapshot.geometry(i,j,shared ? 1 : same ? 2 : 3);
    return same;
#endif
}
// Each frame's first attempt solves the light. Codes distinguish insufficient
// evidence, disagreement and rejection at individual validation steps.
enum class Anchor : uint8_t {
    none, history, pass, camera, root, view, attachment, jump, tag, basis, first, agree, different_view, disagreement
};
static Anchor shadow_anchor_reason[256];
static void shadow_note(const ShadowPart& part,Anchor code) {
    shadow_anchor_reason[&part-shadow_parts.data()]=code;
}
