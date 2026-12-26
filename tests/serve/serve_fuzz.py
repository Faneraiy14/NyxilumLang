#!/usr/bin/env python3
"""serve_fuzz.py NX [СЕКУНД] [СІМ'Я] - зіпсовані HTTP-запити й кадри WebSocket проти httpServe.

Сервер - tests/serve/server.nx без межі з'єднань на адресу. Він має жити, відповідати на звичайний запит і не роздуватись;
дрібних витоків (межа - 60 МБ) і правильності відповідей тест не бачить (це serve_test.py). Останні дані - у файлі, шлях друкується при провалі."""
import atexit, os, random, re, shutil, signal, socket, struct, subprocess, sys, tempfile, time

NX = os.path.abspath(sys.argv[1])
secs = float(sys.argv[2]) if len(sys.argv) > 2 else 8
seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
random.seed(seed)
recent = []        # останні навантаження - надрукувати при провалі
HERE = os.path.dirname(os.path.abspath(__file__))
W = tempfile.mkdtemp()
src = open(HERE + "/server.nx", encoding="utf-8").read()
assert '"maxConnsPerIp", 8' in src
open(W + "/server.nx", "w", encoding="utf-8").write(src.replace('"maxConnsPerIp", 8', '"maxConnsPerIp", 0'))
probe = socket.socket()
probe.bind(("127.0.0.1", 0))
port = probe.getsockname()[1]
probe.close()
log = open(W + "/log", "wb")
srv = subprocess.Popen([NX, W + "/server.nx"], stdout=log, stderr=log, cwd=W,
                       env=dict(os.environ, SERVE_PORT=str(port), NX_HEADLESS="1", NX_NO_CACHE="1", NX_PATH=HERE + "/../../lib"))
atexit.register(srv.kill)
signal.signal(signal.SIGTERM, lambda *a: sys.exit(143))     # timeout: atexit теж спрацює


def fail(why, n):
    print(open(W + "/log", "rb").read()[-600:].decode("utf-8", "replace"))
    for d in recent:
        print("  дані: %r%s" % (d[:300], " ... (%d Б)" % len(d) if len(d) > 300 else ""))
    # останнім рядком: у CI вивід іде через tail
    print("ПРОВАЛ: %s після %d спроб, сім'я %d; останні дані - %s/last" % (why, n, seed, W))
    sys.exit(1)


def conn(t):
    s = socket.create_connection(("127.0.0.1", port), t)
    s.settimeout(t)
    return s


for _ in range(100):
    try:
        conn(2).close()
        break
    except OSError:
        time.sleep(0.1)
else:
    fail("сервер не запустився", 0)

REQ = [
    b"GET / HTTP/1.1\r\nHost: a\r\n\r\n",
    b"POST /echo?a=%41&b=%zz HTTP/1.1\r\nHost: a\r\nContent-Type: application/json\r\nContent-Length: 7\r\n\r\n{\"a\":1}",
    b"POST /echo HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n3;x=y\r\nabc\r\n0\r\nT: 1\r\n\r\n",
    b"POST /echo HTTP/1.1\r\nHost: a\r\nContent-Type: application/octet-stream\r\nContent-Length: 20\r\nExpect: 100-continue\r\n\r\n" + bytes(range(20)),
    b"GET /q?a=1 HTTP/1.1\r\nHost: a\r\nConnection: keep-alive\r\n\r\nGET /b HTTP/1.0\r\n\r\n",
    b"HEAD / HTTP/1.1\r\nHost: a\r\nRange: bytes=0-5\r\n\r\n",
]
WS = (b"GET /ws?name=bob HTTP/1.1\r\nHost: a\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
      b"Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n")
BIG = b"GET /big HTTP/1.1\r\nHost: a\r\n\r\n"
TOK = [b"\r\n", b"\n", b"\r", b" ", b"\t", b":", b"%", b"%00", b"\0", b"\xff", b"-1", b"99999999999999999999", b"7fffffffffffffff",
       b"ffffffffffffffff", b"chunked", b"Content-Length: 5\r\n", b"Transfer-Encoding: chunked\r\n", b"A" * 9000, b"X: y\r\n" * 50,
       b"?", b"&&==", b"/../..", b"HTTP/9.9", b";"]


NUM = [b"0", b"-1", b"1", b"fffff", b"7fffffff", b"80000000", b"ffffffff", b"7fffffffffffffff", b"fffffffffffffff0", b"ffffffffffffffff",
       b"99999999999999999999", b"0" * 5000 + b"5", b"0x5", b"+5", b" 5", b""]


