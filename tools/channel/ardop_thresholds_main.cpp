// ardop-thresholds: weak-signal thresholds of every classic frame through
// the channel simulator, against SwiftARDOP's table (thresholds.hpp).
//
//   ardop-thresholds [--only NAME,NAME] [--tries N] [--offset HZ] [--ppm PPM]
//                    [--fading good|moderate|poor|flutter] [--jobs N] [--full] [--counts]
//                    [--phase-ramp-fix] [--refine600]
//
// Prints one row per frame: threshold, SwiftARDOP's, and whether it is within
// 2 dB.  Exits 1 when any frame with a reference is more than 2 dB worse
// (with no offset, clock error or fading, the table's conditions), except
// rows where SwiftARDOP's figure comes from a change of its own.  --full
// runs every step instead of stopping below the first failing one; --counts
// prints the decodes at each step.  --phase-ramp-fix turns on upstream's
// 2026-10-10 CorrectPhaseForTuningOffset fix (ReceiveSettings, plan 05 item 9);
// --refine600 SwiftARDOP's 600 baud timing refinement (item 11).

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "ardop/channel/thresholds.hpp"

using namespace ardop::channel;
namespace th = ardop::channel::thresholds;

int main(int argc, char** argv) {
    th::Sweep sweep;
    std::set<std::string> only;
    unsigned jobs = std::max(1u, std::thread::hardware_concurrency());
    bool full = false;
    bool verbose = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--phase-ramp-fix" || arg == "--refine600") {
            (arg == "--refine600" ? sweep.receive.refine600BaudTiming : sweep.receive.phaseRampFix) = true;
            continue;
        }
        if (arg == "--full" || arg == "--counts") {
            (arg == "--full" ? full : verbose) = true;
            continue;
        }
        if (i + 1 >= argc) {
            std::fprintf(stderr, "ardop-thresholds: %s needs a value\n", argv[i]);
            return 2;
        }
        const std::string value = argv[++i];
        if (arg == "--only") {
            std::stringstream list(value);
            for (std::string name; std::getline(list, name, ',');) only.insert(name);
        } else if (arg == "--tries") {
            sweep.tries = std::atoi(value.c_str());
        } else if (arg == "--offset") {
            sweep.channel.offsetHz = std::atof(value.c_str());
        } else if (arg == "--ppm") {
            sweep.channel.clockPpm = std::atof(value.c_str());
        } else if (arg == "--fading") {
            sweep.channel.fading = FadingProfile::named(value);
            if (!sweep.channel.fading) {
                std::fprintf(stderr, "ardop-thresholds: unknown fading profile %s\n", value.c_str());
                return 2;
            }
        } else if (arg == "--jobs") {
            jobs = static_cast<unsigned>(std::max(1, std::atoi(value.c_str())));
        } else {
            std::fprintf(stderr, "ardop-thresholds: unknown option %s\n", argv[i - 1]);
            return 2;
        }
    }

    const ardop::core::Modulator modulator;
    auto cases = th::classicCases(modulator);
    if (!only.empty())
        std::erase_if(cases, [&](const th::Case& c) { return !only.contains(c.name); });

    std::vector<th::Counts> counts(cases.size());
    std::atomic<std::size_t> next{0};
    {
        std::vector<std::jthread> pool;
        for (unsigned j = 0; j < jobs; ++j)
            pool.emplace_back([&] {
                for (std::size_t i; (i = next++) < cases.size();) counts[i] = th::measure(cases[i], sweep, !full);
            });
    }

    const bool tableConditions =
        sweep.channel.offsetHz == 0 && sweep.channel.clockPpm == 0 && !sweep.channel.fading;
    std::printf("Pink noise (Channel.vb) 0-3 kHz; offset %+g Hz, clock %+g ppm, fading %s%s%s; %d tries per point\n",
                sweep.channel.offsetHz, sweep.channel.clockPpm, sweep.channel.fading ? "on" : "none",
                sweep.receive.phaseRampFix ? "; phase-ramp fix on" : "",
                sweep.receive.refine600BaudTiming ? "; 600 baud refinement on" : "", sweep.tries);
    std::printf("Threshold = lowest S:N with >= 4/5 decodes at it and every higher point.\n\n");
    std::printf("  %-18s %9s %11s\n", "frame", "ardop-cpp", "SwiftARDOP");
    int worse = 0;
    const auto fmt = [](std::optional<int> v) { return v ? (std::to_string(*v) + " dB") : std::string("never"); };
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const auto t = th::threshold(counts[i], sweep.tries);
        const auto ref = th::swiftArdop(cases[i].name);
        std::string refText = "-";
        std::string verdict;
        if (ref) {
            refText = ref->low == ref->high ? std::to_string(ref->low)
                                            : std::to_string(ref->low) + ".." + std::to_string(ref->high);
            refText += " dB";
            if (ref->swiftOnly) {
                verdict = std::string("(SwiftARDOP's figure uses its ") + ref->swiftOnly + ")";
            } else if (tableConditions) {
                const bool ok = t && *t <= ref->high + 2;
                verdict = ok ? (t && *t < ref->low - 2 ? "better by more than 2 dB" : "") : "WORSE by more than 2 dB";
                worse += ok ? 0 : 1;
            }
        }
        std::printf("  %-18s %9s %11s  %s\n", cases[i].name.c_str(), fmt(t).c_str(), refText.c_str(), verdict.c_str());
        if (verbose) {
            std::printf("    ");
            for (auto it = counts[i].rbegin(); it != counts[i].rend(); ++it) std::printf(" %+d:%d", it->first, it->second);
            std::printf("\n");
        }
    }
    return worse == 0 ? 0 : 1;
}
