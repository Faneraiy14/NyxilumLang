#!/bin/bash
# tls_evil.sh - sys/tls проти зловмисного сервера (tls_evil.py): кожна знахідка ШІ-аудиту
# 30.11.2026 стала регресійним сценарієм. Очікування - правильна відмова (або успіх для
# легітимних випадків). Запуск: bash tests/systems/tls_evil.sh   (NXC=...)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
HERE="$(pwd)"; ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
python3 -c "import cryptography" 2>/dev/null || { echo "⚠️  пакета cryptography немає - tls_evil пропущено"; exit 0; }
W="$(mktemp -d)"; SP=""; trap '[ -n "$SP" ] && kill $SP 2>/dev/null; rm -rf "$W"' EXIT
nxc_elf tls_get.nx "$W/tg" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ tls_get.nx не скомпілювався"; exit 1; }
python3 tls_pki.py "$W" >/dev/null || exit 1
(cd "$W" && python3 "$HERE/tls_evil_pki_ip.py" && python3 "$HERE/tls_evil_pki_nc.py") >/dev/null || exit 1
fail=0; n=0
run() {  # назва очікуване сценарій лист корінь хост
    local name=$1 want=$2 scen=$3 leaf=$4 ca=$5 host=$6
    : >"$W/srv.log"
    (cd "$W" && exec timeout 60 python3 "$HERE/tls_evil.py" 0 $scen . $leaf >"$W/srv.log" 2>&1) &
    SP=$!
    local PORT=""
    for _ in $(seq 300); do PORT=$(awk '/^READY/{print $2; exit}' "$W/srv.log" 2>/dev/null); [ -n "$PORT" ] && break; sleep 0.1; done
    local out=""
    [ -n "$PORT" ] && out=$(timeout 30 "$W/tg" 127.0.0.1 "$PORT" "$W/$ca" "" $host 2>&1 | head -c 2000 | grep -aE "^suite|TLS ERR|hello" | tr '\n' ' ')
    kill $SP 2>/dev/null; wait $SP 2>/dev/null; SP=""
    n=$((n + 1))
    if [[ "$out" != *"$want"* ]]; then echo "  ❌ $name: очікувалось «$want», маємо «$out» (порт ${PORT:-нема}; сервер: $(tail -3 "$W/srv.log" | tr '\n' ' '))"; fail=$((fail + 1)); fi
}
run "звичайний"                   "hello" normal "" root.pem localhost
run "close_notify замість SH"     "TLS ERR сервер закрив" plain_close "" root.pem localhost
run "close_notify після EE"       "TLS ERR сервер закрив" enc_close_after_ee "" root.pem localhost
run "CCS після рукостискання"     "TLS ERR неочікуваний ChangeCipherSpec" ccs_after "" root.pem localhost
run "HRR з тією ж групою"         "TLS ERR HelloRetryRequest просить" hrr_same "" root.pem localhost
run "HRR без змін"                "TLS ERR HelloRetryRequest нічого" hrr_empty "" root.pem localhost
run "HRR просить гібрид 4588"     "TLS ERR HelloRetryRequest просить" hrr_4588 "" root.pem localhost
run "HRR на 23, SH з 4588"        "TLS ERR сервер обрав іншу групу" hrr23_sh4588 "" root.pem localhost
run "HRR на 23, SH з 29"          "TLS ERR сервер обрав іншу групу" hrr23_sh29 "" root.pem localhost
run "4588 довжиною 32"            "TLS ERR сервер обрав іншу групу" sh4588_short "" root.pem localhost
run "4588 довжиною 1119"          "TLS ERR сервер обрав іншу групу" sh4588_len1119 "" root.pem localhost
run "4588 довжиною 1121"          "TLS ERR сервер обрав іншу групу" sh4588_len1121 "" root.pem localhost
run "4588 з нульовим x25519"      "TLS ERR ключ сервера X25519 малого порядку" sh4588_zero "" root.pem localhost
run "4588 з чужим шифротекстом"   "TLS ERR запис не розшифровано" sh4588_rand "" root.pem localhost
run "завелика підкладка"          "TLS ERR очікувався зашифрований" bigpad "" root.pem localhost
run "KeyUpdate request=7"         "TLS ERR зіпсований KeyUpdate" ku_bad "" root.pem localhost
run "затоплення KeyUpdate"        "TLS ERR зіпсований KeyUpdate" keyupdate_flood "" root.pem localhost
run "IP у iPAddress SAN"          "hello" normal ipsan aroot.pem 127.0.0.1
run "IP лише в dNSName"           "TLS ERR сертифікат не для цього імені" normal ipdns aroot.pem 127.0.0.1
run "шаблон *.0.0.1 для IP"       "TLS ERR сертифікат не для цього імені" normal ipwild aroot.pem 127.0.0.1
run "CA з nameConstraints"        "TLS ERR ланцюжок не веде" normal nc ncroot.pem localhost
if [ $fail -ne 0 ]; then echo "❌ TLS проти зловмисного сервера: $fail з $n"; exit 1; fi
echo "✅ TLS проти зловмисного сервера: $n сценаріїв (усі знахідки ШІ-аудиту закриті)"
