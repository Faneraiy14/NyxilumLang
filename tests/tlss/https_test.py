#!/usr/bin/env python3
# 5.4: httpServe з tlsCert/tlsKey (свій TLS 1.3) - запуск: python3 tests/tlss/https_test.py NX
# Сервер - tests/serve/server.nx (ті самі обробники, що й serve_test) з SERVE_CERT/SERVE_KEY.
#  - curl (HTTP/1.1, перевірка ланцюжка й імені); Python urllib (POST 1 МБ двійкових); свій клієнт nx (lib/sys/tls);
#  - конвеєр кількох запитів в одному TLS-з'єднанні; велика відповідь (4 МБ) через TLS;
#  - WebSocket через TLS (wss): привітання, спільний стан між двома з'єднаннями, кадр 60 КБ;
#  - звичайний HTTP на HTTPS-порт - відмова, сервер живий; відповідь з Connection: close закінчується close_notify;
#  - поновлення сертифіката на ходу: нові файли -> за ~10 с нові з'єднання бачать новий сертифікат.
import base64, os, shutil, socket, ssl, struct, subprocess, sys, tempfile, time, urllib.request

NX = os.path.abspath(sys.argv[1])
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
T = tempfile.mkdtemp()
passes = fails = 0

def ok(name, cond, info=""):
    global passes, fails
    if cond:
        passes += 1; print("  OK    " + name)
    else:
        fails += 1; print("  ПРОВАЛ " + name + "  " + str(info)[:400])

def sh(*a):
    return subprocess.run(list(a), capture_output=True, text=True, timeout=60)

def P(n):
    return os.path.join(T, n)

sh("openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", P("ca.key"))
sh("openssl", "req", "-x509", "-new", "-key", P("ca.key"), "-subj", "/CN=nx test CA", "-days", "30", "-out", P("ca.pem"),
   "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign")
def leaf(name, keyargs, san="DNS:localhost,IP:127.0.0.1"):
    sh("openssl", *keyargs, "-out", P(name + ".key"))
    sh("openssl", "req", "-new", "-key", P(name + ".key"), "-subj", "/CN=" + name, "-out", P(name + ".csr"))
    open(P(name + ".ext"), "w").write("subjectAltName=" + san + "\nextendedKeyUsage=serverAuth\nkeyUsage=digitalSignature\n")
    sh("openssl", "x509", "-req", "-in", P(name + ".csr"), "-CA", P("ca.pem"), "-CAkey", P("ca.key"), "-days", "30",
       "-extfile", P(name + ".ext"), "-out", P(name + ".crt"))
    open(P(name + ".chain"), "w").write(open(P(name + ".crt")).read() + open(P("ca.pem")).read())
leaf("one", ["genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256"])
leaf("two", ["genpkey", "-algorithm", "ED25519"])
leaf("other", ["genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256"], "DNS:other.test")
shutil.copy(P("one.chain"), P("live.crt"))
shutil.copy(P("one.key"), P("live.key"))

def wait_up(port, proc):
    # до 60 с: з NX_NO_CACHE сервер спершу компілює lib (у CI-контейнері це довго - CI 49069321759)
    t0 = time.time()
    while time.time() - t0 < 60:
        if proc.poll() is not None:
            print("сервер упав на старті:", proc.communicate()[0][-2000:].decode(errors="replace").rstrip())
            sys.exit(1)
        try:
            socket.create_connection(("127.0.0.1", port), 0.2).close()
            return
        except OSError:
            time.sleep(0.1)
    print("сервер не піднявся за 60 с на порту", port)
    sys.exit(1)

def free_port():
    # щойно перед запуском, а не PORT + 2: після ch_fuzz і records_test лишаються сотні портів у TIME_WAIT,
    # і сервер на такому порту падав на старті з «Address already in use» (CI 157181301618)
    s0 = socket.socket(); s0.bind(("127.0.0.1", 0)); p = s0.getsockname()[1]; s0.close()
    return p

