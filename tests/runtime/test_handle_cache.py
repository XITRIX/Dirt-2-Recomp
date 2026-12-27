"""Test handle cache lifetime and invalidation across concurrent callers."""
import pathlib
import subprocess
import sys
import tempfile

source = pathlib.Path(sys.argv[1]).read_text()
table = source[source.index('struct alignas(64) HandleBucket'):source.index('}  // namespace\n\nvoid register_shim')]
body = source[source.index('uint32_t handle_new('):source.index('// ---- strings ----')]
harness = r"""
#include <atomic>
#include <cassert>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
struct KObject { unsigned tag; };
""" + table + body + r"""
int main() {
    auto obj = std::make_shared<KObject>();
    std::weak_ptr<KObject> lifetime = obj;
    const auto h = handle_new(obj), other = handle_dup(h);
    assert(handle_get(h) == obj && handle_get(other) == obj);
    obj.reset();
    std::atomic<int> cached{0};
    std::atomic<bool> closed{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) threads.emplace_back([&] {
        assert(handle_get(h) == lifetime.lock());
        ++cached;
        while (!closed.load()) std::this_thread::yield();
        assert(!handle_get(h) && !handle_dup(h) && !handle_close(h));
        assert(handle_get(other) == lifetime.lock());
        for (unsigned j = 0; j < 5000; ++j) {
            auto a = handle_new(std::make_shared<KObject>(j));
            auto b = handle_dup(a);
            auto owned = handle_get(a);
            assert(owned && owned->tag == j && handle_get(b) == owned);
            assert(handle_close(a) && !handle_get(a));
            assert(handle_get(b) == owned && handle_close(b));
            assert(!handle_get(b) && owned->tag == j);
        }
    });
    while (cached.load() < 8) std::this_thread::yield();
    assert(handle_close(h));
    closed = true;
    for (auto& th : threads) th.join();
    assert(!handle_get(h) && handle_close(other) && lifetime.expired());
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = pathlib.Path(tmp) / 'handles.cpp'
    path.write_text(harness)
    exe = path.with_suffix('')
    sdk = ['-isysroot', sys.argv[3]] if len(sys.argv) > 3 and sys.argv[3] else []
    subprocess.run([sys.argv[2], *sdk, '-D__SWITCH2__', '-std=c++20', '-pthread', '-UNDEBUG',
                    str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True, timeout=20)
