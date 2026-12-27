// Guest threads: each host thread owns an X86 context, a guest stack, a TEB
// and a copy of the image's static TLS block.
#include <pthread.h>
#include <cstdio>
#include <setjmp.h>

#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include "recomp/host.h"

namespace rt {

struct Thread {
    X86 cpu{};
    uint32_t id = 0;
    uint32_t teb = 0, stack_base = 0, stack_size = 0;
    uint32_t entry = 0, param = 0;
    pthread_t host{};
    std::function<void(uint32_t)> on_exit;
    // CREATE_SUSPENDED gate.
    std::mutex gate_mu;
    std::condition_variable gate_cv;
    int suspend_count = 0;
    jmp_buf exit_jmp;
    uint32_t exit_code = 0;
};

namespace {

constexpr uint32_t kTebSize = 0x1000;
// Guest call depth maps onto the host stack. Horizon commits a thread's whole
// stack up front (from the heap), so guest threads get less there.
#if defined(__SWITCH__)
constexpr size_t kHostStack = 16u << 20;
#else
constexpr size_t kHostStack = 64u << 20;
#endif

thread_local Thread* t_cur = nullptr;
std::atomic<uint32_t> g_next_id{0x100};
uint32_t g_peb = 0;
std::mutex g_mu;
std::unordered_map<uint32_t, Thread*> g_threads;

void init_peb() {
    if (g_peb) return;
    g_peb = vm_alloc(0, kPage, true);
    wr32(g_peb + 0x08, recomp_image_info.image_base);  // ImageBaseAddress
}

Thread* make_thread(uint32_t stack_size) {
    init_peb();
    auto* t = new Thread;
    t->id = g_next_id += 4;
    t->stack_size = stack_size ? (stack_size + 0xFFFF) & ~0xFFFFu : 1u << 20;
    if (t->stack_size < (256u << 10)) t->stack_size = 256u << 10;
    t->stack_base = vm_alloc(0, t->stack_size, true);
    t->teb = vm_alloc(0, kTebSize, true);
    if (!t->stack_base || !t->teb) fatal("cannot allocate thread stack/TEB");
    const uint32_t top = t->stack_base + t->stack_size;
    wr32(t->teb + 0x00, 0xFFFFFFFF);    // SEH chain end
    wr32(t->teb + 0x04, top);           // StackBase
    wr32(t->teb + 0x08, t->stack_base); // StackLimit
    wr32(t->teb + 0x18, t->teb);        // Self
    wr32(t->teb + 0x20, 0x10);          // ClientId.UniqueProcess
    wr32(t->teb + 0x24, t->id);         // ClientId.UniqueThread
    wr32(t->teb + 0x30, g_peb);

    // Static TLS: ThreadLocalStoragePointer[index] -> copy of the template.
    const RecompImageInfo& ii = recomp_image_info;
    if (ii.tls_end > ii.tls_start || ii.tls_zero_fill) {
        const uint32_t tsize = ii.tls_end - ii.tls_start + ii.tls_zero_fill;
        const uint32_t block = heap_alloc(tsize + 16, true);
        std::memcpy(host_ptr(block), host_ptr(ii.tls_start), ii.tls_end - ii.tls_start);
        const uint32_t vec = heap_alloc(64 * 4, true);
        wr32(vec, block);
        wr32(t->teb + 0x2C, vec);
        if (ii.tls_index) wr32(ii.tls_index, 0);
    }

    X86& c = t->cpu;
    c.esp = (top - 64) & ~15u;
    c.fs_base = t->teb;
    c.fcw = 0x027F;   // Windows default: 53-bit precision, exceptions masked
    c.ftag = 0xFFFF;
    c.mxcsr = 0x1F80;
    c.host = t;
    std::lock_guard lk(g_mu);
    g_threads[t->id] = t;
    return t;
}

void* thread_main(void* arg) {
    auto* t = static_cast<Thread*>(arg);
    t_cur = t;
#if defined(__SWITCH__) && !defined(DIRT2_SWITCH_RELEASE)
    profile_register_thread(t->entry, t->id);
#endif
    {
        // Named by guest entry point, for profilers and debuggers.
        char name[32];
        std::snprintf(name, sizeof name, "guest %08X", t->entry);
#if defined(__APPLE__)
        pthread_setname_np(name);
#elif defined(__SWITCH__)
        (void)name;  // newlib only declares pthread_setname_np for _GNU_SOURCE; not worth it here
#else
        pthread_setname_np(pthread_self(), name);
#endif
    }
    {
        std::unique_lock lk(t->gate_mu);
        t->gate_cv.wait(lk, [&] { return t->suspend_count <= 0; });
    }
    if (setjmp(t->exit_jmp) == 0) t->exit_code = invoke(&t->cpu, t->entry, {t->param}, true);
    if (t->on_exit) t->on_exit(t->exit_code);
#if defined(__SWITCH__) && !defined(DIRT2_SWITCH_RELEASE)
    profile_unregister_thread();
#endif
    return nullptr;
}

}  // namespace

X86* current_cpu() { return t_cur ? &t_cur->cpu : nullptr; }
Thread* current_thread() { return t_cur; }
uint32_t current_thread_id() { return t_cur ? t_cur->id : 0; }
uint32_t current_teb() { return t_cur ? t_cur->teb : 0; }

X86* create_main_thread() {
    Thread* t = make_thread(recomp_image_info.image_size ? (2u << 20) : (1u << 20));
    t_cur = t;
#if defined(__SWITCH__) && !defined(DIRT2_SWITCH_RELEASE)
    profile_register_thread(recomp_image_info.entry, t->id);
#endif
    return &t->cpu;
}

uint32_t start_thread(uint32_t entry, uint32_t param, uint32_t stack_size, bool suspended,
                      std::function<void(uint32_t)> on_exit) {
    Thread* t = make_thread(stack_size);
    t->entry = entry;
    t->param = param;
    t->on_exit = std::move(on_exit);
    t->suspend_count = suspended ? 1 : 0;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, kHostStack);
    if (pthread_create(&t->host, &attr, thread_main, t) != 0) fatal("pthread_create failed");
    pthread_attr_destroy(&attr);
    return t->id;
}

int resume_thread(uint32_t id) {
    Thread* t;
    {
        std::lock_guard lk(g_mu);
        auto it = g_threads.find(id);
        if (it == g_threads.end()) return -1;
        t = it->second;
    }
    std::lock_guard lk(t->gate_mu);
    const int prev = t->suspend_count;
    if (t->suspend_count > 0 && --t->suspend_count == 0) t->gate_cv.notify_all();
    return prev;
}

void exit_current_thread(uint32_t code) {
    Thread* t = t_cur;
    if (!t || !t->entry) {
        log("ExitThread on main thread: exiting process with %u", code);
        std::exit(int(code));
    }
    t->exit_code = code;
    longjmp(t->exit_jmp, 1);
}

}  // namespace rt
