#!/usr/bin/env python3
# nxhost-nx: повторне використання з'єднань https (hnPool* у hostnet.nx): python3 tests/nxhost/keepalive_test.py NX
# Сервер TLS рахує з'єднання й запити і поводиться по-різному: мовчки закриває, обриває на другому запиті, шле зайві
# байти, довго думає, плутає межі. Перевіряємо: з'єднань мало, відповіді правильні, POST не повторюється.
import http.server, os, shutil, socket, ssl, subprocess, sys, tempfile, threading, time

NX = os.path.abspath(sys.argv[1])
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
T = tempfile.mkdtemp()
fails = 0

def sh(*a):
    r = subprocess.run(a, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr

def P(n): return os.path.join(T, n)

sh("openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-keyout", P("ca.key"), "-out", P("ca.pem"),
   "-subj", "/CN=nx test CA", "-days", "30", "-addext", "keyUsage=critical,keyCertSign")
sh("openssl", "req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-keyout", P("s.key"), "-out", P("s.csr"), "-subj", "/CN=localhost")
open(P("s.ext"), "w").write("subjectAltName=DNS:localhost,IP:127.0.0.1\nextendedKeyUsage=serverAuth\nkeyUsage=digitalSignature\n")
sh("openssl", "x509", "-req", "-in", P("s.csr"), "-CA", P("ca.pem"), "-CAkey", P("ca.key"), "-days", "30", "-extfile", P("s.ext"), "-out", P("s.crt"))

S = {"conns": 0, "posts": 0, "hang": 0}
L = threading.Lock()

class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def setup(self):
        super().setup()
        self.n = 0
        with L: S["conns"] += 1
    def say(self, code, body=b"", extra=()):
        self.send_response(code)
        for k, v in extra: self.send_header(k, v)
        if code != 204: self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if self.command != "HEAD": self.wfile.write(body)
    def do_HEAD(self): self.do_GET()
    def do_POST(self):
        self.rfile.read(int(self.headers.get("Content-Length", 0)))
        with L: S["posts"] += 1
        self.say(200, b"posted")
    def do_GET(self):
        self.n += 1
        p = self.path
        if p.startswith("/f/"):
            n = int(p[3:]); self.say(200, bytes([n % 251]) * (n * 37 + 1))
        elif p == "/bye":       # закриває без попередження
            self.say(200, b"bye"); self.close_connection = True
        elif p == "/once":      # другий запит на тому самому з'єднанні - обрив без відповіді
            if self.n > 1: self.close_connection = True; return
            self.say(200, b"once")
        elif p == "/slow":      # довга, але жива відповідь (long polling): запит не повторювати
            with L: S["hang"] += 1
            if self.n > 1: time.sleep(11)
            self.say(200, b"slow")
        elif p == "/hints":     # 103 і пауза посеред заголовка
            self.wfile.write(b"HTTP/1.1 103 Early Hints\r\nLink: x\r\n\r\nHTTP/1.1 200 OK\r\n"); time.sleep(0.3)
            self.wfile.write(b"Content-Length: 5\r\n\r\nhints")
        elif p == "/twocl":     # дві різні довжини - межі непевні
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: 9\r\nContent-Length: 3\r\n\r\ntwo")
        elif p == "/oddhead":   # пробіл перед двокрапкою
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length : 9\r\nContent-Length: 3\r\n\r\nodd")
        elif p == "/lfchunk":   # рядки chunked без CR
            self.wfile.write(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\nlf\r\n0\n\n")
        elif p == "/badchunk":  # після шматка не CRLF
            self.wfile.write(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nbadXX0\r\n\r\n")
        elif p == "/extra":     # зайві байти після відповіді: наступний запит не має їх побачити
            self.say(200, b"ok"); self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\nEVIL")
        elif p == "/chunked":
            self.send_response(200); self.send_header("Transfer-Encoding", "chunked"); self.end_headers()
            self.wfile.write(b"5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n")
        elif p == "/close": self.say(200, b"closing", [("Connection", "close")])
        elif p == "/eof":       # кінець тіла - лише закриття
            self.send_response(200); self.end_headers(); self.wfile.write(b"till eof"); self.close_connection = True
        elif p == "/go": self.say(302, b"moved", [("Location", "/f/7")])
        elif p == "/204": self.say(204)
        elif p == "/s":         # лічильники - звичайним текстом
            with L: b = f"{S['conns']} {S['posts']} {S['hang']}".encode()
            self.say(200, b)
        else: self.say(404, b"no")

class Srv(http.server.ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 128
    def finish_request(self, sock, addr):
        sock.settimeout(30)
        try: sock = CTX.wrap_socket(sock, server_side=True)
        except Exception: return
        try: super().finish_request(sock, addr)
        finally:
            try: sock.shutdown(socket.SHUT_RDWR)
            except OSError: pass
            sock.close()
    def handle_error(self, *a): pass

CTX = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); CTX.load_cert_chain(P("s.crt"), P("s.key"))
srv = Srv(("127.0.0.1", 0), H); PORT = srv.server_address[1]
threading.Thread(target=srv.serve_forever, daemon=True).start()
ENV = dict(os.environ, SSL_CERT_FILE=P("ca.pem"), NX_NO_CACHE="1", NX_PATH=ROOT + "/lib", NX_HEADLESS="1")
ENV.pop("NX_SOCKS5", None)

def run(name, src, want, conns=None, info=lambda: ""):
    global fails
    with L: S.update(conns=0, posts=0, hang=0)
    f = P("t.nx"); open(f, "w").write('extern func httpDownload(url, path, headers, timeoutS)\nextern func httpFetch(url, method, body, headers, timeoutS)\nvar B = "https://localhost:%d"\nvar D = "%s"\n' % (PORT, T) + src)
    r = subprocess.run([NX, f], capture_output=True, text=True, env=ENV, timeout=100)
    got = (r.stdout + r.stderr).strip()
    with L: c = S["conns"]
    ok = got == want and (conns is None or conns[0] <= c <= conns[1])
    if not ok: fails += 1
    print(("  OK    " if ok else "  ПРОВАЛ ") + name + f" (з'єднань {c})" + ("" if ok else f"\n    є:   {got[:600]!r}\n    мало: {want!r} {conns}"))

GET = 'func g(p) { return mapGet(httpFetch(B + p, "GET", null, null, 20), "body") }\n'
run("40 файлів одним з'єднанням", '''
for i in 0..40 {
    var r = httpDownload(B + "/f/" + toString(i), D + "/f" + toString(i), null, 20)
    if r.status != 200 || r.size != i * 37 + 1 { print("погано " + toString(i)) }
}
print("готово")
''', "готово", (1, 1))
assert all(open(P(f"f{i}"), "rb").read() == bytes([i % 251]) * (i * 37 + 1) for i in range(40)), "вміст файлів"
run("chunked, 404, 204, HEAD, переадресація", GET + '''
print(g("/chunked") + "|" + g("/nema") + "|" + g("/204") + "|" + mapGet(httpFetch(B + "/f/3", "HEAD", null, null, 20), "body") + "|" + toString(len(httpGet(B + "/go"))) + "|" + g("/chunked"))
''', "hello world|no|||260|hello world", (2, 2))   # після HEAD - нове
run("сервер закриває мовчки", GET + 'for i in 0..5 { print(g("/bye")) }', "\n".join(["bye"] * 5), (5, 5))
run("обрив на другому запиті - ще раз на новому", GET + 'for i in 0..4 { print(g("/once")) }', "\n".join(["once"] * 4), (4, 4))
run("Connection: close і тіло до кінця з'єднання", GET + 'print(g("/close") + g("/close") + g("/eof") + g("/eof"))', "closingclosingtill eoftill eof", (4, 4))
run("зайві байти не стають чужою відповіддю", GET + 'for i in 0..5 { print(g("/extra") + g("/nema")) }', "\n".join(["okno"] * 5))
run("POST - завжди рівно раз", '''
for i in 0..5 { httpFetch(B + "/p", "POST", "x", null, 20) }
print(mapGet(httpFetch(B + "/s", "GET", null, null, 20), "body"))
''', "6 5 0", (6, 6))
run("повільна відповідь - один запит, без повтору", GET + '''
print(g("/slow") + mapGet(httpFetch(B + "/slow", "GET", null, null, 13), "body") + "|" + g("/s"))
''', "slowslow|1 0 2", (1, 1))
run("1xx і заголовок шматками", GET + 'print(g("/hints") + g("/hints"))', "hintshints", (1, 1))
run("дві Content-Length, кривий chunk - без запасу", GET + 'print(g("/twocl") + g("/badchunk") + g("/oddhead") + g("/lfchunk") + g("/nema"))', "twobadoddlfno", (5, 5))
run("свій заголовок Connection - без запасу", '''
var h = newMap()
mapSet(h, "Connection", "close")
for i in 0..3 { print(mapGet(httpFetch(B + "/f/1", "GET", null, h, 20), "status")) }
''', "200\n200\n200", (3, 3))
run("інше ім'я - інше з'єднання", '''
print(mapGet(httpFetch(B + "/f/1", "GET", null, null, 20), "status"))
print(mapGet(httpFetch(replace(B, "localhost", "127.0.0.1") + "/f/1", "GET", null, null, 20), "status"))
''', "200\n200", (2, 2))
run("8 потоків по 60 файлів", '''
func w(k) {
    var bad = 0
    for i in 0..60 {
        var n = k * 60 + i
        var r = httpDownload(B + "/f/" + toString(n), D + "/w" + toString(n), null, 20)
        if r.status != 200 || r.size != n * 37 + 1 { bad = bad + 1 }
    }
    return bad
}
var ws = []
for k in 0..8 { append(ws, spawn(w, k)) }
var bad = 0
for h in ws { bad = bad + workerJoin(h) }
print(bad)
''', "0", (1, 16))
assert all(open(P(f"w{i}"), "rb").read() == bytes([i % 251]) * (i * 37 + 1) for i in range(480)), "вміст файлів потоків"

# пам'ять: нове з'єднання TLS щоразу (вдале й з недовіреним сертифікатом) - RSS не росте. До 25.12 текло ~50 КБ на з'єднання
def leak(name, env, want):
    global fails
    f = P("lk.nx"); open(f, "w").write('''extern func httpFetch(url, method, body, headers, timeoutS)
var h = newMap()
mapSet(h, "Connection", "close")
func rss() {
    var s = readFile("/proc/self/status")
    var t = trim(substring(s, indexOf(s, "VmRSS:") + 6, 24))
    return toInt(substring(t, 0, indexOf(t, " ")))
}
var ok = 0
func turn(n) {
    for i in 0..n {
        try { if mapGet(httpFetch("https://localhost:%d/f/1", "GET", null, h, 20), "status") == 200 { ok = ok + 1 } } catch (e) { }
        if i %% 10 == 0 { gc_collect() }
    }
}
turn(100)
var a = rss()
turn(300)
print(toString(ok) + " " + toString(rss() - a))
''' % PORT)
    r = subprocess.run([NX, f], capture_output=True, text=True, env=env, timeout=100)
    out = (r.stdout + r.stderr).split()
    good = len(out) == 2 and out[0] == want and int(out[1]) < 2500
    if not good: fails += 1
    print(("  OK    " if good else "  ПРОВАЛ ") + f"{name}: 300 з'єднань, RSS +{out[-1] if out else '?'} КБ" + ("" if good else f"\n    є: {out}"))

if sys.platform == "linux" and not NX.endswith(".sh"):
    leak("пам'ять", ENV, "400")
    leak("пам'ять, сертифікат недовірений", {k: v for k, v in ENV.items() if k != "SSL_CERT_FILE"}, "0")

shutil.rmtree(T)
print("keepalive_test: " + ("OK" if not fails else f"ПРОВАЛІВ {fails}"))
sys.exit(1 if fails else 0)
