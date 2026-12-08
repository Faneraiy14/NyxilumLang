#!/bin/bash
# mlkem_cross.sh - перехресна перевірка sys/mlkem (Заслін, крок 2) з OpenSSL 3.5+ як еталоном:
#   ключі із зерна (d||z) - ek і dk побайтово; інкапсуляція з заданим m (hexikme) - ct і ss побайтово;
#   наше розкриття ct від OpenSSL (і випадкового, і з m); ЗІПСОВАНИЙ ct - «неявна відмова» дає той самий
#   ss, що в OpenSSL; ek з коефіцієнтом >= q (випадковий коефіцієнт випадкового многочлена) - наша відмова
#   (FIPS 203 §7.2); dk з чужим H(ek) - наша відмова (§7.3); k поза 2..4 - відмова.
# Без ML-KEM в OpenSSL (< 3.5) - пропуск з ⚠️; REQUIRE_MLKEM=1 - тоді провал.
# OpenSSL - ЛИШЕ тут, у тесті; у мові його немає. Вектори - у 33_sys_mlkem.nx.
# Запуск: bash tests/systems/mlkem_cross.sh   (N=... випадків на розмір, типово 40; SEED=...)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
if ! openssl list -kem-algorithms 2>/dev/null | grep -q ML-KEM-768; then
    [ -n "${REQUIRE_MLKEM:-}" ] && { echo "❌ OpenSSL без ML-KEM (треба 3.5+), а REQUIRE_MLKEM=1"; exit 1; }
    echo "⚠️  OpenSSL без ML-KEM (треба 3.5+) - звірку пропущено"; exit 0
fi
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf mlkem_cross.nx "$W/drv" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ mlkem_cross.nx не скомпілювався"; exit 1; }
python3 - "$W" "${SEED:-1}" "${N:-40}" <<'PY'
import random, re, subprocess, sys
w, seed, N = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
r = random.Random(seed)
def rb(n): return bytes(r.getrandbits(8) for _ in range(n))
def ossl(*a, inp=None):
    return subprocess.run(["openssl", *a], capture_output=True, input=inp)
def rd(p): return open(p, "rb").read()
def text_fields(pem):
    t = ossl("pkey", "-in", pem, "-text", "-noout").stdout.decode()
    out, cur = {}, None
    for ln in t.splitlines():
        m = re.match(r"^(\w+):\s*$", ln)
        if m: cur = m.group(1); out[cur] = ""; continue
        if cur and ln.startswith(" "): out[cur] += ln.strip().replace(":", "")
    return out
cases, want, names = [], [], []
def add(c, x, name): cases.append(c); want.append(x); names.append(name)
for k, alg in ((2, "ML-KEM-512"), (3, "ML-KEM-768"), (4, "ML-KEM-1024")):
    for t in range(N):
        sd = rb(64)
        kp, pub = f"{w}/k.pem", f"{w}/p.pem"
        ossl("genpkey", "-algorithm", alg, "-pkeyopt", "hexseed:" + sd.hex(), "-out", kp)
        ossl("pkey", "-in", kp, "-pubout", "-out", pub)
        f = text_fields(kp)
        ek, dk = f["ek"], f["dk"]
        add(f"kg {k} {sd.hex()}", f"{ek} {dk}", f"{alg} ключі із зерна")
        m = rb(32)
        ossl("pkeyutl", "-encap", "-pubin", "-inkey", pub, "-pkeyopt", "hexikme:" + m.hex(), "-out", f"{w}/c", "-secret", f"{w}/s")
        ct, ss = rd(f"{w}/c"), rd(f"{w}/s")
        add(f"enc {k} {ek} {m.hex()}", f"{ct.hex()} {ss.hex()}", f"{alg} інкапсуляція з m")
        add(f"dec {k} {dk} {ct.hex()}", ss.hex(), f"{alg} розкриття ct від OpenSSL")
        ossl("pkeyutl", "-encap", "-pubin", "-inkey", pub, "-out", f"{w}/c", "-secret", f"{w}/s")
        add(f"dec {k} {dk} {rd(f'{w}/c').hex()}", rd(f"{w}/s").hex(), f"{alg} розкриття випадкового ct")
        bad = bytearray(ct); p = r.randrange(len(bad)); bad[p] ^= 1 << r.randrange(8)
        open(f"{w}/b", "wb").write(bytes(bad))
        ossl("pkeyutl", "-decap", "-inkey", kp, "-in", f"{w}/b", "-secret", f"{w}/s")
        add(f"dec {k} {dk} {bytes(bad).hex()}", rd(f"{w}/s").hex(), f"{alg} зіпсований ct (неявна відмова)")
        if t < 5:
            # ek з коефіцієнтом 4095 (>= q): стандарт вимагає відмови
            # випадковий коефіцієнт c у випадковому многочлені: 12 бітів = 4095
            ekb = bytearray.fromhex(ek); c = r.randrange(256 * k); b = (c // 2) * 3
            if c % 2 == 0: ekb[b] = 0xFF; ekb[b + 1] |= 0x0F
            else: ekb[b + 1] |= 0xF0; ekb[b + 2] = 0xFF
            add(f"enc {k} {bytes(ekb).hex()} {m.hex()}", "ERR", f"{alg} ek з коефіцієнтом >= q")
            dkb = bytearray.fromhex(dk); hp = 768 * k + 32; dkb[hp] ^= 1
            add(f"dec {k} {bytes(dkb).hex()} {ct.hex()}", "ERR", f"{alg} dk із чужим H(ek)")
for bk in (0, 1, 5):
    add(f"enc {bk} {'00' * 1600} {'00' * 32}", "ERR", f"k={bk} - відмова в enc")
    add(f"dec {bk} {'00' * 3200} {'00' * 1600}", "ERR", f"k={bk} - відмова в dec")
open(f"{w}/cases.txt", "w").write("\n".join(cases) + "\n")
got = subprocess.run([f"{w}/drv", f"{w}/cases.txt"], capture_output=True, text=True).stdout.split("\n")
if len(got) - 1 != len(cases):
    print(f"❌ драйвер дав {len(got) - 1} рядків замість {len(cases)}"); sys.exit(1)
bad = [(nm, x, y) for nm, x, y in zip(names, want, got) if x != y]
if bad:
    print(f"❌ mlkem != OpenSSL: {len(bad)} з {len(cases)}")
    for nm, x, y in bad[:5]: print("   ", nm, "\n     OpenSSL:", x[:96], "\n     наш:    ", y[:96])
    sys.exit(1)
print(f"✅ mlkem = OpenSSL: {len(cases)} перевірок (512/768/1024: ключі, інкапсуляція, розкриття, неявна відмова, відмови)")
PY
