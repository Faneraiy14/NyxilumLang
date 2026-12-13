#!/usr/bin/env python3
# Точний розбір десяткових чисел (аудит 13.12): parseDoubleBits (selfhost/numparse.nx) і jsonParse (lib/sys/json.nx)
# мають давати ті самі біти float64, що й Python float() (найближче, при рівності - парне), і швидко - навіть
# для мільйона цифр (раніше квадратично) і нулів спереду ("0.000...01").
#   python3 tests/systems/numparse_test.py DRIVER [SEED]   (DRIVER - зібраний tests/systems/numparse_test.nx)
import random, struct, subprocess, sys, tempfile, time, os
from decimal import Decimal, getcontext

drv = sys.argv[1]
rnd = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 1)
getcontext().prec = 2000

def bits(x):
    return struct.unpack("<Q", struct.pack("<d", x))[0]

def halfway(a):
    # точне десяткове значення середини між a і наступним float64 (для перевірки «при рівності - парне»)
    import math
    b = math.nextafter(a, math.inf)
    return format((Decimal(a) + Decimal(b)) / 2, "f")

cases = []
# прості й крайові
cases += ["0", "0.0", "1", "0.1", "0.30000000000000004", "123456789012345678901234567890", "1e308", "1.7976931348623157e308",
          "1.7976931348623159e308", "2e308", "4.9e-324", "2.4703282292062327e-324", "2.4703282292062328e-324", "1e-400",
          "2.2250738585072011e-308", "2.2250738585072014e-308", "9007199254740993", "9007199254740995", "1e23", "8.98846567431158e307",
          "0." + "0" * 5000 + "1", "1" + "0" * 5000 + "e-5000", "1." + "0" * 3000 + "1", "0." + "0" * 300 + "1e300"]
# середини між сусідніми float64 (до 767 значущих цифр) і ± крихта після 800-ї цифри
for _ in range(150):
    a = rnd.choice([rnd.uniform(0, 1), rnd.uniform(1, 1e6), 10.0 ** rnd.randint(-300, 300) * rnd.random(), 5e-324 * rnd.randint(1, 10 ** 6)])
    h = halfway(a)
    cases.append(h)
    cases.append(h + "0" * 900 + "1")     # трохи більше середини, ненульова цифра далеко за 800-ю
    cases.append(h.rstrip("0") + "0" * 900)
# випадкові довгі
for _ in range(400):
    nd = rnd.choice([1, 5, 16, 17, 18, 19, 25, 100, 790, 801, 810, 2000])
    d = "".join(rnd.choice("0123456789") for _ in range(nd)).lstrip("0") or "0"
    p = rnd.randint(0, len(d))
    t = d[:p] + ("." + d[p:] if p < len(d) else "")
    if t.startswith("."):
        t = "0" + t
    if rnd.random() < 0.5:
        t += "e" + rnd.choice(["", "-", "+"]) + str(rnd.randint(0, 400))
    cases.append(t)
# великі: мільйон цифр (раніше - хвилини)
big = ["7" * 1000000, "0." + "0" * 1000000 + "3", "1." + "1" * 1000000 + "e-10", "9" * 400000 + "e-399990"]

with tempfile.TemporaryDirectory() as T:
    f = os.path.join(T, "c.txt")
    open(f, "w").write("\n".join(cases) + "\n")
    out = subprocess.run([drv, f], capture_output=True, text=True, timeout=120).stdout.split("\n")
    fails = 0
    for c, o in zip(cases, out):
        want = "%016x" % bits(float(c))
        parts = o.split()
        if len(parts) != 2 or parts[0] != want or parts[1] != want:
            fails += 1
            if fails <= 10:
                print("  ПРОВАЛ %s... чекали %s, маємо %s" % (c[:60], want, o))
    if len(out) < len(cases):
        fails += 1; print("  ПРОВАЛ: виводу менше, ніж випадків (%d з %d)" % (len(out), len(cases)))
    open(f, "w").write("\n".join(big) + "\n")
    t0 = time.time()
    out = subprocess.run([drv, f], capture_output=True, text=True, timeout=120).stdout.split("\n")
    dt = time.time() - t0
    for c, o in zip(big, out):
        want = "%016x" % bits(float(c))
        if o.split() != [want, want]:
            fails += 1; print("  ПРОВАЛ великий %s... чекали %s, маємо %s" % (c[:30], want, o))
    if dt > 10:
        fails += 1; print("  ПРОВАЛ: 4 числа по ~мільйону цифр - %.1f с (межа 10)" % dt)
    print("numparse: %d випадків + 4 великі (%.2f с), провалів %d" % (len(cases), dt, fails))
    sys.exit(1 if fails else 0)
