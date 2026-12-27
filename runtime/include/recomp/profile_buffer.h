#pragma once
#include <array>
#include <cstddef>
#include <cstring>
#include <mutex>

namespace rt {
// Two bounded buffers. Producers only copy bytes under the queue lock.
// The profiler can block on storage without holding up a Present or wakeup.
template<size_t Capacity>
class ProfileBuffer {
    std::array<char, Capacity> buffers[2]{};
    std::mutex producer, consumer;
    unsigned current = 0;
    size_t used = 0;
public:
    bool append(const char* line, size_t length) {
        std::lock_guard lock(producer);
        if (length > Capacity - used) return false;
        std::memcpy(buffers[current].data() + used, line, length);
        used += length;
        return true;
    }

    template<class Writer>
    void flush(Writer write) {
        std::lock_guard drain(consumer);
        unsigned index;
        size_t length;
        {
            std::lock_guard lock(producer);
            if (!used) return;
            index = current;
            current ^= 1;
            length = used;
            used = 0;
        }
        write(buffers[index].data(), length);
    }
};
}
