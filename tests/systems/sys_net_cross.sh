#!/bin/bash
# Перехресні мережеві тести sys/http, sys/ws, sys/dns (H4.1, системний режим x86-64):
#   1. наш сервер (net/sys_server.nx) <- curl: GET, POST, великі тіла (Expect: 100-continue),
#      chunked в обидва боки, HEAD, переспрямування, keep-alive (повторне з'єднання), 404;
#   2. наш сервер <- клієнт C#-nx (динамічна мова: httpGet/httpPost/httpRequest/wsConnect...);
#   3. наш клієнт (net/sys_client.nx) -> сервер C#-nx (httpServer з обробником WebSocket);
#   4. DNS: localhost; справжній запит до DNS-сервера - лише з NX_TEST_DNS=1 (інтернет у CI
#      не гарантований), порівняння з getent.
# Лише 127.0.0.1. Запуск: bash tests/systems/sys_net_cross.sh
# H8: наше збирає nxc (tests/common.sh); динамічна сторона (п.2-3) - C#-nx, якщо є (NX=...),
# інакше nx-next (NX_NEXT, типово nxhost/build/nx-next: там той самий httpGet/wsConnect/httpServer).
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"; . "$ROOT/tests/common.sh"
if nx_have_cs; then DYN="$NX"; DYNN="C#-nx"; else DYN="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"; DYNN="nx-next"
    [ -x "$DYN" ] || { echo "⚠️  нема ні C#-nx, ні nx-next ($DYN) - збери: cmake -S nxhost -B nxhost/build && cmake --build nxhost/build"; exit 1; }
fi
W="$(mktemp -d)"
PIDS=""
cleanup() { for p in $PIDS; do kill "$p" 2>/dev/null; done; rm -rf "$W"; }
trap cleanup EXIT
pass=0; fail=0
ok() { echo "✅ $1"; pass=$((pass + 1)); }
bad() { echo "❌ $1"; [ -n "$2" ] && printf '%s\n' "$2" | head -12 | sed 's/^/    /'; fail=$((fail + 1)); }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1" "чекав: $3"$'\n'"маю:   $2"; fi; }

command -v curl >/dev/null || { echo "⚠️  curl не знайдено"; exit 1; }
for f in sys_server sys_client dns_lookup dns_server_q; do
    if ! out=$(nxc_elf "net/$f.nx" "$W/$f" 2>&1); then bad "компіляція net/$f.nx" "$out"; fi
done
[ $fail = 0 ] || { echo "Успішно: $pass | Провалено: $fail"; exit 1; }

free_port() { python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])'; }

