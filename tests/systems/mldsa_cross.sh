#!/bin/bash
# mldsa_cross.sh - перехресна перевірка sys/mldsa (Заслін, крок 3) з OpenSSL 3.5+ як еталоном:
#   ключі із зерна ξ - pk і sk побайтово; детермінований підпис і підпис із заданим rnd (hextest-entropy) -
#   побайтово, з контекстом 0..255 байтів; перевірка випадкових підписів OpenSSL; відмова на чужому повідомленні,
#   чужому контексті, зіпсованому підписі, зіпсованій секції підказок (хвіст, порядок, дублікати, лічильники) -
#   результат звіряється з OpenSSL; контекст 256 байтів - відмова.
# OpenSSL - ЛИШЕ тут, у тесті. Без ML-DSA в OpenSSL (< 3.5) - пропуск з ⚠️; REQUIRE_MLDSA=1 - тоді провал.
# Запуск: bash tests/systems/mldsa_cross.sh   (N=... випадків на розмір, типово 20; SEED=...)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
. "$ROOT/tests/common.sh"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
if ! openssl list -signature-algorithms 2>/dev/null | grep -q ML-DSA-65; then
    [ -n "${REQUIRE_MLDSA:-}" ] && { echo "❌ OpenSSL без ML-DSA (треба 3.5+), а REQUIRE_MLDSA=1"; exit 1; }
    echo "⚠️  OpenSSL без ML-DSA (треба 3.5+) - звірку пропущено"; exit 0
fi
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
nxc_elf mldsa_cross.nx "$W/drv" >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ mldsa_cross.nx не скомпілювався"; exit 1; }
python3 - "$W" "${SEED:-1}" "${N:-20}" <<'PY'
import random, re, subprocess, sys
w, seed, N = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
r = random.Random(seed)
def rb(n): return bytes(r.getrandbits(8) for _ in range(n))
def h(b): return b.hex() if b else "-"
def ossl(*a): return subprocess.run(["openssl", *a], capture_output=True)
def text_fields(pem):
    t = ossl("pkey", "-in", pem, "-text", "-noout").stdout.decode()
    out, cur = {}, None
    for ln in t.splitlines():
        m = re.match(r"^(\w+):\s*$", ln)
        if m: cur = m.group(1); out[cur] = ""; continue
        if cur and ln.startswith(" "): out[cur] += ln.strip().replace(":", "")
    return out
def sign(kp, msg, ctx, extra):
    open(f"{w}/m", "wb").write(msg)
    a = ["pkeyutl", "-sign", "-inkey", kp, "-rawin", "-in", f"{w}/m", "-out", f"{w}/s"] + extra
    if ctx: a += ["-pkeyopt", "hexcontext-string:" + ctx.hex()]
    res = ossl(*a)
    assert res.returncode == 0, res.stderr
    return open(f"{w}/s", "rb").read()
def verify(pub, msg, ctx, sig):
    open(f"{w}/m", "wb").write(msg); open(f"{w}/s", "wb").write(sig)
    a = ["pkeyutl", "-verify", "-pubin", "-inkey", pub, "-rawin", "-in", f"{w}/m", "-sigfile", f"{w}/s"]
    if ctx: a += ["-pkeyopt", "hexcontext-string:" + ctx.hex()]
    return "1" if ossl(*a).returncode == 0 else "0"
