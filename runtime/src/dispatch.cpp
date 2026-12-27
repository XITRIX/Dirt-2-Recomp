// Indirect control flow: guest address -> generated function or import shim.
// Unknown targets are appended to recomp_discovered.txt so the next lift can
// include them as extra entry points.
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <memory>
#include <string>
#include <unordered_map>

#include "recomp/host.h"
#include "recomp/seh.h"

namespace rt {

namespace {

std::mutex g_mu;
std::unordered_map<uint32_t, recomp_fn> g_thunks;
std::unordered_map<uint32_t, recomp_fn> g_extra;  // functions registered at run time

constexpr uint32_t kAllocatedBase = kThunkBase + 0xC0000;
#if defined(__SWITCH2__) || defined(DIRT2_TEST_DIRECT_THUNKS)
// 150,782 of this image's 160,840 entries are 16-byte aligned. Populate
// one shared read-only index before any guest threads start. Leave holes,
// unaligned entries and other images to the ordinary lookup.
constexpr uint32_t kImageStart = 0x00400000;
constexpr uint32_t kImageSpan = 0x01000000;
constexpr bool image_slot(uint32_t offset) {
    return offset < kImageSpan && (offset & 15) == 0;
}
struct ImageIndex {
    recomp_fn slots[kImageSpan / 16]{};
    ImageIndex() {
        for (uint32_t i = 0; i < recomp_fn_count; ++i) {
            const auto& entry = recomp_fn_table[i];
            const auto offset = entry.addr - kImageStart;
            if (image_slot(offset)) slots[offset >> 4] = entry.fn;
        }
    }
};
const ImageIndex g_image;

// Imports, dynamically resolved shims and COM thunks share the last MiB.
std::atomic<recomp_fn> g_allocated[((uint64_t{1} << 32) - kThunkBase) >> 4]{};
bool allocated_slot(uint32_t addr) {
    return addr >= kThunkBase && (addr & 15) == 0;
}
inline recomp_fn direct_target(uint32_t addr) {
    const uint32_t offset = addr - kImageStart;
    if (image_slot(offset)) return g_image.slots[offset >> 4];
    if (allocated_slot(addr))
        return g_allocated[(addr - kThunkBase) >> 4].load(std::memory_order_acquire);
    return nullptr;
}
#endif

std::string g_discovery_log = "recomp_discovered.txt";

void record_unknown(uint32_t addr) {
    if (FILE* f = std::fopen(g_discovery_log.c_str(), "a")) {
        std::fprintf(f, "%08X\n", addr);
        std::fclose(f);
    }
}

}  // namespace

namespace {
void invalidate_cached();
}  // namespace

void set_discovery_log(const std::string& path) { g_discovery_log = path; }

uint32_t alloc_thunk(recomp_fn fn) {
    static std::atomic<uint32_t> next{kAllocatedBase};
    const uint32_t a = next.fetch_add(16);
    register_thunk(a, fn);
    return a;
}

void register_thunk(uint32_t addr, recomp_fn fn) {
#if defined(__SWITCH2__) || defined(DIRT2_TEST_DIRECT_THUNKS)
    // A nonstandard image can have generated functions in the reserved range.
    // Keep those addresses on the ordinary path so generated code wins.
    if (allocated_slot(addr) && (!recomp_fn_count || addr > recomp_fn_table[recomp_fn_count - 1].addr)) {
        g_allocated[(addr - kThunkBase) >> 4].store(fn, std::memory_order_release);
        return; // These slots never enter the per-thread cache.
    }
#endif
    std::lock_guard lk(g_mu);
    g_thunks[addr] = fn;
    invalidate_cached();  // retire cached mappings on every guest thread
}

namespace {

// A lookup cache must have one writer. Publishing address/function separately
// in shared slots allows colliding writers to publish A's address with B's
// function, even when readers recheck the address. Per-thread slots also avoid
// cache-line contention between the engine's workers.
constexpr uint32_t kCacheBits = 12;
// Keep the previous target alongside the current one. Two frequently
// alternating calls in the same bucket should not each pay a table search.
struct CacheSlot {
    uint32_t addr = 0, previous_addr = 0;
    recomp_fn fn = nullptr, previous_fn = nullptr;
    uint64_t generation = 0;
};
struct LookupCache {
    CacheSlot slots[1u << kCacheBits]{};
};
std::atomic<uint64_t> g_cache_generation{1};
// Keep only the owner pointer in static TLS. libnx reserves TLS inside supplied
// thread stacks, including the64KiB native watchdog/profiler stacks.
thread_local LookupCache* g_cache = nullptr;

[[gnu::noinline]] LookupCache* init_cache() {
    // Let TLS own the allocation but keep its constructor/destructor guard
    // and allocation off the path of every indirect call.
    static thread_local auto owner = std::make_unique<LookupCache>();
    return g_cache = owner.get();
}

CacheSlot& slot_for(LookupCache& cache, uint32_t addr) {
    return cache.slots[(addr * 0x9E3779B1u) >> (32 - kCacheBits)];
}

void invalidate_cached() { g_cache_generation.fetch_add(1, std::memory_order_release); }

[[gnu::noinline]] recomp_fn lookup_slow(uint32_t addr) {
    const RecompFnEntry* b = recomp_fn_table;
    const RecompFnEntry* e = recomp_fn_table + recomp_fn_count;
    const RecompFnEntry* it = std::lower_bound(b, e, addr, [](const RecompFnEntry& x, uint32_t a) { return x.addr < a; });
    if (it != e && it->addr == addr) return it->fn;
    std::lock_guard lk(g_mu);
    if (auto t = g_thunks.find(addr); t != g_thunks.end()) return t->second;
    if (auto t = g_extra.find(addr); t != g_extra.end()) return t->second;
    return nullptr;
}

}  // namespace

recomp_fn lookup(uint32_t addr) {
#if defined(__SWITCH2__) || defined(DIRT2_TEST_DIRECT_THUNKS)
    if (auto fn = direct_target(addr)) return fn;
    if (allocated_slot(addr)) return lookup_slow(addr);
#endif
    const uint64_t generation = g_cache_generation.load(std::memory_order_acquire);
    auto* cache = g_cache;
    if (!cache) cache = init_cache();
    CacheSlot& c = slot_for(*cache, addr);
    // Dynamic thunk registrations can arrive in bursts. Invalidate lazily
    // so no worker has to clear 4096 slots at once. A generation mismatch
    // must discard both ways, including on a failed lookup.
    if (c.generation == generation) {
        if (c.addr == addr && c.fn) return c.fn;
        if (c.previous_addr == addr && c.previous_fn) return c.previous_fn;
    } else {
        c = {};
        c.generation = generation;
    }
    recomp_fn fn = lookup_slow(addr);
    if (fn && addr) c = {addr, c.addr, fn, c.fn, generation};
    return fn;
}

uint32_t invoke(X86* c, uint32_t addr, std::initializer_list<uint32_t> args, bool callee_pops) {
    recomp_fn fn = lookup(addr);
    if (!fn) {
        record_unknown(addr);
        fatal("invoke: no function at 0x%08X", addr);
    }
    const uint32_t esp0 = c->esp;
    for (auto it = std::rbegin(args); it != std::rend(args); ++it) push32(c, *it);
    push32(c, kReturnSentinel);
    fn(c);
    if (!callee_pops) c->esp += uint32_t(args.size()) * 4;
    if (c->esp != esp0) log("invoke 0x%08X: stack imbalance %d bytes", addr, int(c->esp - esp0));
    c->esp = esp0;
    return c->eax;
}

}  // namespace rt

