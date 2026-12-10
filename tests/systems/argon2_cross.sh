#!/bin/bash
# argon2_cross.sh - BLAKE2b (RFC 7693) і Argon2 (RFC 9106) проти еталонів: hashlib.blake2b; вектори RFC 9106
# §5 для Argon2d/i/id (тексту стандарту, не виводу програми) і Python cryptography (OpenSSL) Argon2id на
# випадкових параметрах - пароль/сіль/секрет/AD різної довжини, кілька смуг, теги 4..1100 байтів (H'
# змінної довжини), і параметри Обрію (m = 64 МіБ, t = 3, p = 1, 64 байти) з часом. Етап 5.1.
# Запуск: bash tests/systems/argon2_cross.sh   (N=... випадків Argon2id, типово 40; SEED=...)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
python3 -c "from cryptography.hazmat.primitives.kdf.argon2 import Argon2id" 2>/dev/null || { echo "⚠️  пакета cryptography (>= 44, Argon2id) немає - пропущено"; exit 0; }
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf argon2_cross.nx "$W/drv" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ argon2_cross.nx не скомпілювався"; exit 1; }
python3 - "$W" "${SEED:-1}" "${N:-40}" <<'PY'
import random, subprocess, sys, time, hashlib
from cryptography.hazmat.primitives.kdf.argon2 import Argon2id
w, seed, N = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
r = random.Random(seed)
def rb(n): return bytes(r.getrandbits(8) for _ in range(n))
def hx(b): return b.hex() or "-"
cases, want = [], []
for ln in [0, 1, 3, 63, 64, 65, 127, 128, 129, 255, 256, 257, 1000, 5000]:
    for ol in [1, 16, 32, 63, 64]:
        d = rb(ln); cases.append(f"b2 {ol} {hx(d)}"); want.append(hashlib.blake2b(d, digest_size=ol).hexdigest())
# RFC 9106 §5.1-5.3: P = 32 x 01, S = 16 x 02, K = 8 x 03, X = 12 x 04, t = 3, m = 32, p = 4, T = 32
P, S, K, X = "01" * 32, "02" * 16, "03" * 8, "04" * 12
rfc = {0: "512b391b6f1162975371d30919734294f868e3be3984f3c1a13a4db9fabe4acb",
       1: "c814d9d1dc7f37aa13f0d77f2494bda1c8de6b016dd388d29952a4c4672b6ce8",
       2: "0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659"}
for ty, tag in rfc.items():
    cases.append(f"a2 {ty} 3 32 4 32 {P} {S} {K} {X}"); want.append(tag)
for i in range(N):
    p = r.choice([1, 1, 2, 3, 4])
    m = r.choice([8 * p, 8 * p + 3, 64, 100, 256, 1024, r.randrange(8 * p, 2048)])
    t = r.choice([1, 2, 3, 4])
    ol = r.choice([4, 16, 32, 64, 65, 100, 128, 1024, 1100])
    pw, sa = rb(r.choice([0, 1, 8, 32, 100])), rb(r.choice([8, 16, 32]))
    se = rb(r.choice([0, 0, 8, 32])); ad = rb(r.choice([0, 0, 12]))
    kw = dict(salt=sa, length=ol, iterations=t, lanes=p, memory_cost=m)
    if se: kw["secret"] = se
    if ad: kw["ad"] = ad
    cases.append(f"a2 2 {t} {m} {p} {ol} {hx(pw)} {hx(sa)} {hx(se)} {hx(ad)}"); want.append(Argon2id(**kw).derive(pw).hex())
# погані параметри - відмова
for bad in ["a2 2 0 64 1 32 00 0000000000000000 - -", "a2 2 1 7 1 32 00 0000000000000000 - -", "a2 2 1 64 1 3 00 0000000000000000 - -", "a2 2 1 15 2 32 00 0000000000000000 - -"]:
    cases.append(bad); want.append("0")
open(f"{w}/cases.txt", "w").write("\n".join(cases) + "\n")
got = subprocess.run([f"{w}/drv", f"{w}/cases.txt"], capture_output=True, text=True).stdout.split("\n")
if len(got) - 1 != len(cases):
    print(f"❌ драйвер дав {len(got) - 1} рядків замість {len(cases)}"); sys.exit(1)
bad = [(c, x, y) for c, x, y in zip(cases, want, got) if x != y]
if bad:
    print(f"❌ BLAKE2b/Argon2 != еталон: {len(bad)} з {len(cases)}")
    for c, x, y in bad[:4]: print("   ", c[:90], "\n     еталон:", x[:100], "\n     наш:   ", y[:100])
    sys.exit(1)
# параметри Обрію: m = 64 МіБ, t = 3, p = 1, 64 байти
pw, sa = b"correct horse battery staple", rb(16)
open(f"{w}/obriy.txt", "w").write(f"a2 2 3 65536 1 64 {pw.hex()} {sa.hex()} - -\n")
t0 = time.time(); g = subprocess.run([f"{w}/drv", f"{w}/obriy.txt"], capture_output=True, text=True).stdout.strip(); dt = time.time() - t0
t1 = time.time(); e = Argon2id(salt=sa, length=64, iterations=3, lanes=1, memory_cost=65536).derive(pw).hex(); dt2 = time.time() - t1
if g != e:
    print("❌ Argon2id з параметрами Обрію != OpenSSL"); sys.exit(1)
print(f"✅ BLAKE2b і Argon2 = еталон: {len(cases)} випадків (вектори RFC 9106 d/i/id, {N} випадкових Argon2id = OpenSSL); параметри Обрію (64 МіБ, t=3): наш {dt:.2f} с, OpenSSL {dt2:.2f} с")
PY
