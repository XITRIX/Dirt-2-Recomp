#pragma once
#include "../frame_waits.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
namespace shim::d3d11 {
// Invalid samples break the chain. Spanning a missing boundary would
// incorrectly charge two frames of work to one frame.
struct CpuInterval {
    uint64_t previous = UINT64_MAX;
    double add(uint64_t current) {
        const auto start = previous;
        previous = current;
        if (current == UINT64_MAX || current < start) return -1;
        return double(current - start) / 1e6;
    }
};

// A single long hitch can fall outside even the p99 in a five-second
// report. Keep counts and context for the worst frame without a per-frame log.
struct FrameOutliers {
    unsigned over_16 = 0, over_33 = 0, over_50 = 0;
    double longest_ms = 0, present_ms = 0;
    FrameWaits waits{};
    double render_cpu_ms = -1, update_cpu_ms = -1;
    // Compare both threads over the same valid intervals. CPU time overlaps.
    unsigned paired = 0;
    double render_sum = 0, update_sum = 0;
    double mean_render() const { return paired ? render_sum / paired : -1; }
    double mean_update() const { return paired ? update_sum / paired : -1; }
    void add(double elapsed, double present, FrameWaits blocked, double render_cpu = -1, double update_cpu = -1) {
        if (render_cpu >= 0 && update_cpu >= 0) {
            ++paired;
            render_sum += render_cpu;
            update_sum += update_cpu;
        }
        over_16 += elapsed > 1000.0 / 60;
        over_33 += elapsed > 1000.0 / 30;
        over_50 += elapsed > 50;
        if (elapsed > longest_ms) {
            longest_ms = elapsed;
            present_ms = present;
            waits = blocked;
            render_cpu_ms = render_cpu;
            update_cpu_ms = update_cpu;
        }
    }
};

// Bounded storage for intervals between Present returns. Percentiles use
// nearest ranks over the last 1024 intervals at most, with no heap traffic.
struct PresentIntervals {
    std::array<double, 1024> ms{};
    std::size_t count = 0;
    void add(double elapsed) { ms[count++ % ms.size()] = elapsed; }
    std::array<double, 3> take() {
        const auto n = std::min(count, ms.size());
        count = 0;
        if (!n) return {};
        std::sort(ms.begin(), ms.begin() + n);
        return {ms[(n * 50 - 1) / 100], ms[(n * 95 - 1) / 100], ms[(n * 99 - 1) / 100]};
    }
};
// Must match the pinned Switch DXVK export in patch0005. Tick counters are
// microseconds of aggregate waits/queue inactivity, not GPU shader timings.
enum PerfCounter : unsigned {
    Draws, Dispatches, RenderPasses, Barriers, Submits, Presents,
    GpuWaits, GpuWaitUs, GpuIdleUs, CsWaits, CsWaitUs, CsIdleUs,
    CsChunks, CompileDone, CompileTotal, PerfCounterCount
};
using PerfStats = std::array<uint64_t, PerfCounterCount>;
inline PerfStats perf_delta(const PerfStats& now, const PerfStats& before) {
    PerfStats result{};
    for (unsigned i = 0; i < result.size(); ++i)
        result[i] = now[i] >= before[i] ? now[i] - before[i] : 0;
    return result;
}
}
