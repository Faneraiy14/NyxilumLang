#!/usr/bin/env python3
# 5.5: lib/smtp.nx і lib/webpush.nx проти заглушок на Python. Запуск: python3 tests/mailpush/mailpush_test.py NX
# SMTP: свій сервер-заглушка (STARTTLS, неявний TLS, AUTH PLAIN/LOGIN), лист розбирає модуль email.
# Web push: заглушка push-сервісу перевіряє VAPID (підпис ES256 відкритим ключем з k=, aud, exp, sub) і
# розшифровує тіло aes128gcm незалежною реалізацією RFC 8291 (бібліотека cryptography).
import base64, email, email.policy, email.utils, http.server, json, os, socket, ssl, subprocess, sys, tempfile, threading, time

from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import encode_dss_signature
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.kdf.hkdf import HKDF
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.exceptions import InvalidSignature

NX = os.path.abspath(sys.argv[1])
HERE = os.path.dirname(os.path.abspath(__file__))
T = tempfile.mkdtemp()
passes = fails = 0

def ok(name, cond, info=""):
    global passes, fails
    if cond:
        passes += 1; print("  OK    " + name)
    else:
        fails += 1; print("  ПРОВАЛ " + name + "  " + str(info)[:500])

def P(n):
    return os.path.join(T, n)

def sh(*a):
    return subprocess.run(list(a), capture_output=True, text=True, timeout=60)

sh("openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", P("ca.key"))
sh("openssl", "req", "-x509", "-new", "-key", P("ca.key"), "-subj", "/CN=mail test CA", "-days", "30", "-out", P("ca.pem"),
   "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign")
sh("openssl", "genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", P("s.key"))
sh("openssl", "req", "-new", "-key", P("s.key"), "-subj", "/CN=localhost", "-out", P("s.csr"))
open(P("s.ext"), "w").write("subjectAltName=DNS:localhost\nextendedKeyUsage=serverAuth\n")
sh("openssl", "x509", "-req", "-in", P("s.csr"), "-CA", P("ca.pem"), "-CAkey", P("ca.key"), "-days", "30", "-extfile", P("s.ext"), "-out", P("s.crt"))
sctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
sctx.load_cert_chain(P("s.crt"), P("s.key"))

def free_port():
    s = socket.socket(); s.bind(("127.0.0.1", 0)); p = s.getsockname()[1]; s.close(); return p

# ---------- SMTP-заглушка ----------
class Smtp:
    def __init__(self, mode, auths="PLAIN LOGIN", starttls=True, password="секрет-123", inject=False):
        self.mode, self.auths, self.starttls, self.password, self.inject = mode, auths, starttls, password, inject
        self.log = []; self.mail = None; self.rcpt = []; self.data = None; self.auth_tls = None
        self.port = free_port()
        self.ls = socket.socket(); self.ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.ls.bind(("127.0.0.1", self.port)); self.ls.listen(1)
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        c, _ = self.ls.accept()
        c.settimeout(10)
        tls = False
        if self.mode == "tls":
            c = sctx.wrap_socket(c, server_side=True); tls = True
        f = c.makefile("rb")
        def say(s):
            c.sendall(s.encode() + b"\r\n")
        try:
            say("220 mock ESMTP")
            while True:
                line = f.readline()
                if not line:
                    break
                l = line.decode("utf-8", "replace").rstrip("\r\n")
                self.log.append(l)
                u = l.upper()
                if u.startswith("EHLO"):
                    caps = ["mock"]
                    if self.starttls and not tls:
                        caps.append("STARTTLS")
                    if self.auths:
                        caps.append("AUTH " + self.auths)
                    caps.append("SIZE 1000000")
                    for i, cp in enumerate(caps):
                        say("250" + ("-" if i < len(caps) - 1 else " ") + cp)
                elif u == "STARTTLS":
                    if self.inject:
                        c.sendall(b"220 go\r\n250 AUTH PLAIN\r\n")   # CVE-2011-0411: «відповідь» до TLS
                    else:
                        say("220 go")
                    c = sctx.wrap_socket(c, server_side=True); tls = True
                    f = c.makefile("rb")
                elif u.startswith("AUTH PLAIN "):
                    self.auth_tls = tls
                    parts = base64.b64decode(l[11:]).split(b"\0")
                    good = len(parts) == 3 and parts[1] == b"robot" and parts[2] == self.password.encode()
                    say("235 ok" if good else "535 bad credentials")
                elif u == "AUTH LOGIN":
                    self.auth_tls = tls
                    say("334 VXNlcm5hbWU6")
                    us = base64.b64decode(f.readline().strip())
                    say("334 UGFzc3dvcmQ6")
                    pw = base64.b64decode(f.readline().strip())
                    say("235 ok" if us == b"robot" and pw == self.password.encode() else "535 bad credentials")
                elif u.startswith("MAIL FROM:"):
                    self.mail = l[10:]; say("250 ok")
                elif u.startswith("RCPT TO:"):
                    self.rcpt.append(l[8:]); say("250 ok")
                elif u == "DATA":
                    say("354 go")
                    buf = b""
                    while not buf.endswith(b"\r\n.\r\n"):
                        d = f.readline()
                        if not d:
                            break
                        buf += d
                    lines = buf[:-5].split(b"\r\n")
                    self.data = b"\r\n".join(x[1:] if x.startswith(b".") else x for x in lines)
                    say("250 queued")
                elif u == "QUIT":
                    say("221 bye"); break
                else:
                    say("500 what")
        except Exception as e:
            self.log.append("EXC " + repr(e))
        try:
            c.close()
        except Exception:
            pass