def mutate(b):
    for _ in range(random.choice([0, 1, 1, 2, 4])):
        i = random.randrange(len(b) + 1)
        k = random.random()
        nums = [m.span() for m in re.finditer(rb"(?<=\n)[0-9a-f]+(?=[\r;])|(?<=: )\d+", b)]
        if k < 0.35 and nums:        # розмір шматка чи Content-Length
            i, j = random.choice(nums)
            b = b[:i] + random.choice(NUM) + b[j:]
        elif k < 0.6:
            b = b[:i] + random.choice(TOK) + b[i:]
        elif k < 0.7:
            b = b[:i] + b[i + random.randrange(1, 12):]
        elif k < 0.85 and b:
            b = b[:i] + bytes([random.randrange(256)]) + b[i + 1:]
        else:
            b = b[:i]
    return b


def frame():
    op = random.choice([0, 1, 1, 1, 2, 2, 8, 9, 10, 3, 15])
    fin = random.choice([128] * 12 + [0] * 4 + [0xC0, 0x90])
    n = random.choice([0, 1, 5, 125, 126, 127, 300]) if random.random() < 0.97 else random.choice([65535, 65536, 65537])
    p = random.randbytes(n) if random.random() < 0.3 else b"a" * n
    if op == 8 and random.random() < 0.7:
        p = struct.pack(">H", random.choice([1000, 1005, 999, 4000, 65535])) + random.choice([b"", b"x", b"\xff\xfe"])
    claim = len(p) if random.random() < 0.85 else random.choice([0, 2**31, 2**63, 2**64 - 1, len(p) + 3, 125])
    m = 128 if random.random() < 0.93 else 0
    if claim < 126:
        h = bytes([fin | op, m | claim])
    elif claim < 65536:
        h = bytes([fin | op, m | 126]) + struct.pack(">H", claim)
    else:
        h = bytes([fin | op, m | 127]) + struct.pack(">Q", claim)
    if not m:
        return h + p
    key = random.randbytes(4)
    return h + key + bytes(x ^ key[i & 3] for i, x in enumerate(p))


def rss():
    try:
        return int([x for x in open("/proc/%d/status" % srv.pid) if x.startswith("VmRSS")][0].split()[1])
    except OSError:
        return 0        # не Linux


def alive():
    try:
        s = conn(10)
        s.sendall(REQ[0])
        ok = s.recv(100).startswith(b"HTTP/1.1 200")
        s.close()
    except OSError:
        ok = False
    if not ok:
        fail("звичайний запит без відповіді", n)


t0 = time.time()
n = 0
keep = []
first = 0
while time.time() - t0 < secs or n < 300:      # не менше 300 спроб і на повільній машині
    n += 1
    kind = random.random()
    big = False
    if kind < 0.6:
        data = mutate(random.choice(REQ))
    elif kind < 0.9:
        data = WS + b"".join(frame() for _ in range(random.randrange(1, 6)))
    else:       # конвеєр: кілька запитів одним шматком, серед них велика відповідь і перехід на WebSocket
        big = random.random() < 0.1
        data = b"".join([BIG] * big + [random.choice(REQ) for _ in range(random.randrange(3))]) + mutate(WS + frame())
    # усе випадкове - до мережі: інакше обрив зсунув би решту потоку, і сім'я не відтворювала б прогін
    cut = random.randrange(len(data)) if random.random() < 0.3 and len(data) > 3 else 0
    read, rst, hold = random.random() < 0.7, random.random() < 0.2, random.random() < 0.1
    recent = recent[-3:] + [data]
    with open(W + "/last", "wb") as f:
        f.write(data)
    try:
        s = conn(0.02)
        if cut:
            s.sendall(data[:cut])
            time.sleep(0.002)
            s.sendall(data[cut:])
        else:
            s.sendall(data)
        if big:
            s.settimeout(0.5)
            got = 0
            while got < 4100000:
                part = s.recv(1 << 20)
                if not part:
                    break
                got += len(part)
        if read:
            try:
                s.recv(65536)
            except OSError:
                pass
        if rst:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))      # RST замість FIN
        if hold:
            keep.append(s)
        else:
            s.close()
        if len(keep) > 30:
            for x in keep:
                x.close()
            keep = []
    except OSError:
        pass
    if srv.poll() is not None:
        fail("сервер вийшов з кодом %d" % srv.returncode, n)
    if n == 100:
        first = rss()
    if n % 200 == 0:
        alive()
for x in keep:
    x.close()
alive()
last = rss()
if first and last > first + 60000:
    fail("пам'ять росте: %d -> %d КБ" % (first, last), n)
srv.kill()
srv.wait()
log.close()
shutil.rmtree(W, ignore_errors=True)
print("фазинг httpServe: %d спроб, пам'ять %d -> %d КБ" % (n, first, last))
