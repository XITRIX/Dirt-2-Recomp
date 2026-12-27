#include "shims/com/proxy_lookup_cache.h"
#include <cassert>
#include <map>
#include <random>
#include <cstdio>
int main() {
    ProxyLookupCache<void*, 8> cache;
    int a = 1, b = 2;
    {
        ProxyLookupCache<void*, 4> receivers;
        assert(!receivers.find_receiver(0, 0));
        receivers.put(0x10, 1, &a);
        assert(receivers.find_receiver(0x10, 1) == &a);
        for (unsigned i = 2; i < 10; ++i) receivers.put(i * 16, 1, &b);
        assert(!receivers.find(0x10, 1));
        assert(receivers.find_receiver(0x10, 1) == &a);
        assert(receivers.take_receiver_hits() == 1 && receivers.take_receiver_hits() == 0);
        assert(!receivers.find_receiver(0x10, 2));
        receivers.put(0x10, 2, &b);
        assert(receivers.find_receiver(0x10, 2) == &b);
        receivers.put(0x10, 2, &a);
        assert(receivers.find_receiver(0x10, 2) == &a);
        const auto counts = receivers.take_statistics();
        assert(counts[0] == 4 && counts[1] == 3);
    }
    assert(!cache.find(0, 1));
    cache.put(0x1000, 1, &a);
    assert(cache.find(0x1000, 1) == &a);
    // Retirement invalidates every thread's previous generation. Reusing the
    // native address for a different proxy must not resurrect the old proxy.
    assert(!cache.find(0x1000, 2));
    cache.put(0x1010, 2, &a);
    assert(!cache.find(0x1000, 2));
    cache.put(0x1000, 2, &b);
    assert(cache.find(0x1000, 2) == &b);
    // Force collisions, removals and re-creations against an authoritative
    // registry, including stable references across unrelated insertions.
    std::map<uint32_t, void*> registry;
    uint64_t generation = 3;
    std::mt19937 random(7);
    for (unsigned i = 0; i < 100000; ++i) {
        const uint32_t key = 0x1000 + 16 * (random() % 32);
        switch (random() % 4) {
        case 0: registry.erase(key); ++generation; break;
        case 1: registry[key] = random() % 2 ? &a : &b; ++generation; break;
        default: {
            const auto it = registry.find(key);
            void* expected = it == registry.end() ? nullptr : it->second;
            void* found = cache.find(key, generation);
            if (found) assert(found == expected);
            else if (expected) cache.put(key, generation, expected);
            break;
        }
        }
    }
    // Sweep a stable set larger than the previous 256-entry cache.
    ProxyLookupCache<void*, 2048> expanded;
    ProxyLookupCache<void*, 256> previous;
    for (unsigned i = 0; i < 10240; ++i) {
        const auto key = 0x20000010u + (i % 1024) * 32;
        if (!expanded.find(key, 1)) expanded.put(key, 1, &a);
        if (!previous.find(key, 1)) previous.put(key, 1, &a);
    }
    const auto new_hits = expanded.take_statistics()[0], old_hits = previous.take_statistics()[0];
    assert(new_hits >= 9000 && new_hits > old_hits);
    assert(!expanded.find(0x20000010u, 2));
    ProxyLookupCache<void*, 4096> larger;
    for (unsigned i = 0; i < 24576; ++i) {
        const auto key = 0x30000010u + (i % 3072) * 32;
        if (!larger.find(key, 1)) larger.put(key, 1, &a);
        if (!expanded.find(key, 1)) expanded.put(key, 1, &a);
    }
    assert(larger.take_statistics()[0] > expanded.take_statistics()[0]);
    assert(!larger.find(0x30000010u, 2));
    std::printf("1024 live proxies: %llu -> %llu hits / 10240\n",
                (unsigned long long)old_hits, (unsigned long long)new_hits);
    // Allocator-aligned live proxies can share all six low index bits. A
    // cyclic working set must stay hot rather than repeatedly lock/hash the
    // authoritative registry. Compare with the actual former indexing rule.
    for (uint32_t stride : {32u, 64u, 128u, 1024u, 4096u}) {
        ProxyLookupCache<void*> aligned;
        struct OldEntry { uint32_t guest = 0; void* host = nullptr; };
        OldEntry old[64]{};
        uint64_t old_hits = 0;
        for (unsigned i = 0; i < 10000; ++i) {
            const uint32_t key = 0x20000010u + (i % 16) * stride;
            if (auto* found = aligned.find(key, 9)) assert(found == &a);
            else aligned.put(key, 9, &a);
            auto& e = old[((key >> 4) * 0x9E3779B1u) & 63];
            if (e.guest == key && e.host) ++old_hits;
            else e = {key, &a};
        }
        const auto stats = aligned.take_statistics();
        assert(stats[0] + stats[1] == 10000);
        assert(stats[0] >= 9900);
        assert(aligned.take_statistics()[0] == 0);
        std::printf("stride%u: old hits%llu, new hits%llu/10000\n", stride,
                    (unsigned long long)old_hits, (unsigned long long)stats[0]);
    }

}
