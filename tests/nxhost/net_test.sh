#!/bin/bash
# ============================================================
# net_test.sh - мережа господаря nx: C-версія (nxhost/net*.c) проти нового nx (nxhost-nx/hostnet.nx).
# Лише localhost, без зовнішньої мережі. Вивід обох має збігатися побайтово.
#
#   NX_NEXT_C=.../nx-next NX_NEXT_NX=.../nx bash tests/nxhost/net_test.sh
#
#  1. HTTP-клієнт, urlStatus, tcp*, WebSocket-клієнт проти python3-сервера (net_test_srv.py):
#     заголовки, тіла, коди, chunked, переспрямування, charset, обриви, тайм-аут urlStatus (5 с),
#     помилки (відмова, нема хоста, хибні URL), стани WebSocket, ping/pong, фрагменти.
#  2. TLS (python ssl, самопідписаний сертифікат, згенерований openssl): tcpStartTls, https, wss -
#     без довіри до сертифіката і з SSL_CERT_FILE. Тексти помилок перевірки - як у .NET в обох.
#  3. httpServer на nx (net_test_server.nx; обробник у потоці VM, wsHandler у потоці з новою VM) і
#     клієнт net_test_client2.nx - у всіх чотирьох поєднаннях C/nx; вивід клієнта й сервера - той
#     самий, що в C/C.
# Під NX_GC_STRESS=1 усе повільніше (компіляція скриптів): очікування готовності - до 5 хвилин.
# Відмінності TLS (свій TLS 1.3 замість OpenSSL), які цей тест свідомо не порівнює: зміст байтів
# після НЕВДАЛОЇ перевірки сертифіката (net_cross.sh) і сервери лише з TLS 1.2.
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
CN="${NX_NEXT_C:-$ROOT/nxhost/build/nx-next}"
NN="${NX_NEXT_NX:-${NX_NEXT:-}}"
# Етап 4: без C nx його роль грає Nyx, а логи «C» звіряються із золотом tests/golden/cref/net (cgold)
C="$CN"; CREF_TEST=net; . "$ROOT/tests/nxhost/cref.sh"
[ -x "$NN" ] || { echo "Не знайдено новий nx: $NN (NX_NEXT_NX)"; exit 1; }
command -v python3 >/dev/null || { echo "потрібен python3"; exit 1; }
export NX_NO_CACHE=1
unset NX_HTTP_HOST SSL_CERT_FILE SSL_CERT_DIR
W="$(mktemp -d)"
pids=()
trap 'for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done; rm -rf "$W"' EXIT
cp "$HERE"/net_test_*.nx "$HERE"/net_test_srv.py "$W/"
cd "$W" || exit 1
pass=0; fail=0
bin() { if [ "$1" = c ] && have_c; then echo "$CN"; else echo "$NN"; fi; }

free_port() {   # вільний порт і гарантовано закритий
    local p
    for _ in $(seq 1 50); do
        # нижче 32768: звідти система сама роздає порти клієнтам - зайнятий таким нічого не слухає, тож перевірка нижче
        # його не бачить, а сервер отримує «Address already in use»
        p=$(( 20000 + RANDOM % 12000 ))
        (exec 3<>"/dev/tcp/127.0.0.1/$p") 2>/dev/null || { echo "$p"; return; }
    done
    echo 28765
}
check() {   # check <назва> <файл1> <файл2>
    if cmp -s "$2" "$3"; then pass=$((pass + 1)); echo "  OK    $1"
    else fail=$((fail + 1)); echo "  ПРОВАЛ $1"; diff "$2" "$3" | head -20; fi
}
wait_ready() {   # wait_ready <команда перевірки> [секунд]
    local n=$(( ${2:-300} * 2 ))
    for _ in $(seq 1 "$n"); do eval "$1" && return 0; sleep 0.5; done
    return 1
}
has_nl() { grep -q "^кінець$" "$1"; }

DEAD=$(free_port)
HAVE_TLS=1
command -v openssl >/dev/null || HAVE_TLS=0
mkdir -p tls
if [ $HAVE_TLS = 1 ]; then
    openssl req -x509 -newkey rsa:2048 -nodes -keyout tls/key.pem -out tls/cert.pem -days 2 -subj "/CN=localhost" \
        -addext "subjectAltName=DNS:localhost,IP:127.0.0.1" >/dev/null 2>&1 || HAVE_TLS=0
