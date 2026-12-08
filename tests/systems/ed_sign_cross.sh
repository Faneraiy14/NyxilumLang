#!/bin/bash
# ed_sign_cross.sh - перехресна перевірка ПІДПИСУ Ed25519 (Заслін: сервер підписує) з OpenSSL як еталоном
# (Python cryptography): відкритий ключ із секрету і підпис (детермінований за RFC 8032) - побайтово;
# наш же ed25519Verify приймає кожен наш підпис. Повідомлення 0..~10 КБ. Перевірка чужих підписів - sig_cross.sh.
# Запуск: bash tests/systems/ed_sign_cross.sh   (N=... випадків, типово 1000; SEED=...)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
python3 -c "from cryptography.hazmat.primitives.asymmetric import ed25519" 2>/dev/null || { echo "⚠️  пакета cryptography немає - пропущено"; exit 0; }
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf ed_sign_cross.nx "$W/drv" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ ed_sign_cross.nx не скомпілювався"; exit 1; }
python3 - "$W" "${SEED:-1}" "${N:-1000}" <<'PY'
import random, subprocess, sys
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
from cryptography.hazmat.primitives import serialization as S
w, seed, N = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
r = random.Random(seed)
def rb(n): return bytes(r.getrandbits(8) for _ in range(n))
cases, want = [], []
for i in range(N):
    sd = rb(32)
    if i == 0: sd = bytes(32)
    if i == 1: sd = b"\xff" * 32
    k = Ed25519PrivateKey.from_private_bytes(sd)
    pub = k.public_key().public_bytes(S.Encoding.Raw, S.PublicFormat.Raw)
    cases.append(f"pk {sd.hex()}"); want.append(pub.hex())
    m = rb(r.choice([0, 1, 32, 64, 100, 1000, r.randrange(0, 10000)]))
    cases.append(f"sign {sd.hex()} {m.hex() or '-'}"); want.append(k.sign(m).hex() + " 1")
open(f"{w}/cases.txt", "w").write("\n".join(cases) + "\n")
got = subprocess.run([f"{w}/drv", f"{w}/cases.txt"], capture_output=True, text=True).stdout.split("\n")
if len(got) - 1 != len(cases):
    print(f"❌ драйвер дав {len(got) - 1} рядків замість {len(cases)}"); sys.exit(1)
bad = [(c, x, y) for c, x, y in zip(cases, want, got) if x != y]
if bad:
    print(f"❌ підпис Ed25519 != OpenSSL: {len(bad)} з {len(cases)}")
    for c, x, y in bad[:4]: print("   ", c[:80], "\n     OpenSSL:", x[:96], "\n     наш:    ", y[:96])
    sys.exit(1)
print(f"✅ підпис Ed25519 = OpenSSL: {N} ключів і {N} підписів побайтово, усі проходять нашу перевірку")
PY
