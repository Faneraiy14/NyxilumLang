#!/usr/bin/env python3
# 5.3: NyxilumDb під обривами. Запуск: python3 tests/db/power_test.py ШЛЯХ_ДО_NX
#  - kill -9 у випадкові моменти потоку записів: усе підтверджене (dbSet повернувся) - на місці, без дірок;
#  - журнал, обрізаний на КОЖНОМУ байті останніх кадрів і зі зіпсованими байтами (так виглядає обрив живлення
#    посеред запису): база відкривається з останнім цілим кадром, а новий запис після цього не губиться;
#  - знімки після обриву посеред компакції (сміття в .tmp; новий знімок + старий журнал);
#  - помилка запису посеред кадру (ulimit -f): наступний запис не губиться за сміттям;
#  - бекап на ходу: у теці бекапу - стан рівно на момент бекапу, відкривається як база.
import os, random, resource, shutil, signal, struct, subprocess, sys, tempfile, time

NX = os.path.abspath(sys.argv[1])
HERE = os.path.dirname(os.path.abspath(__file__))
W = os.path.join(HERE, "worker.nx")
ENV = dict(os.environ, NX_NO_CACHE="1")
# не tmpfs (там fsync нічого не робить): тека поруч із тестом у дереві проєкту, або NX_DB_TMP
T = tempfile.mkdtemp(dir=os.environ.get("NX_DB_TMP") or os.path.dirname(os.path.dirname(HERE)), prefix=".dbpower-")
passes = fails = 0
import atexit
atexit.register(shutil.rmtree, T, True)   # і при падінні тесту - без сміття в дереві проєкту

def ok(name, cond, info=""):
    global passes, fails
    if cond:
        passes += 1
        print("  OK    " + name)
    else:
        fails += 1
        print("  ПРОВАЛ " + name + "  " + str(info))

def run(*args, **kw):
    r = subprocess.run([NX, W] + [str(a) for a in args], capture_output=True, text=True, env=ENV, timeout=300, **kw)
    return r.stdout + r.stderr

def dump(d):
    out = run(d, "dump").strip()
    parts = out.split()
    if len(parts) >= 4 and parts[0] == "count":
        return int(parts[1]), int(parts[3]), out
    return -1, -1, out

# --- 1. kill -9 посеред потоку записів
random.seed(5)
bad = []
for trial in range(12):
    d = os.path.join(T, "kill%d" % trial)
    ack = d + ".ack"
    p = subprocess.Popen([NX, W, d, "seq", "0", ack], stdout=subprocess.DEVNULL, env=ENV)
    time.sleep(0.3 + random.random() * 0.7)
    p.send_signal(signal.SIGKILL)
    p.wait()
    acked = -1
    if os.path.exists(ack):
        for line in open(ack).read().splitlines():
            if line.startswith("ok "):
                acked = int(line[3:])
    n, holes, out = dump(d)
    # усе підтверджене є; понад підтверджене - щонайбільше один (записаний, але вбитий до "ok")
    if not (acked >= 50 and n >= acked + 1 and n <= acked + 2 and holes == 0):   # >= 50: спроба не вхолосту
        bad.append("спроба %d: підтверджено %d, у базі %s" % (trial, acked + 1, out))
ok("kill -9 x12 посеред записів: підтверджене на місці, без дірок і сміття", not bad, bad)

# --- 2. обрізаний / зіпсований журнал (обрив живлення посеред запису кадру)
base = os.path.join(T, "base")
run(base, "seq", 40)   # без dbClose: усе в журналі
wal = open(os.path.join(base, "nyxilumdb.wal"), "rb").read()
ends = []
pos = 8
while pos + 8 <= len(wal):
    plen = struct.unpack("<I", wal[pos:pos + 4])[0]
    pos += 8 + plen
    ends.append(pos)
ok("журнал: 40 кадрів", len(ends) == 40 and ends[-1] == len(wal), (len(ends), len(wal)))
bad = []
cuts = list(range(ends[-4], len(wal) + 1))
for cut in cuts:
    d = os.path.join(T, "cut")
    shutil.rmtree(d, ignore_errors=True)
    shutil.copytree(base, d)
    with open(os.path.join(d, "nyxilumdb.wal"), "r+b") as f:
        f.truncate(cut)
    whole = sum(1 for e in ends if e <= cut)
    n, holes, out = dump(d)
    if n != whole or holes != 0:
        bad.append("обріз %d: очікувалось %d, %s" % (cut, whole, out))
        continue
    run(d, "append", "after")   # дописати після відкриття: хвіст мав бути зрізаний ДО цього
    n2, _, out2 = dump(d)
    if n2 != whole or "after=так" not in out2:
        bad.append("обріз %d, потім запис: %s" % (cut, out2))
ok("журнал, обрізаний на кожному байті останніх 3 кадрів (%d варіантів): цілі кадри є, новий запис не губиться" % len(cuts), not bad, bad[:3])
bad = []
for k in range(60):
    d = os.path.join(T, "flip")
    shutil.rmtree(d, ignore_errors=True)
    shutil.copytree(base, d)
    fr = random.randrange(20, 40)
    start = ends[fr - 1]
    off = random.randrange(start, ends[fr])
    b = bytearray(wal)
    b[off] ^= 1 << random.randrange(8)
    open(os.path.join(d, "nyxilumdb.wal"), "wb").write(b)
    n, holes, out = dump(d)
    if n != fr or holes != 0:
        bad.append("кадр %d, байт %d: %s" % (fr, off, out))
ok("зіпсований біт у кадрі (60 випадків): база - до останнього цілого кадру", not bad, bad[:3])

