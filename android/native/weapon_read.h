#pragma once
#include "weapon_trace.h"
#include <fstream>
#include <stdexcept>

namespace tls_weapon {
template<class F> void read(const std::string& path,F callback) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    auto need=[](bool b) { if(!b) throw std::runtime_error("Invalid or incomplete weapon trace"); };
    need(file && file.tellg()==std::streamoff(bytes));
    auto get=[&](void* p,size_t n) { if(n) need(bool(file.read(static_cast<char*>(p),n))); };
    Header h{};
    file.seekg(0); get(&h,sizeof h); need(valid(h));
    uint64_t prev=0;
    for(uint64_t i=h.last>capacity?h.last-capacity+1:1;i<=h.last;++i) {
        Frame f{};
        file.seekg(offset(i)); get(&f,sizeof f);
        if(!f.sequence && h.last>=capacity && i==h.last-capacity+1) continue;
        need(f.sequence==i && f.frame>prev && used(f)<=stride && f.views<=f.loads && !(f.flags&~3u));
        prev=f.frame;
        std::vector<Load> loads(f.loads);
        std::vector<Part> parts(f.parts);
        get(loads.data(),loads.size()*sizeof(Load)); get(parts.data(),parts.size()*sizeof(Part));
        unsigned view=0;
        for(auto& l:loads) {
            if(!l.tag) ++view;
            need(l.row<=61 && l.view==view && !(l.tag && (l.tag&3u)==3u));
            for(float v:l.matrix) need(std::isfinite(v));
            for(float v:l.root) need(std::isfinite(v));
        }
        need(view==f.views);
        for(auto& p:parts) {
            need(p.row<=61 && p.view<=view && (p.load==invalid ||
                 (p.load<f.loads && p.tag && loads[p.load].tag==p.tag && loads[p.load].row==p.row)));
            for(const auto& m:{p.raw,p.pre,p.middle})
                for(int k=0;k<12;++k) need(std::isfinite(m[k]));
        }
        callback(f,loads.data(),parts.data());
    }
}
} // namespace tls_weapon
