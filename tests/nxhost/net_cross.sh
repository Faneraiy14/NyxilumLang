#!/bin/bash
# ============================================================
# net_cross.sh — Фаза H3.2 (SELFHOST_ROADMAP.md): мережа nx-next
# (nxhost/net*.c) проти C#-nx на localhost.
#
#  1. Сервер net_server.nx (httpServer з wsHandler) і клієнт net_client.nx
#     (http*, urlStatus, ws*, tcp*, сирий HTTP через tcp*) - у всіх чотирьох
#     поєднаннях C#/nx-next; вивід клієнта й сервера має збігатися з C#/C#.
#     Друк самого хендла (print(ws)) у клієнті не використовується: nyxvm
#     друкує об'єкти програми інакше, ніж .NET (відома відмінність).
#  2. TLS (якщо є openssl): tcpStartTls проти openssl s_server з
#     самопідписаним сертифікатом - перевірка (UntrustedRoot, чуже ім'я,
#     довірений через SSL_CERT_FILE) і без перевірки; обидва однаково.
#
# Запуск:  NX_EXE=.../Nx NX_NEXT=.../nx-next bash tests/nxhost/net_cross.sh
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$ROOT/tests/common.sh"
NEXT="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"
[ -x "$NEXT" ] || { echo "Не знайдено: $NEXT"; exit 1; }
# H8: без C#-nx (або NX_USE_GOLDEN=1) логи пари C#/C# і TLS-клієнта C# беруться із
# заморожених tests/golden/net/; NX_GOLDEN_WRITE=1 з C# - перезаписати.
G="$ROOT/tests/golden/net"
if nx_have_cs && [ -z "${NX_USE_GOLDEN:-}" ]; then SIDES="cs nn"; else SIDES="nn"; fi
gold() {   # gold <файл-логу> <ключ>: записати в золото або взяти з нього
    if [ -n "${NX_GOLDEN_WRITE:-}" ]; then mkdir -p "$G"; cp "$1" "$G/$2"
    elif [ "$SIDES" = nn ]; then cp "$G/$2" "$1" 2>/dev/null || { echo "  ПРОВАЛ нема золота tests/golden/net/$2"; fail=$((fail + 1)); why="$why; нема золота $2"; }; fi
}
export NX_NO_CACHE=1
unset NX_HTTP_HOST
W="$(mktemp -d)"
pids=()
trap 'for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done; rm -rf "$W"' EXIT
cp "$HERE"/net_server.nx "$HERE"/net_client.nx "$HERE"/net_tls.nx "$W/"
cd "$W" || exit 1
fail=0; pass=0; why=""   # why - що саме не так, в останній рядок: CI показує лише його
bin() { [ "$1" = cs ] && echo "$NX" || echo "$NEXT"; }

# вільний порт (і ще один - гарантовано закритий)
free_port() {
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
    else fail=$((fail + 1)); echo "  ПРОВАЛ $1"; diff "$2" "$3" | head -20
        why="$why; $1: $(diff "$2" "$3" | grep '^[<>]' | head -4 | cut -c1-160 | tr '\n' ' ')"; fi
}

wait_port() {   # чекати, поки сервер почне слухати (до 15 с); C# HttpListener
    # слухає лише першу адресу localhost - на деяких машинах це ::1
    for _ in $(seq 1 150); do
        (exec 3<>"/dev/tcp/127.0.0.1/$1") 2>/dev/null && return 0
        (exec 3<>"/dev/tcp/::1/$1") 2>/dev/null && return 0
        sleep 0.1
    done
    return 1
}

echo "1. httpServer / http* / ws* / tcp*"
for sv in $SIDES; do
    for cl in $SIDES; do
        port=$(free_port); dead=$(free_port)
        "$(bin $sv)" net_server.nx "$port" > "srv_$sv$cl.log" 2>&1 &
        spid=$!; pids+=("$spid")
        wait_port "$port" || echo "  сервер $sv не запустився"
        timeout 120 "$(bin $cl)" net_client.nx "$port" "$dead" > "cl_$sv$cl.log" 2>&1
        sleep 1
        kill "$spid" 2>/dev/null; wait "$spid" 2>/dev/null
        sed -i "s/\b$port\b/PORT/g; s/\b$dead\b/DEAD/g" "srv_$sv$cl.log" "cl_$sv$cl.log"
        # вада .NET HttpListener на IPv6 (сервер C# слухає лише ::1 на деяких
        # машинах): HTTP/1.0 без Host -> "Invalid url: http://[:PORT" (400); на
        # IPv4 той самий C# дає 404, як nx-next - порівнюємо з IPv4-поведінкою
        [ "$sv" = cs ] && sed -i 's#^raw без Host 1.0 => HTTP/1.1 400 Bad Request|.*Invalid url: http://\[.*$#raw без Host 1.0 => HTTP/1.1 404 Not Found|Content-Type: text/html|Server: Microsoft-NetCore/2.0|Content-Length: 30|Connection: close|Keep-Alive: true||<h1>Not Found (Not Found)</h1>#' "cl_$sv$cl.log"
    done
