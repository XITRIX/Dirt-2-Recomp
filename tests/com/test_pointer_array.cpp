#include "shims/com/pointer_array.h"
#include <cassert>
#include <array>
#include <utility>
int main() {
    PointerArray<int*> a;
    std::array<int, 128> objects{};
    for (unsigned source : {0u, 0x1234u}) {
        for (unsigned count : {0u, 1u, 2u, 16u, 17u, 128u}) {
            unsigned reads = 0, calls = 0;
            auto object = [&](unsigned i) { return i % 3 == 1 ? nullptr : &objects[i]; };
            with_pointer_inputs<int*>(source, count, [&](uint32_t addr) {
                assert(source && reads < count && addr == source + 4 * reads);
                return object(reads++);
            }, [&](int* const* values) {
                ++calls;
                assert(bool(values) == bool(source && count));
                if (values)
                    for (unsigned i = 0; i < count; ++i) assert(values[i] == object(i));
            });
            assert(calls == 1 && reads == (source ? count : 0));
        }
    }
    for (unsigned count : {0u, 1u, 16u, 17u, 128u, 3u, 0u}) {
        auto* p = a.resize(count);
        assert((p != nullptr) == (count != 0));
        for (unsigned i = 0; i < count; ++i) p[i] = &objects[i];
        for (unsigned i = 0; i < count; ++i) assert(a[i] == &objects[i]);
        auto moved = std::move(a);
        for (unsigned i = 0; i < count; ++i) assert(moved[i] == &objects[i]);
        a = std::move(moved);
        // Getter calls must clear prior input values on both stack and heap
        // paths, including a large getter followed by a small one.
        p = a.resize(count, true);
        for (unsigned i = 0; i < count; ++i) assert(p[i] == nullptr);
    }
}
