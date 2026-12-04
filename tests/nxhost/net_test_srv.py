# Допоміжний сервер для net_test.sh: сирі HTTP/1.1-відповіді (chunked, переспрямування, обриви,
# повільні, різні кодування), TCP-ехо і TLS (сертифікат з теки) - лише localhost.
#   python3 -I net_test_srv.py <тека з cert.pem/key.pem> <файл із портами>
# Пише в файл рядок "http_порт tcp_порт tls_порт" і працює, доки його не вб'ють.
import socket, ssl, sys, threading, time, json, hashlib, base64

def recv_request(c):
    data = b""
    while b"\r\n\r\n" not in data:
        d = c.recv(65536)
        if not d:
            return None
        data += d
        if data[:2] == b"\x16\x03":   # ClientHello на звичайному порту - просто закрити
            return None
    head, rest = data.split(b"\r\n\r\n", 1)
    lines = head.decode("latin1").split("\r\n")
    meth, target, ver = lines[0].split(" ")
    hdrs = []
    for l in lines[1:]:
        k, v = l.split(":", 1)
        hdrs.append((k, v.strip()))
    hd = {k.lower(): v for k, v in hdrs}
    body = b""
    if hd.get("transfer-encoding", "").lower() == "chunked":
        buf = rest
        while True:
            while b"\r\n" not in buf:
                buf += c.recv(65536)
            ln, buf = buf.split(b"\r\n", 1)
            n = int(ln.split(b";")[0], 16)
            if n == 0:
                break
            while len(buf) < n + 2:
                buf += c.recv(65536)
            body += buf[:n]
            buf = buf[n + 2:]
    else:
        n = int(hd.get("content-length", "0"))
        body = rest
        while len(body) < n:
            body += c.recv(65536)
    return meth, target, hdrs, body

def resp(c, code, reason, headers, body):
    out = "HTTP/1.1 %d %s\r\n" % (code, reason)
    for k, v in headers:
        out += "%s: %s\r\n" % (k, v)
    out += "\r\n"
    c.sendall(out.encode("latin1") + body)

def drain(c):
    # дочекатись, поки клієнт сам закриє з'єднання (щоб не було RST із недочитаним)
    c.settimeout(10)
    try:
        while True:
            d = c.recv(4096)
            if not d:
                break
            if (d[0] & 15) == 8:
                c.sendall(b"\x88\x00")
    except Exception:
        pass

