#include "shims/d3d11/shadow_write.h"
#include "shims/d3d11/map_shadows.h"
#include "shims/d3d11/perf_stats.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

int main() {
    // Both subresources collide in the recent map. Releasing a proxy
    // must clear every cached node and leave other resources usable.
    shim::d3d11::MapShadows<unsigned> shadows;
    for (unsigned i = 1; i <= 4096; ++i) {
        shadows.get({16 * i, 0}) = i;
        shadows.get({16 * i, 512}) = i + 4096;
    }
    for (unsigned i = 1; i <= 4096; ++i) {
        assert(*shadows.find({16 * i, 0}) == i);
        assert(*shadows.find({16 * i, 512}) == i + 4096);
        assert(!shadows.find({16 * i, 3}));
        assert(shadows.get({16 * i, 0}) == i);
        unsigned released = 0;
        shadows.release(16 * i, [&](unsigned value) { released += value; });
        assert(released == 2 * i + 4096);
        assert(!shadows.find({16 * i, 0}) && !shadows.find({16 * i, 512}));
        assert(shadows.get({16 * i, 0}) == 0);
    }
    shim::d3d11::CpuInterval cpu;
    assert(cpu.add(1000000) == -1);
    assert(cpu.add(3500000) == 2.5);
    assert(cpu.add(UINT64_MAX) == -1);
    assert(cpu.add(9000000) == -1);
    assert(cpu.add(8000000) == -1);
    assert(cpu.add(8000000) == 0);
    shim::d3d11::FrameOutliers outliers;
    assert(outliers.mean_render() == -1 && outliers.mean_update() == -1);
    shim::FrameWaits waits;
    waits.add(7, 264, 0x1234);
    waits.add(1, 344, 0x5678);
    outliers.add(1000.0 / 60, 0.1, {});
    outliers.add(1000.0 / 30, 0.2, {});
    outliers.add(57, 0.3, waits, 12.5, 23);
    outliers.add(50, 0.4, {});
    assert(outliers.over_16 == 3 && outliers.over_33 == 2 && outliers.over_50 == 1);
    assert(outliers.longest_ms == 57 && outliers.present_ms == 0.3);
    assert(outliers.render_cpu_ms == 12.5 && outliers.update_cpu_ms == 23);
    assert(outliers.waits.total_ms == 8 && outliers.waits.longest_ms == 7);
    assert(outliers.waits.notifier == 264 && outliers.waits.caller == 0x1234);
    outliers.add(12, 0.1, {}, 7.5, 9.0);
    outliers.add(13, 0.1, {}, -1, 1.0);
    outliers.add(14, 0.1, {}, 5.0, -1);
    assert(outliers.paired == 2 && outliers.mean_render() == 10 && outliers.mean_update() == 16);
    shim::d3d11::PresentIntervals intervals;
    for (int i = 100; i; --i) intervals.add(i);
    const auto stats = intervals.take();
    assert(stats[0] == 50 && stats[1] == 95 && stats[2] == 99);
    assert(intervals.take()[2] == 0);
    for (int i = 0; i < 2048; ++i) intervals.add(i < 1024 ? 1 : 7);
    assert(intervals.take()[0] == 7);
    std::array<uint8_t, 257> baseline{}, shadow{}, native{};
    uint32_t seed = 12345;
    for (unsigned run = 0; run < 1000; ++run) {
        size_t dirty = 0;
        for (size_t i = 0; i < shadow.size(); ++i) {
            seed = seed * 1664525 + 1013904223;
            baseline[i] = uint8_t(seed >> 24);
            shadow[i] = seed & 7 ? baseline[i] : uint8_t(baseline[i] ^ 0x55);
            native[i] = 0xDA;
            dirty += shadow[i] != baseline[i];
        }
        assert(shim::d3d11::write_shadow_changes(native.data(), shadow.data(), baseline.data(), shadow.size()) == dirty);
        for (size_t i = 0; i < shadow.size(); ++i)
            assert(native[i] == (shadow[i] != baseline[i] ? shadow[i] : 0xDA));
    }
    // Every dirty-byte pattern, including runs ending on the last lane.
    for (unsigned mask = 0; mask < 65536; ++mask) {
        baseline.fill(0);
        native.fill(0xDA);
        unsigned count = 0;
        for (unsigned i = 1; i <= 16; ++i) {
            shadow[i] = (mask >> (i - 1)) & 1;
            count += shadow[i];
        }
        assert(shim::d3d11::write_shadow_changes(native.data()+1, shadow.data()+1, baseline.data()+1, 16) == count);
        for (unsigned i = 1; i <= 16; ++i) assert(native[i] == (shadow[i] ? 1 : 0xDA));
        assert(native[0] == 0xDA && native[17] == 0xDA);
    }
    // Check aligned streaming stores and the unaligned fallback, including
    // short tails and sentinels immediately outside each upload.
    alignas(64) std::array<uint8_t, 4160> bytes{}, output{}, expected{};
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = uint8_t(i * 13);
    for (size_t n = 0; n <= 4096; ++n) {
        for (size_t offset : {16u, 17u}) {
            output.fill(0x5a);
            expected.fill(0x5a);
            std::memcpy(expected.data() + offset, bytes.data() + n % 16, n);
            shim::d3d11::write_shadow_full(output.data() + offset, bytes.data() + n % 16, n);
            assert(output == expected);
        }
    }
    // Untouched ranges stand in for GPU-owned data. Any write there faults,
    // catching full-buffer copies as well as over-wide aligned dirty spans.
    const size_t page = size_t(sysconf(_SC_PAGESIZE));
    auto* mapped = static_cast<uint8_t*>(mmap(nullptr, page * 3, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0));
    assert(mapped != MAP_FAILED);
    std::vector<uint8_t> old(page * 3, 0), current(old);
    current[page] = 1; current[page * 2 - 1] = 2;
    assert(mprotect(mapped, page, PROT_READ) == 0);
    assert(mprotect(mapped + page * 2, page, PROT_READ) == 0);
    assert(shim::d3d11::write_shadow_changes(mapped, current.data(), old.data(), old.size()) == 2);
    assert(mapped[page] == 1 && mapped[page * 2 - 1] == 2);
    shim::d3d11::ShadowBaseline snapshot;
    assert(!snapshot.begin(old.data(), old.size()));
    assert(snapshot.upload(mapped, current.data()) == 2);
    assert(snapshot.begin(current.data(), current.size()));
    assert(snapshot.upload(mapped, current.data()) == 0);
    assert(snapshot.begin(current.data(), current.size()));
    assert(snapshot.upload(mapped, old.data()) == 2);
    assert(mapped[page] == 0 && mapped[page * 2 - 1] == 0);
    assert(munmap(mapped, page * 3) == 0);

    // Alternate discard, resized, consecutive and interrupted partial maps.
    // Compare against a fresh snapshot of the guest bytes on every call.
    for (size_t size : {1u, 15u, 16u, 17u, 63u, 64u, 65u, 127u, 256u, 36000u}) {
        std::vector<uint8_t> guest(size + 2, 0), target(size + 2), reference(size + 2);
        for (unsigned round = 0; round < 80; ++round) {
            if (round % 13 == 3) {
                snapshot.invalidate();
                guest[1] ^= 0x55;
            }
            const auto prior = guest;
            const bool reused = snapshot.begin(guest.data() + 1, size);
            assert(reused == (round != 0 && round % 13 != 3));
            if (round % 17 == 2) assert(!snapshot.begin(guest.data() + 1, size));
            std::fill(target.begin(), target.end(), 0x5a);
            reference = target;
            size_t changed = 0;
            for (size_t i = 1; i <= size; ++i) {
                seed = seed * 1664525 + 1013904223;
                if (round % 4 == 0 || (round % 4 == 1 && i <= 25) ||
                    (round % 4 == 2 && (seed & 31) == 0)) guest[i] ^= 0x7f;
                if (prior[i] != guest[i]) {
                    ++changed;
                    reference[i] = guest[i];
                }
            }
            assert(snapshot.upload(target.data() + 1, guest.data() + 1) == changed);
            assert(target == reference);
        }
    }
}