def send_mail(srv, sec, user="robot", pw="секрет-123", kind="both"):
    r = subprocess.run([NX, os.path.join(HERE, "send_mail.nx")], capture_output=True, text=True, timeout=60,
                       env=dict(os.environ, SSL_CERT_FILE=P("ca.pem"), SMTP_PORT=str(srv.port if srv else 1), SMTP_SEC=sec,
                                SMTP_USER=user, SMTP_PASS=pw, SMTP_KIND=kind, NX_NO_CACHE="1"))
    time.sleep(0.2)
    return (r.stdout + r.stderr).strip()

SUBJ = "Код для Обрію: 123456 — довга тема з літерами ї, є, ґ і ще трохи тексту"
s = Smtp("starttls")
out = send_mail(s, "starttls")
ok("STARTTLS + AUTH PLAIN: лист прийнято", out == "НАДІСЛАНО", out + str(s.log))
si = Smtp("starttls", inject=True)
oi = send_mail(si, "starttls")
ok("STARTTLS: відкритий текст після «220» -> відмова (CVE-2011-0411), MAIL не надіслано", "до початку TLS" in oi and si.mail is None, oi + str(si.log))
ok("AUTH лише після TLS", s.auth_tls is True, s.auth_tls)
ok("MAIL FROM і два RCPT", s.mail == "<noreply@obriy.test>" and s.rcpt == ["<user@example.org>", "<friend@example.org>"], "%r %r" % (s.mail, s.rcpt))
m = email.message_from_bytes(s.data or b"", policy=email.policy.default)
ok("тема (RFC 2047, UTF-8) розкодовується точно", str(m["subject"]) == SUBJ, repr(m["subject"]))
ok("From з кириличним ім'ям", m["from"].addresses[0].display_name == "Обрій Тест" and m["from"].addresses[0].addr_spec == "noreply@obriy.test", str(m["from"]))
ok("To: два одержувачі", [a.addr_spec for a in m["to"].addresses] == ["user@example.org", "friend@example.org"], str(m["to"]))
try:
    dt = email.utils.parsedate_to_datetime(m["date"]).timestamp()
except Exception:
    dt = 0
ok("Date за RFC 5322 і близька до зараз", abs(dt - time.time()) < 120, m["date"])
ok("Message-ID є", m["message-id"] and m["message-id"].endswith("@obriy.test>"), m["message-id"])
body = m.get_body(("plain",))
html = m.get_body(("html",))
ok("multipart/alternative: text (з рядком, що починається крапкою) і html",
   m.get_content_type() == "multipart/alternative" and body and body.get_content() == "Ваш код: 123456\n.рядок з крапкою\nДіє 10 хвилин."
   and html and "123456" in html.get_content(), repr(body.get_content() if body else None))

s = Smtp("tls", auths="LOGIN")
out = send_mail(s, "tls", kind="text")
m = email.message_from_bytes(s.data or b"", policy=email.policy.default)
ok("неявний TLS (465) + лише AUTH LOGIN, лист лише text", out == "НАДІСЛАНО" and s.auth_tls is True and m.get_content_type() == "text/plain", out + str(s.log))

s = Smtp("starttls")
out = send_mail(s, "starttls", pw="не-той")
ok("поганий пароль -> помилка з кодом 535, пароль не потрапив у текст помилки", out.startswith("ПОМИЛКА") and "535" in out and "не-той" not in out, out)

s = Smtp("starttls", starttls=False)
out = send_mail(s, "starttls")
ok("сервер без STARTTLS -> відмова, AUTH не надіслано (без пониження)", out.startswith("ПОМИЛКА") and s.auth_tls is None and not any(x.upper().startswith("AUTH") for x in s.log), out + str(s.log))

out = send_mail(None, "none")
ok("security none + пароль -> відмова ще до з'єднання", out.startswith("ПОМИЛКА") and "незашифроване" in out, out)

# ---------- web push ----------
ua_priv = ec.generate_private_key(ec.SECP256R1())
ua_pub = ua_priv.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
auth = os.urandom(16)
vapid_priv = ec.generate_private_key(ec.SECP256R1())
vp_raw = vapid_priv.private_numbers().private_value.to_bytes(32, "big")
vk_raw = vapid_priv.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
b64u = lambda b: base64.urlsafe_b64encode(b).rstrip(b"=").decode()
def unb64u(s):
    return base64.urlsafe_b64decode(s + "=" * (-len(s) % 4))

