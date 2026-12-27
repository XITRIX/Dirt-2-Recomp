"""Compare caller-visible registers and guest RAM with and without localization."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / 'tools/scripts'))
from switch_registers import localize_registers

prefix = r'''
#include "recomp/ops.h"
#include <assert.h>
uint8_t *recomp_mem;
static X86 *expected;
static __attribute__((noinline)) void f_00001000(X86* c) {
    assert(c == expected);
    assert(pop32(c) == 0xBEEFu);
    c->eax += c->xmm[2].u[1];
    c->xmm[2].u[1] ^= c->edx;
    c->esi = pop32(c);
    wr32(36, c->esi);
}
void recomp_call(X86* c, uint32_t target) {
    assert(c == expected);
    if (target == 0x1234) {
        assert(pop32(c) == 0xDEFu);
        c->eax += c->edx;
        c->xmm[2].u[1] = c->eax;
        c->esi = 56;
        c->edi = 72;
        c->ecx = 3;
        c->df = c->edx & 1;
    } else {
        assert(target == 0x4321);
        c->eax = c->esi ^ c->edi ^ c->xmm[2].u[1];
        c->esp += 4;
    }
}
void recomp_div_error(X86* c, uint32_t pc) {
    assert(c == expected && pc == 0x123u);
    c->eax = 0xDEADu;
}
'''
body = 'void f_00002000(X86* c) {\n' + ''.join(
    f'    /* step {i} */ c->eax += rd32({i}); c->xmm[2].u[1] ^= c->eax;\n'
    for i in range(48)) + r'''
    if (c->eax & 1) { c->esp += 4; return; }
    push32(c, c->eax);
    push32(c, 0xBEEFu); f_00001000(c);
    c->eax += c->xmm[2].u[1] + c->esi;
    wr32(41, c->eax);
    c->esp += 4; return;
}
'''
optimized = localize_registers(body)
assert 'X86 regs_;' in optimized and 'f_00001000(c);' in optimized
pinned = body.replace('f_00002000', 'f_00F62FD0')
assert localize_registers(pinned) == pinned
for bypass in ['RecompFrame fr_;', 'recomp_call(c, t);', 'recomp_call(c, c->eax); return;',
               'recomp_stos(c, 1, 0);', 'c->xmm[i].u[0] = 0;', 'unknown(c);']:
    unsafe = body.replace('push32(c, c->eax);', bypass)
    assert localize_registers(unsafe) == unsafe, bypass
dispatch = body[:body.index('    if (c->eax')].replace('f_00002000', 'f_00003000') + r'''
    const uint32_t t = 0x1234;
    push32(c, 0xDEFu); recomp_call(c, t);
    recomp_movs(c, 1, 1);
    if (c->edx & 2) { recomp_div_error(c, 0x123u); return; }
    switch (c->eax) {
    default: recomp_call(c, 0x4321u); return;
    }
}
'''
localized_dispatch = localize_registers(dispatch)
assert 'X86 regs_;' in localized_dispatch and 'recomp_movs(&regs_' in localized_dispatch
assert '@' not in localized_dispatch
suffix = r'''
int main(void) {
    unsigned calls = 0;
    for (unsigned i = 0; i < 4096; ++i) {
        uint8_t a[128], b[128];
        for (unsigned j = 0; j < sizeof a; ++j) a[j] = b[j] = i * 19 + 7 * j;
        X86 x = {0};
        x.eax = i; x.esp = 90 + (i % 7); x.edx = 0xFEEDu ^ i;
        x.xmm[2].q[0] = 1234567890123ULL + i;
        X86 y;
        memcpy(&y, &x, sizeof x);
        expected = &x; recomp_mem = a; f_00002000(&x);
        expected = &y; recomp_mem = b; localized(&y);
        assert(!memcmp(&x, &y, sizeof x));
        assert(!memcmp(a, b, sizeof a));
        calls += x.esi != 0;
        expected = &x; recomp_mem = a; f_00003000(&x);
        expected = &y; recomp_mem = b; localized_dispatch(&y);
        assert(!memcmp(&x, &y, sizeof x));
        assert(!memcmp(a, b, sizeof a));
    }
    assert(calls && calls < 4096);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    src = directory / 'test.c'
    src.write_text(prefix + body + optimized.replace('f_00002000', 'localized') +
                   dispatch + localized_dispatch.replace('f_00003000', 'localized_dispatch') + suffix)
    exe = directory / 'test'
    sdk = ['-isysroot', sys.argv[2]] if len(sys.argv) > 2 and sys.argv[2] else []
    subprocess.run([sys.argv[1], *sdk, '-O2', '-std=gnu11', '-DRECOMP_TSO=1',
                    '-I', root / 'runtime/include', src, '-o', exe], check=True)
    subprocess.run([exe], check=True)
