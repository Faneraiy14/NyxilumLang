#!/usr/bin/env python3
"""Мінімальний SOCKS5-проксі для tests/nxhost/socks5_test.sh (RFC 1928, без пароля, лише CONNECT).
socks5_proxy.py PORTFILE LOG — кожен запит пише в LOG рядок «atyp host port». Особливі імена:
nodns.test -> відповідь 4 (ім'я не знайдено), deny.test -> 2 (заборонено), banner.test -> відповідь (BND - ім'я) і
банер «220 hi» одним сегментом; решта - справжнє з'єднання."""
import os, socket, sys, threading

portfile, logf = sys.argv[1], sys.argv[2]
lock = threading.Lock()


def rd(c, n):
    b = b""
    while len(b) < n:
        k = c.recv(n - len(b))
        if not k:
            raise OSError("eof")
        b += k
    return b


def pump(a, b):
    try:
        while True:
            d = a.recv(65536)
            if not d:
                break
            b.sendall(d)
    except OSError:
        pass
    try:
        b.shutdown(socket.SHUT_WR)
    except OSError:
        pass


def one(c):
    try:
        v, n = rd(c, 2)
        meth = rd(c, n)
        if v != 5 or 0 not in meth:
            c.sendall(b"\x05\xff")
            return
        c.sendall(b"\x05\x00")
        v, cmd, _, at = rd(c, 4)
        if at == 1:
            host = socket.inet_ntoa(rd(c, 4))
        elif at == 3:
            host = rd(c, rd(c, 1)[0]).decode()
        elif at == 4:
            host = socket.inet_ntop(socket.AF_INET6, rd(c, 16))
        port = int.from_bytes(rd(c, 2), "big")
        with lock, open(logf, "a") as f:
            f.write("%d %s %d\n" % (at, host, port))
        rep = {"nodns.test": 4, "deny.test": 2}.get(host, 0)
        t = None
        if rep == 0:
            try:
                t = socket.create_connection((host if host != "named.test" else "127.0.0.1", port), timeout=5)
            except OSError:
                rep = 5
        if host == "banner.test":
            # ціль вітається першою: відповідь проксі й банер - одним сегментом
            c.sendall(bytes([5, 0, 0, 3, 4]) + b"bndh" + b"\x00\x00" + b"220 hi\r\n")
            c.recv(10)
            return
        c.sendall(bytes([5, rep, 0, 1, 0, 0, 0, 0, 0, 0]))
        if t:
            threading.Thread(target=pump, args=(t, c), daemon=True).start()
            pump(c, t)
    except OSError:
        pass
    finally:
        c.close()


ls = socket.socket()
ls.bind(("127.0.0.1", 0))
ls.listen(16)
with open(portfile + ".tmp", "w") as f:
    f.write(str(ls.getsockname()[1]))
os.rename(portfile + ".tmp", portfile)
while True:
    c, _ = ls.accept()
    threading.Thread(target=one, args=(c,), daemon=True).start()
