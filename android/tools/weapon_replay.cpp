// Replay the renderer's real camera and pose pairing on recorded matrix
// loads. This stops before per-draw mesh tests, shading and presentation.
// There is no GL context, disc access or native command stream in a capture.
#include "video.cpp"
#include "weapon_read.h"
#include <array>
#include <charconv>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string_view>

namespace {
using Pose = std::array<float,12>;

// Reconstruct only these typed commands. The input never controls an opcode,
// a byte count or an unchecked register address.
void feed(const tls_weapon::Load& l) {
    std::array<uint8_t, 80> buf{};
    size_t n = 0;
    auto emit = [&](auto v) {
        std::memcpy(buf.data()+n, &v, sizeof v);
        n += sizeof v;
    };
    if (!l.tag) {
        emit(uint8_t(VC_VIEW));
    } else {
        if (l.row > 61) throw std::runtime_error("Invalid position register");
        emit(uint8_t(l.owner ? VC_XFPOSE : VC_XFTAG));
        emit(l.tag);
        if (l.owner) {
            emit(l.owner);
            for (float x : l.root) emit(x);
        }
        emit(uint8_t(VC_XF));
        emit(uint16_t(l.row * 4));
        emit(uint16_t(12));
    }
    for (float x : l.matrix) emit(x);
    exec_bytes(buf.data(), n);
}

void forget_history() {
    tls_poses.clear();
    tags.clear();
    std::fill(tag_slots.begin(), tag_slots.end(), TagSlot{});
    views_cur.clear();
    views_prev.clear();
    view_idx = 0;
    view_ok = cam_ok = false;
    row_prev_ok = post_prev_ok = moving_rows = row_named = 0;
}

void finish_pose(bool reset) {
    tls_poses_advance();
    for (auto it=tags.begin(); it!=tags.end();) {
        auto& rec = it->second;
        advance_tag(rec, reset);
        if (rec.prev.empty()) it=tags.erase(it);
        else ++it;
    }
    std::fill(tag_slots.begin(), tag_slots.end(), TagSlot{});
    views_prev.swap(views_cur);
    views_cur.clear();
}

struct Replay {
    FILE* csv;
    bool idle_start=false;
    std::map<uint32_t,bool> duplicate;
    uint64_t frames=0, last=0, missing=0, overflow=0, skipped=0;
    uint64_t compared=0, within=0, unmatched=0, warmup=0;
    double worst=0;
    std::vector<Pose> predicted;

    explicit Replay(FILE* stream): csv(stream) {
        opt.interpolate = true;
        tls_refine_motion = true;
        tls_classic_motion = false;
        mid_at(.5f);
        xf[0x1026]=0;
        std::fputs("frame,part,load,error", csv);
        for (int k=0; k<12; ++k) std::fprintf(csv,",m%d",k);
        std::fputc('\n',csv);
    }

    // The trace keeps perspective loads only. Simulate a second, orthographic
    // pass of the selected rigid models at a distinct position. It exercises
    // the renderer's normal tag history without changing a recorded matrix
    // or writing any matching decision. No second pass is measured here.
    void extra_pass(const tls_weapon::Frame& f, const tls_weapon::Load* loads) {
        if (duplicate.empty()) return;
        xf[0x1026]=1;
        for (uint32_t i=0; i<f.loads; ++i) {
            const auto& l=loads[i];
            if (l.row || (l.tag&3)!=2 || !l.owner) continue;
            auto it=duplicate.find(l.owner);
            if (it==duplicate.end()) continue;
            it->second=true;
            auto copy=l;
            copy.matrix[3]+=100.f;
            feed(copy);
        }
        xf[0x1026]=0;
    }

    void execute(const tls_weapon::Frame& f, const tls_weapon::Load* loads, bool middle) {
        mid_mode = false;
        for (uint32_t i=0; i<f.loads; ++i) feed(loads[i]);
        extra_pass(f,loads);
        // Duplicate tags use camera-relative distance for occurrence pairing.
        // Reconstruct the estimate from named loads as the renderer does.
        if (!duplicate.empty()) estimate_camera();
        if (middle) {
            mid_mode = true;
            ++mid_gen;
            view_idx = 0;
            view_ok = leapt = false;
            row_prev_ok = post_prev_ok = moving_rows = 0;
            predicted.resize(f.loads);
            for (uint32_t i=0; i<f.loads; ++i) {
                const auto& l = loads[i];
                feed(l);
                if (l.tag) std::memcpy(predicted[i].data(), xf+4*l.row, 48);
            }
            extra_pass(f,loads);
            mid_mode = false;
        }
    }

