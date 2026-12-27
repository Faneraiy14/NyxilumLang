#!/bin/bash
# mac_run.sh ТЕКА - на macOS ARM64: запуск Mach-O з tests/a64/mac_build.sh (CI job macos-arm64):
# системні тести (вивід і код як .expected), div0 (SIGFPE), forms (= x86), nxc збирає сам себе
# (стадії 1 = 2 = 3, .s = x86-nxc).
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
A="$(cd "${1:?тека}" && pwd)"
cd "$ROOT"
uname -a
chmod +x "$A"/nxc1 "$A"/div0 "$A"/forms "$A"/[0-9][0-9]_* 2>/dev/null
codesign -dv "$A/nxc1" 2>&1 | head -4
W="$(mktemp -d)"
# timeout на macOS нема - perl alarm (зависання = код 142)
tmo() { perl -e 'alarm shift; exec @ARGV or die' "$@"; }
fail=0; n=0; ok=0; bad=""
for e in "$A"/[0-9][0-9]_*; do
    case "$e" in *.expected) continue ;; esac
    b=$(basename "$e"); n=$((n + 1))
    want=$(grep -E '^// expect-exit: [0-9]+' tests/systems/$b.nx | grep -oE '[0-9]+' || true); want=${want:-0}
    mkdir -p "$W/run_$b"
    out=$(cd "$W/run_$b" && NX_TEST_VAR=значення tmo 60 "$A/$b" "перший аргумент" two 2>&1 < /dev/null); code=$?
    if [ "$code" = "$want" ] && [ "$out" == "$(cat "$A/$b.expected")" ]; then
        ok=$((ok + 1))
    else
        bad="$bad $b"; echo "РІЗНЕ: $b - код $code (очікувався $want)"
        diff <(printf '%s\n' "$out") "$A/$b.expected" | head -8
    fi
done
if [ -z "$bad" ]; then echo "✅ системні тести на macOS ARM64: $ok з $n"; else echo "❌ системні тести на macOS ARM64: $ok з $n, різне:$bad"; fail=1; fi
c=$(tmo 20 "$A/div0" > /dev/null 2>&1; echo $?) 2>/dev/null
if [ "$c" = 136 ]; then echo "✅ div0: SIGFPE"; else echo "❌ div0: код $c"; fail=1; fi
bash tests/a64/bench_cmp.sh "$A/nx_bench" cc
chmod +x "$A/mac_sig"
if tmo 60 "$A/mac_sig"; then :; else echo "❌ mac_sig: код $?"; fail=1; fi
# GUI Cocoa (крок 3.26): вікно на справжньому Mac (раннер GitHub має сесію Aqua) - кадр, розмір, закриття
chmod +x "$A/mac_cocoa"
if tmo 60 "$A/mac_cocoa"; then :; else echo "❌ mac_cocoa: код $?"; fail=1; fi
# виклик C не псує дробових змінних nxc -O, що лежать у регістрах
chmod +x "$A/mac_clob"
if cc -O1 -dynamiclib -o "$W/clob.dylib" tests/a64/mac_clob.c && tmo 60 "$A/mac_clob" "$W/clob.dylib"; then :; else echo "❌ mac_clob: код $?"; fail=1; fi
# surface* у nx - справжнє вікно (без NX_HEADLESS)
if tmo 20 "$A/forms" 2>&1 | cmp -s - "$A/forms.expected"; then echo "✅ forms = x86"; else echo "❌ forms"; "$A/forms" 2>&1 | diff - "$A/forms.expected" | head; fail=1; fi
P=selfhost/prelude/X64Prelude.nx
# ім'я файлу входить у підпис (ident) - кожна стадія пише nxc1 у свою теку
mkdir -p "$W/s2" "$W/s3"
if tmo 300 "$A/nxc1" selfhost/nxc.nx -o "$W/s2/nxc1" --macho --prelude $P && tmo 300 "$W/s2/nxc1" selfhost/nxc.nx -o "$W/s3/nxc1" --macho --prelude $P &&
   tmo 300 "$W/s3/nxc1" selfhost/nxc.nx -o "$W/nxc3.s" --prelude $P && cmp "$A/nxc1" "$W/s2/nxc1" && cmp "$W/s2/nxc1" "$W/s3/nxc1" && cmp "$W/nxc3.s" "$A/nxc_ref.s"; then
    echo "✅ nxc на macOS ARM64: стадії 1 = 2 = 3, .s = x86-nxc"
