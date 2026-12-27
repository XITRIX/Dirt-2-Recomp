"""Check the real exit path on both SDKs with simulated terminal calls."""
import pathlib
import subprocess
import sys
import tempfile

source = pathlib.Path(sys.argv[1]).read_text()
start = source.index("[[noreturn]] void exit_process(uint32_t code)")
body = source[start:source.index("\n}\n#endif", start)+2]
harness = r"""
#include <cassert>
#include <cstdio>
#include <cstdint>
enum AppletType { AppletType_Application, AppletType_SystemApplication, Other };
enum { AppletFocusHandlingMode_NoSuspend };
struct Service { unsigned object_id = 1; } self;
using Result = unsigned;
int __nx_applet_exit_mode;
int restored, focus, attempts, sdk, dispatch_result, mode, main_calls;
bool enabled, install;
AppletType type;
enum Stop { Am, Handler, Forced };
namespace rt { void flush_profile_buffer() {} void log(const char*, ...) {} }
namespace switch_platform { void restore_cpu_clock() { ++restored; } }
template<typename Fn> void on_main(Fn fn) { ++main_calls; fn(); }
AppletType appletGetAppletType() { return type; }
Service* appletGetServiceSession_SelfController() { return &self; }
bool serviceIsActive(Service*) { return enabled; }
void appletSetFocusHandlingMode(int) { ++focus; }
bool R_SUCCEEDED(Result r) { return !r; }
Result serviceDispatch(Service* s, int cmd) {
    assert(s == &self && cmd == 0 && restored == 1 && !sdk);
    ++attempts;
    return dispatch_result;
}
void loader(int) { assert(false); }
void handler(int code) { assert(code == 7); throw Handler; }
auto envGetExitFuncPtr() { return (sdk && install) ? handler : loader; }
void appletExit() { assert(__nx_applet_exit_mode == 1); ++sdk; }
[[noreturn]] void svcSleepThread(int64_t ns) { assert(ns > 0); throw Am; }
[[noreturn]] void svcExitProcess() { throw Forced; }
""" + body + r"""
int main() {
    for (int i = 0; i < 7; ++i) {
        main_calls = restored = focus = sdk = attempts = 0;
        enabled = i != 2;
        self.object_id = i == 3 ? 0 : 1;
        type = i == 4 ? Other : i == 5 ? AppletType_SystemApplication : AppletType_Application;
        dispatch_result = i == 1 || i == 6;
        install = i != 6;
        try { exit_process(7); }
        catch (Stop stop) {
            assert(main_calls == 1);
#ifdef __SWITCH2__
            assert(restored == 1 && attempts == (i == 0 || i == 1 || i == 5 || i == 6));
            assert(focus == (attempts && type == AppletType_Application));
            if (i == 0 || i == 5) { assert(stop == Am && !sdk); continue; }
#else
            assert(!restored && !attempts && !focus);
#endif
            assert(sdk == 1 && stop == (install ? Handler : Forced));
        }
    }
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = pathlib.Path(tmp) / 'exit.cpp'
    path.write_text(harness)
    exe = path.with_suffix('')
    sdk = ['-isysroot', sys.argv[3]] if len(sys.argv) > 3 and sys.argv[3] else []
    for flags in ([], ['-D__SWITCH2__']):
        subprocess.run([sys.argv[2], *sdk, *flags, '-std=c++20', '-UNDEBUG', str(path), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, timeout=10)
