#!/bin/bash
# x64mac/run.sh ТЕКА - на macOS Intel: запуск Mach-O x86-64 з tests/x64mac/build.sh (CI job macos-x64):
# системні тести (вивід і код як .expected), div0 (SIGFPE), forms (= Linux), mac_sig, nxc збирає сам себе
# (стадії 1 = 2 = 3, .s = Linux-nxc).
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
A="$(cd "${1:?тека}" && pwd)"
cd "$ROOT"
uname -a
chmod +x "$A"/nxc1 "$A"/div0 "$A"/forms "$A"/mac_sig "$A"/[0-9][0-9]_* 2>/dev/null
file "$A/nxc1"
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
if [ -z "$bad" ]; then echo "✅ системні тести на macOS Intel: $ok з $n"; else echo "❌ системні тести на macOS Intel: $ok з $n, різне:$bad"; fail=1; fi
c=$(tmo 20 "$A/div0" > /dev/null 2>&1; echo $?) 2>/dev/null
if [ "$c" = 136 ]; then echo "✅ div0: SIGFPE"; else echo "❌ div0: код $c"; fail=1; fi
if tmo 20 "$A/forms" 2>&1 | cmp -s - "$A/forms.expected"; then echo "✅ forms = Linux"; else echo "❌ forms"; "$A/forms" 2>&1 | diff - "$A/forms.expected" | head; fail=1; fi
if tmo 60 "$A/mac_sig"; then :; else echo "❌ mac_sig: код $?"; fail=1; fi
P=selfhost/prelude/X64Prelude.nx
# ім'я файлу входить у підпис (ident) - кожна стадія пише nxc1 у свою теку
mkdir -p "$W/s2" "$W/s3"
if tmo 300 "$A/nxc1" selfhost/nxc.nx -o "$W/s2/nxc1" --macho --arch x64 --prelude $P && tmo 300 "$W/s2/nxc1" selfhost/nxc.nx -o "$W/s3/nxc1" --macho --arch x64 --prelude $P &&
   tmo 300 "$W/s3/nxc1" selfhost/nxc.nx -o "$W/nxc3.s" --prelude $P && cmp "$A/nxc1" "$W/s2/nxc1" && cmp "$W/s2/nxc1" "$W/s3/nxc1" && cmp "$W/nxc3.s" "$A/nxc_ref.s"; then
    echo "✅ nxc на macOS Intel: стадії 1 = 2 = 3, .s = Linux-nxc"
else
    echo "❌ nxc на macOS Intel: самозбирання не зійшлося"; fail=1
fi
rm -rf "$W"
chmod +x "$A/mac_cocoa"
if tmo 60 "$A/mac_cocoa"; then :; else echo "❌ mac_cocoa: код $?"; fail=1; fi
# nx (nxhost-nx) для macOS Intel - мовні тести; nxc для інструментів - Mach-O-обгортка
chmod +x "$A/nx/nx" "$A"/tools/nx* 2>/dev/null
"$A/nx/nx" --version || fail=1
o=$(NX_HEADLESS=0 NX_TOOLS="$A/tools" tmo 60 "$A/nx/nx" tests/a64/mac_surface.nx 2>&1); rc=$?; echo "$o"; echo "mac_surface: код виходу $rc"
case "$o" in *"mac_surface: OK"*) ;; *) echo "❌ mac_surface"; fail=1 ;; esac
T="$(mktemp -d)"
printf '#!/bin/sh\nexec "%s" "$@" --macho --arch x64\n' "$A/nxc1" > "$T/nxc" && chmod +x "$T/nxc"
command -v timeout > /dev/null || {
    printf '#!/bin/sh\ns=${1%%s}; shift\nexec perl -e '"'"'alarm shift; exec @ARGV or die "timeout: $!\\n"'"'"' "$s" "$@"\n' > "$T/timeout"
    chmod +x "$T/timeout"; export PATH="$T:$PATH"
}
export NXC="$T/nxc"
# відомості ОС без /proc (lib/sys/macos.nx): правдоподібні числа і procKill усього дерева
yes > /dev/null & YES=$!
sleep 1
if tmo 60 "$A/nx/nx" tests/a64/mac_os_check.nx $YES "$(sysctl -n hw.activecpu)" "$(uname -r)" X64; then :; else echo "❌ mac_os_check"; fail=1; fi
kill $YES 2>/dev/null; wait $YES 2>/dev/null
# nx з інструментами, як в архіві релізу - check, format, lint, compile-native (типова ціль - ця машина)
# гарячі цикли машинним кодом (nyxvm-nx/fast.nx) = звичайна VM
bash tests/fuzz/fast/run.sh "$A/nx/nx" 60 || fail=1
NX_NEXT_NX="$A/nx/nx" bash tests/nxhost/ide_check.sh || fail=1
S="$(mktemp -d)"
printf 'import "strings"\nprint("привіт, " + capitalize("nx"))\n' > "$S/h.nx"
printf 'import "sys/std"\nfunc main() {\n    print("привіт, нативно")\n}\n' > "$S/n.nx"
if (cd "$S" && [ "$(NX_TOOLS="$A/tools" "$A/nx/nx" check h.nx)" = OK ] && NX_TOOLS="$A/tools" "$A/nx/nx" format h.nx > /dev/null &&
   NX_TOOLS="$A/tools" "$A/nx/nx" lint h.nx > /dev/null && NX_TOOLS="$A/tools" "$A/nx/nx" compile-native n.nx -o n &&
   [ "$(./n)" = "привіт, нативно" ]); then echo "✅ nx check/format/lint/compile-native з інструментами"