else
    echo "❌ nxc на macOS ARM64: самозбирання не зійшлося"; fail=1
fi
rm -rf "$W"
# nx (nxhost-nx) для macOS ARM64 - мовні тести; nxc для інструментів - Mach-O-обгортка
chmod +x "$A/nx/nx"
"$A/nx/nx" --version || fail=1
o=$(NX_HEADLESS=0 NX_TOOLS="$A/tools" tmo 60 "$A/nx/nx" tests/a64/mac_surface.nx 2>&1); rc=$?; echo "$o"; echo "mac_surface: код виходу $rc"
case "$o" in *"mac_surface: OK"*) ;; *) echo "❌ mac_surface"; fail=1
    # де саме падає: backtrace і регістри (lldb з Xcode є на раннерах macOS)
    NX_HEADLESS=0 NX_TOOLS="$A/tools" tmo 120 lldb --batch -o run -k "bt 40" -k "register read" -k 'image lookup -a $lr' -k 'disassemble -s $lr-64 -c 20' \
        -k "frame select 1" -k "register read x0 x1 x8 x9 x16 x17 x19 x20 x21 x22 x28 fp sp" -k "frame select 2" -k "frame info" -k "frame select 3" -k "frame info" \
        -- "$A/nx/nx" tests/a64/mac_surface.nx > "$A/lldb.txt" 2>&1
    grep -v '^dyld\[' "$A/lldb.txt" | head -150 ;;
esac
T="$(mktemp -d)"
printf '#!/bin/sh\nexec "%s" "$@" --macho\n' "$A/nxc1" > "$T/nxc" && chmod +x "$T/nxc"
# у macOS нема timeout (GNU coreutils), а набори тестів запускають через нього - заміна на perl alarm
command -v timeout > /dev/null || {
    printf '#!/bin/sh\ns=${1%%s}; shift\nexec perl -e '"'"'alarm shift; exec @ARGV or die "timeout: $!\\n"'"'"' "$s" "$@"\n' > "$T/timeout"
    chmod +x "$T/timeout"; export PATH="$T:$PATH"
}
export NXC="$T/nxc"
# відомості ОС без /proc (крок 3.21, lib/sys/macos.nx): правдоподібні числа і procKill усього дерева
yes > /dev/null & YES=$!
sleep 1
if tmo 60 "$A/nx/nx" tests/a64/mac_os_check.nx $YES "$(sysctl -n hw.activecpu)" "$(uname -r)"; then :; else echo "❌ mac_os_check"; fail=1; fi
kill $YES 2>/dev/null; wait $YES 2>/dev/null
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
# test_chacha20 - швидкість: на раннері macOS pbkdf2 близько межі 5 с, тому пропуск; замір - для журналу
printf 'import "crypto"\nimport "bytes"\nvar t0 = timestamp()\npbkdf2Native(utf8Encode("p"), utf8Encode("salt"), 600000, 32)\nprint(timestamp() - t0)\n' > "$T/pb.nx"
echo "pbkdf2 600000 на macOS ARM64: $(cd tests && "$A/nx/nx" "$T/pb.nx") с"
# гарячі цикли машинним кодом (nyxvm-nx/fasta64.nx) = звичайна VM
bash tests/fuzz/fast/run.sh "$A/nx/nx" 100 "${GITHUB_RUN_NUMBER:-1}" || fail=1
NX_NEXT_NX="$A/nx/nx" bash tests/nxhost/ide_check.sh || fail=1
for v in 0 1; do echo "vm_bench, NX_FAST=$v:"; NX_FAST=$v "$A/nx/nx" tests/bench/vm_bench.nx | tail -12; done
NX_EXTRA_SKIP="test_chacha20.nx" NX_NEXT="$A/nx/nx" bash tests/run_all.sh > "$T/ra.log" 2>&1 || fail=1
grep -E -A6 "^(Успішно|  test|Проблемні)|❌" "$T/ra.log" | head -40
grep -A8 "❌ test_websocket_server" "$T/ra.log" | head -12; echo "--- ws server log:"; head -12 /tmp/nx_ws_server.log 2>/dev/null
KNOWN_DIFF="test_runtime.nx test_os_process_disk.nx complex_demo.nx test_chacha20.nx" NX_USE_GOLDEN=1 NX_NEXT="$A/nx/nx" bash nxhost/run_compare.sh > "$T/cmp.log" 2>&1 || fail=1
tail -12 "$T/cmp.log"
# 5.2: httpServe (HTTP + WebSocket в одному циклі подій) на справжньому Маку
python3 tests/serve/serve_test.py "$A/nx/nx" > "$T/serve.log" 2>&1 || { fail=1; grep -v "^  OK" "$T/serve.log"; }
tail -1 "$T/serve.log"
# діагностика розбіжностей (вивід + код як у tests/golden/compare)
for t in ${MAC_DIAG:-}; do
    echo "--- $t"
    c=0; (cd tests && tmo 60 "$A/nx/nx" "$t" < /dev/null > "$T/o.txt" 2>&1) || c=$?
    { cat "$T/o.txt"; echo "[код $c]"; } | diff - "tests/golden/compare/$t.out" | head -25
