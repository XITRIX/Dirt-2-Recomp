#pragma once

#if defined(__SWITCH2__) && !defined(DIRT2_SWITCH_RELEASE)
#include "recomp/host.h"
#include <switch/arm/counter.h>
#include <cstdlib>

namespace shim {
// Track gaps that single-object wait samples cannot explain. Use the same
// buffered telemetry path and only consult the guest thread ID on slow calls.
class UpdateTiming {
    const char* operation;
    uint32_t value;
    uint64_t start;
    static bool enabled() {
        static const bool trace = [] {
            const char* e = std::getenv("DIRT2_PROFILE_WAITS");
            return e && e[0] == '1';
        }();
        return trace;
    }
public:
    UpdateTiming(const char* name, uint32_t argument)
        : operation(name), value(argument), start(enabled() ? armGetSystemTick() : 0) {}
    ~UpdateTiming() {
        if (!start) return;
        const auto elapsed = armTicksToNs(armGetSystemTick() - start);
        if (elapsed >= 16000000 && rt::current_thread_id() == 264)
            rt::log("perf-update-call: %s argument %08X elapsed %.3f ms", operation, value, elapsed / 1e6);
    }
};
} // namespace shim
#endif
