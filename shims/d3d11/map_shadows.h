#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <utility>

namespace shim::d3d11 {
// The bridge holds its registry mutex for every operation. std::map
// keeps node addresses stable across inserts and unrelated erasures.
template<class Value>
class MapShadows {
    using Key = std::pair<uint32_t, uint32_t>;
    using Table = std::map<Key, Value>;
    Table table;
#if defined(__SWITCH2__)
    using Node = typename Table::value_type;
    std::array<Node*, 512> recent{};
    Node*& slot(Key key) {
        const uint32_t hash = (key.first >> 4) * 0x9e3779b1u;
        return recent[((hash >> 23) ^ key.second) & 511u];
    }
#endif
public:
    Value& get(Key key) {
#if defined(__SWITCH2__)
        auto& hit = slot(key);
        if (hit && hit->first == key) return hit->second;
        hit = &*table.try_emplace(key).first;
        return hit->second;
#else
        return table[key];
#endif
    }
    Value* find(Key key) {
#if defined(__SWITCH2__)
        auto* hit = slot(key);
        if (hit && hit->first == key) return &hit->second;
#endif
        auto it = table.find(key);
        return it == table.end() ? nullptr : &it->second;
    }
    template<class Release>
    void release(uint32_t proxy, Release free_shadow) {
        auto it = table.lower_bound({proxy, 0});
        while (it != table.end() && it->first.first == proxy) {
#if defined(__SWITCH2__)
            auto& hit = slot(it->first);
            if (hit == &*it) hit = nullptr;
#endif
            free_shadow(it->second);
            it = table.erase(it);
        }
    }
};
} // namespace shim::d3d11