done
# lldb на падінні (MAC_LLDB - тест): потоки, регістри, верх емульованого стека x28
if [ -n "${MAC_LLDB:-}" ]; then
    (cd tests && tmo 120 lldb --batch -o "process handle SIGSEGV -s true -p false" -o "run" -o "thread list" -o "register read x0 x1 x2 x3 x5 x16 x17 x19 x20 x21 x22 x23 x27 x28 x29 x30 sp pc" \
        -o "memory read -fx -s8 -c12 \$x28" -o "thread backtrace all" -- "$A/nx/nx" "$MAC_LLDB" 2>&1 | grep -vE "^\s*$" | tail -60)
fi
# звіти macOS про збої (~/Library/Logs/DiagnosticReports): pc/lr/far відносно початку образу
python3 - <<'PY'
import glob, json, os
fs = sorted(glob.glob(os.path.expanduser("~/Library/Logs/DiagnosticReports/*.ips")), key=os.path.getmtime)[-4:]
for f in fs:
    try:
        t = open(f).read().split("\n", 1)
        h = json.loads(t[0]); d = json.loads(t[1])
        base = d["usedImages"][0]["base"]
        th = [x for x in d["threads"] if x.get("triggered")][0]["threadState"]
        r = {k: th[k]["value"] for k in ("pc", "lr", "far", "sp") if k in th}
        xs = [v.get("value", 0) for v in th.get("x", [])]
        print(os.path.basename(f), h.get("app_name"), d.get("exception", {}).get("type"), d.get("exception", {}).get("signal"),
              "pc+%#x lr+%#x far=%#x" % (r.get("pc", 0) - base, r.get("lr", 0) - base, r.get("far", 0)),
              "x0-x5:", [hex(v) for v in xs[:6]], "x28:", hex(xs[28]) if len(xs) > 28 else "?")
        imgs = d["usedImages"]
        for i, t2 in enumerate(d["threads"]):
            fr = ["%s+%#x%s" % (imgs[x["imageIndex"]].get("name", "?") if "imageIndex" in x else "?", x.get("imageOffset", 0),
                                ("(" + x["symbol"] + ")") if "symbol" in x else "") for x in t2.get("frames", [])[:8]]
            print("   потік", i, "*" if t2.get("triggered") else " ", " <- ".join(fr))
    except Exception as e:
        print(f, "?", e)
PY
rm -rf "$T"
exit $fail
