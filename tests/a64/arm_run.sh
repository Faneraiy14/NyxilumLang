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
    src=${b%_O}   # *_O - той самий тест, зібраний з -O (arm_build.sh)
    want=$(grep -E '^// expect-exit: [0-9]+' tests/systems/$src.nx | grep -oE '[0-9]+' || true); want=${want:-0}
    mkdir -p "$W/run_$b"
    # timeout: гонка в потоках (37_threads_stress) на справжньому ARM дає зависання - провал (124), а не 6 годин CI
    out=$(cd "$W/run_$b" && NX_TEST_VAR=значення timeout 300 "$A/$b" "перший аргумент" two 2>&1 < /dev/null); code=$?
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
bash tests/a64/bench_cmp.sh "$A/nx_bench" "${CC:-cc}"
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
# крок 3.25: nx з інструментами, як в архіві релізу - check, format, lint, compile-native (типова ціль - ця машина)
S="$(mktemp -d)"
printf 'import "strings"\nprint("привіт, " + capitalize("nx"))\n' > "$S/h.nx"
printf 'import "sys/std"\nfunc main() {\n    print("привіт, нативно")\n}\n' > "$S/n.nx"
chmod +x "$A"/tools/nx* 2>/dev/null
# з чужої теки (не з кореня репо): lib/ має знайтись поруч із nx, а не в поточній теці
if (cd "$S" && [ "$(NX_TOOLS="$A/tools" "$A/nx/nx" check h.nx)" = OK ] && NX_TOOLS="$A/tools" "$A/nx/nx" format h.nx > /dev/null &&
   NX_TOOLS="$A/tools" "$A/nx/nx" lint h.nx > /dev/null && NX_TOOLS="$A/tools" "$A/nx/nx" compile-native n.nx -o n &&
   [ "$(./n)" = "привіт, нативно" ]); then echo "✅ nx check/format/lint/compile-native з інструментами"
else echo "❌ nx з інструментами (check/format/lint/compile-native)"; fail=1; fi
rm -rf "$S"
# nxc для run_all (інструменти nx): насіння - x86, тож ARM-nxc, що одразу пише ELF ARM64
T="$(mktemp -d)"
printf '#!/bin/sh\nexec "%s" "$@" --arch arm64\n' "$A/nxc1" > "$T/nxc" && chmod +x "$T/nxc"
export NXC="$T/nxc"
# швидкість: pbkdf2 600000 ітерацій (на x86 - близько 2 с); test_chacha20 вимагає < 5 с -
# з кроку 3.24 (bl/ret, b.cond, push/pop у регістрах) на ARM64 Linux ~3 с, тест не пропускається
printf 'import "crypto"\nimport "bytes"\nvar t0 = timestamp()\npbkdf2Native(utf8Encode("p"), utf8Encode("salt"), 600000, 32)\nprint(timestamp() - t0)\n' > "$T/pb.nx"
echo "pbkdf2 600000 на ARM64: $(cd tests && "$A/nx/nx" "$T/pb.nx") с"
# гарячі цикли машинним кодом (nyxvm-nx/fasta64.nx) = звичайна VM; на справжньому ARM - ще й кеш інструкцій
chmod +x "$A/nyxvm"
bash tests/fuzz/fast/run.sh "$A/nx/nx" 200 "${GITHUB_RUN_NUMBER:-1}" || fail=1
NX_NEXT_NX="$A/nx/nx" bash tests/nxhost/ide_check.sh || fail=1
NX_GC_STRESS=3 bash tests/fuzz/fast/run.sh "$A/nyxvm" 100 "${GITHUB_RUN_NUMBER:-1}" || fail=1
for v in 0 1; do echo "vm_bench, NX_FAST=$v:"; NX_FAST=$v "$A/nx/nx" tests/bench/vm_bench.nx | tail -12; done
NX_NEXT="$A/nx/nx" bash tests/run_all.sh > "$T/ra.log" 2>&1 || fail=1
tail -3 "$T/ra.log"
KNOWN_DIFF="test_runtime.nx test_os_process_disk.nx complex_demo.nx" NX_USE_GOLDEN=1 NX_NEXT="$A/nx/nx" bash nxhost/run_compare.sh > "$T/cmp.log" 2>&1 || fail=1
tail -4 "$T/cmp.log"
rm -rf "$T"
exit $fail