done
gold cl_cscs.log cl_cscs.log; gold srv_cscs.log srv_cscs.log
for p in csnn nncs nnnn; do
    [ "$SIDES" = nn ] && [ $p != nnnn ] && continue
    check "клієнт ($p)" cl_cscs.log "cl_$p.log"
    check "сервер ($p)" srv_cscs.log "srv_$p.log"
done
grep -q "^кінець$" cl_cscs.log || { echo "  ПРОВАЛ клієнт C# не дійшов до кінця"; fail=$((fail + 1)); why="$why; клієнт C# не дійшов до кінця"; }

if command -v openssl >/dev/null; then
    echo "2. TLS (openssl s_server)"
    openssl req -x509 -newkey rsa:2048 -nodes -keyout key.pem -out cert.pem -days 2 -subj "/CN=localhost" \
        -addext "subjectAltName=DNS:localhost,IP:127.0.0.1" >/dev/null 2>&1
    tls_case() {   # tls_case <назва> <ім'я> <v|n> [SSL_CERT_FILE]
        for who in $SIDES; do
            port=$(free_port)
            timeout 20 openssl s_server -quiet -accept "$port" -cert cert.pem -key key.pem -rev </dev/null >/dev/null 2>&1 &
            local sp=$!
            wait_port "$port"
            if [ -n "$4" ]; then SSL_CERT_FILE="$4" "$(bin $who)" net_tls.nx "$port" "$2" "$3" > "tls_$who.log" 2>&1
            else "$(bin $who)" net_tls.nx "$port" "$2" "$3" > "tls_$who.log" 2>&1; fi
            kill "$sp" 2>/dev/null; wait "$sp" 2>/dev/null
        done
        tls_n=$((tls_n + 1)); gold tls_cs.log "tls_$tls_n.log"   # номер кейсу (порядок нижче)
        # після невдалої перевірки сертифіката сокет лишається відкритим без шифрування, і receive бачить сирий
        # заголовок запису TLS від сервера. C/C# (OpenSSL/SslStream) спершу ДОВОДЯТЬ рукостискання до кінця й
        # відкидають сертифікат потім - це квиток сесії (250 байтів); nxhost-nx суворіший: зупиняється одразу
        # після перевірки ланцюжка, не надіславши Finished, - це ще непрочитаний CertificateVerify (281). 4-й байт
        # (старший байт довжини) тому не порівнюємо; що сервер НЕ отримав "abc" як прикладні дані TLS (нема
        # перевернутого "cba" у відповідь, як у вдалих випадках) - перевіряється окремо нижче
        sed -i -E 's/^(receive => \[23, 3, 3, )[0-9]+\]$/\1*]/' tls_cs.log tls_nn.log
        check "$1" tls_cs.log tls_nn.log
        if grep -q "^tcpStartTls.* !! " tls_nn.log && grep -q "^receive => \[99, 98, 97, 10\]" tls_nn.log; then
            fail=$((fail + 1)); why="$why; $1: сервер отримав cba"; echo "  ПРОВАЛ $1: сертифікат відкинуто, а сервер отримав дані як прикладні TLS (cba)"
        fi
    }
    tls_n=0
    tls_case "самопідписаний, перевірка" localhost v
    tls_case "самопідписаний, без перевірки" localhost n
    tls_case "чуже ім'я, перевірка" wronghost v
    tls_case "IP, перевірка" 127.0.0.1 v
    tls_case "довірений (SSL_CERT_FILE)" localhost v "$W/cert.pem"
    tls_case "довірений, чуже ім'я" wronghost v "$W/cert.pem"
    tls_case "довірений, чужий IP" 127.0.0.2 v "$W/cert.pem"
else
    echo "2. TLS - пропущено (нема openssl)"
fi

echo
echo "однаково $pass, різне $fail$why"
[ $fail -eq 0 ]