#if defined(__SWITCH2__) || defined(DIRT2_TEST_DIRECT_THUNKS)
[[gnu::noinline]] static void call_fallback(X86* c, uint32_t target);

extern "C" void recomp_call(X86* c, uint32_t target) {
    // Keep the entire common case a tail call. TLS, profiling scopes and
    // unknown-target recovery would otherwise require saving registers here.
#if defined(__SWITCH__) && !defined(DIRT2_SWITCH_RELEASE)
    if (rt::profile_indirect_enabled.load(std::memory_order_relaxed)) [[unlikely]]
        return call_fallback(c, target);
#endif
    if (auto fn = rt::direct_target(target)) return fn(c);
    return call_fallback(c, target);
}
static void call_fallback(X86* c, uint32_t target) {
#else
extern "C" void recomp_call(X86* c, uint32_t target) {
#endif
    if (recomp_fn fn = rt::lookup(target)) {
#if defined(__SWITCH__) && !defined(DIRT2_SWITCH_RELEASE)
        if (rt::profile_indirect_enabled.load(std::memory_order_relaxed)) {
            struct ContextScope {
                uint64_t previous;
                ~ContextScope() { rt::profile_indirect_context.store(previous, std::memory_order_relaxed); }
            } scope{rt::profile_indirect_context.load(std::memory_order_relaxed)};
            rt::profile_indirect_context.store((uint64_t(target) << 32) | rd32(c->esp), std::memory_order_relaxed);
            fn(c);
            return;
        }
#endif
        fn(c);
        return;
    }
    // A jump into the middle of an active function (catch continuation, __except block).
    recomp_resume_at(target);
    rt::record_unknown(target);
    rt::fatal("call to unknown target 0x%08X (return address 0x%08X)", target, rd32(c->esp));
}