# ---------- 1-2. наш сервер ----------
"$W/sys_server" "$W/port" & SP=$!; PIDS="$PIDS $SP"
for _ in $(seq 50); do [ -s "$W/port" ] && break; sleep 0.1; done
P=$(cat "$W/port" 2>/dev/null)
B="http://127.0.0.1:$P"
if [ -z "$P" ]; then bad "наш сервер не запустився"; else
    check "curl GET" "$(curl -s "$B/hello")" "привіт від системного сервера"
    check "curl POST форма" "$(curl -s -d 'a=1&b=2' "$B/echo?z=1")" "POST q=z=1 len=7 body=a=1&b=2"
    head -c 200000 /dev/urandom > "$W/rnd"
    sum=$(python3 -c 'import sys; print(sum(open(sys.argv[1],"rb").read()))' "$W/rnd")
    check "curl POST 200 КБ (Expect: 100-continue)" "$(curl -s -H "Expect: 100-continue" --expect100-timeout 5 --data-binary @"$W/rnd" "$B/echo")" "POST q= len=200000 body=sum$sum"
    check "curl POST chunked" "$(curl -s -X PUT -H 'Transfer-Encoding: chunked' --data-binary @"$W/rnd" "$B/echo")" "PUT q= len=200000 body=sum$sum"
    check "curl відповідь chunked" "$(curl -s -D "$W/h" "$B/chunked"; grep -ci '^transfer-encoding: chunked' "$W/h")" "шматки по п'ять байтів1"
    check "curl HEAD" "$(curl -sI "$B/hello" | tr -d '\r' | grep -E '^(HTTP|Content-Length)')" $'HTTP/1.1 200 OK\nContent-Length: 55'
    check "curl -L переспрямування" "$(curl -sL -w ' %{num_redirects}' "$B/redir")" "привіт від системного сервера 1"
    check "curl 404" "$(curl -s -w ' %{http_code}' "$B/nothing")" "нема 404"
    check "curl keep-alive (3 запити, 1 з'єднання)" "$(curl -s -o /dev/null -o /dev/null -o /dev/null -w '%{num_connects}' "$B/hello" "$B/hello" "$B/hello")" "100"
    check "curl HTTP/1.0" "$(curl -s -0 "$B/echo?v=10")" "GET q=v=10 len=0 body="
    # клієнт C#-nx (.NET HttpClient/ClientWebSocket) проти нашого сервера
    if out=$(timeout 60 "$DYN" net/dyn_client.nx "$P" 2>&1) && [ "$out" = "$(cat net/dyn_client.expected)" ]; then
        ok "клієнт $DYNN -> наш сервер (HTTP і WebSocket)"
    else bad "клієнт $DYNN -> наш сервер" "$(diff <(printf '%s\n' "$out") net/dyn_client.expected)"; fi
    curl -s "$B/quit" >/dev/null
    for _ in $(seq 50); do kill -0 $SP 2>/dev/null || break; sleep 0.1; done
    if kill -0 $SP 2>/dev/null; then bad "наш сервер не зупинився за /quit"; else ok "наш сервер зупинився (/quit)"; fi
fi

# ---------- 3. наш клієнт -> сервер C#-nx ----------
DPORT=$(free_port)
"$DYN" net/dyn_server.nx "$DPORT" > "$W/dyn.log" 2>&1 & DP=$!; PIDS="$PIDS $DP"
for _ in $(seq 100); do grep -q "запущено" "$W/dyn.log" 2>/dev/null && break; sleep 0.1; done
if out=$(timeout 60 "$W/sys_client" "http://localhost:$DPORT" "ws://localhost:$DPORT/ws" 2>&1) && [ "$out" = "$(cat net/sys_client.expected)" ]; then
    ok "наш клієнт -> сервер $DYNN (HTTP і WebSocket, ім'я localhost)"
else bad "наш клієнт -> сервер $DYNN" "$(diff <(printf '%s\n' "$out") net/sys_client.expected; cat "$W/dyn.log")"; fi
kill $DP 2>/dev/null; wait $DP 2>/dev/null

# ---------- 4. DNS ----------
check "DNS: localhost" "$("$W/dns_lookup" localhost)" "127.0.0.1"
check "DNS: числова адреса" "$("$W/dns_lookup" 10.1.2.3)" "10.1.2.3"
# ворожий DNS-сервер (прохід 12.12): петлі стиснення, вихід за межі, чуже питання, мітки з крапкою...
if out=$(python3 dns_evil.py "$W/dns_server_q" 2>&1); then ok "DNS: ворожий сервер ($(printf '%s\n' "$out" | grep -c '^  OK') випадків)"
else bad "DNS: ворожий сервер" "$(printf '%s\n' "$out" | grep -v '^  OK')"; fi
if [ "$NX_TEST_DNS" = "1" ]; then
    for host in example.com one.one.one.one; do
        got=$("$W/dns_lookup" "$host")
        if getent ahostsv4 "$host" | awk '{print $1}' | grep -qxF "$got"; then ok "DNS: $host -> $got (є серед getent)"
        else bad "DNS: $host" "наш: $got; getent: $(getent ahostsv4 "$host" | awk '{print $1}' | sort -u | tr '\n' ' ')"; fi
    done
else echo "⚠️  NX_TEST_DNS не задано - справжній DNS-запит пропущено"; fi

echo "======================================"
echo "Успішно: $pass | Провалено: $fail"
[ $fail = 0 ]
