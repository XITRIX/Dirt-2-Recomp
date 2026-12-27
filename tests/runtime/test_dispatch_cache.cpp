// Links the real dispatcher; no substitute cache implementation.
#include "recomp/host.h"
#include <atomic>
#include <barrier>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
void first(X86*);
void second(X86*);
void mark(X86*);
void check_profile(X86*);
extern "C" {
uint8_t* recomp_mem = nullptr;
const RecompFnEntry recomp_fn_table[] = {
    {0x003FFFF0, first}, {0x00400000, mark}, {0x00400001, second},
    {0x00401000, check_profile}, {0x013FFFF0, first}, {0x01400000, second}
};
const uint32_t recomp_fn_count = std::size(recomp_fn_table);
void recomp_resume_at(uint32_t) {}
}
namespace rt {
std::atomic<bool> profile_indirect_enabled{false};
thread_local std::atomic<uint64_t> profile_indirect_context{0};
void log(const char*, ...) {}
[[noreturn]] void fatal(const char*, ...) { std::abort(); }
}
void first(X86*) {}
void second(X86*) {}
void mark(X86* c) { c->eax = 42; }
void check_profile(X86* c) {
    assert(rt::profile_indirect_context == 0x0040100012345678ull);
    c->eax = 64;
}
int main() {
    for (const auto& entry : recomp_fn_table) {
        rt::register_thunk(entry.addr, second);
        assert(rt::lookup(entry.addr) == entry.fn);
    }
    assert(!rt::lookup(0x00400002));
    assert(!rt::lookup(0x00400010));
    rt::register_thunk(0x00400010, first);
    assert(rt::lookup(0x00400010) == first);
    rt::register_thunk(0x00400010, second);
    assert(rt::lookup(0x00400010) == second);
    X86 cpu{};
    recomp_call(&cpu, 0x00400000);
    assert(cpu.eax == 42);
    alignas(16) uint8_t stack[16]{};
    recomp_mem = stack;
    wr32(cpu.esp, 0x12345678);
    rt::profile_indirect_context = 17;
    rt::profile_indirect_enabled = true;
    recomp_call(&cpu, 0x00401000);
    assert(cpu.eax == 64 && rt::profile_indirect_context == 17);
    rt::profile_indirect_enabled = false;
    for (auto addr : {rt::kThunkBase, rt::kThunkBase + 0x80000}) {
        rt::register_thunk(addr, mark);
        cpu.eax = 0;
        recomp_call(&cpu, addr);
        assert(cpu.eax == 42 && rt::profile_indirect_context == 17);
    }
    const uint32_t slot = rt::alloc_thunk(mark);
    assert(slot == rt::kThunkBase + 0xC0000);
    assert(rt::lookup(slot + 16) == nullptr);
    rt::register_thunk(slot - 16, second);
    rt::register_thunk(slot + 1, first);
    rt::register_thunk(0xfffffff0, second);
    assert(rt::lookup(slot - 16) == second && rt::lookup(slot + 1) == first);
    assert(rt::lookup(0xfffffff0) == second && !rt::lookup(0xffffffff));
    cpu.eax = 0;
    recomp_call(&cpu, slot);
    assert(cpu.eax == 42);
    std::thread replace([&] { rt::register_thunk(slot, second); });
    replace.join();
    assert(rt::lookup(slot) == second);
    rt::register_thunk(slot, nullptr);
    assert(!rt::lookup(slot) && rt::lookup(slot + 1) == first);
    // Collide in both the former shared65536-slot and new4096-slot hashes.
    const uint32_t a = 0x1000;
    const auto bucket = [](uint32_t k) { return (k * 0x9E3779B1u) >> 16; };
    uint32_t b = a + 1;
    while (bucket(b) != bucket(a)) ++b;
    rt::register_thunk(a, first); rt::register_thunk(b, second);
    std::atomic<unsigned> wrong{0};
    std::barrier ready(8);
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < 8; ++t) threads.emplace_back([&, t] {
        ready.arrive_and_wait();
        for (unsigned i = 0; i < 500000; ++i) {
            const bool which = (i + t) & 1;
            if (rt::lookup(which ? a : b) != (which ? first : second)) ++wrong;
        }
    });
    for (auto& t : threads) t.join();
    if (wrong) std::fprintf(stderr,"Wrong function lookups: %u\n",wrong.load());
    assert(wrong == 0);
    // A different thread must retire an already hot mapping after registration.
    std::barrier sync(2);
    std::thread reader([&] {
        assert(rt::lookup(a) == first);
        sync.arrive_and_wait(); sync.arrive_and_wait();
        assert(rt::lookup(a) == second);
        assert(rt::lookup(b) == second);
        assert(rt::lookup(0x12345678) == nullptr);
    });
    sync.arrive_and_wait(); rt::register_thunk(a, second); sync.arrive_and_wait();
    reader.join();
    // Warm both ways, replace the older target, then refill the other
    // way first. It must not carry a stale address across the generation.
    for (unsigned i = 0; i < 5000; ++i) {
        rt::register_thunk(a, first);
        assert(rt::lookup(a) == first && rt::lookup(b) == second);
        rt::register_thunk(a, second);
        assert(rt::lookup(b) == second && rt::lookup(a) == second);
    }
    std::puts("PASS: 4 million colliding lookups and cross-thread invalidation");
}
