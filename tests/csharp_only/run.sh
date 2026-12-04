#!/bin/bash
# Лише C#-специфічні перевірки (tests/csharp_only/checks.sh) - для job csharp-reference (H8 крок 9).
#   NX_EXE=.../Nx bash tests/csharp_only/run.sh
TESTS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EXE="${NX_EXE:?NX_EXE - шлях до C#-nx}"
export NX_HEADLESS=1
TIMEOUT_SEC=25
cd "$TESTS_DIR" || exit 1
pass=0; fail=0; failed=()
. "$TESTS_DIR/csharp_only/checks.sh"
# полотно і pty - є лише в C#
for f in test_pty.nx test_surface.nx test_surface_scale.nx test_surface_ttf.nx; do
    out=$(timeout "$TIMEOUT_SEC" "$EXE" "$f" 2>&1)
    if [ $? -ne 124 ] && ! echo "$out" | grep -qiE "Runtime Error|Parse Error|Unhandled exception"; then echo "✅ $f"; pass=$((pass+1))
    else echo "❌ $f"; echo "$out" | head -3 | sed 's/^/       /'; fail=$((fail+1)); failed+=("$f"); fi
done
echo "C#-специфічне: успішно $pass, провалено $fail"
[ ${#failed[@]} = 0 ] || { printf '  %s\n' "${failed[@]}"; exit 1; }
