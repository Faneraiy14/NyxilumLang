#!/usr/bin/env python3
"""tests/image/image_test.py NX - imageDecode (lib/sys/image.nx): PNG усіх типів і глибин, Adam7, tRNS; JPEG
базовий (1/3 компоненти, 4:4:4, 4:2:2, 4:2:0, перезапуски, EXIF-орієнтація) - звірка з PIL; зіпсовані й «бомби» -
null без падіння; surfaceImage/imageResize. Запуск: python3 tests/image/image_test.py шлях/до/nx"""
import warnings; warnings.simplefilter("ignore")
import io, os, struct, subprocess, sys, tempfile, time, zlib
from PIL import Image
NX = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
T = tempfile.mkdtemp(prefix="nximg-", dir=os.environ.get("TMPDIR"))
passes = fails = 0
def _pix(im):
    # Pillow 11+: get_flattened_data; Pillow 10 (apt Ubuntu 24.04): getdata
    return im.get_flattened_data() if hasattr(im, "get_flattened_data") else im.getdata()

def ok(name, cond, info=""):
    global passes, fails
    if cond: passes += 1; print("  OK    " + name)
    else: fails += 1; print("  ПРОВАЛ " + name + "  " + str(info)[:300])

def dump(data, nopix=False):
    p = os.path.join(T, "x.bin"); open(p, "wb").write(data)
    r = subprocess.run([NX, os.path.join(HERE, "dump.nx")], capture_output=True, text=True, timeout=120,
                       env=dict(os.environ, NX_NO_CACHE="1", NX_HEADLESS="1", IMG_FILE=p, IMG_NOPIX="1" if nopix else ""))
    lines = r.stdout.strip().split("\n")
    if not lines or not lines[0].startswith("SIZE"):
        return (r.stdout + r.stderr).strip(), None
    w, h = map(int, lines[0].split()[1:])
    px = [int(v) for l in lines[1:] for v in l.split()] if not nopix else None
    return (w, h), px

def argb(im):
    im = im.convert("RGBA")
    return [(a << 24) | (r << 16) | (g << 8) | b for (r, g, b, a) in _pix(im)]

def pngbytes(im, **kw):
    b = io.BytesIO(); im.save(b, "PNG", **kw); return b.getvalue()

import random
random.seed(5)
def noise(mode, w, h):
    im = Image.new("RGBA", (w, h))
    im.putdata([(random.randrange(256), random.randrange(256), random.randrange(256), random.randrange(256)) for _ in range(w * h)])
    return im.convert(mode) if mode != "RGBA" else im

# --- PNG ---
for mode in ["RGBA", "RGB", "L", "LA", "P", "1", "I;16"]:
    im = noise("RGBA", 37, 23)
    if mode == "P":
        im = im.convert("RGB").quantize(50)
    elif mode == "I;16":
        im = im.convert("L").point(lambda v: v).convert("I").point(lambda v: v * 257).convert("I;16")
    else:
        im = im.convert(mode)
    for inter in [0, 1]:
        data = pngbytes(im, optimize=False) if not inter else None
        if inter:
            p = os.path.join(T, "i.png"); im.save(p); subprocess.run(["convert", p, "-interlace", "PNG", p + "2.png"], check=True); data = open(p + "2.png", "rb").read()
        sz, px = dump(data)
        exp = argb(Image.open(io.BytesIO(data)))
        if mode == "I;16":
            # 16 біт -> старший байт; PIL неправильно читає 16-бітний Adam7 - еталон з неінтерльованого
            vals = list(_pix(im))
            exp = [0xff000000 | ((v >> 8) * 0x10101) for v in vals]
        ok("PNG %s%s 37x23" % (mode, " Adam7" if inter else ""), sz == (37, 23) and px == exp, (sz, (px or [])[:3], exp[:3]))
# палітра з tRNS, 1/2/4 біти
for bits in [1, 2, 4]:
    im = Image.new("P", (19, 7)); n = 1 << bits
    im.putpalette([i * 30 % 256 for i in range(n * 3)])
    im.putdata([random.randrange(n) for _ in range(19 * 7)])
    data = pngbytes(im, bits=bits, transparency=0)
    sz, px = dump(data)
    ok("PNG палітра %d біт + tRNS" % bits, px == argb(Image.open(io.BytesIO(data))), (sz, (px or [])[:4], argb(Image.open(io.BytesIO(data)))[:4]))