    void consume(const tls_weapon::Frame& f, const tls_weapon::Load* loads,
                 const tls_weapon::Part* parts) {
        ++frames;
        skipped += f.skipped;
        const bool gap = last && f.frame != last+1;
        if (gap) ++missing;
        if (gap || f.dropped_loads) forget_history();
        // Pairing a prefix of a truncated pose would silently remove
        // conflicts. Discard it and use the next complete pose to restart.
        if (f.dropped_loads) {
            ++overflow;
            last = 0;
            return;
        }
        cnt.frames = f.frame;
        const bool paired = last && !gap && !(f.flags & 2);
        // Two preceding stationary poses give the first measured step the
        // renderer's two ticks of idle history. Never score a synthetic pair
        // or carry that history across a real cut, gap or truncated update.
        const bool prime=idle_start && frames==1 && !(f.flags&2);
        if (prime) {
            execute(f,loads,false);
            finish_pose(false);
            execute(f,loads,true);
            finish_pose(false);
        }
        execute(f,loads,prime || (paired && (f.flags&1)));
        for (uint32_t i=0; i<f.parts; ++i) {
            const auto& p = parts[i];
            if (!(p.flags & 1)) continue;
            if (!paired) { ++warmup; continue; }
            if (!(f.flags & 1) || p.load>=f.loads ||
                std::memcmp(p.raw, loads[p.load].matrix, 48)) {
                ++unmatched;
                continue;
            }
            const Pose& matrix = predicted[p.load];
            double err = 0;
            for (int k=0; k<12; ++k) {
                if (!std::isfinite(matrix[k])) throw std::runtime_error("Nonfinite pose prediction");
                err=std::max(err, std::abs(double(matrix[k])-p.pre[k]));
            }
            ++compared;
            within += err<=1e-4;
            worst = std::max(worst,err);
            std::fprintf(csv,"%llu,%u,%u,%.9g", static_cast<unsigned long long>(f.frame),i,p.load,err);
            for (float x : matrix) std::fprintf(csv,",%.9g",x);
            std::fputc('\n',csv);
        }
        finish_pose(f.flags & 2);
        last=f.frame;
    }
};
} // namespace

int main(int argc, char** argv) {
    const auto usage=[&] {
        std::fprintf(stderr,"Usage: %s [--idle-start] [--duplicate-pass OWNER]... weapon.bin predictions.csv\n",argv[0]);
        return 2;
    };
    bool idle=false;
    std::map<uint32_t,bool> owners;
    const char* paths[2]{};
    unsigned n=0;
    for(int i=1;i<argc;++i) {
        std::string_view arg(argv[i]);
        if(arg=="--idle-start") idle=true;
        else if(arg=="--duplicate-pass") {
            if(++i==argc) return usage();
            std::string_view number(argv[i]);
            bool hex=number.starts_with("0x") || number.starts_with("0X");
            if(hex) number.remove_prefix(2);
            uint32_t owner{};
            auto end=number.data()+number.size();
            auto [p,err]=std::from_chars(number.data(),end,owner,hex?16:10);
            if(err!=std::errc{} || p!=end || !owner) return usage();
            owners.emplace(owner,false);
        } else if(n<2 && !arg.starts_with("--")) paths[n++]=argv[i];
        else return usage();
    }
    if(n!=2) return usage();
    // Publish only after validating every slot and completing the replay.
    std::string path=std::string(paths[1])+".XXXXXX";
    FILE* output=nullptr;
    try {
        struct stat src{}, dst{};
        if (!stat(paths[0],&src) && !stat(paths[1],&dst) &&
            src.st_ino==dst.st_ino && src.st_dev==dst.st_dev)
            throw std::runtime_error("Input and output must be different files");
        const int fd=mkstemp(path.data());
        if (fd<0) throw std::runtime_error("Cannot create output");
        output=fdopen(fd,"w");
        if (!output) {
            close(fd);
            unlink(path.c_str());
            throw std::runtime_error("Cannot open output");
        }
        Replay r(output);
        r.idle_start=idle;
        r.duplicate=owners;
        if(idle || !owners.empty())
            std::printf("Simulated inputs: idle start %s, extra orthographic pass for %zu owner(s)\n",
                        idle?"on":"off",owners.size());
        tls_weapon::read(paths[0],[&](const auto& f, const auto* l, const auto* p) { r.consume(f,l,p); });
        for(const auto& [id,seen]:r.duplicate)
            if(!seen) throw std::runtime_error("Duplicate pass owner has no recorded rigid loads: "+std::to_string(id));
        const int failed=std::ferror(output);
        const int status=std::fclose(output);
        output=nullptr;
        if (failed || status || std::rename(path.c_str(),paths[1])) {
            unlink(path.c_str());
            throw std::runtime_error("Cannot write output");
        }
        std::printf("Pose frames %zu, discontinuities %zu, incomplete frames %zu, omitted parts %zu\n"
                    "Pre-draw parity within 1e-4: %zu/%zu, max matrix error %.9g, "
                    "unmatched %zu, no previous pose %zu\n",
                    size_t(r.frames),size_t(r.missing),size_t(r.overflow),size_t(r.skipped),
                    size_t(r.within),size_t(r.compared),r.worst,size_t(r.unmatched),size_t(r.warmup));
        if (!r.compared) std::puts("No comparable midpoint parts.");
        return 0;
    } catch (const std::exception& e) {
        if (output) { std::fclose(output); unlink(path.c_str()); }
        std::fprintf(stderr,"Pose replay failed: %s\n",e.what());
        return 1;
    }
}
