#!/usr/bin/env python3
"""http_leak_test.py NX - HTTP-клієнт не губить пам'ять на запит (26.12: губив 1,4-2 КБ: адреса, заголовки, відповідь).

Адреса, заголовки запиту й відповіді - по 8 КБ, тож будь-який забутий рядок за 1500 запитів дає 12+ МБ (межа - 8 МБ).
Випадки: успіх, 404, переадресація (POST -> GET, Authorization губиться), обірване тіло, httpDownload, відмова з'єднання.
Лише Linux (/proc)."""
import os, socket, subprocess, sys, tempfile, threading

NX = os.path.abspath(sys.argv[1])
LONG = b"v" * 8000
L = socket.socket()
L.bind(("127.0.0.1", 0))
L.listen(64)
port = L.getsockname()[1]
closed = socket.socket()
closed.bind(("127.0.0.1", 0))       # зайнято, але не слухає - «connection refused»


def reply(path):
    head = b"\r\nContent-Type: text/plain; x=" + LONG + b"\r\n"
    if path.startswith(b"/ok"):
        return b"HTTP/1.1 200 " + LONG + head + b"Content-Length: 5\r\n\r\nhello"
    if path.startswith(b"/go"):
        return b"HTTP/1.1 302 Found" + head + b"Location: /ok" + LONG + b"\r\nContent-Length: 0\r\n\r\n"
    if path.startswith(b"/cut"):
        return b"HTTP/1.1 200 OK" + head + b"Content-Length: 50000\r\n\r\n" + LONG
    return b"HTTP/1.1 404 " + LONG + head + b"Content-Length: 8000\r\n\r\n" + LONG


def serve():
    while True:
        s, _ = L.accept()
        s.settimeout(10)
        try:
            d = b""
            while b"\r\n\r\n" not in d:
                part = s.recv(65536)
                if not part:
                    break
                d += part
            head, _, body = d.partition(b"\r\n\r\n")
            need = [int(x.split(b":")[1]) for x in head.split(b"\r\n") if x.lower().startswith(b"content-length:")]
            while need and len(body) < need[0]:     # не дочитане тіло дало б RST замість відповіді
                part = s.recv(65536)
                if not part:
                    break
                body += part
            if d:
                s.sendall(reply(d.split(b" ")[1]))
        except (OSError, ValueError, IndexError):
            pass
        s.close()


threading.Thread(target=serve, daemon=True).start()
SRC = r'''
extern func httpDownload(url, path, headers, t)
extern func httpFetch(url, method, body, headers)
var base = "http://127.0.0.1:" + osEnv("P_OPEN")
var shut = "http://127.0.0.1:" + osEnv("P_SHUT")
var long = repeat("a", 8000)
var hs = newMap()
mapSet(hs, "X-Long", long)
mapSet(hs, "Authorization", long)
mapSet(hs, "Content-Type", long)
mapSet(hs, "Content-Language", long)
mapSet(hs, "bad name", long)
func rss() {
    var t = readFile("/proc/self/status")
    var i = indexOf(t, "VmRSS:")
    return toInt(trim(split(substring(t, i + 6, 30), "kB")[0]))
}
func one(kind) {
    if kind == 0 { return len(httpGet(base + "/ok" + long)) == 5 }
    if kind == 1 { return mapGet(httpRequest(base + "/no" + long, "PUT", long, hs), "status") == 404 }
    if kind == 2 { return mapGet(httpRequest(base + "/go" + long, "POST", long, hs), "status") == 200 }
    if kind == 3 { return httpDownload(base + "/ok" + long, "f.bin", hs, 10).size == 5 }
    if kind == 4 { return mapGet(httpFetch(base + "/go" + long, "GET", null, hs), "status") == 302 }
    if kind == 5 { return urlStatus(base + "/no" + long) == 404 }
    var failed = false
    try {
        if kind == 6 { httpGet(base + "/cut" + long) }
        if kind == 7 { httpDownload(base + "/cut" + long, "f.bin", hs, 10) }
        if kind == 8 { httpRequest(shut + "/" + long, "GET", "", hs) }
        if kind == 9 { httpGet("zzz://" + long) }
        if kind == 10 { httpGet(base + "/no" + long) }
        if kind == 11 { httpPost(shut + "/" + long, long) }
    } catch (e) {
        failed = true
    }
    return failed
}
var kind = 0
while kind < 12 {
    var i = 0
    var good = true
    var first = 0
    while i < 1800 {
        if i == 300 { first = rss() }
        if !one(kind) { good = false }
        i = i + 1
    }
    print(toString(kind) + " " + toString(good) + " " + toString(rss() - first))
    kind = kind + 1
}
'''
with tempfile.TemporaryDirectory() as w:
    with open(w + "/t.nx", "w", encoding="utf-8") as f:
        f.write(SRC)
    env = dict(os.environ, P_OPEN=str(port), P_SHUT=str(closed.getsockname()[1]), NX_NO_CACHE="1", NX_HEADLESS="1")
    r = subprocess.run([NX, "t.nx"], cwd=w, env=env, capture_output=True, text=True, timeout=300)
rows = [x.split() for x in r.stdout.splitlines()]
bad = [x for x in rows if len(x) != 3 or x[1] != "True" or int(x[2]) > 8192]
if len(rows) != 12 or bad or r.returncode:
    print(r.stdout[-1500:], r.stderr[-1500:])
    print("http_leak_test: ПРОВАЛ (випадок, чи правильно, ріст КБ):", bad)
    sys.exit(1)
print("http_leak_test: 12 випадків, найбільший ріст %d КБ" % max(int(x[2]) for x in rows))
