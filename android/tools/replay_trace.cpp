// Offline. Drive the real scheduler with a recording, never call a GPU or
// sleep. Record verification and alternative queue policies are separate:
// a captured swap cost isn't a prediction of a phone driver's next swap.
#include "display_clock.h"
#include "frame_selection.h"
#include "gameplay_trace.h"
#include <cstdio>
#include <string_view>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace std::chrono;
using namespace tls_trace;
using Pass = std::vector<Picture>;
struct Candidate { const Picture* raw; bool mid; };
using Queue = std::vector<Candidate>;
enum class Policy { recorded, v15 = 15, v16 = 16, v17 = 17, v18 = 18, v19 = 19, v21 = 21 };

struct TlsReplayClock {
    TlsDisplayClock clock;
    // Freeze the measured oscillator at the value the scheduler actually
    // saw before begin(). Leave phase, drift, deadline and recovery in the
    // production implementation. No EGL calls or second feedback loop.
    void inputs(const Picture& p, Policy policy = Policy::recorded) {
        clock.adaptive = p.flags & Adaptive;
        clock.protect = policy == Policy::recorded ? bool(p.flags & PairPacing) : policy != Policy::v15;
        clock.smooth_recovery = policy == Policy::recorded ? bool(p.flags & GpuPacing) : policy >= Policy::v17;
        clock.transitions = policy == Policy::recorded ? bool(p.activity & Transitions) : policy >= Policy::v18;
        clock.midpoint_pacing = policy == Policy::recorded ? bool(p.activity & MidpointPacing) : policy >= Policy::v19;
        clock.protect_targets = policy == Policy::recorded ? bool(p.activity & ProtectTargets) : policy >= Policy::v21;
        clock.interval = Ns(p.refresh);
        clock.anchor = Time(Ns(p.anchor));
        clock.latency = Ns(p.latency);
        // The period field falls back to NTSC on unmatched panels.
        // Check the physical refresh first so a 90/144 Hz trace cannot
        // accidentally opt into the matched 60/120 Hz recovery path.
        const auto cycle = clock.interval < 12ms ? 2 * clock.interval : clock.interval;
        const bool matched = clock.adaptive && tls_vi::near_ntsc(cycle);
        clock.panel.set_refresh(matched ? Ns(p.period) : Ns(0));
    }
    void protect_short(bool enable) { clock.protect_targets = enable && clock.transitions; }
    void first(const Picture& p) {
        inputs(p);
        if (p.due) {
            // Ring starts in the middle of a surface. We can estimate the
            // previous phase from its next due time, but not unround it.
            clock.running = true;
            clock.ready = Time(Ns(p.due));
            if (p.activity & CutAdjusted) clock.ready -= Ns(p.period);
            clock.phase = clock.ready + clock.margin;
        }
    }
};