# RGB з ключем прозорості
im = noise("RGB", 9, 9); im.putpixel((3, 3), (10, 20, 30))
data = pngbytes(im, transparency=(10, 20, 30)); sz, px = dump(data)
ok("PNG RGB + tRNS-ключ", px is not None and px[3 * 9 + 3] == 0x000a141e and px == argb(Image.open(io.BytesIO(data))), (px or [])[30:31])

# --- JPEG ---
def jpg(im, **kw):
    b = io.BytesIO(); im.save(b, "JPEG", **kw); return b.getvalue()
def mae(a, b):
    s = 0
    for x, y in zip(a, b):
        for sh in (0, 8, 16):
            s += abs(((x >> sh) & 255) - ((y >> sh) & 255))
    return s / (3 * len(a))
grad = Image.new("RGB", (64, 48))
grad.putdata([((x * 4) % 256, (y * 5) % 256, ((x + y) * 3) % 256) for y in range(48) for x in range(64)])
photo = grad.resize((131, 77))
for sub, name, lim in [(0, "4:4:4", 1.5), (1, "4:2:2", 4.0), (2, "4:2:0", 4.0)]:
    data = jpg(photo, quality=90, subsampling=sub)
    sz, px = dump(data)
    e = mae(px, argb(Image.open(io.BytesIO(data)))) if px else 999
    ok("JPEG %s 131x77 (середня похибка %.2f до PIL)" % (name, e), sz == (131, 77) and e < lim, sz)
data = jpg(photo.convert("L"), quality=85); sz, px = dump(data)
e = mae(px, argb(Image.open(io.BytesIO(data)))) if px else 999
ok("JPEG сірий (похибка %.2f)" % e, sz == (131, 77) and e < 1.5, sz)
# маркери перезапуску (DRI): Pillow >= 10.2 сам (restart_marker_blocks); інакше - convert (ImageMagick 6
# з apt Ubuntu 24.04 ігнорує jpeg:restart-interval, тож він лише запасний)
b = io.BytesIO()
try:
    photo.save(b, "JPEG", quality=92, restart_marker_blocks=3)
    data = b.getvalue()
except TypeError:
    data = b""
if b"\xff\xdd" not in data:
    p = os.path.join(T, "r.jpg"); photo.save(p + ".png"); subprocess.run(["convert", p + ".png", "-define", "jpeg:restart-interval=3", "-quality", "92", p], check=True)
    data = open(p, "rb").read()
sz, px = dump(data)
e = mae(px, argb(Image.open(io.BytesIO(data)))) if px else 999
ok("JPEG з інтервалами перезапуску (похибка %.2f)" % e, b"\xff\xdd" in data and sz == (131, 77) and e < 4.0, sz)
from PIL import ImageOps
for o in [3, 6, 8, 2, 5, 7]:
    ex = Image.Exif(); ex[274] = o
    data = jpg(photo, quality=95, subsampling=0, exif=ex.tobytes())
    sz, px = dump(data)
    ref = ImageOps.exif_transpose(Image.open(io.BytesIO(data)))
    e = mae(px, argb(ref)) if px else 999
    ok("JPEG EXIF Orientation=%d -> як exif_transpose (похибка %.2f)" % (o, e), sz == ref.size and e < 1.5, sz)
# прогресивний (ITU T.81, додаток G): DC/AC, перший прохід і уточнення, різне проріджування, свої таблиці
for sub, name, lim in [(0, "4:4:4", 1.5), (1, "4:2:2", 4.0), (2, "4:2:0", 4.0)]:
    for opt in (False, True):
        data = jpg(photo, quality=90, subsampling=sub, progressive=True, optimize=opt)
        sz, px = dump(data)
        e = mae(px, argb(Image.open(io.BytesIO(data)))) if px else 999
        ok("прогресивний JPEG %s%s (похибка %.2f)" % (name, " optimize" if opt else "", e), b"\xff\xc2" in data and sz == (131, 77) and e < lim, sz)