cases, want, names = [], [], []
def add(c, x, nm): cases.append(c); want.append(x); names.append(nm)
for mode in (44, 65, 87):
    alg = f"ML-DSA-{mode}"
    for t in range(N):
        xi = rb(32)
        kp, pub = f"{w}/k.pem", f"{w}/p.pem"
        ossl("genpkey", "-algorithm", alg, "-pkeyopt", "hexseed:" + xi.hex(), "-out", kp)
        ossl("pkey", "-in", kp, "-pubout", "-out", pub)
        f = text_fields(kp)
        pk, sk = f["pub"], f["priv"]
        add(f"kg {mode} {xi.hex()}", f"{pk} {sk}", f"{alg} ключі із зерна")
        msg = rb(r.choice([1, 33, 100, 1000, r.randrange(1, 3000)]))   # 0 - OpenSSL CLI не вміє (порожнє - у 34_sys_mldsa)
        ctx = rb(r.choice([0, 0, 1, 16, 255]))
        sd = sign(kp, msg, ctx, ["-pkeyopt", "deterministic:1"])
        add(f"sign {mode} {sk} {h(msg)} {h(ctx)} -", sd.hex(), f"{alg} детермінований підпис")
        rnd = rb(32)
        sr = sign(kp, msg, ctx, ["-pkeyopt", "hextest-entropy:" + rnd.hex()])
        add(f"sign {mode} {sk} {h(msg)} {h(ctx)} {rnd.hex()}", sr.hex(), f"{alg} підпис із rnd")
        sx = sign(kp, msg, ctx, [])
        add(f"ver {mode} {pk} {h(msg)} {h(ctx)} {sx.hex()}", "1", f"{alg} перевірка випадкового підпису OpenSSL")
        other = msg + b"x"
        add(f"ver {mode} {pk} {h(other)} {h(ctx)} {sx.hex()}", verify(pub, other, ctx, sx), f"{alg} чуже повідомлення")
        octx = ctx + b"y" if len(ctx) < 255 else ctx[:-1]
        add(f"ver {mode} {pk} {h(msg)} {h(octx)} {sx.hex()}", verify(pub, msg, octx, sx), f"{alg} чужий контекст")
        bad = bytearray(sx); p = r.randrange(len(bad)); bad[p] ^= 1 << r.randrange(8); bad = bytes(bad)
        add(f"ver {mode} {pk} {h(msg)} {h(ctx)} {bad.hex()}", verify(pub, msg, ctx, bad), f"{alg} зіпсований підпис (байт {p})")
        if t < 4:
            # секція підказок (HintBitUnpack): ω байтів індексів + k лічильників; кожна мутація - як скаже OpenSSL
            K = {44: 4, 65: 6, 87: 8}[mode]; L = {44: 4, 65: 5, 87: 7}[mode]; OM = {44: 80, 65: 55, 87: 75}[mode]
            CT = {44: 32, 65: 48, 87: 64}[mode]; ZB = 18 if mode == 44 else 20
            off = CT + L * 32 * ZB
            hy = bytearray(sx[off:]); used = hy[OM + K - 1]
            muts = []
            if used < OM: m1 = bytearray(hy); m1[OM - 1] = 1; muts.append(("ненульовий хвіст", m1))
            if hy[OM] >= 2: m2 = bytearray(hy); m2[0], m2[1] = m2[1], m2[0]; muts.append(("обмін індексів", m2))
            if hy[OM] >= 2: m3 = bytearray(hy); m3[1] = m3[0]; muts.append(("дублікат індексу", m3))
            m4 = bytearray(hy); m4[OM] = OM + 1; muts.append(("лічильник > ω", m4))
            if K >= 2 and hy[OM + 1] > 0: m5 = bytearray(hy); m5[OM + 1] = max(0, hy[OM] - 1) if hy[OM] > 0 else 0; m5[OM] = hy[OM + 1]; muts.append(("спадний лічильник", m5))
            m6 = bytearray(hy); m6[OM + K - 1] = (used + 1) % 256; muts.append(("останній лічильник +1", m6))
            if used > 0: m7 = bytearray(hy); m7[OM + K - 1] = used - 1; muts.append(("останній лічильник -1", m7))
            for nm, mh in muts:
                ms = sx[:off] + bytes(mh)
                add(f"ver {mode} {pk} {h(msg)} {h(ctx)} {ms.hex()}", verify(pub, msg, ctx, ms), f"{alg} підказки: {nm}")
    add(f"sign {mode} {sk} 00 {'ab' * 256} -", "ERR", f"{alg} контекст 256 байтів")
for bm in (0, 43, 66):
    add(f"sign {bm} 00 00 - -", "ERR", f"mode={bm} - відмова в sign")
    add(f"ver {bm} 00 00 - 00", "0", f"mode={bm} - відмова в ver")
open(f"{w}/cases.txt", "w").write("\n".join(cases) + "\n")
got = subprocess.run([f"{w}/drv", f"{w}/cases.txt"], capture_output=True, text=True).stdout.split("\n")
if len(got) - 1 != len(cases):
    print(f"❌ драйвер дав {len(got) - 1} рядків замість {len(cases)}"); sys.exit(1)
bad = [(nm, x, y) for nm, x, y in zip(names, want, got) if x != y]
if bad:
    print(f"❌ mldsa != OpenSSL: {len(bad)} з {len(cases)}")
    for nm, x, y in bad[:5]: print("   ", nm, "\n     OpenSSL:", x[:96], "\n     наш:    ", y[:96])
    sys.exit(1)
print(f"✅ mldsa = OpenSSL: {len(cases)} перевірок (44/65/87: ключі, підписи побайтово, перевірка, відмови)")
PY