fi
if [ $HAVE_TLS = 0 ]; then
    # без openssl: сертифікат не потрібен лише частинам 1 і 3; TLS-сервер python не стартує - беремо
    # заготовку, що не буде використана
    echo "  (нема openssl - TLS пропущено)"
fi

if [ $HAVE_TLS = 1 ]; then
    python3 -I net_test_srv.py "$W/tls" "$W/ports.txt" > py.log 2>&1 &
    pids+=("$!")
    wait_ready '[ -s ports.txt ]' 30 || { echo "python-сервер не стартував"; cat py.log; exit 1; }
    read HP TP SP < ports.txt

    echo "1. HTTP-клієнт, tcp*, WebSocket-клієнт проти python (localhost)"
    for who in c n; do
        timeout 900 "$(bin $who)" net_test_client.nx "$HP" "$TP" "$DEAD" > cl_$who.log 2>&1
        # \b: порт 30000 - не частина числа 300000 з самого тесту (CI 26.12)
        sed -i "s/\b$HP\b/HTTPPORT/g; s/\b$TP\b/TCPPORT/g; s/\b$DEAD\b/DEAD/g" cl_$who.log
    done
    cgold client.log cl_c.log
    check "клієнт http/tcp/ws" cl_c.log cl_n.log
    has_nl cl_c.log || { fail=$((fail + 1)); echo "  ПРОВАЛ клієнт C не дійшов до кінця"; }
    has_nl cl_n.log || { fail=$((fail + 1)); echo "  ПРОВАЛ клієнт nx не дійшов до кінця"; }

    echo "2. TLS (python ssl; самопідписаний сертифікат)"
    for mode in none ca; do
        for who in c n; do
            if [ $mode = ca ]; then export SSL_CERT_FILE="$W/tls/cert.pem"; else unset SSL_CERT_FILE; fi
            timeout 900 "$(bin $who)" net_test_tls.nx "$SP" "$HP" "$DEAD" > tl_${mode}_$who.log 2>&1
            sed -i "s/\b$SP\b/TLSPORT/g; s/\b$HP\b/HTTPPORT/g; s/\b$DEAD\b/DEAD/g" tl_${mode}_$who.log
        done
        unset SSL_CERT_FILE
        cgold tls_$mode.log tl_${mode}_c.log
        check "tls ($([ $mode = ca ] && echo 'з SSL_CERT_FILE' || echo 'без довіри'))" tl_${mode}_c.log tl_${mode}_n.log
        has_nl tl_${mode}_c.log || { fail=$((fail + 1)); echo "  ПРОВАЛ TLS-клієнт C не дійшов до кінця ($mode)"; }
    done
    # вибіркові перевірки змісту (щоб однаково-хибний вивід не пройшов)
    grep -q "UntrustedRoot" tl_none_c.log && grep -q "^https get => " tl_ca_c.log || { fail=$((fail + 1)); echo "  ПРОВАЛ зміст TLS-логів (C)"; }
    grep -q "UntrustedRoot" tl_none_n.log && grep -q "^https get => " tl_ca_n.log || { fail=$((fail + 1)); echo "  ПРОВАЛ зміст TLS-логів (nx)"; }
else
    echo "1-2. пропущено (нема openssl для сертифіката python-сервера)"
fi

echo "3. httpServer на nx + клієнт (C/nx)"
for sv in c n; do
    for cl in c n; do
        # дві спроби: порт від free_port між перевіркою й bind може зайняти хтось інший (раз у CI)
        for try in 1 2; do
            port=$(free_port)
            "$(bin $sv)" net_test_server.nx "$port" > srv_$sv$cl.log 2>&1 &
            spid=$!; pids+=("$spid")
            wait_ready "grep -q 'Сервер запущено' srv_$sv$cl.log || ! kill -0 $spid 2>/dev/null" 300
            grep -q 'Сервер запущено' srv_$sv$cl.log && break
            echo "  сервер $sv не запустився (спроба $try, порт $port):"; head -5 srv_$sv$cl.log | sed 's/^/    /'
            if [ $try = 1 ]; then echo "::warning::net_test: сервер $sv$cl не запустився з першої спроби"; else fail=$((fail + 1)); fi
            kill "$spid" 2>/dev/null; wait "$spid" 2>/dev/null
        done
        timeout 900 "$(bin $cl)" net_test_client2.nx "$port" "$DEAD" > cl2_$sv$cl.log 2>&1
        sleep 1
        kill "$spid" 2>/dev/null; wait "$spid" 2>/dev/null
        sed -i "s/\b$port\b/PORT/g; s/\b$DEAD\b/DEAD/g" srv_$sv$cl.log cl2_$sv$cl.log
        # два одночасні WS-з'єднання (one/two) друкують навперемін: print скидається перед wsReceive
        # (12.12), тож порядок МІЖ ними залежить від часу - у їхніх місцях спершу рядки one, потім two
        # (порядок усередині з'єднання зберігається)
        python3 - srv_$sv$cl.log <<'PY'
