#!/bin/bash
# arm_run.sh ТЕКА - на справжньому ARM64 Linux (не qemu: тут видно і порядок пам'яті, і швидкість):
# запуск ELF з tests/a64/arm_build.sh - системні тести, div0, forms, nxc збирає сам себе
# (стадії 1 = 2 = 3, .s = x86-nxc), nx - мовні тести (run_all) і порівняння з еталоном (compare).
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
A="$(cd "${1:?тека}" && pwd)"
cd "$ROOT"
uname -m
chmod +x "$A"/nxc1 "$A"/div0 "$A"/forms "$A"/nx/nx "$A"/[0-9][0-9]_* 2>/dev/null
W="$(mktemp -d)"
fail=0; n=0; ok=0; bad=""
for e in "$A"/[0-9][0-9]_*; do
    case "$e" in *.expected) continue ;; esac
    b=$(basename "$e"); n=$((n + 1))
    want=$(grep -E '^// expect-exit: [0-9]+' tests/systems/$b.nx | grep -oE '[0-9]+' || true); want=${want:-0}
    mkdir -p "$W/run_$b"
    out=$(cd "$W/run_$b" && NX_TEST_VAR=значення "$A/$b" "перший аргумент" two 2>&1 < /dev/null); code=$?
    if [ "$code" = "$want" ] && [ "$out" == "$(cat "$A/$b.expected")" ]; then
        ok=$((ok + 1))
    else
        bad="$bad $b"; echo "РІЗНЕ: $b - код $code (очікувався $want)"
        diff <(printf '%s\n' "$out") "$A/$b.expected" | head -8
    fi
done
if [ -z "$bad" ]; then echo "✅ системні тести на ARM64: $ok з $n"; else echo "❌ системні тести на ARM64: $ok з $n, різне:$bad"; fail=1; fi
c=$("$A/div0" > /dev/null 2>&1; echo $?) 2>/dev/null
if [ "$c" = 136 ]; then echo "✅ div0: SIGFPE"; else echo "❌ div0: код $c"; fail=1; fi
if "$A/forms" 2>&1 | cmp -s - "$A/forms.expected"; then echo "✅ forms = x86"; else echo "❌ forms"; fail=1; fi
P=selfhost/prelude/X64Prelude.nx
if "$A/nxc1" selfhost/nxc.nx -o "$W/nxc2" --elf --arch arm64 --prelude $P && "$W/nxc2" selfhost/nxc.nx -o "$W/nxc3" --elf --arch arm64 --prelude $P &&
   "$W/nxc3" selfhost/nxc.nx -o "$W/nxc3.s" --prelude $P && cmp "$A/nxc1" "$W/nxc2" && cmp "$W/nxc2" "$W/nxc3" && cmp "$W/nxc3.s" "$A/nxc_ref.s"; then
    echo "✅ nxc на ARM64: стадії 1 = 2 = 3, .s = x86-nxc"
else
    echo "❌ nxc на ARM64: самозбирання не зійшлося"; fail=1
fi
rm -rf "$W"
"$A/nx/nx" --version
NX_NEXT="$A/nx/nx" bash tests/run_all.sh 2>&1 | tail -3
[ "${PIPESTATUS[0]}" = 0 ] || fail=1
NX_USE_GOLDEN=1 NX_NEXT="$A/nx/nx" bash nxhost/run_compare.sh 2>&1 | tail -4
[ "${PIPESTATUS[0]}" = 0 ] || fail=1
exit $fail