else echo "❌ nx з інструментами (check/format/lint/compile-native)"; fail=1; fi
rm -rf "$S"
printf 'import "crypto"\nimport "bytes"\nvar t0 = timestamp()\npbkdf2Native(utf8Encode("p"), utf8Encode("salt"), 600000, 32)\nprint(timestamp() - t0)\n' > "$T/pb.nx"
echo "pbkdf2 600000 на macOS Intel: $(cd tests && "$A/nx/nx" "$T/pb.nx") с"
NX_EXTRA_SKIP="test_chacha20.nx" NX_NEXT="$A/nx/nx" bash tests/run_all.sh > "$T/ra.log" 2>&1 || fail=1
grep -E -A6 "^(Успішно|  test|Проблемні)|❌" "$T/ra.log" | head -40
KNOWN_DIFF="test_runtime.nx test_os_process_disk.nx complex_demo.nx test_chacha20.nx" NX_USE_GOLDEN=1 NX_NEXT="$A/nx/nx" bash nxhost/run_compare.sh > "$T/cmp.log" 2>&1 || fail=1
tail -12 "$T/cmp.log"
# 5.2: httpServe (HTTP + WebSocket в одному циклі подій) на справжньому Маку
python3 tests/serve/serve_test.py "$A/nx/nx" > "$T/serve.log" 2>&1 || { fail=1; grep -v "^  OK" "$T/serve.log"; }
tail -1 "$T/serve.log"
for t in ${MAC_DIAG:-}; do
    echo "--- $t"
    c=0; (cd tests && tmo 60 "$A/nx/nx" "$t" < /dev/null > "$T/o.txt" 2>&1) || c=$?
    { cat "$T/o.txt"; echo "[код $c]"; } | diff - "tests/golden/compare/$t.out" | head -25
done
rm -rf "$T"
# звіти macOS про збої (~/Library/Logs/DiagnosticReports): rip відносно початку образу
python3 - <<'PY'
import glob, json, os
fs = sorted(glob.glob(os.path.expanduser("~/Library/Logs/DiagnosticReports/*.ips")), key=os.path.getmtime)[-4:]
for f in fs:
    try:
        t = open(f).read().split("\n", 1)
        h = json.loads(t[0]); d = json.loads(t[1])
        base = d["usedImages"][0]["base"]
        th = [x for x in d["threads"] if x.get("triggered")][0]["threadState"]
        r = {k: th[k]["value"] for k in ("rip", "rsp", "cr2") if k in th}
        print(os.path.basename(f), h.get("app_name"), d.get("exception", {}).get("type"), d.get("exception", {}).get("signal"),
              "rip+%#x cr2=%#x" % (r.get("rip", 0) - base, r.get("cr2", 0)),
              {k: hex(th[k]["value"]) for k in ("rax", "rdi", "rsi", "rdx", "rsp") if k in th})
    except Exception as e:
        print(f, "?", e)
PY
exit $fail
