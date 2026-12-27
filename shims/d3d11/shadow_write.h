#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
#include <arm_neon.h>
#include <bit>
#endif

namespace shim::d3d11 {
// Separate guest and native allocations never overlap. Stream large
// uploads forwards with paired vector loads/stores. No destination reads,
// overlap checks or repeated writes at either end of the mapped region.
inline void write_shadow_full(void* destination, const void* shadow, size_t size) {
    auto* dst = static_cast<uint8_t*>(destination);
    const auto* src = static_cast<const uint8_t*>(shadow);
#if defined(__SWITCH2__) && defined(__aarch64__) && defined(__ARM_NEON)
    if (size >= 256 && !(reinterpret_cast<uintptr_t>(dst) & 15)) {
        do {
            const auto a = vld1q_u8(src);
            const auto b = vld1q_u8(src + 16);
            const auto c = vld1q_u8(src + 32);
            const auto d = vld1q_u8(src + 48);
            vst1q_u8(dst, a);
            vst1q_u8(dst + 16, b);
            vst1q_u8(dst + 32, c);
            vst1q_u8(dst + 48, d);
            dst += 64;
            src += 64;
            size -= 64;
        } while (size >= 64);
    }
#endif
    if (size) std::memcpy(dst, src, size);
}

// NO_OVERWRITE permits writes only to the region the application updates.
// Copying an entire persistent shadow also writes regions still read by the
// GPU, even if their values happen to be unchanged. Never read the host map:
// it can be write-combined memory. Compare against a normal-memory baseline.
template<bool Refresh = false>
inline size_t write_shadow_changes(void* destination, const void* shadow,
                                   std::conditional_t<Refresh, void*, const void*> baseline, size_t size) {
    auto* dst = static_cast<uint8_t*>(destination);
    const auto* src = static_cast<const uint8_t*>(shadow);
    auto* old = static_cast<std::conditional_t<Refresh, uint8_t*, const uint8_t*>>(baseline);
    size_t written = 0, i = 0;
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
    // Compare each group once, before writing any part of it. Narrow the
    // comparison to four bits per byte, low address first. Never over-store
    // an unchanged byte, including at the end of a mapping.
    for (; size - i >= 16; i += 16) {
#if defined(__SWITCH2__)
        // Most of a NO_OVERWRITE mapping is untouched. Check 64 bytes
        // per branch while clean, then resolve mixed blocks exactly.
        while ((i & 63) == 0 && size - i >= 64) {
            const auto a = veorq_u8(vld1q_u8(src + i), vld1q_u8(old + i));
            const auto b = veorq_u8(vld1q_u8(src + i + 16), vld1q_u8(old + i + 16));
            const auto c = veorq_u8(vld1q_u8(src + i + 32), vld1q_u8(old + i + 32));
            const auto d = veorq_u8(vld1q_u8(src + i + 48), vld1q_u8(old + i + 48));
            if (vmaxvq_u8(vorrq_u8(vorrq_u8(a, b), vorrq_u8(c, d)))) break;
            i += 64;
        }
        if (size - i < 16) break;
#endif
        const auto equal = vceqq_u8(vld1q_u8(src + i), vld1q_u8(old + i));
        const auto packed = vshrn_n_u16(vreinterpretq_u16_u8(equal), 4);
        uint64_t dirty = ~vget_lane_u64(vreinterpret_u64_u8(packed), 0);
        if (!dirty) continue;
        // Only the private comparison buffer may receive the whole group.
        if constexpr (Refresh) std::memcpy(old + i, src + i, 16);
        if (dirty == UINT64_MAX) {
            std::memcpy(dst + i, src + i, 16);
            written += 16;
            continue;
        }
        while (dirty) {
            const unsigned start = std::countr_zero(dirty);
            const unsigned bits = std::countr_one(dirty >> start);
            const size_t first = i + start / 4;
            std::memcpy(dst + first, src + first, bits / 4);
            written += bits / 4;
            dirty &= ~(((uint64_t{1} << bits) - 1) << start);
        }
    }
#endif
    while (i < size) {
        if (size - i >= 64 && std::memcmp(src + i, old + i, 64) == 0) { i += 64; continue; }
        if (src[i] == old[i]) { ++i; continue; }
        const size_t first = i++;
        while (i < size && src[i] != old[i]) ++i;
        std::memcpy(dst + first, src + first, i - first);
        if constexpr (Refresh) std::memcpy(old + first, src + first, i - first);
        written += i - first;
    }
    return written;
}

// Each guest shadow owns its comparison buffer. Between Unmap and the next
// Map the application has no access to the mapped pointer. Keep the snapshot
// synchronized as we upload dirty bytes, and resnapshot on any other map mode.
class ShadowBaseline {
    std::vector<uint8_t> bytes;
    bool current = false;
public:
    void invalidate() { current = false; }
    bool begin(const void* shadow, size_t size) {
        const bool reuse = current && bytes.size() == size;
        current = false; // a second Map without an intervening Unmap must recopy
        if (!reuse) {
            bytes.resize(size);
            if (size) std::memcpy(bytes.data(), shadow, size);
        }
        return reuse;
    }
    size_t upload(void* dst, const void* shadow) {
        const size_t written = write_shadow_changes<true>(dst, shadow, bytes.data(), bytes.size());
        current = true;
        return written;
    }
};
} // namespace shim::d3d11
