#!/usr/bin/env python3
# 5.4: свій клієнт ACME (lib/acme.nx) проти Pebble (тестовий CA Let's Encrypt). Запуск:
#   python3 tests/acme/acme_test.py NX PEBBLE_BIN PEBBLE_DIR
# PEBBLE_DIR - тека з test/config.json, test/certs/localhost/{cert,key}.pem, test/certs/pebble.minica.pem
# (з репо letsencrypt/pebble). Перевіряє: видача (акаунт ES256, замовлення, HTTP-01 через httpServe, CSR, finalize),
# ланцюжок до кореня Pebble і SAN, повторний запуск без зайвої видачі (той самий акаунт), поновлення зіпсованого
# сертифіката, HTTPS httpServe на виданому сертифікаті (curl з коренем Pebble), CSR на кілька доменів.
import json, os, re, socket, ssl, subprocess, sys, tempfile, time, urllib.request

NX = os.path.abspath(sys.argv[1])
PEB = os.path.abspath(sys.argv[2])
PD = os.path.abspath(sys.argv[3])
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
T = tempfile.mkdtemp()
passes = fails = 0

def ok(name, cond, info=""):
    global passes, fails
    if cond:
        passes += 1; print("  OK    " + name)
    else:
        fails += 1; print("  ПРОВАЛ " + name + "  " + str(info)[:600])

