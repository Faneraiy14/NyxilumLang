#!/usr/bin/env python3
"""mkfence.py X64Prelude.nx вихід.nx - копія прелюдії, де alloc кладе кожен блок упритул до забороненої сторінки, а free
знімає його зовсім: вихід за кінець блока на байт (не перед початком) чи звертання до звільненого - одразу SIGSEGV. Лише для tests/fuzz/sys."""
import sys
s = open(sys.argv[1], encoding="utf-8").read()


def cut(name, new):
    global s
    i = s.index("func " + name + "(")
    s = s[:i] + new + s[s.index("\n}\n", i) + 3:]


cut("__nx_alloc_u", """func __nx_alloc_u(n: int64) -> ptr<void> {
    if n < 0 {
        n = 0
    }
    var body = (n + 16 + 4095) & ~4095
    var r = syscall(9, 0, body + 4096, 3, 34, -1, 0)
    if r < 0 && r > -4096 {
        return asptr(0)
    }
    syscall(10, r + body, 4096, 0)
    var h: ptr<int64> = asptr(r + body - n - 16)
    h[0] = n
    h[1] = r
    return asptr(r + body - n)
}
""")
cut("__nx_release_u", """func __nx_release_u(p: ptr<void>) {
    if p == null {
        return
    }
    var h: ptr<int64> = asptr(int64(p) - 16)
    var n = h[0]
    syscall(11, h[1], ((n + 16 + 4095) & ~4095) + 4096)
}
""")
i = s.index("func __nx_realloc(")
a, b = s.index("    var cap: int64 = 0\n", i), s.index("    if n <= cap {", i)
s = s[:a] + "    var cap = b[0]\n" + s[b:]
open(sys.argv[2], "w", encoding="utf-8").write(s)
