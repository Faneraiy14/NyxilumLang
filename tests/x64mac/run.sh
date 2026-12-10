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