static std::vector<Pass> load(const char* file) {
    auto data = std::make_unique<Ring>();
    std::ifstream in(file, std::ios::binary);
    auto& h = data->header;
    if (!in.read(reinterpret_cast<char*>(data.get()), bytes) || in.peek() != EOF ||
        std::memcmp(h.magic, "TLSFRM15", 8) || (h.version != 1 && h.version != 2) || h.header_bytes != sizeof(Header) ||
        h.stride != sizeof(Picture) || h.slots != capacity || !h.last || h.last > (1ull << 60))
        throw std::runtime_error("Expected 0.15 through 0.41 frames.bin from gameplay_trace.py");
    const bool cadence = h.version == 2 && !std::memcmp(h.reserved, "EV22", 4) &&
                         !std::memcmp(h.reserved + 8, "C051", 4);
    std::vector<Pass> passes;
    uint64_t previous_time = 0;
    for (uint64_t i = h.last > capacity ? h.last - capacity + 1 : 1; i <= h.last; ++i) {
        const auto& p = data->pictures[(i - 1) % capacity];
        if (p.id != i || !p.enqueue) continue;
        const auto limit = uint64_t(duration_cast<Ns>(hours(24 * 365)).count());
        if (p.enqueue < previous_time || p.enqueue > limit || p.begin > limit || p.due > limit ||
            p.target > limit || p.blit_end > limit || p.swap_begin > limit || p.swap_end > limit ||
            (h.version == 1 && (p.activity || p.tex_wait_us || p.storage_us || p.upload_us)) ||
            p.anchor > limit || p.depth_in > 3 || p.depth_out > 3 ||
            (p.refresh && (p.refresh < 4000000 || p.refresh > 20000000)) || p.latency > 50000000 ||
            ((p.flags & Swapped) && (!p.begin || !p.depth_out || p.begin < p.enqueue ||
             p.blit_end < p.begin || p.swap_begin < p.blit_end || p.swap_end < p.swap_begin ||
             !tls_vi::near_ntsc(Ns(p.period)))))
            throw std::runtime_error("Invalid timing or queue depth");
        previous_time = p.enqueue;
        if (passes.empty() || passes.back().back().segment != p.segment || passes.back().back().id + 1 != i)
            passes.emplace_back();
        passes.back().push_back(p);
        if (!cadence) passes.back().back().observed &= 0xffffffff;
        else if (abs(cadence_offset(p)) > Ns(4'200'000))
            throw std::runtime_error("Invalid target offset");
    }
    if (passes.empty()) throw std::runtime_error("No complete records");
    return passes;
}

struct Counts {
    size_t starts = 0, held = 0, due = 0, targets = 0, approximate = 0;
    size_t evicted = 0, checked = 0, same = 0, decisions = 0;
};

static void verify(const Pass& pass, Counts& tally) {
    TlsReplayClock replay;
    auto& clock = replay.clock;
    bool first = true;
    Queue queue;
    bool overflow = false;
    // Queue ownership changes in enqueue order. Each recorded evict time
    // equals the replacement's enqueue instant. Reconstruct historical
    // dequeues before each arrival and check the eviction victim by ID.
    for (const auto& p : pass) {
        while (!queue.empty() && queue.front().raw->begin && queue.front().raw->begin <= p.enqueue) {
            queue.erase(queue.begin());
            overflow = false;
        }
        if (queue.size() == 3) {
            const auto it = std::find_if(queue.begin(), queue.end(),
                    [&](Candidate c) { return c.raw->evict == p.enqueue; });
            if (it != queue.end()) {
                const auto pick = tls_evict(queue, overflow && (p.flags & Adaptive));
                ++tally.checked;
                tally.same += queue[pick].raw->id == it->raw->id;
                queue.erase(it);
                overflow = true;
            } else {
                // A dequeue can acquire the mutex just before the next
                // enqueue but read its clock just afterwards.
                queue.erase(queue.begin());
                overflow = false;
            }
        }
        queue.push_back({&p, bool(p.flags & Middle)});
        if (p.flags & Evicted) ++tally.evicted;
        if (!(p.flags & Swapped)) continue;
        if (first) {
            replay.first(p);
            tally.approximate += !!p.due;
            first = false;
        } else replay.inputs(p);
        ++tally.starts;
        const auto request = clock.begin(std::max(Time(Ns(p.begin)), clock.due()), p.depth_out,
                                         p.cuts && !(p.flags & Middle), Time(Ns(p.enqueue)), p.flags & Middle);
        tally.due += clock.submission() == Time(Ns(p.due));
        // The independent EGL-centering hint never moves a swap. Its
        // exact correction is captured even when a ring begins mid-run.
        tally.targets += request + cadence_offset(p) == Time(Ns(p.target));
        tally.decisions += clock.guarded() == bool(p.flags & Spaced) &&
                           clock.rephased() == bool(p.flags & Recovered) &&
                           clock.cut_adjusted() == bool(p.activity & CutAdjusted) &&
                           clock.advanced_refresh() == bool(p.activity & NextRefresh) &&
                           clock.midpoint_shifted() == bool(p.activity & MidpointShift) &&
                           clock.extended_target() == bool(p.activity & ExtendedTarget);
        tally.held += p.swap_end - p.swap_begin > 25000000;
    }
}

