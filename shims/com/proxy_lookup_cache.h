#pragma once
#include <array>
#include <cstdint>
#include <cstddef>

// Per-thread cache only. The owner publishes a new generation when a proxy is
// retired, and fills a miss while holding the same mutex as its object registry.
// This cache neither owns objects nor changes COM reference-counting rules.
template <typename Pointer, std::size_t Slots = 64>
class ProxyLookupCache {
    static_assert(Slots && !(Slots & (Slots - 1)));
    static constexpr std::size_t Ways = Slots < 4 ? Slots : 4;
    static constexpr std::size_t Sets = Slots / Ways;
    // A generation change invalidates every way in a set together. Store
    // tags next to one another and touch only the matched host pointer.
    struct alignas(64) Set {
        std::array<uint32_t, Ways> guests{};
        std::array<Pointer, Ways> hosts{};
        uint64_t generation = 0;
        uint8_t next = 0;
    };
    std::array<Set, Sets> sets{};
    mutable uint64_t hits = 0, misses = 0;
    uint64_t receiver_generation = 0;
    Pointer receiver_host{};
    uint32_t receiver_guest = 0;
    uint64_t receiver_hits = 0;
    static std::size_t index(uint32_t guest) {
        // Low-bit masking preserved allocator strides: proxies separated by
        // 1024 bytes all evicted one another in the former64-slot direct map.
        // Use the high product bits and four ways without enlarging the table.
        const uint32_t hash = (guest >> 4) * 0x9E3779B1u;
        return std::size_t((uint64_t(hash) * Sets) >> 32);
    }
public:
    // The device context is usually the receiver of consecutive draw calls.
    // Argument lookups must not evict this entry. Use exactly the same
    // lifetime check as the four-way cache, including on address reuse.
    Pointer find_receiver(uint32_t guest, uint64_t generation) {
        if (guest && guest == receiver_guest && generation == receiver_generation) {
            ++hits;
            ++receiver_hits;
            return receiver_host;
        }
        auto host = find(guest, generation);
        if (host) {
            receiver_guest = guest;
            receiver_generation = generation;
            receiver_host = host;
        }
        return host;
    }
    uint64_t take_receiver_hits() {
        auto result = receiver_hits;
        receiver_hits = 0;
        return result;
    }
    Pointer find(uint32_t guest, uint64_t generation) const {
        const Set& set = sets[index(guest)];
        if (guest && set.generation == generation) {
            for (std::size_t i = 0; i < Ways; ++i) {
                if (set.guests[i] == guest) {
                    ++hits;
                    return set.hosts[i];
                }
            }
        }
        ++misses;
        return nullptr;
    }
    void put(uint32_t guest, uint64_t generation, Pointer host) {
        if (guest == receiver_guest) receiver_guest = 0;
        Set& set = sets[index(guest)];
        if (set.generation != generation) {
            set.guests.fill(0);
            set.next = 0;
            set.generation = generation;
        }
        for (std::size_t i = 0; i < Ways; ++i) {
            if (set.guests[i] == guest || !set.guests[i]) {
                set.guests[i] = guest;
                set.hosts[i] = host;
                return;
            }
        }
        set.guests[set.next] = guest;
        set.hosts[set.next] = host;
        set.next = uint8_t((set.next + 1) % Ways);
    }
    // Called on the owning thread only; no shared per-call counter contention.
    std::array<uint64_t, 2> take_statistics() const {
        const std::array<uint64_t, 2> result{hits, misses};
        hits = misses = 0;
        return result;
    }
};
