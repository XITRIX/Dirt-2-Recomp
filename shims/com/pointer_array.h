#pragma once
#include <array>
#include <vector>
#include <cstdint>
#include <algorithm>

// Synchronous input-only calls consume the translated pointers before returning.
// Fill each element once. No tuple moves or zeroing unused stack slots.
template <typename Pointer, typename Resolve, typename Bind>
void with_pointer_inputs(uint32_t source, uint32_t count, Resolve resolve, Bind bind) {
    if (!source || !count) return bind(nullptr);
    if (count == 1) {
        Pointer one = resolve(source);
        return bind(&one);
    }
    if (count <= 16) {
        Pointer local[16];
        for (uint32_t i = 0; i < count; ++i) local[i] = resolve(source + i * 4);
        return bind(local);
    }
    std::vector<Pointer> large(count);
    for (uint32_t i = 0; i < count; ++i) large[i] = resolve(source + i * 4);
    bind(large.data());
}

// Most resource-binding calls contain only a few pointers. Keep those on the
// call's stack; larger valid arrays still use dynamically sized storage.
template <typename Pointer, unsigned Capacity = 16>
class PointerArray {
    std::array<Pointer, Capacity> local{};
    std::vector<Pointer> overflow;
    uint32_t size = 0;
public:
    Pointer* resize(uint32_t count, bool clear = false) {
        size = count;
        if (count > Capacity) overflow.resize(count);
        Pointer* result = data();
        if (clear && count) std::fill_n(result, count, nullptr);
        return result;
    }
    Pointer* data() { return !size ? nullptr : (size <= Capacity ? local.data() : overflow.data()); }
    Pointer& operator[](uint32_t i) { return data()[i]; }
};
