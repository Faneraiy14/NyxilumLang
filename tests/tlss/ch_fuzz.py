#!/usr/bin/env python3
# Структурний фазинг ClientHello для сервера TLS 1.3 (lib/sys/tlss.nx), прохід 13.12.2026.
#   python3 tests/tlss/ch_fuzz.py ECHO_BINARY [КІЛЬКІСТЬ=1500] [ЗЕРНО=1]
# ECHO_BINARY - зібраний tests/tlss/echo.nx. На відміну від tlss_test.py (випадкові байти в справжньому
# ClientHello), тут ClientHello збирається з розширень, і псуються ОКРЕМІ поля: довжини (0, на 1 більше/менше,
# 0xFFFF), дублікати розширень, порожні й непарні списки, key_share з чужою довжиною для групи, багато часток,
# pre_shared_key не останнім, supported_versions без 1.3, SNI з NUL/дуже довгий, ALPN з порожнім протоколом,
# legacy_session_id > 32, повідомлення розбите на кілька записів, зайві байти після розширень тощо.
# Сервер мусить на кожне з'єднання надрукувати рядок (ok/ERR) і не впасти й не зависнути; після всього -
# звичайне з'єднання OpenSSL працює.
import os, random, socket, struct, subprocess, sys, tempfile, queue, threading

ECHO = os.path.abspath(sys.argv[1])
N = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
SEED = int(sys.argv[3]) if len(sys.argv) > 3 else 1
T = tempfile.mkdtemp()
P = lambda n: os.path.join(T, n)
sh = lambda *a: subprocess.run(list(a), capture_output=True, timeout=60)

sh("openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", P("ca.key"))
sh("openssl", "req", "-x509", "-new", "-key", P("ca.key"), "-subj", "/CN=nx fuzz CA", "-days", "30", "-out", P("ca.pem"),
   "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign")
sh("openssl", "genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", P("ec.key"))
sh("openssl", "req", "-new", "-key", P("ec.key"), "-subj", "/CN=localhost", "-out", P("ec.csr"))
open(P("ec.ext"), "w").write("subjectAltName=DNS:localhost\nextendedKeyUsage=serverAuth\nkeyUsage=digitalSignature\n")
sh("openssl", "x509", "-req", "-in", P("ec.csr"), "-CA", P("ca.pem"), "-CAkey", P("ca.key"), "-days", "30",
   "-extfile", P("ec.ext"), "-out", P("ec.crt"))
open(P("ec.chain"), "w").write(open(P("ec.crt")).read() + open(P("ca.pem")).read())