data = jpg(photo.convert("L"), quality=85, progressive=True); sz, px = dump(data)
e = mae(px, argb(Image.open(io.BytesIO(data)))) if px else 999
ok("прогресивний JPEG сірий (похибка %.2f)" % e, sz == (131, 77) and e < 1.5, sz)
# прогресивний і базовий файл з тими самими таблицями несуть ті самі коефіцієнти - пікселі мають збігтися точно
# (з PIL на шумі 4:2:0 похибка велика в обох: PIL відновлює колір «гладко», ми - найближчим сусідом)
big = noise("RGB", 403, 297)
cases = [("шум 403x297 q=%d" % q, big, dict(quality=q, subsampling=2)) for q in (30, 75, 97)]
cases += [("%dx%d" % (w, h), photo.resize((w, h)), dict(quality=90)) for w, h in ((1, 1), (9, 17), (16, 8))]
for name, im, kw in cases:
    szp, pxp = dump(jpg(im, progressive=True, **kw))
    szb, pxb = dump(jpg(im, **kw))
    ok("прогресивний JPEG %s = базовий (піксель у піксель)" % name, szp == im.size and szp == szb and pxp == pxb, (szp, szb))
try:
    b = io.BytesIO(); photo.save(b, "JPEG", quality=90, progressive=True, restart_marker_blocks=2); data = b.getvalue()
    sz, px = dump(data)
    e = mae(px, argb(Image.open(io.BytesIO(data)))) if px else 999
    ok("прогресивний JPEG з інтервалами перезапуску (похибка %.2f)" % e, b"\xff\xdd" in data and sz == (131, 77) and e < 4.0, sz)
except TypeError:
    print("  (Pillow без restart_marker_blocks - прогресивний з DRI пропущено)")

