#!/usr/bin/env python3
# 5.4: сервер TLS 1.3 (lib/sys/tlss.nx) проти справжніх клієнтів. Запуск: python3 tests/tlss/tlss_test.py ECHO_BINARY [soft]
# soft - сервер без інструкцій AES у процесорі (програмний AES-GCM, першим - ChaCha20)
# ECHO_BINARY - зібраний tests/tlss/echo.nx (nxc ... --elf). Потрібен openssl 3.5+ (X25519MLKEM768).
#  - OpenSSL s_client: усі 3 набори x усі 3 групи (X25519MLKEM768, X25519, P-256), з перевіркою ланцюжка й імені;
#  - HelloRetryRequest: клієнт підтримує групу, але не надіслав її частку;
#  - ключі P-256 і Ed25519, SNI (вибір сертифіката), ALPN http/1.1;
#  - Python ssl (інша обгортка OpenSSL) - звичайне з'єднання й великий обмін (2 МБ луною, записи по 16 КБ);
#  - KeyUpdate з боку клієнта;
#  - відмови: TLS 1.2-клієнт, клієнт без нашої схеми підпису, ALPN лише h2.
import os, platform, socket, ssl, subprocess, sys, tempfile, time

ECHO = os.path.abspath(sys.argv[1])
SOFT = sys.argv[2:3] == ["soft"]
try:
    _f = set(open("/proc/cpuinfo").read().split())
except OSError:
    _f = set()
HW = not SOFT and platform.machine() in ("x86_64", "AMD64") and {"aes", "pclmulqdq", "ssse3"} <= _f
T = tempfile.mkdtemp()
passes = fails = 0

def ok(name, cond, info=""):
    global passes, fails
    if cond:
        passes += 1
        print("  OK    " + name)
    else:
        fails += 1
        print("  ПРОВАЛ " + name + "  " + str(info)[:400])

def sh(*a, **kw):
    return subprocess.run(list(a), capture_output=True, text=True, timeout=60, **kw)

def P(n):
    return os.path.join(T, n)

# --- PKI: корінь (P-256) -> лист P-256 (localhost, 127.0.0.1) і лист Ed25519 (ed.test)
sh("openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", P("ca.key"))
sh("openssl", "req", "-x509", "-new", "-key", P("ca.key"), "-subj", "/CN=nx test CA", "-days", "30", "-out", P("ca.pem"),
   "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign")
def leaf(name, keyargs, san):
    sh("openssl", *keyargs, "-out", P(name + ".key"))
    sh("openssl", "req", "-new", "-key", P(name + ".key"), "-subj", "/CN=" + name, "-out", P(name + ".csr"))
    open(P(name + ".ext"), "w").write("subjectAltName=%s\nextendedKeyUsage=serverAuth\nkeyUsage=digitalSignature\n" % san)
    sh("openssl", "x509", "-req", "-in", P(name + ".csr"), "-CA", P("ca.pem"), "-CAkey", P("ca.key"), "-days", "30",
       "-extfile", P(name + ".ext"), "-out", P(name + ".crt"))
    open(P(name + ".chain"), "w").write(open(P(name + ".crt")).read() + open(P("ca.pem")).read())
leaf("ec", ["genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256"], "DNS:localhost,IP:127.0.0.1")
leaf("ed", ["genpkey", "-algorithm", "ED25519"], "DNS:ed.test")
# SEC1-ключ («BEGIN EC PRIVATE KEY») - теж має читатися
sh("openssl", "ec", "-in", P("ec.key"), "-out", P("ec.sec1"))

def free_port():
    s = socket.socket(); s.bind(("127.0.0.1", 0)); p = s.getsockname()[1]; s.close(); return p