got = {}
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass
    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        got["body"] = self.rfile.read(n)
        got["headers"] = dict(self.headers)
        got["path"] = self.path
        self.send_response(410 if "gone" in self.path else 201)
        self.send_header("Content-Length", "0")
        self.end_headers()
PPORT = free_port()
hs = http.server.HTTPServer(("127.0.0.1", PPORT), H)
threading.Thread(target=hs.serve_forever, daemon=True).start()

TEXT = '{"title":"Обрій","body":"Нове повідомлення від Нікіти ✉"}'
def send_push(path, text=TEXT, extra=None):
    env = dict(os.environ, PUSH_ENDPOINT="http://127.0.0.1:%d%s" % (PPORT, path), PUSH_P256DH=b64u(ua_pub), PUSH_AUTH=b64u(auth),
               VAPID_PUBLIC=b64u(vk_raw), VAPID_PRIVATE=b64u(vp_raw), PUSH_TEXT=text, NX_NO_CACHE="1")
    env.update(extra or {})
    r = subprocess.run([NX, os.path.join(HERE, "send_push.nx")], capture_output=True, text=True, timeout=60, env=env)
    return (r.stdout + r.stderr).strip()

def decrypt(body):
    salt, rs, idlen = body[:16], int.from_bytes(body[16:20], "big"), body[20]
    as_pub = body[21:21 + idlen]
    ct = body[21 + idlen:]
    shared = ua_priv.exchange(ec.ECDH(), ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), as_pub))
    ikm = HKDF(hashes.SHA256(), 32, auth, b"WebPush: info\0" + ua_pub + as_pub).derive(shared)
    cek = HKDF(hashes.SHA256(), 16, salt, b"Content-Encoding: aes128gcm\0").derive(ikm)
    nonce = HKDF(hashes.SHA256(), 12, salt, b"Content-Encoding: nonce\0").derive(ikm)
    pt = AESGCM(cek).decrypt(nonce, ct, None)
    assert pt.endswith(b"\x02") and rs == 4096 and idlen == 65
    return pt[:-1]

out = send_push("/push/ok")
ok("webpushSend -> ok (201)", out.startswith("ok 201"), out)
h = got.get("headers", {})
ok("заголовки: Content-Encoding aes128gcm, TTL 86400, Urgency high", h.get("Content-Encoding") == "aes128gcm" and h.get("TTL") == "86400" and h.get("Urgency") == "high", h)
try:
    pt = decrypt(got["body"])
except Exception as e:
    pt = repr(e)
ok("тіло розшифровується незалежною реалізацією RFC 8291 у той самий текст", pt == TEXT.encode(), pt)
a = h.get("Authorization", "")
good = False
info = a
try:
    t = a.split("t=")[1].split(",")[0].strip()
    k = a.split("k=")[1].strip()
    hd, cl, sg = t.split(".")
    sig = unb64u(sg)
    pub = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), unb64u(k))
    pub.verify(encode_dss_signature(int.from_bytes(sig[:32], "big"), int.from_bytes(sig[32:], "big")), (hd + "." + cl).encode(), ec.ECDSA(hashes.SHA256()))
    claims = json.loads(unb64u(cl))
    good = (unb64u(k) == vk_raw and json.loads(unb64u(hd)) == {"typ": "JWT", "alg": "ES256"} and claims["aud"] == "http://127.0.0.1:%d" % PPORT
            and 0 < claims["exp"] - time.time() <= 24 * 3600 and claims["sub"] == "mailto:test@obriy.test")
    info = claims
except (Exception, InvalidSignature) as e:
    info = repr(e) + " " + a
ok("VAPID: JWT ES256 підписано ключем з k=, aud = походження, exp <= 24 год, sub", good, info)
out = send_push("/push/gone")
ok("410 -> gone (підписку видалити)", out.startswith("gone 410"), out)
out = send_push("/push/ok", text="x" * 4000)
ok("вміст понад 3993 байти -> error без запиту", out.startswith("error 0") and "3993" in out, out)
out = send_push("/push/ok", extra={"PUSH_P256DH": b64u(b"\x04" + b"\x01" * 64)})
ok("ключ підписки не на кривій -> error", out.startswith("error 0"), out)
out = send_push("/push/ok", extra={"PUSH_KEYS": "1"})
kl = [l for l in out.splitlines() if l.startswith("KEYS ")]
try:
    kp, ks = kl[0].split()[1:]
    d = int.from_bytes(unb64u(ks), "big")
    kgood = len(unb64u(kp)) == 65 and ec.derive_private_key(d, ec.SECP256R1()).public_key().public_bytes(
        serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint) == unb64u(kp)
except Exception as e:
    kgood = False
ok("webpushKeys: base64url 65/32 байти, відкритий відповідає приватному", kgood, out)
hs.shutdown()
print("пошта і web push: %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
