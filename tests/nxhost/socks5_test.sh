#!/bin/bash
# socks5_test.sh - NX_SOCKS5 у господаря nx (hostnet.nx hnSocks5): httpFetch і tcpConnect через SOCKS5-проксі.
#   NX_NEXT_NX=.../nx bash tests/nxhost/socks5_test.sh        (лише localhost; проксі - socks5_proxy.py)
# Перевіряє: ім'я цілі йде проксі (ATYP 3, DNS робить проксі), коди відмов проксі -> помилки як без проксі,
# недоступний проксі - помилка, а не пряме з'єднання; tcpConnect теж через проксі.
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NN="${NX_NEXT_NX:-${NX_NEXT:-}}"
[ -x "$NN" ] || { echo "Не знайдено nx: $NN (NX_NEXT_NX)"; exit 1; }
export NX_NO_CACHE=1
W="$(mktemp -d)"; pids=()
trap 'for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done; rm -rf "$W"' EXIT
fail=0
ok() { echo "✅ $1"; }
bad() { echo "❌ $1"; [ -n "$2" ] && echo "$2" | sed 's/^/   /'; fail=1; }
waitf() { for _ in $(seq 100); do [ -s "$1" ] && return 0; sleep 0.1; done; return 1; }
mkdir "$W/www"; echo "привіт" > "$W/www/a.txt"
python3 -u -m http.server 0 --bind 127.0.0.1 --directory "$W/www" > "$W/http.log" 2>&1 & pids+=($!)
for _ in $(seq 100); do HP=$(grep -o 'port [0-9]*' "$W/http.log" | grep -o '[0-9]*' | head -1); [ -n "$HP" ] && break; sleep 0.1; done
python3 - "$W/echo.port" <<'PY' & pids+=($!)
import os, socket, sys, threading
ls = socket.socket(); ls.bind(("127.0.0.1", 0)); ls.listen(4)
open(sys.argv[1] + ".t", "w").write(str(ls.getsockname()[1])); os.rename(sys.argv[1] + ".t", sys.argv[1])
def one(c):
    d = c.recv(100); c.sendall(d); c.close()
while True:
    c, _ = ls.accept(); threading.Thread(target=one, args=(c,), daemon=True).start()
PY
python3 "$HERE/socks5_proxy.py" "$W/px.port" "$W/px.log" & pids+=($!)
waitf "$W/echo.port" && waitf "$W/px.port" && [ -n "$HP" ] || { echo "❌ допоміжні сервери не стартували"; exit 1; }
EP=$(cat "$W/echo.port"); PX=$(cat "$W/px.port")
out=$(NX_SOCKS5="127.0.0.1:$PX" "$NN" "$HERE/socks5_client.nx" "$HP" "$EP" 2>&1)
echo "$out" | grep -qx "ім'я через проксі: 200 привіт" && ok "httpFetch через проксі за ім'ям" || bad "httpFetch за ім'ям" "$out"
grep -qx "3 named.test $HP" "$W/px.log" && ok "проксі отримав ім'я (ATYP 3), DNS - на проксі" || bad "проксі не отримав ім'я" "$(cat "$W/px.log")"
echo "$out" | grep -q "^nodns.test: .*Name or service not known" && ok "відповідь 4 -> помилка DNS" || bad "код 4" "$out"
echo "$out" | grep -q "^deny.test: .*заборонив" && ok "відповідь 2 -> заборонено" || bad "код 2" "$out"
echo "$out" | grep -qx "tcp: \[108, 117, 110, 97\]" && grep -q "^1 127.0.0.1 $EP\$\|^3 127.0.0.1 $EP\$" "$W/px.log" && ok "tcpConnect через проксі" || bad "tcpConnect" "$out"
echo "$out" | grep -qx "банер: \[50, 50, 48, 32\]" && ok "ціль вітається першою (дані слідом за відповіддю проксі не губляться)" || bad "банер" "$out"
DEAD=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
out2=$(NX_SOCKS5="127.0.0.1:$DEAD" "$NN" "$HERE/socks5_client.nx" "$HP" "$EP" 2>&1)
echo "$out2" | grep -q "проксі недоступний" && ! echo "$out2" | grep -q "200 привіт" && ok "проксі недоступний - помилка, без прямого з'єднання" || bad "недоступний проксі" "$out2"
out3=$(NX_SOCKS5="без-порту" "$NN" "$HERE/socks5_client.nx" "$HP" "$EP" 2>&1)
echo "$out3" | grep -q "потрібно хост:порт" && ok "погане NX_SOCKS5 - зрозуміла помилка" || bad "погане NX_SOCKS5" "$out3"
# netSetProxy: перемикання під час роботи (без NX_SOCKS5) - з проксі ім'я йде проксі, "" - напряму, null - як оточення
out4=$(env -u NX_SOCKS5 "$NN" "$HERE/socks5_switch.nx" "$HP" "$PX" 2>&1)
echo "$out4" | grep -qx "напряму: 200 привіт" && echo "$out4" | grep -qx "через проксі: 200 привіт" && echo "$out4" | grep -qx "знову: 200 привіт" \
    && ok "netSetProxy: напряму -> через проксі за ім'ям -> знову" || bad "netSetProxy: увімкнення" "$out4"
echo "$out4" | grep -q "^вимкнено: помилка" && echo "$out4" | grep -qx "вимкнено, адреса: 200 привіт" && echo "$out4" | grep -q "^як оточення: помилка" \
    && ok "netSetProxy(\"\") - напряму (ім'я вже не через проксі), null - як оточення" || bad "netSetProxy: вимкнення" "$out4"
nb=$(echo "$out4" | grep -c "^погане .*: .*netSetProxy")
[ "$nb" = 10 ] && echo "$out4" | grep -qx "після поганих - стан той самий: 200 привіт" && ok "netSetProxy: 10 поганих значень - помилка, стан не змінено" || bad "netSetProxy: погані значення ($nb з 10)" "$out4"
# з NX_SOCKS5: "" - напряму попри оточення, null - знову через проксі. Запити до 127.0.0.1 - три: на початку (оточення ->
# проксі), після "" (напряму - запису нема), наприкінці (null -> оточення -> проксі): у лозі проксі рівно 2
: > "$W/px.log"
out6=$(NX_SOCKS5="127.0.0.1:$PX" "$NN" "$HERE/socks5_switch.nx" "$HP" "$PX" 2>&1)
n127=$(grep -c "127.0.0.1 $HP\$" "$W/px.log")
echo "$out6" | grep -q "^вимкнено: помилка" && echo "$out6" | grep -qx "вимкнено, адреса: 200 привіт" && echo "$out6" | grep -qx "як оточення: 200 привіт" \
    && [ "$n127" = 2 ] && ok "з NX_SOCKS5: \"\" - напряму попри оточення, null - знову через проксі" || bad "netSetProxy з NX_SOCKS5 (записів 127.0.0.1: $n127, чекали 2)" "$out6"
printf '%s\n' 'extern func netSetProxy(v)' 'try {' '    netSetProxy("127.0.0.1:1")' '    print("прийнято?!")' '} catch (e) {' '    print(toString(e))' '}' > "$W/sb.nx"
out5=$(cd "$W" && env -u NX_SOCKS5 NX_SANDBOX=1 "$NN" sb.nx 2>&1)
echo "$out5" | grep -q "заборонено в пісочниці" && ok "netSetProxy у пісочниці - заборонено" || bad "netSetProxy у пісочниці" "$out5"
[ $fail == 0 ] && echo "socks5: усе" || echo "❌ є провали"
exit $fail