// Replay only the presentation-time hint. Both clocks consume the same
// captured wake times and keep that pass's other policies (including the
// old midpoint setting). A driver is free to ignore either request.
static void targets(const Pass& pass) {
    TlsReplayClock before, after;
    bool first = true;
    for (const auto& p : pass) {
        if (!(p.flags & Swapped)) continue;
        if (first) {
            before.first(p);
            after.first(p);
            first = false;
        } else {
            before.inputs(p);
            after.inputs(p);
        }
        const auto request = [&](TlsReplayClock& r, bool enable) {
            auto& c = r.clock;
            r.protect_short(enable);
            auto target = c.begin(std::max(Time(Ns(p.begin)), c.due()), p.depth_out,
                                  p.cuts && !(p.flags & Middle), Time(Ns(p.enqueue)), p.flags & Middle);
            if (c.submission() != Time(Ns(p.due)))
                throw std::runtime_error("Cannot isolate target change on this recording");
            return target + cadence_offset(p);
        };
        const auto old = request(before, false), next = request(after, true);
        if (((p.activity & ProtectTargets) ? next : old) != Time(Ns(p.target)))
            throw std::runtime_error("Cannot reproduce reference target");
        std::printf("%llu,%lld,%lld,%u\n", (unsigned long long)p.id,
                    (long long)duration_cast<Ns>(old.time_since_epoch()).count(),
                    (long long)duration_cast<Ns>(next.time_since_epoch()).count(),
                    unsigned(after.clock.extended_target()));
    }
}

struct Result {
    unsigned drops = 0, mid_drops = 0, skipped_pairs = 0, played = 0;
    unsigned sub11 = 0, sub14 = 0, over25 = 0, shifted = 0;
    unsigned boundary = 0, shifts = 0, over42 = 0;
    Ns excess{}, cut_excess{}, peak{};
    unsigned after_cut = 0, after_cut_long = 0, around_cut_long = 0;
    std::vector<uint64_t> age;
};

// Fixed-arrival experiment. Replay the measured CPU service costs by
// presentation ordinal (including blocked swaps) at different queue depths
// and preparation leads. The renderer keeps producing at captured times.
// Only the presenter clock changes. The workload already includes any GPU
// stalls and skipped midpoints recorded by the source build.
static void model(const Pass& pass, unsigned slots, int lead_ms, Policy policy, Result& result) {
    std::vector<const Picture*> costs;
    for (const auto& frame : pass)
        if (frame.flags & Swapped) costs.push_back(&frame);
    if (costs.empty()) return;
    TlsReplayClock replay;
    replay.first(*costs.front());
    auto& clock = replay.clock;
    std::vector<Candidate> waiting;
    size_t i = 0;
    Time free{}, prev{};
    bool last_real = false, last_cut = false;
    for (const auto* service : costs) {
        if (waiting.empty() && i == pass.size()) break;
        const auto& sample = *service;
        replay.inputs(sample, policy);
        auto due = clock.due();
        auto now = std::max(free, due - milliseconds(lead_ms));
        if (waiting.empty()) now = std::max(now, Time(Ns(pass[i].enqueue)));
        bool evicted = false;
        while (i < pass.size() && Time(Ns(pass[i].enqueue)) <= now) {
            if (waiting.size() == slots) {
                const auto victim = tls_evict(waiting, evicted && (sample.flags & Adaptive));
                ++result.drops;
                result.mid_drops += waiting[victim].mid;
                waiting.erase(waiting.begin() + victim);
                evicted = true;
            }
            const auto& item = pass[i++];
            waiting.push_back({&item, bool(item.flags & Middle)});
        }
        const auto item = waiting.front();
        const bool cut = !item.mid && item.raw->cuts;
        clock.begin(std::max(now, due), unsigned(waiting.size()), cut, Time(Ns(item.raw->enqueue)), item.mid);
        due = clock.submission();
        result.shifted += clock.cut_adjusted();
        result.shifts += clock.midpoint_shifted();
        waiting.erase(waiting.begin());
        result.age.push_back(duration_cast<Ns>(now - Time(Ns(item.raw->enqueue))).count());
        result.skipped_pairs += last_real && !item.mid;
        last_real = !item.mid;
        ++result.played;
        const auto ready = now + Ns(sample.blit_end - sample.begin);
        const auto after_wait = sample.swap_begin - std::min(sample.swap_begin, std::max(sample.blit_end, sample.due));
        const auto swap = std::max(ready, due) + Ns(after_wait);
        // A phase diagnostic only. A near-deadline submission by
        // itself does not prove the display missed a refresh.
        if (item.mid && sample.latency >= 35'000'000 && tls_vi::near_ntsc(Ns(sample.refresh))) {
            const auto step = Ns(sample.refresh);
            auto offset = (swap - Time(Ns(sample.anchor))) % step;
            if (offset < 0ns) offset += step;
            result.boundary += offset >= 500us && offset <= 2500us;
        }
        if (prev != Time{}) {
            const auto gap = swap - prev;
            result.sub11 += gap < 11ms;
            result.sub14 += gap < 14ms;
            result.over25 += gap > 25ms;
            result.over42 += gap > 42ms;
            result.peak = std::max(result.peak, gap);
            if (gap > 25ms) {
                // Both sides of a camera cut matter. Count a shared gap once.
                result.excess += gap - tls_vi::ntsc;
                if (last_cut || cut) result.cut_excess += gap - tls_vi::ntsc;
            }
            result.after_cut += last_cut && gap > 25ms;
            result.after_cut_long += last_cut && gap > 42ms;
            result.around_cut_long += (last_cut || cut) && gap > 42ms;
        }
        last_cut = cut;
        prev = swap;
        free = swap + Ns(sample.swap_end - sample.swap_begin);
    }
}

