#include "recomp/profile_buffer.h"
#include <atomic>
#include <cassert>
#include <string>
#include <thread>

int main() {
    rt::ProfileBuffer<8> queue;
    assert(queue.append("abcd", 4));
    assert(!queue.append("12345", 5));
    assert(queue.append("efgh", 4));
    std::string written;
    // Simulate a slow storage write. Producers must still be able to
    // submit the next report without waiting for the writer to return.
    std::atomic<bool> writing{}, submitted{};
    std::thread drain([&] {
        queue.flush([&](const char* data, size_t size) {
            writing = true;
            while (!submitted) std::this_thread::yield();
            written.append(data, size);
        });
    });
    while (!writing) std::this_thread::yield();
    assert(queue.append("next", 4));
    submitted = true;
    drain.join();
    assert(written == "abcdefgh");
    queue.flush([&](const char* data, size_t size) { written.append(data, size); });
    assert(written == "abcdefghnext");
    queue.flush([](const char*, size_t) { assert(false); });
}
