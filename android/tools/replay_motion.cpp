// Offline verification of retained motion decisions. No graphics context,
// game files or timing trace needed. The retained sample is intentionally
// biased toward unusual draws and cannot predict a session-wide rate.
#include "motion_shared.h"
#include <charconv>
#include <cinttypes>
#include <cstdio>
#include <fstream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace tls_guard;
using tls_motion_log::File;

std::unique_ptr<File> read_capture(const char* path) {
    std::ifstream input(path, std::ios::binary);
    auto file = std::make_unique<File>();
    if (!input.read(reinterpret_cast<char*>(file.get()), sizeof(File)) || input.peek() != EOF)
        throw std::runtime_error("Expected a complete 131136-byte motion.bin");
    const auto& h = file->header;
    if (std::memcmp(h.magic, "TLSMOT38", 8) || h.version != 1 || h.stride != sizeof(Sample) ||
        h.slots != tls_motion_log::slots || h.reserved || h.reserved2 || !h.session)
        throw std::runtime_error("Unsupported motion.bin header");
    if (h.used > h.slots || h.total_flagged > h.total_draws || h.total_repaired > h.total_draws)
        throw std::runtime_error("Invalid motion.bin counts");
    return file;
}

void validate(const Sample& s, unsigned slot) {
    if (!(std::isfinite(s.score) && s.score >= 0 && std::isfinite(s.limit) && s.limit >= 0 &&
          std::isfinite(s.width) && s.width > 0 && std::isfinite(s.height) && s.height > 0 &&
          s.row <= 61 && s.vertex < s.count &&
          std::all_of(std::begin(s.payload), std::end(s.payload), [](float x) { return std::isfinite(x); })))
        throw std::runtime_error("Invalid measurements in slot " + std::to_string(slot));
}

bool close_score(float a, float b) {
    // An ARM multiply-add can round just once. Allow subpixel drift without
    // forgiving an inconsistent flag relative to the stored numbers.
    return std::abs(a-b) <= .002f + .00002f * std::max(a, b);
}

struct Result {
    const Sample* sample;
    Decision after;
    unsigned slot;
};