s0 = socket.socket(); s0.bind(("127.0.0.1", 0)); PORT = s0.getsockname()[1]; s0.close()
srv = subprocess.Popen([ECHO, str(PORT), P("ec.chain"), P("ec.key")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
if srv.stdout.readline().strip() != "READY":
    print("❌ ch_fuzz: сервер не стартував"); sys.exit(1)
lines = queue.Queue()
threading.Thread(target=lambda: [lines.put(l.strip()) for l in srv.stdout], daemon=True).start()

R = random.Random(SEED)
u8 = lambda v: struct.pack(">B", v & 0xFF)
u16 = lambda v: struct.pack(">H", v & 0xFFFF)
u24 = lambda v: struct.pack(">I", v & 0xFFFFFF)[1:]

def vec16(b, delta=0):
    return u16(len(b) + delta) + b
def vec8(b, delta=0):
    return u8(len(b) + delta) + b

HARD = [0.35]   # імовірність зіпсувати поле; у «м'якому» режимі (половина випадків) - майже правильний ClientHello

def bad(p=1.0):
    return R.random() < HARD[0] * p

def badlen():
    # «довжина» поля: здебільшого правильна, інколи - на межі
    return R.choice([1, -1, 2, -2, 0x7FFF, 0xFFFF, -0x10000 + 1, 0]) if bad() else 0

GROUPS = [0x11EC, 0x001D, 0x0017, 0x0018, 0x0019, 0x0100, 0x0000, 0xFFFF, 0x6399]
KLEN = {0x11EC: 1216, 0x001D: 32, 0x0017: 65, 0x0018: 97, 0x0019: 133}

def key_for(g):
    n = KLEN.get(g, R.choice([0, 1, 32, 65]))
    if bad(0.7):
        n = R.choice([0, 1, n - 1, n + 1, 31, 33, 64, 66, 1215, 1217, 3000])
    k = bytearray(os.urandom(max(n, 0)))
    if g == 0x0017 and len(k) == 65:
        k[0] = R.choice([2, 3, 0]) if bad() else 4   # стиснена / точка на нескінченності; 4 - нестиснена
    if g == 0x001D and len(k) == 32 and bad(0.5):
        k = bytearray(32)                      # нульова частка X25519
    return bytes(k)

def ext(t, body):
    return u16(t) + vec16(body, badlen())

def e_versions():
    vs = R.choice([[0x0303], [], [0x7F1C], [0x0304] * 200, [0x0304, 0xFAFA]]) if bad() else R.choice([[0x0304], [0x0304, 0x0303]])
    return ext(43, vec8(b"".join(u16(v) for v in vs), badlen()))

def e_groups():
    gs = R.sample(GROUPS, R.randint(0, len(GROUPS))) if bad() else R.sample(GROUPS[:5], R.randint(1, 5))
    body = b"".join(u16(g) for g in gs)
    if bad(0.3):
        body += b"\x00"                        # непарна довжина
    return ext(10, vec16(body, badlen()))

def e_keyshare():
    n = R.choice([0, 2, 3, 40]) if bad() else 1
    ent = b""
    for _ in range(n):
        g = R.choice(GROUPS) if bad() else R.choice(GROUPS[:5])
        ent += u16(g) + vec16(key_for(g), badlen())
    if bad(0.3):
        ent += b"\x00\x1d"                     # обірваний запис
    return ext(51, vec16(ent, badlen()))

def e_sigalgs():
    al = R.choice([[], [0x0201], [0x0403] * 3000, [0xFFFF]]) if bad() else R.choice([[0x0403, 0x0804, 0x0807], [0x0807, 0x0403], [0x0403]])
    return ext(13, vec16(b"".join(u16(a) for a in al), badlen()))

def e_sni():
    name = R.choice([b"", b"a" * 255, b"a" * 70000, b"local\x00host", b"..", b"\xff\xfe", b"x." * 200]) if bad() else R.choice([b"localhost", b"LOCALHOST", b"other.test"])
    if len(name) > 60000:
        name = name[:60000]
    entry = u8(R.choice([1, 255]) if bad(0.5) else 0) + vec16(name, badlen())
    return ext(0, vec16(entry * (R.choice([2, 50]) if bad(0.5) else 1), badlen()))

def e_alpn():
    protos = R.choice([[b""], [], [b"x" * 255], [b"http/1.1"] * 2000, [b"h2"]]) if bad() else R.choice([[b"http/1.1"], [b"h2", b"http/1.1"]])
    return ext(16, vec16(b"".join(vec8(p) for p in protos), badlen()))

def e_pskmodes():
    return ext(45, vec8(bytes(R.choice([[0], [], [1] * 300, [2, 1]]) if bad() else [1]), badlen()))

def e_psk():
    ids = b"".join(vec16(os.urandom(R.choice([0, 1, 32, 300]))) + struct.pack(">I", R.randrange(1 << 32)) for _ in range(R.choice([0, 1, 2, 30])))
    binders = b"".join(vec8(os.urandom(R.choice([0, 32, 48, 255]))) for _ in range(R.choice([0, 1, 2, 30])))
    return ext(41, vec16(ids, badlen()) + vec16(binders, badlen()))

def e_cookie():
    return ext(44, vec16(os.urandom(R.choice([0, 1, 64, 3000])), badlen()))

def e_random():
    return ext(R.choice([42, 49, 50, 27, 21, 0xFAFA, 0xFFFF, 35, 5, 18]), os.urandom(R.choice([0, 1, 4, 100])))

def client_hello():
    HARD[0] = 0.35 if R.random() < 0.5 else 0.04
    exts = [e_versions(), e_groups(), e_keyshare(), e_sigalgs()]
    for f in (e_sni, e_alpn, e_pskmodes, e_cookie, e_random, e_random):
        if R.random() < 0.5:
            exts.append(f())
    R.shuffle(exts)
    if bad(0.4):
        exts.append(R.choice(exts))            # дублікат розширення
    if bad(0.8):
        exts.insert(R.randrange(len(exts) + 1), e_psk())   # pre_shared_key - не обов'язково останнім
    if bad(0.15):
        exts = exts * R.choice([2, 30])
    eb = b"".join(exts)
    suites = R.choice([[], [0x00FF], [0xC02F], [0x1301] * 5000]) if bad() else R.choice([[0x1301, 0x1302, 0x1303], [0x1301], [0x1303], [0x1302]])
    sid = os.urandom(R.choice([33, 255]) if bad(0.5) else R.choice([32, 0]))
    body = (u16(R.choice([0x0301, 0x0304, 0x0000]) if bad(0.3) else 0x0303) + os.urandom(32) + vec8(sid, badlen())
            + vec16(b"".join(u16(c) for c in suites), badlen())
            + vec8(bytes(R.choice([[1], [], [0, 1]]) if bad(0.5) else [0]))
            + vec16(eb, badlen()))
    if bad(0.15):
        body += os.urandom(R.randint(1, 20))   # зайве після розширень
    if bad(0.15):
        body = body[:R.randrange(len(body))]
    msg = u8(R.choice([2, 0, 24]) if bad(0.2) else 1) + u24(len(body) + badlen()) + body
    # записи: одним, кількома (повідомлення через межу записів), з порожнім, з неправильною довжиною
    recs = b""
    if bad(0.5):
        recs += b"\x14\x03\x03\x00\x01\x01"    # ChangeCipherSpec перед привітанням
    pos = 0
    while pos < len(msg):
        k = min(len(msg) - pos, R.choice([1, 5, 100, 4000]) if bad(0.5) else 16384)
        chunk = msg[pos:pos + k]
        recs += b"\x16" + u16(R.choice([0x0300, 0xFFFF]) if bad(0.2) else R.choice([0x0301, 0x0303])) + u16(len(chunk)) + chunk
        pos += k
        if len(recs) > 200000:
            break
    return recs

def send(data, wait):
    so = socket.create_connection(("127.0.0.1", PORT), 5)
    so.settimeout(wait)
    try:
        so.sendall(data)
        while so.recv(65536):
            pass
    except (socket.timeout, ConnectionResetError, BrokenPipeError):
        pass
    so.close()

silent = 0; oks = 0; errs = {}
for i in range(N):
    send(client_hello(), 0.3)
    try:
        got = lines.get(timeout=10)
    except queue.Empty:
        got = "<мовчить>"
    if got == "<мовчить>":
        silent += 1
        print("  сервер мовчав на випадку %d (зерно %d)" % (i, SEED))
    elif got.startswith("ok"):
        oks += 1
    else:
        k = got[:60]; errs[k] = errs.get(k, 0) + 1
    if srv.poll() is not None:
        print("❌ ch_fuzz: сервер упав на випадку %d (зерно %d), код %s" % (i, SEED, srv.returncode)); sys.exit(1)

# після всього - звичайне з'єднання
r = subprocess.run(["openssl", "s_client", "-connect", "127.0.0.1:%d" % PORT, "-servername", "localhost", "-CAfile", P("ca.pem"),
                    "-verify_return_error", "-quiet", "-ign_eof", "-tls1_3"], input=b"hello\nBYE\n", capture_output=True, timeout=30)
normal = r.stdout == b"hello\nBYE\n"
try:
    lines.get(timeout=10)
except queue.Empty:
    pass
srv.kill()
top = sorted(errs.items(), key=lambda kv: -kv[1])[:6]
print("  відмови: " + "; ".join("%s ×%d" % kv for kv in top))
good = silent == 0 and normal
print(("✅" if good else "❌") + " ch_fuzz: %d ClientHello (зерно %d): рукостискань %d, відмов %d, мовчав %d; після - звичайне з'єднання %s"
      % (N, SEED, oks, N - oks - silent, silent, "OK" if normal else "НЕ працює"))
sys.exit(0 if good else 1)