PORT = free_port()
srv = subprocess.Popen([ECHO, str(PORT), P("ec.chain"), P("ec.sec1"), P("ed.chain"), P("ed.key")] + ["soft"] * SOFT,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
line = srv.stdout.readline().strip()
ok("сервер стартував (ланцюжок P-256 + SEC1-ключ, другий - Ed25519 PKCS#8)", line == "READY", line)
if line != "READY":
    print(srv.stdout.read()); sys.exit(1)

import queue, threading
lines = queue.Queue()
threading.Thread(target=lambda: [lines.put(l.strip()) for l in srv.stdout], daemon=True).start()
def srv_line(t=20):
    # рядок від сервера з тайм-аутом: зависання - провал, а не вічне очікування
    try:
        return lines.get(timeout=t)
    except queue.Empty:
        return "<сервер мовчить>"

def s_client(extra, data=b"hello nx\nBYE\n", name="localhost"):
    a = ["openssl", "s_client", "-connect", "127.0.0.1:%d" % PORT, "-servername", name, "-CAfile", P("ca.pem"),
         "-verify_return_error", "-verify_hostname", name, "-quiet", "-ign_eof"] + (extra if "-tls1_2" in extra else ["-tls1_3"] + extra)
    r = subprocess.run(a, input=data, capture_output=True, timeout=30)
    return r.returncode, r.stdout, r.stderr.decode(errors="replace")

SUITES = {"TLS_AES_128_GCM_SHA256": 4865, "TLS_AES_256_GCM_SHA384": 4866, "TLS_CHACHA20_POLY1305_SHA256": 4867}
GROUPS = {"X25519MLKEM768": 4588, "X25519": 29, "P-256": 23, "P-384": 24}
_v = subprocess.run(["openssl", "version"], capture_output=True, text=True).stdout.split()[1].split(".")
NEW_SSL = (int(_v[0]), int(_v[1])) >= (3, 5)   # X25519MLKEM768 і команди s_client -adv - з OpenSSL 3.5
if not NEW_SSL:
    del GROUPS["X25519MLKEM768"]
    print("  (OpenSSL < 3.5: без X25519MLKEM768 і без перевірки KeyUpdate через s_client)")
bad = []
for sn, sv in SUITES.items():
    for gn, gv in GROUPS.items():
        rc, out, err = s_client(["-ciphersuites", sn, "-groups", gn])
        got = srv_line()
        if out != b"hello nx\nBYE\n" or got != "ok %d %d" % (sv, gv):
            bad.append("%s/%s: rc=%d out=%r srv=%r %s" % (sn, gn, rc, out, got, err[-200:]))
ok("OpenSSL s_client: 3 набори x 4 групи (з перевіркою ланцюжка й імені), луна", not bad, bad)

# HelloRetryRequest: підтримує P-256 і X25519, але частку шле лише... OpenSSL шле частку першої групи;
# порядок "P-256:X25519" - частка P-256, ми б узяли P-256 одразу. Щоб змусити HRR: група в списку, частки якої
# нема - "-groups X25519:P-256" + "-tls1_3" шле X25519; ми віддаємо перевагу MLKEM, якого нема -> X25519 без HRR.
# Тому HRR - через Python: клієнт із одним «чужим» ключем неможливий, отже - s_client з -groups ffdhe2048:P-256
rc, out, err = s_client(["-groups", "ffdhe2048:P-256"])
got = srv_line()
ok("HelloRetryRequest: частка лише ffdhe2048 (не наша) -> HRR на P-256 -> луна", out == b"hello nx\nBYE\n" and got.endswith(" 23"), "%r %r %s" % (out, got, err[-300:]))

rc, out, err = s_client(["-groups", "ffdhe2048:P-384"])
got = srv_line()
ok("HelloRetryRequest на P-384 (клієнт лише з secp384r1) -> луна", out == b"hello nx\nBYE\n" and got.endswith(" 24"), "%r %r %s" % (out, got, err[-300:]))

rc, out, err = s_client([], name="ed.test")
got = srv_line()
ok("SNI ed.test -> сертифікат Ed25519 (підпис Ed25519, ланцюжок перевірено)", out == b"hello nx\nBYE\n" and got.startswith("ok "), "%r %r %s" % (out, got, err[-300:]))
# SNI ed.test, але клієнт без ed25519 - не відмова, а типовий сертифікат P-256 (аудит 13.12); перевірка імені -
# localhost, бо саме його має типовий
a = ["openssl", "s_client", "-connect", "127.0.0.1:%d" % PORT, "-servername", "ed.test", "-CAfile", P("ca.pem"),
     "-verify_return_error", "-verify_hostname", "localhost", "-quiet", "-ign_eof", "-tls1_3", "-sigalgs", "ECDSA+SHA256"]
r = subprocess.run(a, input=b"hello nx\nBYE\n", capture_output=True, timeout=30)
got = srv_line()
ok("SNI ed.test без ed25519 у клієнта -> типовий сертифікат P-256, а не відмова", r.stdout == b"hello nx\nBYE\n" and got.startswith("ok "), "%r %r %s" % (r.stdout, got, r.stderr.decode(errors="replace")[-300:]))
rc, out, err = s_client(["-ciphersuites", "TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256"])
got = srv_line()
ok("клієнт пропонує AES-256 і ChaCha20 - сервер бере %s" % ("перший" if HW else "ChaCha20: інструкцій AES нема"),
   out == b"hello nx\nBYE\n" and got.startswith("ok %d " % (4866 if HW else 4867)), "%r %s" % (got, err[-300:]))
rc, out, err = s_client(["-alpn", "http/1.1"])
got = srv_line()
ok("ALPN http/1.1", out == b"hello nx\nBYE\n" and got.startswith("ok "), err[-300:])

# Python ssl: звичайне з'єднання і 2 МБ луною
ctx = ssl.create_default_context(cafile=P("ca.pem"))
ctx.minimum_version = ssl.TLSVersion.TLSv1_3
c = ctx.wrap_socket(socket.create_connection(("127.0.0.1", PORT), 10), server_hostname="localhost")
# без байтів «B» і «S»: echo.nx закриває з'єднання на «BYE» і зупиняється на «STOP» - у випадкових 2 МБ «BYE»
# трапляється в ~12% прогонів (нестабільний тест у CI)
blob = os.urandom(2 * 1024 * 1024).translate(bytes(b if b not in (66, 83) else 65 for b in range(256)))
got_b = b""
c.settimeout(20)
for off in range(0, len(blob), 65536):   # шматками з дочитуванням луни - без взаємного блокування буферів
    c.sendall(blob[off:off + 65536])
    while len(got_b) < off + min(65536, len(blob) - off):
        d = c.recv(65536)
        if not d:
            break
        got_b += d
c.close()
got = srv_line()
ok("Python ssl: 2 МБ туди й назад без змін", got_b == blob and got.startswith("ok "), "%d %r" % (len(got_b), got))

if NEW_SSL:
    # KeyUpdate від клієнта: команди s_client ({keyup:...}) діють лише з -no_ign_eof, тож stdin тримаємо відкритим,
    # поки сервер не відлунає BYE і не закриє з'єднання сам
    kp = subprocess.Popen(["openssl", "s_client", "-connect", "127.0.0.1:%d" % PORT, "-CAfile", P("ca.pem"), "-servername", "localhost",
                           "-tls1_3", "-no_ign_eof", "-adv"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    for chunk in [b"one\n", b"{keyup:req}\n", b"two\n", b"{keyup:noreq}\n", b"three\n", b"BYE\n"]:
        time.sleep(0.4)
        kp.stdin.write(chunk); kp.stdin.flush()
    time.sleep(1.5)   # stdin не закривати одразу: на EOF s_client сам шле close_notify і не дочитує луну BYE
    try:
        kout, kerr = kp.communicate(timeout=15)
    except subprocess.TimeoutExpired:
        kp.kill(); kout, kerr = kp.communicate()
    class R: pass
    r = R(); r.stdout = kout; r.stderr = kerr
    got = srv_line()
    txt = r.stdout.decode(errors="replace")
    ok("KeyUpdate клієнта (з request_update і без) - дані далі йдуть", "two\n" in txt and "three\nBYE" in txt and "KEYUPDATE" in r.stderr.decode(errors="replace") and got.startswith("ok "), txt[-300:] + r.stderr.decode(errors="replace")[-200:])

# відмови
rc, out, err = s_client(["-tls1_2"])
got = srv_line()
ok("клієнт TLS 1.2 - відмова (protocol_version)", out == b"" and got.startswith("ERR"), "%r %s" % (got, err[-200:]))
rc, out, err = s_client(["-sigalgs", "RSA-PSS+SHA256"])
got = srv_line()
ok("клієнт без схеми нашого ключа - відмова (handshake_failure)", out == b"" and got.startswith("ERR"), "%r" % got)
rc, out, err = s_client(["-ciphersuites", "TLS_AES_128_CCM_SHA256"])
got = srv_line()
ok("нема спільного набору (лише CCM) - відмова (handshake_failure), а не ServerHello з набором 0", out == b"" and got.startswith("ERR") and "набору" in got, "%r" % got)
rc, out, err = s_client(["-alpn", "h2"])
got = srv_line()
ok("ALPN лише h2 - відмова (no_application_protocol)", out == b"" and got.startswith("ERR"), "%r" % got)

# зловмисний клієнт: справжній ClientHello (з Python ssl через MemoryBIO), зіпсований по-різному; кожен - нове
# з'єднання. Сервер мусить відповісти відмовою (ERR) або чекати далі, але не впасти й не зависнути
import random
rnd = random.Random(5)
bio_in, bio_out = ssl.MemoryBIO(), ssl.MemoryBIO()
cctx = ssl.create_default_context(); cctx.check_hostname = False; cctx.verify_mode = ssl.CERT_NONE
ob = cctx.wrap_bio(bio_in, bio_out, server_hostname="localhost")
try:
    ob.do_handshake()
except ssl.SSLWantReadError:
    pass
CH = bio_out.read()
def raw(data, wait=1.0):
    so = socket.create_connection(("127.0.0.1", PORT), 5)
    so.settimeout(wait)
    try:
        so.sendall(data)
        resp = so.recv(65536)
    except (socket.timeout, ConnectionResetError, BrokenPipeError):
        resp = b""
    so.close()
    return resp
cases = []
for i in range(150):
    m = bytearray(CH)
    for _ in range(rnd.randint(1, 4)):
        m[rnd.randrange(5, len(m))] = rnd.randrange(256)
    cases.append(bytes(m))
for i in range(40):
    cases.append(CH[:rnd.randrange(1, len(CH))])                       # обрізаний
cases += [b"\x16\x03\x01\xff\xff" + b"A" * 70000,                     # запис понад межу
          b"\x16\x03\x01\x00\x00",                                     # порожній запис
          b"\x17\x03\x03\x00\x10" + b"x" * 16,                          # дані до рукостискання
          b"GET / HTTP/1.1\r\nHost: x\r\n\r\n",                        # не TLS
          b"\x16\x03\x01\x00\x04\x01\xff\xff\xff",                     # повідомлення 16 МБ
          CH + CH,                                                    # два ClientHello
          b"\x14\x03\x03\x00\x01\x01" * 5 + CH]                         # затоплення ChangeCipherSpec
silent = 0
for cs in cases:
    raw(cs, 0.3)
    got = srv_line(10)
    if got == "<сервер мовчить>":
        silent += 1
alive = srv.poll() is None
ok("зловмисний клієнт: %d зіпсованих ClientHello/записів - сервер живий, на кожен відповів" % len(cases), alive and silent == 0, "живий=%s мовчав=%d" % (alive, silent))
rc, out, err = s_client([])
got = srv_line()
ok("після зловмисного - звичайне з'єднання працює", out == b"hello nx\nBYE\n" and got.startswith("ok "), "%r %r" % (out, got))

s_client([], data=b"STOP BYE\n")
srv_line()
try:
    srv.wait(5)
except subprocess.TimeoutExpired:
    srv.kill()
print("сервер TLS 1.3: %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