# --- 3. обрив посеред компакції
d = os.path.join(T, "tmpsnap")
shutil.copytree(base, d)
open(os.path.join(d, "nyxilumdb.snap.tmp"), "wb").write(b"ASNP\x01\x00\x00\x00" + os.urandom(5000))
n, holes, out = dump(d)
ok("сміття в .snap.tmp (обрив посеред знімка) - не заважає", n == 40, out)
a = os.path.join(T, "cpA")
b2 = os.path.join(T, "cpB")
shutil.copytree(base, a)
shutil.copytree(base, b2)
run(b2, "checkpoint")
shutil.copy(os.path.join(a, "nyxilumdb.wal"), os.path.join(b2, "nyxilumdb.wal"))
n, holes, out = dump(b2)
ok("новий знімок + старий журнал (обрив між перейменуванням і обнуленням журналу) - 40, без подвоєнь", n == 40 and holes == 0, out)

# --- 4. помилка запису посеред кадру
d = os.path.join(T, "efbig")
def lim():
    signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
    resource.setrlimit(resource.RLIMIT_FSIZE, (90000, 90000))
out = run(d, "efbig", preexec_fn=lim)
n, holes, out2 = dump(d)
keys = run(d, "dump")
ok("ulimit -f: завеликий запис - відмова, наступний малий - є після перевідкриття", "huge відмова" in out and "after записано" in out and "after=так" in out2, out + " | " + out2)

# --- 5. бекап на ходу
d = os.path.join(T, "live")
b1 = os.path.join(T, "bk1")
bk2 = os.path.join(T, "bk2")
out = run(d, "backup", 300, b1, bk2)
n1, h1, o1 = dump(b1)
n2, h2, o2 = dump(bk2)
# у bk2 видалено k0: dump рахує від k0, тож 0 і 599 «дірок» (k1..k599)
ok("бекап на ходу: перший - рівно 300 записів на момент бекапу", "гаразд" in out and n1 == 300 and h1 == 0, out + o1)
ok("бекап у ту саму теку вдруге (поверх) - новий стан (599 записів без k0)", n2 == 0 and h2 == 599, o2)
ok("бекап - звичайна база: порожній журнал, знімок", os.path.getsize(os.path.join(b1, "nyxilumdb.wal")) == 8 and os.path.exists(os.path.join(b1, "nyxilumdb.snap")) and not os.path.exists(os.path.join(b1, "nyxilumdb.snap.tmp")))
out = run(d, "backup", 1, d, d)
ok("бекап у теку самої бази - помилка", "тека самої бази" in out, out)
bad = []
link = os.path.join(T, "lnk")
for name in ["./", "abs", "lnk", "rel"]:
    a = os.path.join(T, "al-" + name.strip("./") or "dot")
    shutil.rmtree(a, ignore_errors=True)
    os.makedirs(a)
    target = {"./": os.path.join(a, "."), "abs": os.path.abspath(a), "lnk": link, "rel": os.path.relpath(a)}[name]
    if name == "lnk":
        if os.path.lexists(link):
            os.remove(link)
        os.symlink(a, link)
    out = run(a, "alias", target)
    n, holes, o2 = dump(a)
    if "alias: відмова" not in out or "alias: записано" not in out or n != 2:
        bad.append("%s: %s | %s" % (name, out.strip(), o2))
ok("бекап у теку самої бази іншим записом (./, абсолютний, симлінк, відносний) - відмова, жива база ціла", not bad, bad)
out = run(os.path.join(T, "cl"), "closed", os.path.join(T, "cl-bk"))
ok("бекап після dbClose - помилка, а не падіння", "closed: відмова" in out, out)
live2 = os.path.join(T, "notbk")
run(live2, "seq", 5)   # без dbClose: журнал з даними
out = run(os.path.join(T, "src2"), "backup", 3, os.path.join(T, "bk3"), live2)
n, holes, o2 = dump(live2)
ok("бекап поверх теки з непорожнім журналом (жива база) - відмова, її дані цілі", "журнал з даними" in out and n == 5, out + o2)

d = os.path.join(T, "zero2")
shutil.copytree(base, d)   # 40 кадрів у журналі, знімка нема
with open(os.path.join(d, "nyxilumdb.wal"), "r+b") as f:
    f.write(b"\0" * 8)
out = run(d, "dump")
ok("нулі замість заголовка, а далі цілі кадри (пошкоджений носій) - помилка, а не тихе відкидання", "сигнатуру" in out and os.path.getsize(os.path.join(d, "nyxilumdb.wal")) == len(wal), out)

# --- 6. нулі замість заголовка журналу (обрив між обнуленням і fsync) і тека без права читання
d = os.path.join(T, "zero")
shutil.copytree(base, d)
run(d, "checkpoint")   # 40 записів у знімку, журнал обнулено
open(os.path.join(d, "nyxilumdb.wal"), "wb").write(b"\0" * 8)
n, holes, out = dump(d)
run(d, "append", "after")
n2, _, out2 = dump(d)
ok("журнал з 8 нулів (обрив між обнуленням і fsync) - база відкривається, знімок цілий, запис далі працює", n == 40 and n2 == 40 and "after=так" in out2, out + " | " + out2)
d = os.path.join(T, "wx")
os.makedirs(d)
os.chmod(d, 0o300)
out = run(d, "seq", 3)
os.chmod(d, 0o700)
n, holes, o2 = dump(d)
ok("тека з правами 0300 (без читання) - база працює, як і раніше", n == 3, out + o2)

print("NyxilumDb під обривами: %d OK, %d провалів" % (passes, fails))
shutil.rmtree(T, ignore_errors=True)
sys.exit(1 if fails else 0)