PORT = free_port()
env = dict(os.environ, SERVE_PORT=str(PORT), SERVE_CERT=P("live.crt"), SERVE_KEY=P("live.key"), SERVE_CERT2=P("other.chain"), SERVE_KEY2=P("other.key"), NX_NO_CACHE="1")
srv = subprocess.Popen([NX, os.path.join(ROOT, "tests", "serve", "server.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
wait_up(PORT, srv)
URL = "https://localhost:%d" % PORT
ctx = ssl.create_default_context(cafile=P("ca.pem"))

def tconn(ragged=True):
    return ctx.wrap_socket(socket.create_connection(("127.0.0.1", PORT), 5), server_hostname="localhost", suppress_ragged_eofs=ragged)

def readall(s, t=5):
    s.settimeout(t)
    out = b""
    try:
        while True:
            d = s.recv(65536)
            if not d:
                break
            out += d
    except (socket.timeout, ssl.SSLError, ConnectionResetError) as e:
        out += b"<" + type(e).__name__.encode() + b">"
    return out

r = sh("curl", "-sS", "--cacert", P("ca.pem"), "-A", "curl-nx", URL + "/")
ok("curl: GET / через HTTPS (ланцюжок і ім'я перевірено)", (r.stdout.startswith("привіт GET 127.0.0.1 ua=curl-nx") or r.stdout.startswith("привіт GET ::1 ua=curl-nx")), r.stdout + r.stderr)
r = sh("curl", "-sS", "--cacert", P("ca.pem"), "--http1.1", "-o", "/dev/null", "-w", "%{http_version} %{size_download}", URL + "/big")
ok("curl: 4 МБ відповіді через TLS", r.stdout == "1.1 4000000", r.stdout + r.stderr)

blob = os.urandom(1000000)
rq = urllib.request.Request(URL + "/echo", data=blob, headers={"Content-Type": "application/octet-stream"})
with urllib.request.urlopen(rq, context=ctx, timeout=10) as f:
    body = f.read(); st = f.status; xl = f.headers.get("X-Len")
ok("Python urllib: POST 1 МБ двійкових -> те саме назад (201, X-Len)", st == 201 and body == blob and xl == "1000000", "%s %s %d" % (st, xl, len(body)))

s = tconn()
s.sendall(b"GET /q?a=1 HTTP/1.1\r\nHost: x\r\n\r\nGET /q?a=2 HTTP/1.1\r\nHost: x\r\n\r\nGET /q?a=3 HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
d = readall(s)
ok("конвеєр 3 запитів в одному TLS-з'єднанні + чисте закриття (close_notify, без обриву)",
   d.count(b"HTTP/1.1 200") == 3 and b"1|null|null|/q?a=1" in d and b"3|null|null|/q?a=3" in d and not d.endswith(b">"), d[-200:])
s.close()

r = subprocess.run([NX, os.path.join(ROOT, "tests", "tlss", "client.nx")], capture_output=True, text=True, timeout=30,
                   env=dict(os.environ, SSL_CERT_FILE=P("ca.pem"), HTTPS_URL=URL, NX_NO_CACHE="1"))
ok("свій клієнт nx (lib/sys/tls) -> свій сервер (lib/sys/tlss): GET і POST", "привіт GET 127.0.0.1" in r.stdout and "тіло через TLS" in r.stdout, r.stdout + r.stderr)

# WebSocket через TLS
def ws_open(name, ragged=True):
    s = tconn(ragged)
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(("GET /ws?name=%s HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (name, key)).encode())
    resp = b""
    while b"\r\n\r\n" not in resp:
        resp += s.recv(1)
    return s, resp
def recvn(s, n):
    out = b""
    while len(out) < n:
        d = s.recv(n - len(out))
        if not d:
            raise ConnectionError("eof")
        out += d
    return out
def ws_send(s, payload, op=1):
    if isinstance(payload, str):
        payload = payload.encode()
    n = len(payload)
    hdr = struct.pack("!BB", 0x80 | op, 0x80 | n) if n < 126 else struct.pack("!BBH", 0x80 | op, 0x80 | 126, n)
    mk = os.urandom(4)
    s.sendall(hdr + mk + bytes(c ^ mk[i & 3] for i, c in enumerate(payload)))
def ws_recv(s):
    b0, b1 = recvn(s, 2)
    n = b1 & 127
    if n == 126:
        n = struct.unpack("!H", recvn(s, 2))[0]
    elif n == 127:
        n = struct.unpack("!Q", recvn(s, 8))[0]
    return b0 & 15, recvn(s, n)
a, ra = ws_open("alice")
ok("wss: рукостискання 101 і привітання", ra.startswith(b"HTTP/1.1 101") and ws_recv(a) == (1, b"hi alice"), ra[:60])
b, _ = ws_open("bob"); ws_recv(b)
ws_send(a, "to:bob:привіт через TLS")
ok("wss: спільний стан - від alice до bob", ws_recv(b) == (1, "from: привіт через TLS".encode()) and ws_recv(a) == (1, b"sent"))
big = "to:bob:" + "ж" * 30000
ws_send(a, big)
got = ws_recv(b)
ok("wss: повідомлення 60 КБ (кілька записів TLS)", got == (1, ("from: " + "ж" * 30000).encode()) and ws_recv(a) == (1, b"sent"), len(got[1]))
a.close(); b.close()

# аудит 13.12: WSS закривається з close_notify (раніше голий FIN - «unexpected EOF» у суворих клієнтів)
c, _ = ws_open("carol", ragged=False); ws_recv(c)
ws_send(c, b"\x03\xe8", op=8)
clean = None
try:
    c.settimeout(5)
    while True:
        d = c.recv(65536)
        if not d:
            clean = True; break
except ssl.SSLEOFError:
    clean = False
except Exception as e:
    clean = repr(e)
c.close()
ok("wss: після кадру close - close_notify, а не голий FIN", clean is True, clean)

# сервер обирає швидший набір: з інструкціями AES у процесорі - перший від клієнта (AES-GCM), без них - ChaCha20
# (27.12; на ARM nx їх не вживає). Клієнт (OpenSSL) пропонує AES першим.
try:
    flags = set(next(l for l in open("/proc/cpuinfo") if l.startswith("flags")).split())
except (OSError, StopIteration):
    flags = set()
hw = os.uname().machine == "x86_64" and {"aes", "pclmulqdq", "ssse3"} <= flags
t = tconn(); suite = t.cipher()[0]; t.close()
want = ["TLS_AES_256_GCM_SHA384" if hw else "TLS_CHACHA20_POLY1305_SHA256"]
if os.uname().machine == "x86_64" and not flags:
    want = ["TLS_AES_256_GCM_SHA384", "TLS_CHACHA20_POLY1305_SHA256"]     # /proc/cpuinfo нема - не знаємо, котрий
ok("набір шифрів - швидший на цьому процесорі", suite in want, suite)

# аудит 13.12: запит і close_notify в одному TCP-сегменті - відповідь, close_notify і закриття одразу
# (раніше сокет мовчав, EOF не наставав, і з'єднання висіло до idleTimeoutMs)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import raw_client
rc = raw_client.Conn(PORT)
rc.handshake(finish=True)
chunks = []
class _Grab:
    def sendall(self, b):
        chunks.append(b)
real = rc.s
rc.s = _Grab()
rc.send(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n")
rc.sendenc(21, b"\x01\x00")
rc.s = real
t0 = time.time()
rc.s.sendall(b"".join(chunks))
got = rc.recv_all(5.0)
dt = time.time() - t0
rc.s.close()
body = b"".join(x[0] for x in got if isinstance(x, tuple) and len(x) == 2 and x[1] == 23)
notify = any(isinstance(x, tuple) and len(x) == 2 and x[1] == 21 and x[0] == b"\x01\x00" for x in got)
ok("запит + close_notify одним сегментом: відповідь, close_notify, EOF за < 3 с", body.startswith(b"HTTP/1.1 200") and notify and got[-1] == "EOF" and dt < 3, (body[:20], notify, got[-1:], round(dt, 1)))

# аудит 13.12: велика відповідь шифрується порціями - 20 МБ через AES-GCM (повільний на nx) не блокують інших
big = subprocess.Popen(["curl", "-sS", "-o", os.devnull, "-w", "%{size_download}", "--tls13-ciphers", "TLS_AES_128_GCM_SHA256",
                        "--cacert", P("ca.pem"), URL + "/bigger"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
time.sleep(0.8)
t0 = time.time()
small = sh("curl", "-sS", "--cacert", P("ca.pem"), URL + "/")
dt = time.time() - t0
bout, berr = big.communicate(timeout=120)
ok("20 МБ через AES не блокують: дрібний запит паралельно < 1.5 с, велике дійшло ціле", small.stdout.startswith("привіт") and dt < 1.5 and bout.strip() == "20000000", (round(dt, 2), bout.strip(), berr[-100:]))

# tlsCerts: другий сертифікат за SNI (other.test), без SNI чи з іншим іменем - типовий
def peer_cn(name):
    c = ctx.wrap_socket(socket.create_connection(("127.0.0.1", PORT), 10), server_hostname=name)
    cn = dict(x[0] for x in c.getpeercert()["subject"]).get("commonName")
    c.close()
    return cn
try:
    cns = (peer_cn("other.test"), peer_cn("localhost"))
except Exception as e:
    cns = repr(e)
ok("tlsCerts: SNI other.test -> свій сертифікат, localhost -> типовий (ланцюжок і ім'я перевірено)", cns == ("other", "one"), cns)

# звичайний HTTP на HTTPS-порт
p = socket.create_connection(("127.0.0.1", PORT), 5)
p.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n")
d = readall(p, 3)
p.close()
r = sh("curl", "-sS", "--cacert", P("ca.pem"), URL + "/")
ok("звичайний HTTP на HTTPS-порт - сповіщення TLS і закриття, сервер живий", not d.startswith(b"HTTP") and r.stdout.startswith("привіт"), repr(d[:40]))

# поновлення сертифіката (ACME): нові файли - нові з'єднання з новим сертифікатом
def leaf_cn():
    s = tconn(); c = s.getpeercert(); s.close()
    return dict(x[0] for x in c["subject"]).get("commonName")
ok("до поновлення - сертифікат one", leaf_cn() == "one")
shutil.copy(P("two.key"), P("live.key.tmp")); os.replace(P("live.key.tmp"), P("live.key"))
shutil.copy(P("two.chain"), P("live.crt.tmp")); os.replace(P("live.crt.tmp"), P("live.crt"))
cn = None
for _ in range(30):
    time.sleep(1)
    try:
        cn = leaf_cn()
    except Exception as e:
        cn = repr(e)
    if cn == "two":
        break
ok("поновлення на ходу: за <=30 с нові з'єднання - з новим сертифікатом (Ed25519)", cn == "two", cn)

# межа рукостискань (аудит 13.12): tlsHandshakesPerIp = 5 - шосте нове з'єднання з тієї ж адреси за 10 с
# закривається без рукостискання; після запиту з іншої «адреси» (::1 недоступна - перевіряємо лише IPv4)
lim = os.path.join(T, "lim.nx")
LP = free_port()
open(lim, "w").write('import "serve"\nvar h = newMap()\nmapSet(h, "request", func(r) { return "x" })\n'
                     'mapSet(h, "tlsCert", "%s")\nmapSet(h, "tlsKey", "%s")\nmapSet(h, "tlsHandshakesPerIp", 5)\nhttpServe(%d, h)\n'
                     % (P("one.chain"), P("one.key"), LP))
ls = subprocess.Popen([NX, lim], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=dict(os.environ, NX_NO_CACHE="1"))
wait_up(LP, ls)
time.sleep(0.2)
res = []
for i in range(7):
    try:
        so = ctx.wrap_socket(socket.create_connection(("127.0.0.1", LP), 5), server_hostname="localhost")
        so.close(); res.append(True)
    except (ssl.SSLError, OSError):
        res.append(False)
ls.kill(); ls.communicate()
# перше з'єднання циклу очікування (create_connection вище) теж рахується: 5 дозволених = 1 + 4
ok("tlsHandshakesPerIp = 5: з однієї адреси за 10 с - лише 5 нових з'єднань", res == [True] * 4 + [False] * 3, res)

# загальна межа (аудит 13.12, повторний): tlsHandshakesTotal = 3 - рахуються лише справжні рукостискання;
# 30 порожніх connect і connect+FIN бюджет не з'їдають
lim2 = os.path.join(T, "lim2.nx")
LP2 = free_port()
open(lim2, "w").write('import "serve"\nvar h = newMap()\nmapSet(h, "request", func(r) { return "x" })\n'
                      'mapSet(h, "tlsCert", "%s")\nmapSet(h, "tlsKey", "%s")\nmapSet(h, "tlsHandshakesPerIp", 100)\n'
                      'mapSet(h, "tlsHandshakesTotal", 3)\nhttpServe(%d, h)\n' % (P("one.chain"), P("one.key"), LP2))
ls2 = subprocess.Popen([NX, lim2], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=dict(os.environ, NX_NO_CACHE="1"))
wait_up(LP2, ls2)
empties = [socket.create_connection(("127.0.0.1", LP2), 5) for _ in range(30)]
time.sleep(0.3)
for e in empties:
    e.close()
time.sleep(0.3)
res2 = []
for i in range(5):
    try:
        so = ctx.wrap_socket(socket.create_connection(("127.0.0.1", LP2), 5), server_hostname="localhost")
        so.close(); res2.append(True)
    except (ssl.SSLError, OSError):
        res2.append(False)
ls2.kill(); ls2.communicate()
ok("tlsHandshakesTotal = 3: порожні connect не рахуються, 4-те рукостискання - відмова", res2 == [True] * 3 + [False] * 2, res2)

# tlsCert = null (osEnv без змінної) - помилка, а не мовчазний HTTP
bad = os.path.join(T, "bad.nx")
open(bad, "w").write('import "serve"\nvar h = newMap()\nmapSet(h, "request", func(r) { return "x" })\nmapSet(h, "tlsCert", null)\nmapSet(h, "tlsKey", null)\n'
                     'try {\n    httpServe(%d, h)\n    print("ЗАПУСТИВСЯ")\n} catch (e) {\n    print("ВІДМОВА " + toString(e))\n}\n' % (PORT + 1))
r = subprocess.run([NX, bad], capture_output=True, text=True, timeout=20, env=dict(os.environ, NX_NO_CACHE="1"))
ok("tlsCert/tlsKey = null -> відмова запуску (не мовчазний звичайний HTTP)", "ВІДМОВА" in r.stdout and "tlsCert" in r.stdout, r.stdout + r.stderr)
open(bad, "w").write('import "serve"\nvar h = newMap()\nmapSet(h, "request", func(r) { return "x" })\nvar c2 = newMap()\nmapSet(c2, "cert", "a")\nmapSet(c2, "key", "b")\nmapSet(h, "tlsCerts", [c2])\n'
                     'try {\n    httpServe(%d, h)\n    print("ЗАПУСТИВСЯ")\n} catch (e) {\n    print("ВІДМОВА " + toString(e))\n}\n' % (PORT + 1))
r = subprocess.run([NX, bad], capture_output=True, text=True, timeout=20, env=dict(os.environ, NX_NO_CACHE="1"))
ok("tlsCerts без tlsCert -> відмова запуску", "ВІДМОВА" in r.stdout and "tlsCerts" in r.stdout, r.stdout + r.stderr)
urllib.request.urlopen(URL + "/stop", context=ctx, timeout=5).read()
try:
    out = srv.communicate(timeout=10)[0].decode(errors="replace")
except subprocess.TimeoutExpired:
    srv.kill(); out = srv.communicate()[0].decode(errors="replace")
ok("сервер: HTTPS у банері, сертифікат оновлено, зупинка чиста", "(HTTPS)" in out and "сертифікат оновлено" in out and "сервер зупинено" in out, out[-500:])
print("HTTPS (httpServe + tlss): %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