int replay(const File& file, double threshold, bool sensitivity, bool compare_shared) {
    const auto& h = file.header;
    std::vector<Result> results;
    unsigned mismatches = 0, rounding = 0, flagged = 0, repaired = 0;
    unsigned remaining = 0, still_kept = 0, alternative = 0, changes = 0;
    unsigned shared_count = 0, rigid_count = 0;
    for (unsigned i = 0; i < h.used; ++i) {
        const Sample& s = file.samples[i];
        if (!s.frame) continue; // Writer stopped in the middle of a replacement.
        validate(s, i);
        const auto before = evaluate(s);
        const auto after = evaluate(s, true);
        const bool suspect = s.flags & Suspect;
        const bool changed = s.flags & Repaired;
        const bool shared = s.flags & Shared;
        shared_count += shared;
        rigid_count += bool(s.flags & Rigid);
        const bool eligible = !(s.flags & NoCamera) || (s.flags & Seam);
        const bool numbers = close_score(s.score, before.score) && close_score(s.limit, before.limit);
        const bool consistent = suspect == (s.score > s.limit);
        const bool boundary = numbers && consistent && suspect != before.flagged();
        rounding += boundary;
        const bool original = numbers && consistent && (boundary || before.flagged() == suspect);
        // The originating rejection may have aged out of the sample set.
        // Verify the local eligibility and exact output of a shared action.
        const bool action = changed == ((suspect && eligible) || shared) &&
                            (!shared || SharedDecisions::eligible(s));
        // A shared action replaces point A. B can be independent, in which
        // case its proposed position survives unchanged.
        const float* v = s.payload;
        const bool output = !std::memcmp(v+36, v+(changed ? 12 : 24), 12*sizeof(float)) &&
            (!(s.flags & Seam) || !std::memcmp(v+63, v+(changed ? 57 : 60), 3*sizeof(float)) ||
             (shared && !std::memcmp(v+63, v+60, 3*sizeof(float))));
        if (!original || !action || !output) {
            ++mismatches;
            std::fprintf(stderr, "Mismatch slot %u frame %" PRIu64 " draw %u stored %.7g/%.7g "
                         "replayed %.7g/%.7g%s%s%s\n", i, s.frame, s.draw,
                         s.score, s.limit, before.score, before.limit,
                         original ? "" : " score/limit/flag", action ? "" : " action",
                         output ? "" : " final transform");
        }
        flagged += suspect;
        repaired += changed;
        // Respect the device's decision on a rounding tie for a kept draw.
        const bool residual = changed ? after.flagged() : suspect;
        remaining += residual && changed;
        still_kept += residual && !changed;
        // Vary only the threshold of the selected witness. The selected
        // point, matrix candidates and recorded action remain fixed.
        const bool would_flag = double(s.score) > threshold * double(s.limit);
        alternative += would_flag;
        changes += would_flag != suspect;
        results.push_back({&s, after, i});
    }
    if (results.size() > h.total_draws || flagged > h.total_flagged || repaired > h.total_repaired)
        throw std::runtime_error("Motion sample counts exceed session totals");
    std::printf("Session %" PRIu64 " draws %" PRIu64 " flagged %" PRIu64 " repaired %" PRIu64 "\n",
                h.session, h.total_draws, h.total_flagged, h.total_repaired);
    std::printf("Replayed %zu samples, skipped %zu incomplete, flagged %u, repaired %u, "
                "mismatches %u, rounding ties %u\n", results.size(), h.used - results.size(),
                flagged, repaired, mismatches, rounding);
    std::printf("Final flags among retained samples, kept %u, repaired %u\n", still_kept, remaining);
    if (shared_count || rigid_count)
        std::printf("Retained shared repairs %u, rigid draws %u\n", shared_count, rigid_count);
    if (compare_shared) {
        if (shared_count || rigid_count) {
            std::puts("Shared comparison skipped for captures with 0.39 flags");
        } else if (mismatches) {
            std::puts("Shared comparison skipped due to replay mismatches");
        } else {
            // Storage order is unrelated to draw order. Gather all original
            // rejections before replaying the retained 0.38 decisions.
            SharedDecisions rejected;
            for (const auto& r : results) {
                const Sample& s = *r.sample;
                if ((s.flags & (Suspect | Repaired)) == (Suspect | Repaired)) rejected.add(s);
            }
            std::set<uint64_t> ticks;
            unsigned added = 0;
            for (const auto& r : results) {
                const Sample& s = *r.sample;
                if ((s.flags & Repaired) || !rejected.contains(s)) continue;
                ++added;
                ticks.insert(s.frame);
            }
            std::printf("Shared comparison would change %u retained draw%s across %zu game tick%s, "
                        "preserving %u original repair%s\n", added, added == 1 ? "" : "s",
                        ticks.size(), ticks.size() == 1 ? "" : "s", repaired, repaired == 1 ? "" : "s");
        }
    }
    if (sensitivity)
        std::printf("Threshold %.6gx would flag %u retained samples, %u changed decisions\n",
                    threshold, alternative, changes);
    // Highest flagged scores first, then comparison samples if fewer than five.
    auto end = results.begin() + std::min<size_t>(5, results.size());
    std::partial_sort(results.begin(), end, results.end(), [](const Result& a, const Result& b) {
        const auto& x = *a.sample;
        const auto& y = *b.sample;
        if ((x.flags ^ y.flags) & Suspect) return (x.flags & Suspect) != 0;
        if (x.score != y.score) return x.score > y.score;
        return a.slot < b.slot;
    });
    for (auto it = results.begin(); it != end; ++it) {
        const auto& s = *it->sample;
        std::printf("Slot %u frame %" PRIu64 " draw %u key %016" PRIx64 " owner %u view %u "
                    "tag %08x row %u vertex %u suspect %u action %s score/limit %.6g/%.6g "
                    "final %.6g/%.6g\n", it->slot, s.frame, s.draw, s.key, s.owner, s.view,
                    s.tag, s.row, s.vertex, s.flags & Suspect,
                    s.flags & Shared ? "shared" : s.flags & Repaired ? "repaired" : "kept", s.score, s.limit,
                    it->after.score, it->after.limit);
    }
    return mismatches ? 1 : 0;
}
} // namespace

int main(int argc, char** argv) {
    auto usage = [] {
        std::fputs("Usage: replay_motion motion.bin [--threshold MULTIPLIER] [--compare-shared]\n", stderr);
        return 2;
    };
    if (argc < 2) return usage();
    double multiplier = 1;
    bool sensitivity = false, compare_shared = false;
    for (int i = 2; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (option == "--compare-shared" && !compare_shared) {
            compare_shared = true;
            continue;
        }
        if (option != "--threshold" || sensitivity || i+1 == argc) return usage();
        sensitivity = true;
        const std::string_view value(argv[++i]);
        const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), multiplier);
        if (ec != std::errc{} || end != value.data() + value.size() ||
            !(std::isfinite(multiplier) && multiplier > 0)) {
            std::fputs("Expected a positive finite threshold multiplier\n", stderr);
            return 2;
        }
    }
    try {
        return replay(*read_capture(argv[1]), multiplier, sensitivity, compare_shared);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    }
}
