#!/bin/bash
# sha3_cross.sh - перехресна перевірка sys/sha3 (Заслін, крок 1) з OpenSSL як еталоном (Python hashlib).
# Тисячі випадкових входів довжин 0..~66 КБ; межі rate 72/136/168 і кратні - обов'язково;
# SHAKE - довжини виходу через межі rate. OpenSSL - ЛИШЕ тут, у тесті; у мові його немає.
# Вектори стандартів - у 32_sys_sha3.nx.
# Запуск: bash tests/systems/sha3_cross.sh   (NXC=... - інший nxc; SEED=... - інше зерно)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf sha3_cross.nx "$W/drv" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ sha3_cross.nx не скомпілювався"; exit 1; }
python3 - "$W" "${SEED:-1}" <<'PY'
import hashlib, random, subprocess, sys
w, seed = sys.argv[1], int(sys.argv[2])
r = random.Random(seed)
edges = sorted({e for b in (72, 136, 168) for k in (1, 2, 3) for d in (-2, -1, 0, 1, 2) for e in [b * k + d]} | set(range(0, 8)) | {1000, 4096, 65537})
def rb(n): return bytes(r.getrandbits(8) for _ in range(n))
cases, want = [], []
algs = ('sha3_256', 'sha3_512', 'shake_128', 'shake_256')
for i in range(4000):
    n = edges[i % len(edges)] if i < 4 * len(edges) else r.choice([r.randrange(0, 400), r.randrange(0, 5000)])
    d = rb(n)
    alg = algs[i % 4]
    if alg.startswith('shake'):
        L = r.choice([1, 32, 64, 135, 136, 137, 167, 168, 169, 336, 337, 1000, 4000])
        want.append(hashlib.new(alg, d).hexdigest(L))
    else:
        L = 32 if alg == 'sha3_256' else 64
        want.append(hashlib.new(alg, d).hexdigest())
    cases.append(f"{alg} {d.hex() or '-'} {L}")
open(f"{w}/cases.txt", "w").write("\n".join(cases) + "\n")
got = subprocess.run([f"{w}/drv", f"{w}/cases.txt"], capture_output=True, text=True).stdout.split("\n")
if len(got) - 1 != len(cases):
    print(f"❌ драйвер дав {len(got) - 1} рядків замість {len(cases)}"); sys.exit(1)
bad = [(c, x, y) for c, x, y in zip(cases, want, got) if x != y]
if bad:
    print(f"❌ sha3 != OpenSSL: {len(bad)} з {len(cases)}")
    for c, x, y in bad[:4]: print("   ", c[:120], "\n     OpenSSL:", x[:96], "\n     наш:    ", y[:96])
    sys.exit(1)
print(f"✅ sha3 = OpenSSL: {len(cases)} випадків (SHA3-256/512, SHAKE128/256, частинами)")
PY