# --- зіпсовані, бомби ---
good = pngbytes(noise("RGBA", 50, 50))
bad = []
for cut in [10, 33, 60, len(good) // 2, len(good) - 13]:
    bad.append(good[:cut])
mutated = bytearray(good)
for i in range(60, len(mutated), 97): mutated[i] ^= 0x5a
bad.append(bytes(mutated))
jg = jpg(photo)
for cut in [4, 30, 300, len(jg) // 2]:
    bad.append(jg[:cut])
mj = bytearray(jg)
for i in range(400, len(mj), 53): mj[i] ^= 0x33
bad.append(bytes(mj))
res = [dump(b, True)[0] for b in bad]
ok("зіпсовані/обрізані PNG і JPEG - без падіння (null або картинка)", all(isinstance(r, str) and r.startswith("ERR") or isinstance(r, tuple) for r in res), res)
def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
bomb = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 7000, 7000, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(b"\0" * (7000 * 28001), 9)) + chunk(b"IEND", b"")
sz, _ = dump(bomb, True)
ok("PNG 7000x7000 (49 млн пікселів, «бомба» %d КБ) -> завелике" % (len(bomb) // 1024), isinstance(sz, str) and "завелика" in sz, sz)
huge = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 100, 100, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(b"\0" * 50000000, 9)) + chunk(b"IEND", b"")
sz, px = dump(huge, True)
ok("PNG 100x100, IDAT розпаковується в 50 МБ -> не роздуває пам'ять (береться лише потрібне)", sz == (100, 100), sz)

# JPEG (аудит 10.12): перевантажена таблиця Хаффмана писала за межі look; повторні SOS і великий SOF без даних - DoS
def jseg(m, b): return b"\xff" + bytes([m]) + struct.pack(">H", len(b) + 2) + b
sz, _ = dump(b"\xff\xd8" + jseg(0xc4, b"\x00" + bytes([200] + [0] * 15) + bytes(200)) + b"\xff\xd9", True)
ok("JPEG: DHT з 200 кодами довжини 1 -> зіпсовано, без запису за межі", isinstance(sz, str) and sz.startswith("ERR"), sz)
def jbig(nscan):
    cnt = bytes([0, 1] + [0] * 14)
    o = b"\xff\xd8" + jseg(0xdb, b"\x00" + bytes([1] * 64)) + jseg(0xc4, b"\x00" + cnt + b"\x00") + jseg(0xc4, b"\x10" + cnt + b"\x01")
    o += jseg(0xc0, b"\x08" + struct.pack(">HH", 2441, 16384) + b"\x01\x01\x11\x00")
    return o + jseg(0xda, b"\x01\x01\x00\x00\x3f\x00") * nscan + b"\xff\xd9"
t0 = time.time()
r1, _ = dump(jbig(1), True)
r10, _ = dump(jbig(10), True)
ok("JPEG: SOF 16384x2441 без даних і 10 повторних SOS -> зіпсовано швидко (%.1f с)" % (time.time() - t0),
   isinstance(r1, str) and isinstance(r10, str) and r1.startswith("ERR") and r10.startswith("ERR") and time.time() - t0 < 10, (r1, r10))

def jprog(nscan):
    cnt = bytes([0, 1] + [0] * 14)
    o = b"\xff\xd8" + jseg(0xdb, b"\x00" + bytes([1] * 64)) + jseg(0xc4, b"\x00" + cnt + b"\x00") + jseg(0xc4, b"\x10" + cnt + b"\xe0")
    o += jseg(0xc2, b"\x08" + struct.pack(">HH", 2441, 16384) + b"\x01\x01\x11\x00")
    # скан AC 1..63: символ 0xE0 - EOB-серія 2^14 блоків; дані - одиниці (кожен символ - 1 біт + 14 біт)
    return o + (jseg(0xda, b"\x01\x01\x00\x01\x3f\x00") + b"\x00" * 64) * nscan + b"\xff\xd9"
def jprogref(nscan):
    # аудит 12.12: уточнення AC (Ah=1, Al=0) з EOB-серіями на 3 компонентах - кожен порожній блок має бути O(1)
    cnt = bytes([0, 1] + [0] * 14)
    o = b"\xff\xd8" + jseg(0xdb, b"\x00" + bytes([1] * 64)) + jseg(0xc4, b"\x00" + cnt + b"\x00") + jseg(0xc4, b"\x10" + cnt + b"\xe0")
    o += jseg(0xc2, b"\x08" + struct.pack(">HH", 2441, 16384) + b"\x03\x01\x11\x00\x02\x11\x00\x03\x11\x00")
    for i in range(nscan):
        o += jseg(0xda, b"\x01" + bytes([1 + i % 3]) + b"\x00\x01\x3f\x10") + b"\x00" * 200
    return o + b"\xff\xd9"
t0 = time.time()
r, _ = dump(jprogref(192), True)
ok("прогресивний JPEG: 192 скани уточнення AC з EOB-серіями на 16384x2441x3 -> швидко (%.1f с)" % (time.time() - t0), time.time() - t0 < 3, r)
t0 = time.time()
r, _ = dump(jprog(2000), True)
ok("прогресивний JPEG: 16384x2441 і 2000 сканів з EOB-серіями -> зіпсовано швидко (%.1f с)" % (time.time() - t0),
   isinstance(r, str) and r.startswith("ERR") and time.time() - t0 < 10, r)

# --- недокачаний JPEG: файл обірвано на кожному байті ---
def cuts(data, mcu, hi=""):
    p = os.path.join(T, "cut.jpg"); open(p, "wb").write(data)
    r = subprocess.run([NX, os.path.join(HERE, "cuts.nx")], capture_output=True, text=True, timeout=120,
                       env=dict(os.environ, NX_NO_CACHE="1", NX_HEADLESS="1", IMG_FILE=p, IMG_MCU=str(mcu), IMG_HI=str(hi)))
    return (r.stdout + r.stderr).strip()
small = photo.resize((48, 40))
for name, kw, mcu in [("4:2:0", dict(quality=60, subsampling=2), 16), ("4:4:4", dict(quality=60, subsampling=0), 8)]:
    n = -(-48 // mcu) * -(-40 // mcu)
    got = cuts(jpg(small, **kw), mcu)
    # без двох байтів EOI кожен квадрат цілий; коротше - на останніх байтах бракує хоч одного
    ok("недокачаний JPEG %s: ціле - як було, решта сіра" % name, got.startswith("показано True хиб 0 без ознаки 0 цілий True квадратів ") and
       int(got.split()[-1]) >= n - 1, (got, n))
got = cuts(jpg(small.convert("L"), quality=60), 8)
ok("недокачаний JPEG сірий", got.startswith("показано True хиб 0 без ознаки 0 цілий True"), got)
got = cuts(jpg(small, quality=60, progressive=True), 0)
ok("недокачаний прогресивний JPEG: без падіння, з ознакою", got.startswith("показано True хиб 0 без ознаки 0 цілий True"), got)
data = jpg(photo, quality=85, progressive=True)
full = dump(data)[1]
def far(cut):
    sz, px = dump(data[:int(len(data) * cut)])
    return 999 if px is None else sum(abs((a >> s & 255) - (b >> s & 255)) for a, b in zip(px, full) for s in (0, 8, 16)) / (3 * len(full))
e = [far(c) for c in (0.3, 0.6, 0.9, 1)]
ok("прогресивний: що більше прийшло, то ближче до цілої (похибки %s)" % ", ".join("%.2f" % v for v in e), e[0] < 40 and e[0] > e[1] > e[2] > e[3] == 0, e)
odd = photo.resize((45, 37))
got = cuts(jpg(odd, quality=60, subsampling=1), 16, 8)
ok("недокачаний JPEG 4:2:2, 45x37", got.startswith("показано True хиб 0 без ознаки 0 цілий True"), got)
def mark(data):   # None - не розібрано, інакше ознака неповної картинки (і та сама після imageResize)
    p = os.path.join(T, "m.jpg"); open(p, "wb").write(data)
    q = os.path.join(T, "m.nx")
    open(q, "w").write("""import "image"
var m = imageDecode(readFileBytes(osEnv("IMG_FILE")))
if m == null { print("null") } else { print(toString(imagePartial(m)) + " " + toString(imagePartial(imageResize(m, 9, 9)))) }
""")
    r = subprocess.run([NX, q], capture_output=True, text=True, timeout=60, env=dict(os.environ, NX_NO_CACHE="1", NX_HEADLESS="1", IMG_FILE=p))
    return {"null": None, "True True": True, "False False": False}.get(r.stdout.strip(), r.stdout + r.stderr)
base = jpg(photo, quality=80); prog_ = jpg(photo, quality=80, progressive=True)
ok("JPEG без EOI (базовий і прогресивний) - цілий", [mark(d) for d in (base, base[:-2], prog_, prog_[:-2])] == [False] * 4, [mark(d) for d in (base, base[:-2], prog_, prog_[:-2])])
ok("обірваний: ознака є, і після imageResize теж", mark(base[:len(base) * 2 // 3]) is True)
over = base[:-400] + b"\xff\xe1\xff\xff" + base[-396:]
ok("JPEG: маркер з довжиною за кінець файлу посеред даних -> зіпсовано", mark(over) is None, mark(over))
try:
    rst = jpg(photo.resize((400, 400)), quality=80, restart_marker_rows=2)
    at = [i for i in range(len(rst) - 1) if rst[i] == 255 and 0xd0 <= rst[i + 1] <= 0xd7]
    lost = mark(rst[:at[-1]] + b"\xff\xd9")
    # FF C4 / DA / D9 сміттям посеред інтервалу: решта інтервалів має відновитись на наступному RST
    whole = dump(rst)[1]; mid = (at[0] + at[1]) // 2; back = []
    for x in (0xd9, 0xda, 0xc4):
        sz, px = dump(rst[:mid] + bytes([255, x]) + rst[mid + 2:])
        back.append(px is not None and px[96 * 400:] == whole[96 * 400:] and mark(rst[:mid] + bytes([255, x]) + rst[mid + 2:]) is False)
    ok("JPEG з RST, маркер-сміття в одному інтервалі: решта картинки ціла", back == [True] * 3, back)
    ok("JPEG з RST: бракує останнього інтервалу, а EOI є -> не «недокачаний»", lost is not True, lost)
    got = cuts(jpg(small, quality=60, subsampling=2, restart_marker_rows=1), 16)
    ok("недокачаний JPEG з RST", got.startswith("показано True хиб 0 без ознаки 0 цілий True"), got)
except TypeError:
    print("  (Pillow без restart_marker_rows - обрив з RST пропущено)")
sos = [i for i in range(len(prog_) - 1) if prog_[i:i + 2] == b"\xff\xda"]
ok("прогресивний: зіпсована довжина SOS у файлі з EOI -> зіпсовано", mark(prog_[:sos[3] + 2] + b"\xff\xff" + prog_[sos[3] + 4:]) is None)
# один скан DC, обірваний на кожному байті: блок 8x8 - або як у цілому скані, або сірий (недочитаний - стертий)
gray = jpg(small.convert("L"), quality=60, progressive=True)
gs = gray.index(b"\xff\xda"); ge = gray.index(b"\xff", gs + 2)
while gray[ge + 1] == 0: ge = gray.index(b"\xff", ge + 2)
got = cuts(gray[:ge] + b"\xff\xd9", 8)
ok("прогресивний, обрив DC-скану на кожному байті: блок цілий або сірий", got.startswith("показано True хиб 0 без ознаки 0 цілий True"), got)
# прогресивний, обірваний у першому (DC) скані: верх уже кольоровий, низ сірий
first = prog_.index(b"\xff\xda"); second = prog_.index(b"\xff\xda", first + 2)
sz, px = dump(prog_[:first + (second - first) // 2])
ok("прогресивний, обірваний у першому скані: низ сірий, верх ні", px is not None and set(px[-sz[0]:]) == {0xff808080} and set(px[:sz[0]]) != {0xff808080}, sz)
# крихітний файл з величезним SOF, обірваний у даних, - і далі зіпсовано
t0 = time.time()
r, _ = dump(jbig(1)[:-2] + b"\x00" * 40, True)
ok("JPEG: SOF 16384x2441 і 40 байтів даних -> зіпсовано (%.1f с)" % (time.time() - t0), isinstance(r, str) and r.startswith("ERR"), r)

# --- surfaceImage / imageResize ---
src = Image.new("RGBA", (40, 20), (255, 0, 0, 255))
for x in range(20, 40):
    for y in range(20): src.putpixel((x, y), (0, 0, 255, 128))
open(os.path.join(T, "s.png"), "wb").write(pngbytes(src))
prog = os.path.join(T, "draw.nx")
open(prog, "w").write('''import "image"
var img = imageDecode(readFileBytes(osEnv("IMG_FILE")))
var s = surfaceOpen("t", 200, 100)
surfaceClear(s, 0x00ff00)
surfaceImage(s, img, 10, 10, null, null)
surfaceImage(s, img, 100, 10, 80, 40)
surfaceClip(s, 0, 0, 120, 100)
surfaceImage(s, img, 110, 60, 40, 20)
surfaceUnclip(s)
var r = imageResize(img, 4, 2)
print(toString(surfaceGetPixel(s, 15, 15)) + " " + toString(surfaceGetPixel(s, 40, 15)) + " " + toString(surfaceGetPixel(s, 110, 20)) + " " + toString(surfaceGetPixel(s, 170, 40)) + " " + toString(surfaceGetPixel(s, 115, 65)) + " " + toString(surfaceGetPixel(s, 125, 65)) + " " + toString(imageGetPixel(r, 0, 0)) + " " + toString(imageGetPixel(r, 3, 1)) + " " + toString(imageWidth(r)))
''')
r = subprocess.run([NX, prog], capture_output=True, text=True, timeout=60, env=dict(os.environ, NX_NO_CACHE="1", NX_HEADLESS="1", IMG_FILE=os.path.join(T, "s.png")))
v = r.stdout.split()
exp = [0xff0000, 0x007f80, 0xff0000, 0x007f80, 0xff0000, 0x00ff00, 0xffff0000, 0x800000ff, 4]
ok("surfaceImage: 1:1, масштаб 2x, альфа 50%, обрізання; imageResize box", len(v) == 9 and all(abs(int(a) - b) <= 0x010101 if i not in (6, 7, 8) else int(a) == b for i, (a, b) in enumerate(zip(v, exp))), (r.stdout + r.stderr)[:300])
import shutil; shutil.rmtree(T, ignore_errors=True)
print("картинки (PNG/JPEG): %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
