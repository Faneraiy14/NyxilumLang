#!/usr/bin/env python3
# tests/serve/load_test.py - навантаження httpServe: N з'єднань WebSocket, M повідомлень між випадковими
# парами; пам'ять сервера, пропускна здатність, затримка. python3 tests/serve/load_test.py NX [N] [M]
import base64, os, random, selectors, socket, struct, subprocess, sys, time

NX = sys.argv[1]
N = int(sys.argv[2]) if len(sys.argv) > 2 else 500
M = int(sys.argv[3]) if len(sys.argv) > 3 else 20000
HERE = os.path.dirname(os.path.abspath(__file__))
s0 = socket.socket(); s0.bind(("127.0.0.1", 0)); PORT = s0.getsockname()[1]; s0.close()
srv = subprocess.Popen([NX, os.path.join(HERE, "load_server.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       env=dict(os.environ, SERVE_PORT=str(PORT), NX_NO_CACHE="1"))
for _ in range(100):
    try:
        socket.create_connection(("127.0.0.1", PORT), 0.2).close(); break
    except OSError:
        time.sleep(0.1)


def rss_kb():
    for l in open("/proc/%d/status" % srv.pid):
        if l.startswith("VmRSS"):
            return int(l.split()[1])
    return 0


def http(path):
    s = socket.create_connection(("127.0.0.1", PORT), 10)
    s.sendall(("GET %s HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n" % path).encode())
    out = b""
    while True:
        d = s.recv(65536)
        if not d:
            break
        out += d
    s.close()
    return out.partition(b"\r\n\r\n")[2].decode()


def frame(text):
    p = text.encode(); mk = os.urandom(4)
    return struct.pack("!BB", 0x81, 0x80 | len(p)) + mk + bytes(c ^ mk[i & 3] for i, c in enumerate(p))


rss0 = rss_kb()
t0 = time.time()
socks = []
for i in range(N):
    s = socket.create_connection(("127.0.0.1", PORT), 10)
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(("GET /ws?name=u%d HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (i, key)).encode())
    r = b""
    while b"\r\n\r\n" not in r:
        r += s.recv(1)
    assert r.startswith(b"HTTP/1.1 101"), r
    s.setblocking(False)
    socks.append(s)
t_open = time.time() - t0
time.sleep(0.3)
rss1 = rss_kb()

sel = selectors.DefaultSelector()
bufs = {}
for i, s in enumerate(socks):
    sel.register(s, selectors.EVENT_READ, i)
    bufs[i] = b""
got = 0
sent_at = {}
lat = []


def pump(tmo):
    global got
    for key, _ in sel.select(tmo):
        i = key.data
        try:
            d = key.fileobj.recv(65536)
        except BlockingIOError:
            continue
        bufs[i] += d
        b = bufs[i]
        while len(b) >= 2:
            n = b[1] & 127
            if len(b) < 2 + n:
                break
            msg = b[2:2 + n].decode()
            b = b[2 + n:]
            got += 1
            k = msg.split(":", 1)[1]
            if k in sent_at:
                lat.append(time.time() - sent_at.pop(k))
        bufs[i] = b


t1 = time.time()
for m in range(M):
    a = random.randrange(N); b = random.randrange(N)
    k = "m%d" % m
    sent_at[k] = time.time()
    data = frame("u%d:%s" % (b, k))
    while True:
        try:
            socks[a].send(data); break
        except BlockingIOError:
            pump(0.01)
    if m % 200 == 0:
        pump(0)
dl = time.time() + 30
while got < M and time.time() < dl:
    pump(0.2)
t_msg = time.time() - t1
rss2 = rss_kb()
stats = http("/stats")
for s in socks:
    s.close()
time.sleep(1.0)
stats2 = http("/stats")
rss3 = rss_kb()
http("/stop")
try:
    srv.wait(10)
except subprocess.TimeoutExpired:
    srv.kill()
lat.sort()
p = lambda q: lat[min(len(lat) - 1, int(len(lat) * q))] * 1000 if lat else -1
print("з'єднань %d за %.2f с; повідомлень %d/%d за %.2f с (%.0f/с); затримка p50 %.1f мс, p99 %.1f мс" % (N, t_open, got, M, t_msg, got / t_msg, p(0.5), p(0.99)))
print("RSS сервера: старт %d КБ, %d з'єднань %d КБ (%.1f КБ на з'єднання), після повідомлень %d КБ, після закриття %d КБ" % (rss0, N, rss1, (rss1 - rss0) / N, rss2, rss3))
print("сервер: " + stats + " | після закриття: " + stats2)
okk = got == M and ("relayed=%d" % M) in stats and "users=0" in stats2
print("✅ навантаження httpServe" if okk else "❌ навантаження httpServe")
sys.exit(0 if okk else 1)