import re, sys
f = sys.argv[1]; L = open(f, encoding="utf-8", errors="replace").read().split("\n")
k = lambda l: (m := re.match(r"WS (?:/echo q=)?(one|two)(?: |$)", l)) and m.group(1)
idx = [i for i, l in enumerate(L) if k(l)]
grp = [L[i] for i in idx if k(L[i]) == "one"] + [L[i] for i in idx if k(L[i]) == "two"]
for i, l in zip(idx, grp): L[i] = l
open(f, "w", encoding="utf-8").write("\n".join(L))
PY
    done
done
cgold client2.log cl2_cc.log; cgold server.log srv_cc.log
for p in cn nc nn; do
    check "клієнт ($p)" cl2_cc.log "cl2_$p.log"
    check "сервер ($p)" srv_cc.log "srv_$p.log"
done
has_nl cl2_cc.log || { fail=$((fail + 1)); echo "  ПРОВАЛ клієнт C не дійшов до кінця"; }
grep -q "паралельні 3 => one:c" cl2_nn.log || { fail=$((fail + 1)); echo "  ПРОВАЛ зміст ws-логу nx"; }

# переповнення розміру chunk (аудит 2.3): сервер відповідає 400 і живе, клієнт - помилка, не крах
for who in c n; do
    B=$(bin $who)
    P=$(free_port); "$B" "$HERE/net_test_server.nx" "$P" > "chs_$who.srv" 2>&1 & sp=$!
    up=0
    for _ in $(seq 1 300); do
        python3 -c "import socket;socket.create_connection(('127.0.0.1',$P),1)" 2>/dev/null && { up=1; break; }
        kill -0 $sp 2>/dev/null || break   # сервер помер - не чекати 300 с
        sleep 1
    done
    # нестабільно в CI (14.12): сервер не почав слухати - показати чому (вивід сервера, порт)
    [ $up = 1 ] || { echo "  УВАГА: сервер ($who) не слухає порт $P; живий: $(kill -0 $sp 2>/dev/null && echo так || echo ні); вивід:"; sed 's/^/    | /' "chs_$who.srv" | head -20; }
    python3 "$HERE/net_chunk_evil.py" srv "$P" > "chs_$who.log" 2>&1
    kill -0 $sp 2>/dev/null && echo "сервер живий" >> "chs_$who.log"; kill $sp 2>/dev/null; wait $sp 2>/dev/null
    P2=$(free_port); python3 "$HERE/net_chunk_evil.py" cli "$P2" & pp=$!; sleep 0.5
    printf 'func main() {\n    for i in 0..2 {\n        try {\n            print(len(httpGet("http://127.0.0.1:%s/")))\n        } catch (e) {\n            print("ПОМИЛКА " + toString(e))\n        }\n    }\n}\nmain()\n' "$P2" > "chc_$who.nx"
    timeout 60 "$B" "chc_$who.nx" >> "chs_$who.log" 2>&1; echo "код $?" >> "chs_$who.log"; kill $pp 2>/dev/null; wait $pp 2>/dev/null
done
cgold chunk.log chs_c.log
check "chunk-переповнення (C == nx)" chs_c.log chs_n.log
[ "$(grep -c '400 Bad Request' chs_n.log)" = 3 ] && grep -q "сервер живий" chs_n.log && grep -q "^код 0" chs_n.log \
    || { fail=$((fail + 1)); echo "  ПРОВАЛ chunk-переповнення: крах або не 400"; cat chs_n.log; }

echo
echo "однаково $pass, різне $fail"
[ $fail -eq 0 ]
