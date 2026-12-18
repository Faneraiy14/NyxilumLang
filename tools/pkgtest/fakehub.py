#!/usr/bin/env python3
# Лише для тесту nxpkg_cross.sh: локальний «GitHub» за HTTP-проксі (CONNECT) з TLS на тестовому
# сертифікаті. Обидва клієнти (C# nx і tools/nxpkg) ходять на api.github.com / github.com /
# codeload.github.com через HTTPS_PROXY, тож мережа назовні не потрібна.
#   fakehub.py порт-файл реєстр.json тека-з-zip сертифікат.pem ключ.pem журнал
# реєстр: {"owner/repo": {"default_branch": "main", "refs": {"main": "<sha>"}, "status": 200}}
import json, socket, ssl, sys, threading, urllib.parse

portfile, regfile, zipdir, cert, key, logfile = sys.argv[1:7]
reg = json.load(open(regfile))
loglock = threading.Lock()
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.minimum_version = ssl.TLSVersion.TLSv1_3
ctx.load_cert_chain(cert, key)


def log(line):
    with loglock:
        with open(logfile, "a") as f:
            f.write(line + "\n")


def reply(conn, code, reason, body, ctype="application/json", extra=""):
    if isinstance(body, str):
        body = body.encode()
    head = "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\n%s\r\n" % (code, reason, ctype, len(body), extra)
    conn.sendall(head.encode() + body)


def route(conn, host, path, auth=""):
    parts = path.split("?")[0].split("/")
    notfound = lambda: reply(conn, 404, "Not Found", '{"message":"Not Found"}')
    # приватний репозиторій (лише tools/nxpkg_v2.sh): як GitHub - без токена 404
    private = lambda r: r is not None and r.get("private") and auth != "Bearer " + r.get("token", "")
    if host == "api.github.com" and len(parts) >= 4 and parts[1] == "repos":
        repo = reg.get(parts[2] + "/" + parts[3])
        if repo is None or private(repo):
            return notfound()
        if repo.get("status", 200) != 200:
            return reply(conn, repo["status"], repo.get("reason", "Error"), '{"message":"x"}')
        if len(parts) == 4:
            return reply(conn, 200, "OK", json.dumps({"id": 1, "default_branch": repo.get("default_branch")}))
        if len(parts) == 6 and parts[4] == "commits":
            ref = urllib.parse.unquote(parts[5])
            sha = repo["refs"].get(ref)
            if sha is None and ref in repo["refs"].values():
                sha = ref   # як GitHub: SHA коміта - теж ref
            if sha is None:
                return reply(conn, 422, "Unprocessable Entity", '{"message":"No commit found"}')
            return reply(conn, 200, "OK", json.dumps({"sha": sha, "commit": {}}))
        if len(parts) == 6 and parts[4] == "zipball":
            return reply(conn, 302, "Found", "", "text/html",
                         "Location: https://codeload.github.com/%s/%s/zip/%s?token=ONETIME\r\n" % (parts[2], parts[3], parts[5]))
        return notfound()
    if host == "github.com" and len(parts) == 5 and parts[3] == "archive" and parts[4].endswith(".zip"):
        if private(reg.get(parts[1] + "/" + parts[2])):
            return notfound()
        sha = parts[4][:-4]
        return reply(conn, 302, "Found", "", "text/html",
                     "Location: https://codeload.github.com/%s/%s/zip/%s\r\n" % (parts[1], parts[2], sha))
    if host == "codeload.github.com" and len(parts) == 5 and parts[3] == "zip":
        try:
            data = open("%s/%s.zip" % (zipdir, parts[4]), "rb").read()
        except OSError:
            return notfound()
        return reply(conn, 200, "OK", data, "application/zip")
    return notfound()


def serve_tls(conn, host):
    f = conn.makefile("rb")
    while True:
        line = f.readline()
        if not line:
            return
        method, path, _ = line.decode().split(" ", 2)
        headers = {}
        while True:
            h = f.readline().decode()
            if h in ("\r\n", "\n", ""):
                break
            k, v = h.split(":", 1)
            headers[k.strip().lower()] = v.strip()
        n = int(headers.get("content-length", "0"))
        if n:
            f.read(n)
        auth = headers.get("authorization", "")
        log("%s %s %s UA=%s%s" % (method, host, path, headers.get("user-agent", ""), " AUTH=" + auth if auth else ""))
        route(conn, host, path, auth)
        if headers.get("connection", "").lower() == "close":
            return


def handle(sock):
    try:
        f = sock.makefile("rb")
        line = f.readline().decode()
        while True:
            h = f.readline()
            if h in (b"\r\n", b"\n", b""):
                break
        method, target, _ = line.split(" ", 2)
        if method != "CONNECT":
            sock.sendall(b"HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\n\r\n")
            return
        host = target.rsplit(":", 1)[0]
        sock.sendall(b"HTTP/1.1 200 Connection established\r\n\r\n")
        conn = ctx.wrap_socket(sock, server_side=True)
        serve_tls(conn, host)
        try:
            conn.unwrap()
        except Exception:
            pass
    except Exception as e:
        log("! %r" % (e,))
    finally:
        try:
            sock.close()
        except Exception:
            pass


srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", 0))
srv.listen(16)
open(portfile, "w").write(str(srv.getsockname()[1]))
while True:
    s, _ = srv.accept()
    threading.Thread(target=handle, args=(s,), daemon=True).start()
