#pragma once
#include "shadow_write.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <pthread.h>

namespace shim::d3d11 {
// One producer (the bridge holds g_mu). Only a single synchronous Unmap
// owns the pointers. No graphics API calls or guest callbacks on helpers.
class UploadWorker {
    static constexpr size_t chunk = 128 * 1024;
    struct Helper {
        pthread_t thread{};
        std::condition_variable ready;
        UploadWorker* owner = nullptr;
        unsigned index = 0;
    };
    std::array<Helper, 2> helpers{};
    std::mutex mutex;
    std::condition_variable finished;
    unsigned started = 0, eligible = 0, running = 0;
    uint64_t generation = 0;
    bool stopping = false;
    uint8_t* dst = nullptr;
    const uint8_t* src = nullptr;
    size_t bytes = 0, second_bytes = 0;
    std::atomic<size_t> next{0};

    size_t drain() {
        size_t copied = 0;
        for (;;) {
            const auto offset = next.fetch_add(chunk, std::memory_order_relaxed);
            if (offset >= bytes) return copied;
            const auto count = std::min(chunk, bytes - offset);
            write_shadow_full(dst + offset, src + offset, count);
            copied += count;
        }
    }

    void run(Helper& helper) {
        uint64_t last = 0;
        std::unique_lock lock(mutex);
        for (;;) {
            helper.ready.wait(lock, [&] {
                return stopping || (last != generation && helper.index < eligible);
            });
            if (stopping) return;
            last = generation;
            ++running;
            lock.unlock();
            const auto copied = drain();
            lock.lock();
            if (helper.index == 1) second_bytes = copied;
            if (--running == 0) finished.notify_one();
        }
    }

public:
    static constexpr size_t minimum = 512 * 1024;
    static constexpr size_t second_minimum = 2 * 1024 * 1024;
    explicit UploadWorker(bool enabled, unsigned limit = 1) {
        pthread_attr_t attr;
        if (!enabled || !limit || pthread_attr_init(&attr) != 0) return;
        if (pthread_attr_setstacksize(&attr, 128 * 1024) == 0) {
            for (auto& helper : helpers) {
                helper.owner = this;
                helper.index = started;
                if (pthread_create(&helper.thread, &attr, [](void* arg) -> void* {
                    auto& h = *static_cast<Helper*>(arg);
                    h.owner->run(h);
                    return nullptr;
                }, &helper) != 0) break;
                if (++started == limit) break;
            }
        }
        pthread_attr_destroy(&attr);
    }
    ~UploadWorker() {
        if (!started) return;
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        for (unsigned i = 0; i < started; ++i) {
            helpers[i].ready.notify_one();
            pthread_join(helpers[i].thread, nullptr);
        }
    }
    bool available() const { return started != 0; }
    unsigned helper_count() const { return started; }

    // Only wake the second helper for large uploads. Small transfers and
    // failed thread creation retain the original synchronous path.
    size_t copy(void* destination, const void* source, size_t size, size_t* second = nullptr) {
        if (second) *second = 0;
        if (!started || size < minimum) {
            write_shadow_full(destination, source, size);
            return 0;
        }
        std::unique_lock lock(mutex);
        dst = static_cast<uint8_t*>(destination);
        src = static_cast<const uint8_t*>(source);
        bytes = size;
        second_bytes = 0;
        next.store(0, std::memory_order_relaxed);
        ++generation;
        const unsigned wake = size >= second_minimum ? started : 1;
        eligible = wake;
        lock.unlock();
        for (unsigned i = 0; i < wake; ++i) helpers[i].ready.notify_one();
        const auto local = drain();
        lock.lock();
        // Cancel late wakeups and join every outstanding claim before the
        // caller can unmap. Each helper can enter this generation only once.
        eligible = 0;
        finished.wait(lock, [&] { return running == 0; });
        if (second) *second = second_bytes;
        dst = nullptr;
        src = nullptr;
        return size - local;
    }
};
} // namespace shim::d3d11