MINICA = os.path.join(PD, "test", "certs", "pebble.minica.pem")
peb = subprocess.Popen([PEB, "-config", os.path.join(PD, "test", "config.json")], cwd=PD,
                       env=dict(os.environ, PEBBLE_VA_NOSLEEP="1", PEBBLE_WFE_NONCEREJECT="0"),
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
mctx = ssl.create_default_context(cafile=MINICA)
for _ in range(100):
    try:
        urllib.request.urlopen("https://localhost:14000/dir", context=mctx, timeout=1).read(); break
    except Exception:
        time.sleep(0.1)

def run(out, domains="localhost"):
    os.makedirs(out, exist_ok=True)
    r = subprocess.run([NX, os.path.join(ROOT, "tests", "acme", "acme_server.nx")], capture_output=True, text=True, timeout=120,
                       env=dict(os.environ, SSL_CERT_FILE=MINICA, ACME_DIR="https://localhost:14000/dir", ACME_DIRPATH=out,
                                ACME_DOMAINS=domains, ACME_HTTP_PORT="5002", NX_NO_CACHE="1"))
    return r.stdout + r.stderr

OUT = os.path.join(T, "a")
o = run(OUT)
ok("видача: акаунт, замовлення, HTTP-01 через httpServe, CSR, finalize -> файли", "ВИДАНО 1" in o and os.path.exists(os.path.join(OUT, "cert.pem")), o[-600:])

root = urllib.request.urlopen("https://localhost:15000/roots/0", context=mctx, timeout=5).read()
open(os.path.join(T, "root.pem"), "wb").write(root)
cert = os.path.join(OUT, "cert.pem")
v = subprocess.run(["openssl", "verify", "-CAfile", os.path.join(T, "root.pem"), "-untrusted", cert, cert], capture_output=True, text=True)
ok("ланцюжок сходиться до кореня Pebble (openssl verify)", v.returncode == 0 and "OK" in v.stdout, v.stdout + v.stderr)
txt = subprocess.run(["openssl", "x509", "-in", cert, "-noout", "-text"], capture_output=True, text=True).stdout
ok("SAN = DNS:localhost, ключ P-256", "DNS:localhost" in txt and "prime256v1" in txt, txt[:300])
m1 = subprocess.run(["openssl", "x509", "-in", cert, "-noout", "-pubkey"], capture_output=True, text=True).stdout
m2 = subprocess.run(["openssl", "pkey", "-in", os.path.join(OUT, "key.pem"), "-pubout"], capture_output=True, text=True).stdout
ok("key.pem відповідає сертифікату", m1 and m1 == m2)

import stat
mk = lambda n: stat.S_IMODE(os.stat(os.path.join(OUT, n)).st_mode)
ok("приватні ключі (key.pem, account.pem) - права 0600", mk("key.pem") == 0o600 and mk("account.pem") == 0o600, "%o %o" % (mk("key.pem"), mk("account.pem")))
acc = open(os.path.join(OUT, "account.pem")).read()
o = run(OUT)
ok("повторний запуск: сертифікат свіжий - не перевидає", "НЕ ТРЕБА False" in o and "ВИДАНО" not in o, o[-300:])
open(cert, "w").write("зіпсовано\n")
o = run(OUT)
ok("зіпсований сертифікат -> поновлення тим самим акаунтом", "ВИДАНО 1" in o and open(os.path.join(OUT, "account.pem")).read() == acc
   and "створено ключ акаунта" not in o, o[-400:])

# ключ не до сертифіката (обрив між заміною файлів) - самолікування: поновлення
subprocess.run(["openssl", "genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", os.path.join(OUT, "key.pem")], capture_output=True)
o = run(OUT)
m1 = subprocess.run(["openssl", "x509", "-in", cert, "-noout", "-pubkey"], capture_output=True, text=True).stdout
m2 = subprocess.run(["openssl", "pkey", "-in", os.path.join(OUT, "key.pem"), "-pubout"], capture_output=True, text=True).stdout
ok("key.pem не до cert.pem -> перевидано, пара знову збігається", "ВИДАНО 1" in o and m1 == m2, o[-300:])
os.chmod(os.path.join(OUT, "account.pem"), 0o644)
run(OUT)
ok("старий ключ акаунта 0644 -> переписано 0600", mk("account.pem") == 0o600, "%o" % mk("account.pem"))
o = run(os.path.join(T, "b"), domains="Bücher.example")
ok("домен не ASCII (без punycode) -> відмова в acmeNew", "поганий домен" in o, o[-300:])

# HTTPS на виданому сертифікаті
s0 = socket.socket(); s0.bind(("127.0.0.1", 0)); PORT = s0.getsockname()[1]; s0.close()
srv = subprocess.Popen([NX, os.path.join(ROOT, "tests", "serve", "server.nx")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       env=dict(os.environ, SERVE_PORT=str(PORT), SERVE_CERT=cert, SERVE_KEY=os.path.join(OUT, "key.pem"), NX_NO_CACHE="1"))
for _ in range(100):
    try:
        socket.create_connection(("127.0.0.1", PORT), 0.2).close(); break
    except OSError:
        time.sleep(0.1)
r = subprocess.run(["curl", "-sS", "--cacert", os.path.join(T, "root.pem"), "https://localhost:%d/" % PORT], capture_output=True, text=True, timeout=20)
ok("httpServe з виданим сертифікатом: curl з коренем Pebble", r.stdout.startswith("привіт GET"), r.stdout + r.stderr)
subprocess.run(["curl", "-s", "--cacert", os.path.join(T, "root.pem"), "https://localhost:%d/stop" % PORT], capture_output=True, timeout=20)
try:
    srv.wait(10)
except subprocess.TimeoutExpired:
    srv.kill()

# CSR на кілька доменів (Pebble перевіряє лише localhost - тут розбір самим OpenSSL)
probe = os.path.join(T, "csr.nx")
open(probe, "w").write('import "acme"\nvar k = ecGenerate("P-256")\nwriteFileBytes("%s", acmeCsr(["a.example", "www.a.example"], k, ecPublic("P-256", k)))\n'
                       '%s' % (os.path.join(T, "csr.der"), 'print(toJson(acmeCertValidity(readFile("%s"))))\n' % cert))
r = subprocess.run([NX, probe], capture_output=True, text=True, timeout=30, env=dict(os.environ, NX_NO_CACHE="1"))
q = subprocess.run(["openssl", "req", "-inform", "DER", "-in", os.path.join(T, "csr.der"), "-noout", "-verify", "-text"], capture_output=True, text=True)
ok("CSR: підпис правильний, CN і SAN на два домени", q.returncode == 0 and "DNS:a.example, DNS:www.a.example" in q.stdout and re.search(r"CN ?= ?a\.example", q.stdout) is not None,
   q.stdout[-300:] + q.stderr + r.stderr)
end = subprocess.run(["openssl", "x509", "-in", cert, "-noout", "-enddate", "-dateopt", "iso_8601"], capture_output=True, text=True).stdout
try:
    got = json.loads(r.stdout.strip().splitlines()[-1])
    import datetime
    want = int(datetime.datetime.strptime(end.strip().split("=")[1], "%Y-%m-%d %H:%M:%SZ").replace(tzinfo=datetime.timezone.utc).timestamp())
    good = got["notAfter"] == want and got["notBefore"] < want
except Exception as e:
    good, got = False, "%r %r" % (e, r.stdout)
ok("acmeCertValidity = notAfter з OpenSSL", good, "%r %r" % (got, end))

peb.kill()
print("ACME (Pebble): %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