// Pair the perturbations across candidates. All pictures from one game tick
// move together. Clamp the shift at a group boundary to preserve ordering.
static void perturb(Pass& pass, int amplitude_us, uint32_t& seed) {
    if (!amplitude_us) return;
    int64_t prior = 0;
    for (size_t i = 0; i < pass.size();) {
        seed = 1664525u * seed + 1013904223u;
        int64_t shift = (int((seed >> 8) % (2 * amplitude_us + 1)) - amplitude_us) * 1000;
        shift = std::max(shift, prior + 1 - int64_t(pass[i].enqueue));
        const auto game = pass[i].game;
        do {
            prior = int64_t(pass[i].enqueue) + shift;
            pass[i++].enqueue = uint64_t(prior);
        } while (i < pass.size() && pass[i].game == game);
    }
}

// JSON lines keep exact historical verification separate from counterfactual
// runs. Only the latter receive jitter. Never turn swap times into display FPS.
static void bench(const std::vector<Pass>& passes, const Counts& t, Policy policy) {
    size_t total = 0;
    for (const auto& pass : passes) total += pass.size();
    std::printf(R"({"swaps":%zu,"due":%zu,"target":%zu,"decisions":%zu,"evictions":%zu,"checked":%zu,"same":%zu,"estimated":%zu,"pictures":%zu,"policy":%d})" "\n",
                t.starts, t.due, t.targets, t.decisions, t.evicted, t.checked, t.same, t.approximate, total, int(policy));
    for (const int amplitude : {0, 250, 1000, 2000}) {
        for (int k = 1; k <= (amplitude ? 30 : 1); ++k) {
            uint32_t seed = k;
            Result trial;
            for (auto pass : passes) {
                perturb(pass, amplitude, seed);
                model(pass, 3, 3, policy, trial);
            }
            if (!trial.played || trial.played + trial.drops > total)
                throw std::runtime_error("Incomplete or inconsistent simulation");
            auto& age = trial.age;
            const auto rank = (age.size() * 95 - 1) / 100;
            std::nth_element(age.begin(), age.begin() + rank, age.end());
            std::printf(R"({"us":%d,"seed":%d,"served":%u,"drops":%u,"real_drops":%u,"remaining":%zu,"late":%u,"severe":%u,"short":%u,"cut_severe":%u,"boundary":%u,)"
                        R"("excess_ns":%lld,"cut_excess_ns":%lld,"peak_ns":%lld,"queue95_ns":%lld})" "\n",
                        amplitude, k, trial.played, trial.drops, trial.drops - trial.mid_drops,
                        total - trial.played - trial.drops, trial.over25, trial.over42, trial.sub11, trial.around_cut_long,
                        trial.boundary, (long long)trial.excess.count(), (long long)trial.cut_excess.count(),
                        (long long)trial.peak.count(), (long long)age[rank]);
        }
    }
}

