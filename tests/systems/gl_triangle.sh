#!/bin/bash
# S10: кольоровий трикутник OpenGL через sys/dyn (libX11 + libGL) у ВІРТУАЛЬНОМУ екрані Xvfb (Mesa llvmpipe).
# Вікна на справжньому екрані не відкриваються: без xvfb-run тест не запускається.
#   bash tests/systems/gl_triangle.sh      (NXC=... - інший nxc)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc || exit 1
command -v xvfb-run >/dev/null || { echo "gl_triangle: нема xvfb-run - пропущено"; exit 0; }
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf gl_triangle.nx "$W/gl" || { echo "❌ gl_triangle не зібрався"; exit 1; }
out=$(NX_GL_XVFB=1 LIBGL_ALWAYS_SOFTWARE=1 __GLX_VENDOR_LIBRARY_NAME=mesa xvfb-run -a -s "-screen 0 640x480x24" "$W/gl" 2>&1); code=$?
echo "$out"
if [ $code = 0 ] && [ "$(echo "$out" | tail -1)" = OK ]; then echo "✅ gl_triangle"; else echo "❌ gl_triangle (код $code)"; exit 1; fi