def handle(c):
    try:
        while True:
            r = recv_request(c)
            if r is None:
                return
            meth, target, hdrs, body = r
            path = target.split("?")[0]
            if path.startswith("/ws"):
                hd = {k.lower(): v for k, v in hdrs}
                key = hd.get("sec-websocket-key", "")
                acc = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
                if path == "/ws404":
                    resp(c, 404, "Not Found", [("Content-Length", "0")], b"")
                    return
                if path == "/wsbadaccept":
                    acc = "AAAAAAAAAAAAAAAAAAAAAAAAAAA="
                c.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n" % acc).encode())
                if path == "/wsdrop":
                    return
                if path == "/wsping":
                    c.sendall(b"\x89\x04ping")                       # ping
                    c.sendall(b"\x01\x03abc\x80\x03def")             # текст з двох кадрів
                    c.sendall(b"\x82\x03\x01\x02\x03")             # двійкове
                    c.sendall(b"\x88\x05\x03\xe9bye")               # close 1001, "bye"
                    drain(c)
                    return
                if path == "/wsnoclosecode":
                    c.sendall(b"\x88\x00")
                    drain(c)
                    return
                if path == "/wsutf":
                    c.sendall(b"\x81\x03a\xffb")
                    drain(c)
                    return
                drain(c)
                return
            if path == "/echo":
                # без Date/User-Agent: лише те, що прислав клієнт
                j = json.dumps({"method": meth, "target": target, "headers": hdrs, "body": body.decode("utf-8", "replace")}, ensure_ascii=False).encode()
                resp(c, 200, "OK", [("Content-Type", "application/json; charset=utf-8"), ("Content-Length", str(len(j)))], j)
            elif path == "/chunked":
                parts = [b"Hello ", b"chunked ", "світ".encode(), b"!"]
                c.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Type: text/plain\r\n\r\n")
                for p in parts:
                    c.sendall(b"%x\r\n%s\r\n" % (len(p), p))
                    time.sleep(0.02)
                c.sendall(b"0\r\nX-Trailer: 1\r\n\r\n")
            elif path == "/redir":
                resp(c, 302, "Found", [("Location", "/echo?from=redir"), ("Content-Length", "0")], b"")
            elif path == "/redir301":
                resp(c, 301, "Moved Permanently", [("Location", "/echo?from=301"), ("Content-Length", "0")], b"")
            elif path == "/redir303":
                resp(c, 303, "See Other", [("Location", "/echo?from=303"), ("Content-Length", "0")], b"")
            elif path == "/redir307":
                resp(c, 307, "Temporary Redirect", [("Location", "/echo?from=307"), ("Content-Length", "0")], b"")
            elif path == "/redirabs":
                resp(c, 302, "Found", [("Location", "http://localhost:%d/echo?abs" % PORT), ("Content-Length", "0")], b"")
            elif path == "/redirrel":
                resp(c, 302, "Found", [("Location", "echo?rel"), ("Content-Length", "0")], b"")
            elif path == "/loop":
                resp(c, 302, "Found", [("Location", "/loop"), ("Content-Length", "0")], b"")
            elif path == "/slow":
                time.sleep(7)
                resp(c, 200, "OK", [("Content-Length", "4")], b"slow")
            elif path == "/trunc":
                c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n0123456789")
                return
            elif path == "/nolen":
                c.sendall(b"HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nbody until close")
                return
            elif path == "/latin1":
                resp(c, 200, "OK", [("Content-Type", "text/plain; charset=iso-8859-1"), ("Content-Length", "3")], b"caf\xe9")
            elif path == "/bom":
                resp(c, 200, "OK", [("Content-Type", "text/plain"), ("Content-Length", "8")], b"\xef\xbb\xbfBOM ok")
            elif path == "/badutf":
                resp(c, 200, "OK", [("Content-Type", "text/plain"), ("Content-Length", "4")], b"a\xffb\xc3")
            elif path == "/garbage":
                c.sendall(b"WHAT IS THIS\r\n\r\n")
                return
            elif path == "/reset":
                return
            elif path == "/continue":
                c.sendall(b"HTTP/1.1 100 Continue\r\n\r\n")
                resp(c, 200, "OK", [("Content-Length", "2")], b"ok")
            elif path == "/head":
                resp(c, 200, "OK", [("Content-Length", "50")], b"")
            elif path == "/empty":
                resp(c, 200, "OK", [("Content-Length", "0")], b"")
            elif path.startswith("/code/"):
                n = int(path[6:])
                resp(c, n, {404: "Not Found", 418: "I'm a teapot", 500: "Internal Server Error", 503: "Service Unavailable"}.get(n, ""), [("Content-Length", "3")], b"err")
            else:
                resp(c, 404, "Not Found", [("Content-Length", "0")], b"")
    except Exception:
        pass
    finally:
        try:
            c.close()
        except Exception:
            pass

def serve(ls, ctx, kind):
    while True:
        c, _ = ls.accept()
        threading.Thread(target=conn_thread, args=(c, ctx, kind), daemon=True).start()

def conn_thread(c, ctx, kind):
    if ctx:
        try:
            c.settimeout(10)
            c = ctx.wrap_socket(c, server_side=True)
            c.settimeout(None)
        except Exception:
            try:
                c.close()
            except Exception:
                pass
            return
    if kind == "tcp":
        echo(c)
    else:
        handle(c)

def echo(c):
    try:
        while True:
            d = c.recv(4096)
            if not d:
                return
            if d.startswith(b"bye"):
                c.sendall(b"BYE")
                c.close()
                return
            if d.startswith(b"half"):
                c.sendall(b"12345")
                c.close()
                return
            c.sendall(d.upper())
    except Exception:
        pass

def listen():
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", 0))
    s.listen(50)
    return s

d = sys.argv[1]
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(d + "/cert.pem", d + "/key.pem")
sh, st, sl = listen(), listen(), listen()
PORT = sh.getsockname()[1]
threading.Thread(target=serve, args=(sh, None, "http"), daemon=True).start()
threading.Thread(target=serve, args=(st, None, "tcp"), daemon=True).start()
threading.Thread(target=serve, args=(sl, ctx, "http"), daemon=True).start()
open(sys.argv[2], "w").write("%d %d %d\n" % (sh.getsockname()[1], st.getsockname()[1], sl.getsockname()[1]))
while True:
    time.sleep(1)