int main(int argc, char** argv) try {
    const bool compare = argc == 4 && std::string_view(argv[1]) == "--bench";
    const bool inspect = argc == 3 && std::string_view(argv[1]) == "--targets";
    if (!compare && !inspect && argc != 2)
        throw std::runtime_error("Usage: replay_trace [--targets | --bench 15|16|17|18|19|21] frames.bin");
    const auto passes = load(argv[argc - 1]);
    Counts totals;
    for (auto& pass : passes) verify(pass, totals);
    if (!totals.starts) throw std::runtime_error("No successful swaps");
    if (inspect) {
        if (totals.approximate || totals.decisions != totals.starts || totals.targets != totals.starts ||
            totals.due != totals.starts)
            throw std::runtime_error("Target comparison needs complete, exact scheduling history");
        std::puts("id,originalNs,protectedNs,extended");
        for (const auto& pass : passes) targets(pass);
        return 0;
    }
    if (compare) {
        const std::string_view mode(argv[2]);
        if (mode != "21" && (mode.size() != 2 || mode[0] != '1' || mode[1] < '5' || mode[1] > '9'))
            throw std::runtime_error("Unknown scheduler version");
        bench(passes, totals, mode == "21" ? Policy::v21 : Policy(10 + mode[1] - '0'));
        return 0;
    }
    std::printf("Recorded %zu swaps in %zu segments, %zu stalls >25 ms, %zu evictions\n",
                totals.starts, passes.size(), totals.held, totals.evicted);
    std::printf("Production clock replay | due %zu/%zu | target %zu/%zu | estimated starting phases %zu | spacing decisions %zu/%zu\n",
                totals.due, totals.starts, totals.targets, totals.starts, totals.approximate, totals.decisions, totals.starts);
    std::printf("Queue replay | matching victims %zu/%zu checked | %zu recorded\n",
                totals.same, totals.checked, totals.evicted);
    std::puts("Fixed arrival model | captured GPU stalls held fixed | no prediction of GPU overlap or display timing");
    for (unsigned depth : {2u, 3u, 4u}) for (int lead : {0, 3, 5})
    for (Policy policy : {Policy::v15, Policy::v16, Policy::v17, Policy::v18, Policy::v19, Policy::v21}) {
        Result trial;
        for (const auto& pass : passes) model(pass, depth, lead, policy, trial);
        std::sort(trial.age.begin(), trial.age.end());
        auto p95 = trial.age.empty() ? 0 : trial.age[(trial.age.size()*95-1)/100];
        std::printf("0.%d depth %u lead %d ms | served %u | drops %u (%u middle) | real-real %u | p95 queue age %.2f ms"
                    " | swap starts <11 ms %u <14 ms %u >25 ms %u | shifted cuts %u after >25 ms %u >42 ms %u either side >42 ms %u | boundary %u shifts %u\n",
                    static_cast<int>(policy), depth, lead, trial.played, trial.drops, trial.mid_drops,
                    trial.skipped_pairs, p95 / 1e6, trial.sub11, trial.sub14, trial.over25,
                    trial.shifted, trial.after_cut, trial.after_cut_long, trial.around_cut_long, trial.boundary, trial.shifts);
    }
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "Replay error: %s\n", e.what());
    return 1;
}
