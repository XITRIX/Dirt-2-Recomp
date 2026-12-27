"""Run production wait, registration, and signal code with a tiny handle table."""
import pathlib
import subprocess
import sys
import tempfile

source = pathlib.Path(sys.argv[1]).read_text()
body = source[source.index("struct WaitSample {"):source.index("// ---- critical sections:")]
harness = r"""
#include <algorithm>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>
using Clock = std::chrono::steady_clock;
namespace rt { uint32_t current_thread_id() { return 7; } }
struct KObject {
    enum class Kind { Event, Mutex, Semaphore, Thread, Timer };
    explicit KObject(Kind) {}
    virtual ~KObject() = default;
};
std::shared_ptr<KObject> handles[8];
template<class T> auto handle_as(uint32_t h) { return std::dynamic_pointer_cast<T>(handles[h]); }
constexpr int ERROR_INVALID_HANDLE = 6;
void set_last_error(int e) { assert(e == ERROR_INVALID_HANDLE); }
""" + body + r"""
int main() {
    Waiter waiter;
    WaitSample signal;
    waiter.sample = &signal;
    waiter.notify();
    assert(waiter.notified && signal.signal_tid == 7);
    signal.signal_tid = 11;
    waiter.notify();
    assert(signal.signal_tid == 11); // pending wake cannot be overwritten
    auto event = std::make_shared<Event>(false, true);
    handles[1] = event;
    handles[2] = std::make_shared<Semaphore>(1, 2);
    auto single = [](uint32_t h, uint32_t ms) {
        WaitRef ref;
        return wait_handles({&h, 1}, {&ref, 1}, false, ms);
    };
    assert(single(0, 0) == WAIT_FAILED);
    assert(single(1, 0) == 0 && !event->set);
    assert(single(1, 0) == WAIT_TIMEOUT && event->waiters.capacity() == 0);
    uint32_t ids[] = {1, 2};
    WaitRef refs[2];
    assert(wait_handles(ids, refs, true, 0) == WAIT_TIMEOUT);
    assert(wait_handles(ids, refs, false, 0) == 1);
    assert(single(2, 0) == WAIT_TIMEOUT);
    assert(single(1, 2) == WAIT_TIMEOUT && event->waiters.empty());
    auto timer = std::make_shared<Timer>(false);
    handles[3] = timer;
    timer->due = Clock::now() + std::chrono::milliseconds(2);
    timer->active = true;
    assert(single(3, INFINITE) == 0 && !timer->active);
    for (int i = 0; i < 100; ++i) {
        std::thread producer([&] {
            for (;;) {
                { std::lock_guard lock(event->mu); if (!event->waiters.empty()) break; }
                std::this_thread::yield();
            }
            modify<Event>(1, [](Event& e) { e.set = true; return 1u; });
            modify<Semaphore>(2, [](Semaphore& s) { ++s.count; return 1u; });
        });
        assert(wait_handles(ids, refs, true, 1000) == 0);
        producer.join();
        assert(event->waiters.empty() && refs[1]->waiters.empty() && !event->set);
    }
    // Distinct handles to the same object must not lock it twice.
    handles[4] = handles[1];
    uint32_t alias[] = {4, 1};
    assert(wait_handles(alias, refs, false, 1) == WAIT_TIMEOUT);
    // Opposite handle orders, wait-all competing with single waits,
    // multiple permits released before the earlier waiters resume.
    auto sem = handle_as<Semaphore>(2);
    sem->max = 10000;
    auto manual = std::make_shared<Event>(true, true);
    handles[5] = manual;
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) threads.emplace_back([&, i] {
        uint32_t order[] = {i % 2 ? 2u : 5u, i % 2 ? 5u : 2u};
        WaitRef local[2];
        for (int j = 0; j < 500; ++j) {
            if (i < 4) assert(single(2, 2000) == 0);
            else assert(wait_handles(order, local, true, 2000) == 0);
        }
    });
    for (;;) {
        { std::lock_guard lk(sem->mu); if (sem->waiters.size() == 8) break; }
        std::this_thread::yield();
    }
    for (int i = 0; i < 4000; ++i) {
        modify<Semaphore>(2, [](Semaphore& s) { ++s.count; return 1u; });
        if (!(i % 7)) std::this_thread::yield();
    }
    for (auto& thread : threads) thread.join();
    assert(!sem->count && sem->waiters.empty() && manual->waiters.empty());
    // A slow unrelated event cannot stall the signaler.
    WaitSample sample;
    std::thread producer([&] {
        for (;;) {
            { std::lock_guard lk(event->mu); if (!event->waiters.empty()) break; }
            std::this_thread::yield();
        }
        modify<Event>(1, [](Event& e) { e.set = true; return 1u; });
    });
    std::lock_guard held(manual->mu);
    assert(wait_handles({ids, 1}, {refs, 1}, false, 2000, &sample) == 0);
    producer.join();
    assert(sample.signal_tid == 7 && sample.notified != Clock::time_point{});
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = pathlib.Path(tmp) / 'waits.cpp'
    path.write_text(harness)
    exe = path.with_suffix('')
    sdk = ['-isysroot', sys.argv[3]] if len(sys.argv) > 3 and sys.argv[3] else []
    subprocess.run([sys.argv[2], *sdk, '-std=c++20', '-pthread', '-UNDEBUG', str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True, timeout=15)
