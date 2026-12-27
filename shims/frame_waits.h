#pragma once
#include <cstdint>

namespace shim {
// Owned by the guest thread. Snapshot only the presenting thread's waits.
struct FrameWaits {
    double total_ms = 0, longest_ms = 0;
    uint32_t notifier = 0, caller = 0;
    void add(double elapsed, uint32_t tid, uint32_t return_addr) {
        total_ms += elapsed;
        if (elapsed > longest_ms) {
            longest_ms = elapsed;
            notifier = tid;
            caller = return_addr;
        }
    }
};
inline thread_local FrameWaits frame_waits;
}
