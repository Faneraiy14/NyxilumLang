#!/usr/bin/env python3
# tests/serve/serve_test.py - httpServe (крок 5.2): HTTP, двійкові тіла, межі, тайм-аути, WebSocket зі спільним
# станом між з'єднаннями. Сирі сокети - без сторонніх бібліотек.
#   python3 tests/serve/serve_test.py NX   (запускає tests/serve/server.nx сам)
import base64, os, re, select, socket, struct, subprocess, sys, threading, time

NX = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
fails = 0
passes = 0


def ok(name, cond, extra=""):
    global fails, passes
    if cond:
        passes += 1
        print("  OK    " + name)
    else:
        fails += 1
        print("  ПРОВАЛ " + name + ("  " + extra if extra else ""))


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


PORT = free_port()
env = dict(os.environ, SERVE_PORT=str(PORT), NX_NO_CACHE="1")
srv = subprocess.Popen([NX, os.path.join(HERE, "server.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
for _ in range(100):
    try:
        socket.create_connection(("127.0.0.1", PORT), 0.2).close()
        break
    except OSError:
        time.sleep(0.1)


def conn(t=5):
    s = socket.create_connection(("127.0.0.1", PORT), 5)
    s.settimeout(t)
    return s


def recv_all(s):
    out = []   # шматками: out += d щоразу копіював би все отримане (20 МБ - гігабайти копій)
    try:
        while True:
            d = s.recv(65536)
            if not d:
                break
            out.append(d)
    except (socket.timeout, ConnectionResetError):
        pass   # 413 посеред надсилання тіла: сервер відповів і закрив - далі RST
    return b"".join(out)


def http(raw, t=5):
    s = conn(t)
    try:
        s.sendall(raw)
    except (BrokenPipeError, ConnectionResetError):
        pass
    out = recv_all(s)
    s.close()
    return out


def split(resp):
    head, _, body = resp.partition(b"\r\n\r\n")
    lines = head.decode("latin1").split("\r\n")
    hdrs = {}
    for l in lines[1:]:
        k, _, v = l.partition(":")
        hdrs[k.strip().lower()] = v.strip()
    return lines[0], hdrs, body


# --- HTTP
st, h, b = split(http(b"GET / HTTP/1.1\r\nHost: x\r\nUser-Agent: Tst/1\r\nConnection: close\r\n\r\n"))
ok("GET: статус, ip, заголовки малими", st == "HTTP/1.1 200 OK" and b.decode() == "привіт GET 127.0.0.1 ua=Tst/1", st + " " + repr(b))
ok("Server: nx, Content-Length", h.get("server") == "nx" and h.get("content-length") == str(len(b)))

blob = bytes(range(256)) * 3
st, h, b = split(http(b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Type: application/octet-stream\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(blob) + blob))
ok("двійкове тіло туди й назад (0x00..0xFF)", st.startswith("HTTP/1.1 201") and b == blob and h.get("x-len") == "768" and h.get("content-type") == "application/octet-stream", st)

text = "текст ✓".encode()
st, h, b = split(http(b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(text) + text))
ok("текстове тіло UTF-8", b == text and h.get("content-type") == "text/plain; charset=utf-8")

# keep-alive: два запити одним з'єднанням
s = conn()
s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n\r\nGET /stats HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
out = recv_all(s)
s.close()
ok("keep-alive: два запити в одному з'єднанні", out.count(b"HTTP/1.1 200 OK") == 2)

st, h, b = split(http(b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 50000000000\r\n\r\n"))
ok("Content-Length 50 ГБ - 413 одразу, без читання; обробник error дав JSON", st.startswith("HTTP/1.1 413") and h.get("content-type") == "application/json" and b"error" in b and h.get("server") == "nx", st + repr(b))
# 413 посеред надсилання тіла: сервер дочитує й відкидає (linger), клієнт читає відповідь без RST
s9 = conn()
s9.sendall(b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 2000000\r\n\r\n")
rst = False
try:
    for _ in range(30):
        s9.sendall(b"z" * 65536)
except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):   # Windows: 10053
    rst = True
try:
    resp9 = recv_all(s9)
except ConnectionResetError:
    resp9 = b""; rst = True
s9.close()
ok("413 посеред тіла - без RST, відповідь прочитано", resp9.startswith(b"HTTP/1.1 413") and not rst, repr(resp9[:40]) + " rst=%s" % rst)
st, h, b = split(http(b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 1048577\r\n\r\n"))
ok("тіло на 1 байт більше maxBody - 413", st.startswith("HTTP/1.1 413"), st)
big = b"a" * 1048576
st, h, b = split(http(b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(big) + big))
ok("тіло рівно maxBody (1 МБ) - приймається", st.startswith("HTTP/1.1 200") and len(b) == len(big), st)
ch = b"POST /echo HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n" + (b"80000\r\n" + b"b" * 0x80000 + b"\r\n") * 3 + b"0\r\n\r\n"
st, h, b = split(http(ch))
ok("chunked понад maxBody - 413", st.startswith("HTTP/1.1 413"), st)

st, h, b = split(http(b"GET /inject HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))
ok("заголовки відповіді: CRLF і погане ім'я відкинуто, Content-Length не підмінити",
   h.get("x-ok") == "1" and "set-cookie" not in h and "x-bad" not in h and h.get("content-length") == "1", repr(h))

st, h, b = split(http(b"GET /boom HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))
ok("помилка в обробнику - 500, текст помилки не віддається клієнту", st.startswith("HTTP/1.1 500") and b == b"Internal Server Error", st + repr(b))
st, h, b = split(http(b"GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))
ok("після помилки сервер працює", st.startswith("HTTP/1.1 200"))

st, h, b = split(http(b"HEAD / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))
ok("HEAD - без тіла", st.startswith("HTTP/1.1 200") and b == b"")

codes = [split(http(b"GET /limited HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))[0][9:12] for _ in range(5)]
ok("rateHit: 3 спроби, далі 429", codes == ["200", "200", "200", "429", "429"], repr(codes))

# суворий розбір (без проксі не вразливість, але за nginx - підміна запитів)
for name, raw in [("CL + TE", b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n"),
                  ("два різні Content-Length", b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\nContent-Length: 4\r\n\r\nabcd"),
                  ("Content-Length: 3abc", b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 3abc\r\n\r\nabc"),
                  ("chunk-розмір не hex", b"POST /echo HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n\r\n"),
                  ("понад 200 заголовків", b"GET / HTTP/1.1\r\nHost: x\r\n" + b"".join(b"X-%d: 1\r\n" % i for i in range(250)) + b"\r\n")]:
    st = split(http(raw))[0]
    ok("400: " + name, st.startswith("HTTP/1.1 400"), st)
for n, want in ((200, "200"), (201, "400")):      # рівно на межі, останнє ім'я - в останньому рядку
    st = split(http(b"GET / HTTP/1.1\r\nConnection: close\r\n" + b"".join(b"X-%d: 1\r\n" % i for i in range(n - 1)) + b"\r\n"))[0][9:12]
    ok("%d різних заголовків - %s" % (n, want), st == want, st)
# 10 тис. різних імен у 61 КБ: кожне звірялось з усіма попередніми - 0,6 с процесора на запит, сервер стояв для всіх
abc = "abcdefghijklmnopqrstuvwxyz"
many = "".join(a + b + c + ":\r\n" for a in abc for b in abc for c in abc[:15]).encode()
one = b"GET / HTTP/1.1\r\nHost: x\r\n" + many + b"\r\n"
t0 = time.time(); res = [split(http(one))[0][9:12] for _ in range(5)]; dt = time.time() - t0
ok("5 запитів по 10 тис. заголовків - 400 одразу", res == ["400"] * 5 and dt < 1.5, "%r %.2f с" % (res, dt))
# потік \r\n без запиту і chunked-рядок без кінця - не ростуть у пам'яті
s8 = conn()
closed = False
try:
    for _ in range(200):
        s8.sendall(b"\r\n" * 1000)
except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):   # Windows: 10053
    closed = True
if not closed:
    try:
        closed = s8.recv(4096) is not None
    except (ConnectionResetError, socket.timeout):
        closed = True
s8.close()
ok("потік порожніх рядків - 400 і розрив, а не ріст буфера", closed)
s7 = conn()
closed = False
try:
    s7.sendall(b"POST /echo HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n1;")
    for _ in range(100):
        s7.sendall(b"A" * 65536)
except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):   # Windows: 10053
    closed = True
if not closed:
    try:
        d7 = s7.recv(4096)
        closed = d7.startswith(b"HTTP/1.1 413") or d7.startswith(b"HTTP/1.1 400") or d7 == b""
    except ConnectionResetError:
        closed = True
s7.close()
ok("chunked-рядок без кінця (6 МБ) - 400/413, а не ріст буфера", closed)

# chunked розбирається з місця зупинки (прохід 12.12): раніше кожна порція заново розбирала все тіло - O(n²).
# 1) по шматочку: рядок розміру, дані й кінцеві заголовки, розрізані будь-де - тіло те саме
def chunked_parts(parts, pause=0.0):
    s9 = conn(10)
    for p in parts:
        s9.sendall(p)
        if pause:
            time.sleep(pause)
    data = b""
    while True:
        try:
            d = s9.recv(65536)
        except socket.timeout:
            break
        if not d:
            break
        data += d
        if b"\r\n\r\n" in data:
            hh, _, rest = data.partition(b"\r\n\r\n")
            m = re.search(rb"Content-Length: (\d+)", hh)
            if m and len(rest) >= int(m.group(1)):
                break
    s9.close()
    return data
raw = (b"POST /echo HTTP/1.1\r\nHost: x\r\nConnection: close\r\nTransfer-Encoding: chunked\r\n\r\n"
       b"5;ext=1\r\nhello\r\n0006\r\n world\r\n1\r\n!\r\n0\r\nX-Trailer: t\r\n\r\n")
d9 = chunked_parts([raw[i:i + 1] for i in range(len(raw))], 0.002)
ok("chunked по байту - тіло ціле", d9.startswith(b"HTTP/1.1 200") and d9.endswith(b"hello world!"), repr(d9[-60:]))
# 2) 300 тис. чанків по 1 байту (1,8 МБ дроту) порціями по 256 Б: ціле. Час тут - лише запобіжник (на ноуті
# 0,06 с, до виправлення - 0,9 с: дрібні порції зливаються, поки сервер зайнятий, тож квадрат «сам себе гасить»)
body = b"1\r\nx\r\n" * 300000
big = b"POST /echo HTTP/1.1\r\nHost: x\r\nConnection: close\r\nTransfer-Encoding: chunked\r\n\r\n" + body + b"0\r\n\r\n"
t0 = time.time()
d10 = chunked_parts([big[i:i + 256] for i in range(0, len(big), 256)])
dt = time.time() - t0
ok("chunked: 300 тис. чанків по 1 Б - ціле (%.2f с)" % dt,
   d10.startswith(b"HTTP/1.1 200") and d10.endswith(b"x" * 1000) and dt < 20, repr(d10[:80]))
# 2б) порожні рядки перед chunked-запитом і між запитами конвеєра - одним пакетом (аудит 12.12: зсув враховувався двічі)
s12 = conn()
rq = b"POST /echo HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n"
s12.sendall(b"\r\n" + rq + b"\r\n" + rq.replace(b"hello", b"HELLO"))
d12 = b""
try:
    while d12.count(b"HTTP/1.1 ") < 2 or not d12.endswith(b"HELLO world"):
        x = s12.recv(65536)
        if not x:
            break
        d12 += x
except socket.timeout:
    pass
s12.close()
ok("CRLF перед chunked і між запитами - обидва 200 з цілим тілом",
   d12.count(b"HTTP/1.1 200") == 2 and b"hello world" in d12 and d12.endswith(b"HELLO world"), repr(d12[-200:]))
# 3) кінцеві заголовки без кінця - 400, а не очікування вічно
s11 = conn()
s11.sendall(b"POST /echo HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n" + b"X-T: " + b"a" * 9000)
try:
    d11 = s11.recv(4096)
except (ConnectionResetError, socket.timeout):
    d11 = b""
s11.close()
ok("кінцеві заголовки понад 8 КБ - 400", d11.startswith(b"HTTP/1.1 400"), repr(d11[:60]))

st, h, b = split(http(b"GET /h204 HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))
ok("204 - без тіла, Content-Type і Content-Length", st.startswith("HTTP/1.1 204") and b == b"" and "content-length" not in h and "content-type" not in h, repr(h) + repr(b))
st, h, b = split(http("GET /q?a=1+2&%D0%B1=%D1%82%D0%B0%D0%BA HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n".encode()))
ok("queryGet і req.url", b.decode() == "1 2|так|null|/q?a=1+2&%D0%B1=%D1%82%D0%B0%D0%BA", b.decode())

# відповідь 20 МБ (більша за maxOutQueue 16 МБ) - доходить ціла
g2 = conn(20)
g2.sendall(b"GET /bigger HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
big2 = recv_all(g2)
g2.close()
ok("одна відповідь 20 МБ (понад maxOutQueue) - ціла", len(split(big2)[2]) == 20000000, str(len(big2)))
# конвеєр 6 x /big від клієнта, що читає повільно - усе доходить, по черзі
g3 = conn(20)
g3.sendall(b"GET /big HTTP/1.1\r\nHost: x\r\n\r\n" * 5 + b"GET /big HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
time.sleep(1.0)
all3 = recv_all(g3)
g3.close()
ok("конвеєр 6 x 4 МБ (зворотний тиск) - усі відповіді цілі", all3.count(b"HTTP/1.1 200 OK") == 6 and len(all3) > 24000000, str(len(all3)))
# half-close: клієнт закрив запис - відповідь усе одно доходить
g4 = conn(20)
g4.sendall(b"GET /big HTTP/1.1\r\nHost: x\r\n\r\n")
g4.shutdown(socket.SHUT_WR)
all4 = recv_all(g4)
g4.close()
ok("half-close (shutdown запису) - відповідь 4 МБ ціла", len(split(all4)[2]) == 4000000, str(len(all4)))
# half-close після конвеєра: обидва запити отримують відповідь
g5 = conn(20)
g5.sendall(b"GET /big HTTP/1.1\r\nHost: x\r\n\r\nGET / HTTP/1.1\r\nHost: x\r\n\r\n")
g5.shutdown(socket.SHUT_WR)
all5 = recv_all(g5)
g5.close()
ok("half-close після конвеєра (2 запити) - обидві відповіді", all5.count(b"HTTP/1.1 200 OK") == 2, str(all5.count(b"HTTP/1.1 200 OK")))
# Upgrade, відкладений за великою відповіддю, і потік кадрів одразу - сервер не падає (повторний аудит: segfault)
g6 = socket.socket()
g6.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
g6.settimeout(20)
g6.connect(("127.0.0.1", PORT))
key6 = base64.b64encode(os.urandom(16)).decode()
g6.sendall(b"GET /big HTTP/1.1\r\nHost: x\r\n\r\n" + ("GET /ws?name=late HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % key6).encode())
ping6 = bytes([0x89, 0x80]) + os.urandom(4)
stop6 = [False]
def spam6():
    try:
        while not stop6[0]:
            g6.send(ping6)
            time.sleep(0.0005)
    except OSError:
        pass
th6 = threading.Thread(target=spam6, daemon=True)
th6.start()
got6 = 0
try:
    while got6 < 4000000:   # читаємо відповідь - черга спорожніє, і Upgrade обробиться під потоком кадрів
        d6 = g6.recv(2000)
        if not d6:
            break
        got6 += len(d6)
except OSError:
    pass
stop6[0] = True
th6.join(2)
g6.close()
time.sleep(0.3)
ok("Upgrade за великою відповіддю + потік кадрів - сервер живий", srv.poll() is None and split(http(b"GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))[0].startswith("HTTP/1.1 200"), str(srv.poll()))

# --- тайм-аути
s = conn()
s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n")
t0 = time.time()
s.settimeout(6)
try:
    d = s.recv(100)
except socket.timeout:
    d = b"timeout"
dt = time.time() - t0
s.close()
ok("неповні заголовки - з'єднання закрито за ~requestTimeoutMs (1,5 с)", d == b"" and 1.0 < dt < 4.5, "%r %.1f с" % (d, dt))

s = conn()
s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n")
t0 = time.time()
closed = False
try:
    for i in range(6):          # по байту кожні 0,4 с: заголовки так і не закінчуються
        time.sleep(0.4)
        s.sendall(b"X")
    d = s.recv(100)
    closed = d == b""
except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):   # Windows: 10053
    closed = True
except socket.timeout:
    closed = False
s.close()
ok("slowloris (байт за байтом) - закрито, попри активність", closed)

s = conn()
s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n")
time.sleep(0.2)
s.recv(4096)
t0 = time.time()
s.settimeout(8)
try:
    d = s.recv(100)
except socket.timeout:
    d = b"timeout"
dt = time.time() - t0
s.close()
ok("простій keep-alive - закрито за ~idleTimeoutMs (3 с)", d == b"" and 2.0 < dt < 6.5, "%r %.1f с" % (d, dt))

st4, _, b4 = split(http(b"GET /ipnet HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))
ok("req.ipNet: IPv4 - сама адреса", b4 == b"127.0.0.1", repr(b4))

# IPv6: типовий host (localhost) слухає ще й ::1; ip у запиті - текстом RFC 5952.
# Пропуск - лише коли IPv6 нема в системі (пробний bind), а не коли сервер не відповів на ::1
def _has_ipv6():
    try:
        t = socket.socket(socket.AF_INET6)
        t.bind(("::1", 0))
        t.close()
        return True
    except OSError:
        return False
if _has_ipv6():
    try:
        s6 = socket.create_connection(("::1", PORT), 5)
        s6.sendall(b"GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
        r6 = recv_all(s6)
        s6.close()
        ok("IPv6 ::1 - відповідь, ip = ::1", r6.startswith(b"HTTP/1.1 200") and "привіт GET ::1 ".encode() in r6, "%r" % r6[-80:])
        s6 = socket.create_connection(("::1", PORT), 5)
        s6.sendall(b"GET /ipnet HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
        r6 = recv_all(s6)
        s6.close()
        ok("req.ipNet: IPv6 - мережа /64 (::1 -> ::/64)", r6.endswith(b"\r\n\r\n::/64"), "%r" % r6[-40:])
    except OSError as e:
        ok("IPv6 ::1 - сервер слухає", False, repr(e))
else:
    print("  (IPv6 нема в системі - пропущено)")

# аудит 13.12: відповідь, що качається довше idleTimeoutMs (3 с), не вважається простоєм - наступний запит на тому ж
# з'єднанні; і конвеєр: недописаний 2-й запит переживає довгу відповідь на 1-й (requestTimeoutMs 1.5 с).
# 20 МБ і малий буфер прийому клієнта: інакше на macOS/Windows ядро вбирає всю відповідь одразу, і сервер
# справедливо бачить простій, поки клієнт дочитує зі своїх буферів
def slow_get(first, tail_req, pause):
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 65536)
    s.settimeout(20)
    s.connect(("127.0.0.1", PORT))
    s.sendall(first)
    got = 0
    need = None
    head = b""
    t0 = time.time()
    while need is None or got < need:
        d = s.recv(65536)
        if not d:
            break
        if need is None:
            head += d
            if b"\r\n\r\n" in head:
                hdr, _, rest = head.partition(b"\r\n\r\n")
                cl = [l for l in hdr.split(b"\r\n") if l.lower().startswith(b"content-length:")]
                need = int(cl[0].split(b":")[1])
                got = len(rest)
        else:
            got += len(d)
        time.sleep(pause)
    dt = time.time() - t0
    second = b""
    try:
        time.sleep(0.3)
        s.sendall(tail_req)
        second = recv_all(s)
    except OSError:
        pass
    s.close()
    return dt, need is not None and got == need, second

# на Windows раніше пропущено (CI 49062835539): вбирав не loopback, а неблокувальний send сервера, що брав усі 20 МБ
# одним викликом; тепер HttpConn.sendSome віддає ядру не більше 64 КБ за раз (17.12)
dt, whole, second = slow_get(b"GET /bigger HTTP/1.1\r\nHost: x\r\n\r\n", b"GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", 0.012)
ok("повільне завантаження 20 МБ (> idleTimeoutMs) - наступний запит на тому ж з'єднанні", dt > 3.2 and whole and second.startswith(b"HTTP/1.1 200"), "%.1f с, ціле=%s, %r" % (dt, whole, second[:40]))
dt, whole, second = slow_get(b"GET /bigger HTTP/1.1\r\nHost: x\r\n\r\nGET / HTTP/1.1\r\nHost:", b" x\r\nConnection: close\r\n\r\n", 0.012)
ok("конвеєр: недописаний 2-й запит переживає довгу відповідь на 1-й", dt > 1.6 and whole and second.startswith(b"HTTP/1.1 200"), "%.1f с, ціле=%s, %r" % (dt, whole, second[:40]))

# сервер сам був зайнятий довше за idleTimeoutMs (довгий обробник): чужому завантаженню цей час у простій не йде
stalled = [None]


def stall():
    time.sleep(0.4)
    stalled[0] = http(b"GET /stall HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", 20)


th = threading.Thread(target=stall)
th.start()
dt, whole, second = slow_get(b"GET /bigger HTTP/1.1\r\nHost: x\r\n\r\n", b"GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", 0.008)
th.join()
ok("завантаження 20 МБ переживає обробник, що спав довше за idleTimeoutMs", dt > 4 and whole and second.startswith(b"HTTP/1.1 200") and b"200 OK" in stalled[0], "%.1f с, ціле=%s, %r" % (dt, whole, second[:40]))

# але повільний клієнт не живе вічно й тоді, коли сервер зайнятий без перерви (аудит 27.12): лише на одну зупинку довше
busy = [True]


def keep_busy():
    while busy[0]:
        http(b"GET /doze HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", 20)


th = threading.Thread(target=keep_busy)
th.start()
time.sleep(0.3)
s = socket.create_connection(("127.0.0.1", PORT), 10)
s.settimeout(0.25)
t0 = time.time()
gone = False
try:
    s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\nX-Slow: ")
    while time.time() - t0 < 14 and not gone:
        s.sendall(b"a")
        try:
            gone = s.recv(100) == b""
        except socket.timeout:
            pass
except OSError:
    gone = True
dt = time.time() - t0
s.close()
busy[0] = False
th.join()
ok("недописані заголовки на сервері, зайнятому без перерви, - однаково закрито", gone and 1.4 < dt < 9, "%.1f с, закрито=%s" % (dt, gone))

# межа з'єднань з однієї IP (8). Щойно закрите з'єднання попередньої перевірки завантажений сервер ще якусь мить
# рахує, тоді відмову дістає вже 8-ме (CI macOS 26.12) - чекаємо, поки приймуть усі вісім
def closed(s):
    return bool(select.select([s], [], [], 0)[0])


for _ in range(20):
    socks = [conn() for _ in range(8)]
    time.sleep(0.3)
    if not any(closed(x) for x in socks):
        break
    for x in socks:
        x.close()
    time.sleep(0.3)
extra = conn()
extra.settimeout(2)
try:
    d = extra.recv(10)
except socket.timeout:
    d = b"timeout"
except ConnectionResetError:
    d = b""
ok("9-те з'єднання з тієї ж IP - закрито одразу, перші вісім живі", d == b"" and not any(closed(x) for x in socks), repr(d))
extra.close()
for x in socks:
    x.close()
time.sleep(0.3)


# --- WebSocket
def ws_open(name):
    s = conn()
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(("GET /ws?name=%s HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (name, key)).encode())
    resp = b""
    while b"\r\n\r\n" not in resp:
        resp += s.recv(1)
    return s, resp


def ws_send(s, payload, op=1, fin=True, mask=True):
    if isinstance(payload, str):
        payload = payload.encode()
    b0 = (0x80 if fin else 0) | op
    n = len(payload)
    if n < 126:
        hdr = struct.pack("!BB", b0, (0x80 if mask else 0) | n)
    elif n < 65536:
        hdr = struct.pack("!BBH", b0, (0x80 if mask else 0) | 126, n)
    else:
        hdr = struct.pack("!BBQ", b0, (0x80 if mask else 0) | 127, n)
    if mask:
        mk = os.urandom(4)
        payload = bytes(c ^ mk[i & 3] for i, c in enumerate(payload))
        hdr += mk
    s.sendall(hdr + payload)


def recvn(s, n):
    out = b""
    while len(out) < n:
        d = s.recv(n - len(out))
        if not d:
            raise ConnectionError("eof")
        out += d
    return out


def ws_recv(s):
    b0, b1 = recvn(s, 2)
    n = b1 & 127
    if n == 126:
        n = struct.unpack("!H", recvn(s, 2))[0]
    elif n == 127:
        n = struct.unpack("!Q", recvn(s, 8))[0]
    return b0 & 15, recvn(s, n)


a, ra = ws_open("alice")
ok("WS рукостискання - 101", ra.startswith(b"HTTP/1.1 101"), repr(ra[:40]))
ok("wsOpen надіслав привітання", ws_recv(a) == (1, b"hi alice"))
bo, _ = ws_open("bob")
ws_recv(bo)
ws_send(a, "to:bob:привіт, Бобе")
ok("спільний стан: повідомлення від alice дійшло до з'єднання bob", ws_recv(bo) == (1, "from: привіт, Бобе".encode()))
ok("відправник отримав підтвердження", ws_recv(a) == (1, b"sent"))
ws_send(a, "to:carol:x")
ok("невідомий юзер - offline", ws_recv(a) == (1, b"offline"))
ws_send(a, bytes([0, 1, 255]), op=2)
ok("двійкове повідомлення - масив байтів", ws_recv(a) == (1, b"bytes 3"))
ws_send(a, b"pp", op=9)
ok("ping - pong", ws_recv(a) == (10, b"pp"))
ws_send(a, "фраг", op=1, fin=False)
ws_send(a, "мент", op=0, fin=True)
ok("фрагментоване повідомлення зібрано", ws_recv(a) == (1, "echo фрагмент".encode()))
# кадр, розрізаний посеред (цикл не має чекати решту)
raw = b"\x81\x84" + b"\x00\x00\x00\x00" + b"abcd"
a.sendall(raw[:3])
ws_send(bo, "до bob, поки alice шле половину кадру")
ok("половина кадру від alice не блокує інших", ws_recv(bo) == (1, "echo до bob, поки alice шле половину кадру".encode()))
a.sendall(raw[3:])
ok("решта кадру дійшла - повідомлення ціле", ws_recv(a) == (1, b"echo abcd"))
ws_send(a, "crash")
ws_send(a, "after")
ok("помилка в wsMessage - з'єднання живе", ws_recv(a) == (1, b"echo after"))
try:
    ws_send(bo, "x" * 70000)
    op, pl = ws_recv(bo)
    ok("повідомлення понад maxWsMessage - close 1009", op == 8 and pl[:2] == b"\x03\xf1", "%r %r" % (op, pl[:4]))
except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError) as e:
    # Windows: сервер закрив сокет, поки в його буфері лишались непрочитані байти 70 КБ -> TCP RST, і кадр close
    # 1009 губиться в клієнта. Головне - сервер з'єднання розірвав (а не прийняв повідомлення)
    ok("повідомлення понад maxWsMessage - з'єднання розірвано (%s)" % type(e).__name__, os.name == "nt", repr(e))
bo.close()
ws_send(a, "bye")
op, pl = ws_recv(a)
ok("wsClose зі скрипта - кадр close 1000", op == 8 and pl[:2] == b"\x03\xe8", repr(pl))
ws_send(a, struct.pack("!H", 1000), op=8)
a.close()
c, _ = ws_open("carol")
ws_recv(c)
ws_send(c, struct.pack("!H", 4001) + b"pa", op=8)
op, pl = ws_recv(c)
ok("close від клієнта - відповідь тим самим кодом", op == 8 and pl[:2] == struct.pack("!H", 4001), repr(pl))
c.close()
d, _ = ws_open("dave")
ws_recv(d)
d.close()   # обрив без close
time.sleep(0.5)
st, h, b = split(http(b"GET /stats HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))
stats = b.decode()
parts = sorted(stats.split("closes=")[1].split(","))
ok("tick працює, wsClose викликано для кожного (1009, 1000, 4001, 1006 x2)", stats.startswith("ticks>0=True users=0") and parts == sorted(["1009", "1000", "4001", "1006", "1006"]), stats)
ok("у wsClose wsIsOpen(ws) - false (і після обриву)", "openInClose=0 " in stats, stats)
c2, _ = ws_open("carl")
ws_recv(c2)
ws_send(c2, "close4001")
op, pl = ws_recv(c2)
ok("wsClose(ws, 4001, причина) - кадр з кодом і причиною", op == 8 and pl == struct.pack("!H", 4001) + "причина".encode(), repr(pl))
ws_send(c2, struct.pack("!H", 4001), op=8)
c2.close()
time.sleep(0.3)

# код close, якого не можна слати (RFC 6455 7.4), - 1002, а не відлуння; дозволені краї - тим самим кодом
got = []
for code in (999, 1004, 1005, 1006, 1015, 2999, 5000, 65535, 1001, 1007, 1014, 3000, 4999):
    g, _ = ws_open("gina")
    ws_recv(g)
    ws_send(g, struct.pack("!H", code), op=8)
    op, pl = ws_recv(g)
    got.append(struct.unpack("!H", pl[:2])[0] if op == 8 else -op)
    g.close()
ok("хибний код close - 1002, дозволений - той самий", got == [1002] * 8 + [1001, 1007, 1014, 3000, 4999], repr(got))
time.sleep(0.3)

# немасковані кадри від клієнта - порушення протоколу
e, _ = ws_open("eve")
ws_recv(e)
ws_send(e, "hi", mask=False)
op, pl = ws_recv(e)
ok("немаскований кадр клієнта - close 1002", op == 8 and pl[:2] == b"\x03\xea", repr(pl))
e.close()

# клієнт, що не читає: сервер не має зависнути назавжди
f, _ = ws_open("frank")
ws_recv(f)
f.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
ws_send(f, "flood")
time.sleep(0.5)
t0 = time.time()
st, h, b = split(http(b"GET /stats HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", 20))
dt = time.time() - t0
ok("клієнт, що не читає: сервер не чекає, черга понад 16 МБ - розрив", st.startswith("HTTP/1.1 200") and dt < 1.5 and "queue-full" in b.decode(), "%.1f с %r" % (dt, b))
f.close()

# повільне завантаження 4 МБ не гальмує інших
g = conn(10)
g.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 16384)
g.sendall(b"GET /big HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
got = g.recv(1024)
t0 = time.time()
st2 = split(http(b"GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))[0]
dt = time.time() - t0
while True:
    time.sleep(0.02)
    d = g.recv(65536)
    if not d:
        break
    got += d
g.close()
ok("повільне завантаження 4 МБ: інші відповіді одразу, файл дійшов цілим", st2.startswith("HTTP/1.1 200") and dt < 0.5 and got.endswith(b"q" * 1000) and len(split(got)[2]) == 4000000, "%.2f с, %d" % (dt, len(got)))

# --- зупинка: відкритий WebSocket отримує close 1001
zz, _ = ws_open("zed")
ws_recv(zz)
st, h, b = split(http(b"GET /stop HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"))
try:
    op, pl = ws_recv(zz)
except Exception:
    op, pl = None, b""
ok("serveStop - відкритий WebSocket отримав close 1001", op == 8 and pl[:2] == b"\x03\xe9", repr(pl))
zz.close()
try:
    out, _ = srv.communicate(timeout=10)
except subprocess.TimeoutExpired:
    srv.kill()
    out, _ = srv.communicate()
txt = out.decode(errors="replace")
ok("serveStop - httpServe повернувся, програма завершилась", srv.returncode == 0 and "сервер зупинено" in txt, txt[-300:])
ok("помилки обробників - у виводі сервера", "request завершився з помилкою" in txt and "wsMessage завершився з помилкою" in txt)

# пінги WS: окремий сервер з wsPingMs 600
PORT = free_port()
srv2 = subprocess.Popen([NX, os.path.join(HERE, "server.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                        env=dict(os.environ, SERVE_PORT=str(PORT), SERVE_PING="600", NX_NO_CACHE="1"))
for _ in range(100):
    try:
        socket.create_connection(("127.0.0.1", PORT), 0.2).close()
        break
    except OSError:
        time.sleep(0.1)
p1, _ = ws_open("mute")
ws_recv(p1)
p1.settimeout(4)
t0 = time.time()
op1, _ = ws_recv(p1)
gotPing = op1 == 9 and 0.4 < time.time() - t0 < 1.5
d1 = b"timeout"
try:
    while True:   # не відповідаємо (pong) - сервер має закрити після 2,5 x 600 мс; ping-и між тим пропускаємо
        x = p1.recv(10)
        if x == b"":
            d1 = b""
            break
except socket.timeout:
    pass
ok("WS: сервер шле ping після тиші і закриває того, хто мовчить", gotPing and d1 == b"", "%r %r" % (op1, d1))
p1.close()
p2, _ = ws_open("talk")
ws_recv(p2)
p2.settimeout(1)
alive = True
t0 = time.time()
while time.time() - t0 < 2.5:
    try:
        op2, pl2 = ws_recv(p2)
        if op2 == 9:
            ws_send(p2, pl2, op=10)
    except socket.timeout:
        pass
    except Exception:
        alive = False
        break
ws_send(p2, "still")
try:
    alive = alive and ws_recv(p2) == (1, b"echo still")
except Exception:
    alive = False
ok("WS: хто відповідає pong - живий після 2,5 с", alive)
# сервер сам обриває мовчазний WS, а wsClose довго працює: з'єднанню, що стоїть далі в черзі, цей час у простій не йде
p3, _ = ws_open("sleepy")
k = socket.create_connection(("127.0.0.1", PORT), 10)
k.sendall(b"GET /h204 HTTP/1.1\r\nHost: x\r\n\r\n")
first = k.recv(4096)
t0 = time.time()
p3.settimeout(12)
try:
    while p3.recv(4096) != b"":
        pass
except OSError:
    pass
dt = time.time() - t0
try:
    k.sendall(b"GET /h204 HTTP/1.1\r\nHost: x\r\n\r\n")
    second = k.recv(4096)
except OSError as e:
    second = repr(e).encode()
k.close()
p3.close()
ok("keep-alive переживає довгий wsClose чужого з'єднання", dt > 4 and first[:12] == second[:12] == b"HTTP/1.1 204", "%.1f с, %r, %r" % (dt, first[:20], second[:40]))
p2.close()
http(b"GET /stop HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
try:
    srv2.wait(10)
except subprocess.TimeoutExpired:
    srv2.kill()

sw = subprocess.run([NX, os.path.join(HERE, "handler_swap.nx")], capture_output=True, timeout=30, env=dict(os.environ, SERVE_PORT=str(free_port()), NX_NO_CACHE="1"))
ok("обробник, замінений під час роботи, живий", sw.returncode == 0 and "[1,[2,\"три3\"]]" in sw.stdout.decode("utf-8", "replace").replace(" ", ""), str(sw.returncode) + " " + sw.stdout.decode("utf-8", "replace")[-200:])

# клієнт читає постійно, але повільніше, ніж йому шлють: черга відправки ніколи не порожня - відправлене має
# прибиратися (аудит 26.12: 100 МБ pong - +100 МБ пам'яті сервера, а межі черги цього не бачили)
if os.path.exists("/proc/self/status"):
    PORT = free_port()
    srv3 = subprocess.Popen([NX, os.path.join(HERE, "server.nx")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=dict(env, SERVE_PORT=str(PORT)))
    for _ in range(100):
        try:
            socket.create_connection(("127.0.0.1", PORT), 0.2).close(); break
        except OSError:
            time.sleep(0.1)

    def rss():
        return int(re.search(r"VmRSS:\s+(\d+)", open("/proc/%d/status" % srv3.pid).read()).group(1)) // 1024
    slow, _ = ws_open("slow")
    ws_recv(slow)
    slow.settimeout(20)
    block = (struct.pack("!BB", 0x89, 0x80 | 125) + bytes(4) + b"p" * 125) * 500

    def pinger():
        try:
            while True:
                slow.sendall(block)
        except OSError:
            pass
    threading.Thread(target=pinger, daemon=True).start()
    time.sleep(1)
    r0, got, alive = rss(), 0, True
    try:
        while got < 60000000:
            d = slow.recv(65536)
            if not d:
                alive = False; break
            got += len(d)
            time.sleep(0.004)
    except OSError:
        alive = False
    r1 = rss()
    ok("повільний читач: 60 МБ відповідей не лишаються в пам'яті (%d -> %d МБ)" % (r0, r1), alive and r1 - r0 < 20, "%d -> %d МБ, живе: %s, отримано %d" % (r0, r1, alive, got))
    slow.close(); srv3.kill(); srv3.wait()

print("httpServe: %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
