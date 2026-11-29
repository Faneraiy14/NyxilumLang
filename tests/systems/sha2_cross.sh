#!/bin/bash
# sha2_cross.sh - перехресна перевірка sys/sha2 (H4.3, примітиви TLS) з OpenSSL як еталоном:
# Python hashlib/hmac (OpenSSL під капотом) і HKDF з пакета cryptography. Тисячі випадкових
# даних і ключів довжин 0..~66 КБ (межі блоків 55/56/63/64/111/112/127/128 - обов'язково),
# HKDF з порожньою й довгою сіллю й довжинами до 255 блоків. OpenSSL - ЛИШЕ тут, у тесті;
# у мові його немає (рішення С 29.11.2026). Вектори стандартів - у 23_sys_sha2.nx.
# Запуск: bash tests/systems/sha2_cross.sh   (NX=... - інший nx; SEED=... - інше зерно)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
NX="${NX:-nx}"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
"$NX" compile-native sha2_cross.nx -o "$W/drv" --target linux-x64 >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ sha2_cross.nx не скомпілювався"; exit 1; }
python3 - "$W" "${SEED:-1}" <<'PY'
import hashlib, hmac, os, random, subprocess, sys
w, seed = sys.argv[1], int(sys.argv[2])
try:
    from cryptography.hazmat.primitives.kdf.hkdf import HKDF
    from cryptography.hazmat.primitives import hashes
except ImportError:
    HKDF = None
    print("⚠️  пакета cryptography немає - HKDF проти OpenSSL пропущено")
r = random.Random(seed)
edges = [0, 1, 2, 31, 32, 33, 47, 48, 49, 55, 56, 57, 63, 64, 65, 111, 112, 113, 127, 128, 129, 255, 256, 1000, 4096, 65537]
def rb(n): return bytes(r.getrandbits(8) for _ in range(n))
def h(b): return b.hex() if b else '-'
cases, want = [], []
for i in range(3000):
    n = edges[i % len(edges)] if i < 300 else r.choice([r.randrange(0, 300), r.randrange(0, 5000)])
    d = rb(n)
    alg = ('sha256', 'sha384', 'sha512')[i % 3]
    cases.append(f"{alg} {h(d)} - 0"); want.append(hashlib.new(alg, d).hexdigest())
for i in range(2000):
    kn = edges[i % len(edges)] if i < 300 else r.randrange(0, 300)
    k, d = rb(kn), rb(r.randrange(0, 2000))
    alg = ('sha256', 'sha384')[i % 2]
    cases.append(f"hmac{alg[3:]} {h(k)} {h(d)} 0"); want.append(hmac.new(k, d, alg).hexdigest())
if HKDF:
    for i in range(1000):
        ikm, salt = rb(r.randrange(0, 100)), rb(r.choice([0, 0, 13, 32, 48, 64, 200]))
        alg = ('sha256', 'sha384')[i % 2]
        dl = 32 if alg == 'sha256' else 48
        L = r.choice([1, 16, 32, 42, 48, 64, 100, 255 * dl])
        cases.append(f"hkdf{alg[3:]} {h(ikm)} {h(salt)} {L}")
        hh = hashes.SHA256() if alg == 'sha256' else hashes.SHA384()
        want.append(HKDF(hh, L, salt or None, ikm[:16]).derive(ikm).hex())
open(f"{w}/cases.txt", "w").write("\n".join(cases) + "\n")
got = subprocess.run([f"{w}/drv", f"{w}/cases.txt"], capture_output=True, text=True).stdout.split("\n")
bad = [(c, x, y) for c, x, y in zip(cases, want, got) if x != y]
if len(got) - 1 != len(cases):
    print(f"❌ драйвер дав {len(got) - 1} рядків замість {len(cases)}"); sys.exit(1)
if bad:
    print(f"❌ sha2 != OpenSSL: {len(bad)} з {len(cases)}")
    for c, x, y in bad[:4]: print("   ", c[:120], "\n     OpenSSL:", x[:96], "\n     наш:    ", y[:96])
    sys.exit(1)
print(f"✅ sha2 = OpenSSL: {len(cases)} випадків (SHA-256/384/512 частинами, HMAC, HKDF)")
PY
