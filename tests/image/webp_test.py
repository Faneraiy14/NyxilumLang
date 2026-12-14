#!/usr/bin/env python3
"""tests/image/webp_test.py NX - WebP (RFC 9649/6386) у imageDecode (lib/sys/webp.nx) і кодування JPEG (imageEncodeJpeg,
lib/sys/jpegenc.nx). Звірка з Pillow (libwebp) ПІКСЕЛЬ У ПІКСЕЛЬ: VP8L без втрат, VP8 з втратами (YUV->RGB і «fancy»
підвибірка як у libwebp), ALPH, VP8X, анімований (перший кадр); ImageMagick (libwebp) - сегменти, розділи, прості й
звичайні фільтри, фільтри альфи, палітри різного розміру, near-lossless. JPEG: Pillow відкриває без попереджень, PSNR
не гірший за PSNR Pillow на тому ж вході (і вище порогу), наш декодер читає те саме. Зіпсовані - фазинг (мутації
байтів), «бомби», швидкість 2000x1500.
Запуск: python3 tests/image/webp_test.py шлях/до/nx"""
import warnings; warnings.simplefilter("error"); warnings.simplefilter("ignore", ResourceWarning)
import io, math, os, random, struct, subprocess, sys, tempfile, time
from PIL import Image, ImageChops, ImageStat, ImageDraw
NX = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
T = tempfile.mkdtemp(prefix="nxwebp-", dir=os.environ.get("TMPDIR"))
passes = fails = 0
ENV = dict(os.environ, NX_NO_CACHE="1", NX_HEADLESS="1")
def ok(name, cond, info=""):
    global passes, fails
    if cond: passes += 1; print("  OK    " + name)
    else: fails += 1; print("  ПРОВАЛ " + name + "  " + str(info)[:300])

def run(script, timeout=120, **env):
    return subprocess.run([NX, os.path.join(HERE, script)], capture_output=True, text=True, timeout=timeout, env=dict(ENV, **env))

def dump(data, nopix=False):
    p = os.path.join(T, "x.bin")
    with open(p, "wb") as f: f.write(data)
    r = run("dump.nx", IMG_FILE=p, IMG_NOPIX="1" if nopix else "")
    lines = r.stdout.strip().split("\n")
    if r.returncode != 0 or not lines or not lines[0].startswith("SIZE"):
        return (r.stdout + r.stderr).strip() or ("код %d" % r.returncode), None
    w, h = map(int, lines[0].split()[1:])
    px = [int(v) for l in lines[1:] for v in l.split()] if not nopix else None
    return (w, h), px

def argb(im):
    im = im.convert("RGBA")
    d = im.get_flattened_data() if hasattr(im, "get_flattened_data") else im.getdata()
    return [(a << 24) | (r << 16) | (g << 8) | b for (r, g, b, a) in d]

def webp(im, **kw):
    b = io.BytesIO(); im.save(b, "WEBP", **kw); return b.getvalue()

def same(name, data, mode="RGBA"):
    """піксель у піксель з Pillow; для файлів без альфи Pillow дає RGB - порівнюємо з альфою 255"""
    ref = Image.open(io.BytesIO(data)); ref.load()
    sz, px = dump(data)
    exp = argb(ref)
    nd = sum(1 for a, b in zip(px, exp) if a != b) if px is not None and len(px) == len(exp) else -1
    ok(name, sz == ref.size and nd == 0, (sz, ref.size, "відмінних пікселів: %d" % nd))

random.seed(11)
def grad(w, h):
    im = Image.new("RGB", (w, h)); im.putdata([(x * 255 // max(1, w - 1), y * 255 // max(1, h - 1), (x + y) % 256) for y in range(h) for x in range(w)]); return im
def noise(w, h):
    im = Image.new("RGB", (w, h)); im.putdata([(random.randrange(256), random.randrange(256), random.randrange(256)) for _ in range(w * h)]); return im
def text(w, h):
    im = Image.new("RGB", (w, h), (240, 240, 230)); d = ImageDraw.Draw(im)
    for i in range(0, h, 14): d.text((3, i), "Hello WebP test line %d  abcXYZ" % i, fill=(10, 20, 90))
    d.ellipse((w // 4, h // 4, 3 * w // 4, 3 * h // 4), outline=(200, 30, 30)); return im
def alpha(w, h):
    im = grad(w, h).convert("RGBA"); a = Image.new("L", (w, h)); a.putdata([(x * y) % 256 if (x // 7 + y // 5) % 3 else 255 for y in range(h) for x in range(w)]); im.putalpha(a); return im
def photo(w, h):
    im = Image.new("RGB", (w, h)); px = []
    for y in range(h):
        for x in range(w):
            n = random.randint(-10, 10)
            px.append((max(0, min(255, int(127 + 100 * math.sin(x / 23.0) * math.cos(y / 17.0)) + n)), max(0, min(255, int(127 + 100 * math.sin((x + y) / 31.0)) + n)), max(0, min(255, int(127 + 90 * math.cos(x / 11.0 + y / 29.0)) + n))))
    im.putdata(px); d = ImageDraw.Draw(im); d.text((5, 5), "Photo 0123456789", fill=(0, 0, 0)); return im

# --- VP8L (без втрат) ---
for name, f in [("градієнт", grad), ("шум", noise), ("текст", text), ("альфа", alpha)]:
    for (w, h) in [(1, 1), (17, 13), (131, 77), (2, 3)] if name != "шум" else [(1, 1), (17, 13), (64, 48)]:
        same("WebP без втрат %s %dx%d" % (name, w, h), webp(f(w, h), lossless=True))
ph = photo(203, 147)
for m in (0, 3, 6):
    same("WebP без втрат фото 203x147 method=%d" % m, webp(ph, lossless=True, method=m))
    same("WebP без втрат + альфа 203x147 method=%d" % m, webp(alpha(203, 147), lossless=True, method=m))
# палітри (упаковка пікселів 2/4/16/256), кеш кольорів
for n in (2, 3, 4, 9, 16, 17, 100, 256):
    im = Image.new("RGB", (91, 63)); cols = [(random.randrange(256), random.randrange(256), random.randrange(256)) for _ in range(n)]
    im.putdata([cols[((x // 5) + (y // 3) * 2 + (x * y) % 2) % n] for y in range(63) for x in range(91)])
    same("WebP без втрат палітра з %d кольорів" % n, webp(im, lossless=True, method=4))
# --- VP8 (з втратами) ---
for name, f in [("градієнт", grad), ("шум", noise), ("текст", text), ("альфа", alpha)]:
    for (w, h) in [(1, 1), (17, 13), (131, 77), (2, 3)]:
        for q in (10, 75, 100):
            same("WebP з втратами %s %dx%d q=%d" % (name, w, h, q), webp(f(w, h), quality=q, method=4))
for m in (0, 3, 6):
    same("WebP з втратами фото 203x147 method=%d" % m, webp(ph, quality=60, method=m))
# ImageMagick (libwebp) - режими, яких Pillow не вмикає
mgk = subprocess.run(["convert", "-list", "format"], capture_output=True, text=True).stdout if subprocess.run(["which", "convert"], capture_output=True).returncode == 0 else ""
if "WEBP" in mgk:
    ph.save(os.path.join(T, "ph.png")); alpha(203, 147).save(os.path.join(T, "pha.png"))
    def mg(src, *opts):
        out = os.path.join(T, "m.webp")
        subprocess.run(["convert", os.path.join(T, src)] + list(opts) + [out], check=True)
        with open(out, "rb") as f: return f.read()
    for seg, part, ft, fs, sh in [(1, 0, 1, 0, 0), (2, 1, 0, 20, 3), (4, 3, 1, 60, 7), (4, 2, 0, 100, 0), (1, 3, 0, 40, 5), (3, 0, 1, 100, 7)]:
        d = mg("ph.png", "-quality", "60", "-define", "webp:segments=%d" % seg, "-define", "webp:partitions=%d" % part, "-define", "webp:filter-type=%d" % ft,
               "-define", "webp:filter-strength=%d" % fs, "-define", "webp:filter-sharpness=%d" % sh, "-define", "webp:method=3")
        same("WebP з втратами: сегментів %d, розділів %d, фільтр %s, сила %d, різкість %d" % (seg, 1 << part, "простий" if ft == 0 else "звичайний", fs, sh), d)
    for af in (0, 1, 2):
        for ac in (0, 1):
            d = mg("pha.png", "-quality", "70", "-define", "webp:alpha-filtering=%d" % af, "-define", "webp:alpha-compression=%d" % ac, "-define", "webp:alpha-quality=80")
            same("WebP + ALPH: фільтр %d, %s" % (af, "VP8L" if ac else "без стиснення"), d)
    for nl in (0, 40, 80):
        same("WebP near-lossless %d" % nl, mg("ph.png", "-define", "webp:lossless=true", "-define", "webp:near-lossless=%d" % nl))
else:
    print("  (ImageMagick з WebP нема - пропущено сегменти/розділи/фільтри/ALPH-режими)")
# VP8X з метаданими, анімований (перший кадр на полотні)
same("WebP VP8X (ICC + EXIF) без втрат", webp(grad(40, 30), lossless=True, icc_profile=b"x" * 101, exif=b"Exif\0\0" + b"y" * 17))
same("WebP VP8X (EXIF) з втратами", webp(grad(40, 30), quality=80, exif=b"Exif\0\0" + b"y" * 17))
fr = [Image.new("RGBA", (120, 80), (i * 40, 100, 200 - i * 30, 255)) for i in range(5)]
for kw, nm in [(dict(lossless=True), "без втрат"), (dict(quality=70), "з втратами")]:
    b = io.BytesIO(); fr[0].save(b, "WEBP", save_all=True, append_images=fr[1:], duration=100, loop=0, **kw)
    d = b.getvalue(); ref = Image.open(io.BytesIO(d)); ref.load()
    sz, px = dump(d)
    nd = sum(1 for a, c in zip(px or [], argb(ref)) if a != c) if px else -1
    ok("анімований WebP (%s): перший кадр, анімація=%s" % (nm, getattr(ref, "is_animated", None)), sz == (120, 80) and nd == 0 and b"ANMF" in d, (sz, nd))
# анімація з підкадром: кадр 40x30 зі зсувом (10,6) на полотні 100x60 - на прозорому полотні
def riff(chunks):
    body = b"WEBP" + b"".join(chunks)
    return b"RIFF" + struct.pack("<I", len(body)) + body
def chunk(tag, data):
    return tag + struct.pack("<I", len(data)) + data + (b"\0" if len(data) & 1 else b"")
vp8l = webp(grad(40, 30), lossless=True); i = vp8l.index(b"VP8L"); vl = vp8l[i:i + 8 + struct.unpack("<I", vp8l[i + 4:i + 8])[0]]
vp8x = chunk(b"VP8X", bytes([0x12, 0, 0, 0]) + (99).to_bytes(3, "little") + (59).to_bytes(3, "little"))
anmf = chunk(b"ANMF", (5).to_bytes(3, "little") + (3).to_bytes(3, "little") + (39).to_bytes(3, "little") + (29).to_bytes(3, "little") + (100).to_bytes(3, "little") + b"\0" + vl)
d = riff([vp8x, chunk(b"ANIM", b"\0" * 6), anmf])
sz, px = dump(d)
g = argb(grad(40, 30)); exp = [0] * 6000
for y in range(30):
    for x in range(40): exp[(6 + y) * 100 + 10 + x] = g[y * 40 + x]
ok("анімований WebP: підкадр 40x30 зі зсувом на полотні 100x60", sz == (100, 60) and px == exp, sz)
# VP8X з полотном, що не збігається із зображенням -> помилка
bad = riff([chunk(b"VP8X", bytes([0, 0, 0, 0]) + (49).to_bytes(3, "little") + (49).to_bytes(3, "little")), vl])
sz, _ = dump(bad)
ok("VP8X: полотно не збігається з картинкою -> зіпсовано", isinstance(sz, str) and sz.startswith("ERR"), sz)

# --- великі: швидкість і контрольна сума 2000x1500 ---
def csum(im):
    s = 0
    for p in argb(im): s = (s * 31 + p) % 4294967291
    return s
big = Image.effect_mandelbrot((2000, 1500), (-2.2, -1.2, 0.9, 1.2), 60).convert("RGB")
d = ImageDraw.Draw(big)
for i in range(0, 1500, 24): d.text((10, i), "The quick brown fox jumps over the lazy dog 0123456789 " * 3, fill=(255, 255, 255))
for nm, data in [("без втрат", webp(big, lossless=True, method=4)), ("з втратами", webp(big, quality=80, method=4))]:
    p = os.path.join(T, "big.webp")
    with open(p, "wb") as f: f.write(data)
    t0 = time.time(); r = run("checksum.nx", IMG_FILE=p); dt = time.time() - t0
    ref = Image.open(io.BytesIO(data)); ref.load()
    ok("WebP 2000x1500 %s: контрольна сума збігається з Pillow (разом із 3 млн imageGetPixel %.1f с)" % (nm, dt), r.stdout.split() == ["SIZE", "2000", "1500", str(csum(ref))] and dt < 20, (r.stdout + r.stderr)[:200])
    t0 = time.time(); sz, _ = dump(data, nopix=True); dt = time.time() - t0
    ok("WebP 2000x1500 %s: розбір разом із запуском %.2f с" % (nm, dt), sz == (2000, 1500) and dt < 3, (sz, dt))

# --- VP8 з керованим заголовком: сегменти без update_data, дельти фільтра за межами 0..63, show_frame=0, розміри 1..17 ---
class BE:
    """булевий кодер VP8 (RFC 6386 розд. 7)"""
    def __init__(s): s.out = bytearray(); s.rng = 255; s.bot = 0; s.bitc = 24
    def _carry(s):
        i = len(s.out) - 1
        while i >= 0 and s.out[i] == 255: s.out[i] = 0; i -= 1
        if i >= 0: s.out[i] += 1
    def put(s, bit, prob):
        split = 1 + (((s.rng - 1) * prob) >> 8)
        if bit: s.bot += split; s.rng -= split
        else: s.rng = split
        while s.rng < 128:
            s.rng <<= 1
            if s.bot & (1 << 31): s._carry()
            s.bot = (s.bot << 1) & 0xffffffff
            s.bitc -= 1
            if not s.bitc: s.out.append((s.bot >> 24) & 255); s.bot &= 0xffffff; s.bitc = 8
    def lit(s, v, n):
        for i in range(n - 1, -1, -1): s.put((int(v) >> i) & 1, 128)
    def flush(s):
        c = s.bitc; v = s.bot
        if v & (1 << (32 - c)): s._carry()
        v <<= c & 7; c >>= 3
        while c > 0: v <<= 8; c -= 1
        for _ in range(4): s.out.append((v >> 24) & 255); v = (v << 8) & 0xffffffff
    def opt(s, v, bits):
        if v == 0: s.put(0, 128)
        else: s.put(1, 128); s.lit(abs(v), bits); s.put(1 if v < 0 else 0, 128)

def vp8_hdr(R, seg, um, ud, simple, lvl, delta, q, lp=0):
    e = BE()
    e.lit(0, 1); e.lit(0, 1)
    e.lit(seg, 1)
    if seg:
        e.lit(um, 1); e.lit(ud, 1)
        if ud:
            e.lit(R.randrange(2), 1)
            for _ in range(4): e.opt(R.randint(-60, 60), 7)
            for _ in range(4): e.opt(R.randint(-63, 63), 6)
        if um:
            for _ in range(3):
                e.lit(1, 1); e.lit(R.randrange(256), 8)
    e.lit(simple, 1); e.lit(lvl, 6); e.lit(R.randrange(8), 3)
    e.lit(1 if delta else 0, 1)
    if delta:
        e.lit(1, 1)
        for i in range(8): e.opt(R.choice([-63, -40, 40, 63, 20, -20]), 6)   # сума з рівнем виходить за 0..63
    e.lit(lp, 2)
    e.lit(q, 7)
    for _ in range(5): e.opt(R.randint(-15, 15) if R.random() < .5 else 0, 4)
    e.lit(1, 1)
    e.flush()
    return bytes(e.out)

def vp8_build(w, h, seed, show=1, **hk):
    R = random.Random(seed)
    mbs = ((w + 15) // 16) * ((h + 15) // 16)
    hdr = vp8_hdr(R, **hk)
    R2 = random.Random(12345)
    p0 = hdr + bytes(R2.randrange(256) for _ in range(mbs * 40))
    np_ = 1 << hk.get("lp", 0)
    tp = [bytes(R2.randrange(256) if R2.random() < 0.07 else 0 for _ in range(mbs * 120)) for _ in range(np_)]
    tag = (show << 4) | (len(p0) << 5)
    fr = struct.pack("<I", tag)[:3] + bytes([0x9d, 1, 0x2a]) + struct.pack("<HH", w, h) + p0
    fr += b"".join(struct.pack("<I", len(t))[:3] for t in tp[:-1]) + b"".join(tp)
    body = b"WEBP" + b"VP8 " + struct.pack("<I", len(fr)) + fr + (b"\0" if len(fr) & 1 else b"")
    return b"RIFF" + struct.pack("<I", len(body)) + body

def vp8_one(name, w, h, seed, **hk):
    same(name, vp8_build(w, h, seed, **hk))

# сегменти без update_data (абсолютні нулі за замовчуванням) і з update_data
for seed in range(6):
    vp8_one("VP8 сегменти без update_data seed %d" % seed, 33, 20, seed, seg=1, um=1, ud=0, simple=seed & 1, lvl=20 + seed, delta=0, q=40)
# дельти фільтра, сума виходить за 0..63 (один кламп у кінці, як у libwebp)
for seed in range(6):
    vp8_one("VP8 дельти фільтра за межами 0..63 seed %d" % seed, 40, 31, seed, seg=0, um=0, ud=0, simple=0, lvl=[0, 5, 30, 40, 63, 10][seed], delta=1, q=60)
# show_frame=0 - помилка, як у libwebp
r, _ = dump(vp8_build(16, 16, 1, show=0, seg=0, um=0, ud=0, simple=0, lvl=10, delta=0, q=30), True)
ok("VP8 show_frame=0 - помилка", isinstance(r, str), r)
# розміри 1..17 по кожній стороні (з втратами й без)
for n in range(1, 18):
    for (w, h) in ((n, 17), (17, n)):
        vp8_one("VP8 розмір %dx%d" % (w, h), w, h, n * 31 + w, seg=1, um=1, ud=1, simple=n & 1, lvl=n * 3, delta=n & 1, q=50)
        im = photo(w, h)
        same("VP8L розмір %dx%d" % (w, h), webp(im, lossless=True))
        same("VP8 (libwebp) розмір %dx%d" % (w, h), webp(im, quality=60))

# --- зіпсовані, «бомби», фазинг ---
def lossless_hdr(w, h): return b"\x2f" + struct.pack("<I", (w - 1) | ((h - 1) << 14))   # alpha=0, version=0
bomb = riff([chunk(b"VP8L", lossless_hdr(16384, 16384) + b"\0" * 64)])
sz, _ = dump(bomb); ok("VP8L 16384x16384 (268 млн пікселів) -> завелике", isinstance(sz, str) and "завелика" in sz, sz)
vp8 = b"\x10\x02\x00" + bytes([0x9d, 0x01, 0x2a]) + struct.pack("<HH", 16383, 16383) + b"\0" * 64
sz, _ = dump(riff([chunk(b"VP8 ", vp8)])); ok("VP8 16383x16383 -> завелике", isinstance(sz, str) and "завелика" in sz, sz)
sz, _ = dump(riff([chunk(b"VP8X", bytes([0, 0, 0, 0]) + (16383).to_bytes(3, "little") + (16383).to_bytes(3, "little")), vl]))
ok("VP8X: полотно 16384x16384 -> завелике", isinstance(sz, str) and "завелика" in sz, sz)
for nm, data in [("порожній RIFF", riff([])), ("лише VP8X", riff([chunk(b"VP8X", b"\0" * 10)])), ("чанк більший за файл", b"RIFF\x10\0\0\0WEBPVP8L\xff\xff\xff\x7f\x2f"),
                 ("VP8L версія 1", riff([chunk(b"VP8L", b"\x2f\x00\x00\x00\xe0")])), ("VP8 без ключового кадру", riff([chunk(b"VP8 ", b"\x11\x00\x00" + b"\0" * 20)]))]:
    sz, _ = dump(data); ok("WebP %s -> помилка без падіння" % nm, isinstance(sz, str) and sz.startswith("ERR"), sz)
seeds = [webp(f(w, h), **kw) for f, w, h, kw in [(grad, 17, 13, dict(lossless=True)), (noise, 16, 16, dict(lossless=True)), (alpha, 40, 20, dict(lossless=True)), (text, 48, 32, dict(quality=50)),
                                                  (alpha, 33, 21, dict(quality=70)), (noise, 20, 20, dict(quality=90)), (photo, 40, 40, dict(quality=30, method=6))]]
seeds.append(webp(grad(20, 20), lossless=True, icc_profile=b"p" * 30))
b = io.BytesIO(); fr[0].resize((20, 12)).save(b, "WEBP", save_all=True, append_images=[f.resize((20, 12)) for f in fr[1:]], duration=50, lossless=True); seeds.append(b.getvalue())
random.seed(5)
res = []; bad = 0; nok = 0
t0 = time.time()
for n in range(240):
    d = bytearray(random.choice(seeds)); k = random.randrange(5)
    if k == 0:
        for _ in range(random.randint(1, 6)): d[random.randrange(len(d))] = random.randrange(256)
    elif k == 1:
        for _ in range(random.randint(1, 10)): d[random.randrange(len(d))] ^= 1 << random.randrange(8)
    elif k == 2: d = d[:random.randrange(1, len(d))]
    elif k == 3:
        i = random.randrange(len(d)); d[i:i + random.randint(1, 30)] = b""
    else:
        for _ in range(random.randint(1, 4)): d[random.randrange(min(len(d), 64))] = random.choice([0, 255, 1, 127, 128, 0x2f])
    p = os.path.join(T, "fz.webp")
    with open(p, "wb") as f: f.write(bytes(d))
    try:
        r = run("dump.nx", timeout=60, IMG_FILE=p, IMG_NOPIX="1")
    except subprocess.TimeoutExpired:
        bad += 1; print("    завис", n); continue
    first = r.stdout.split("\n")[0] if r.stdout else ""
    if r.returncode != 0 or not (first.startswith("SIZE") or first.startswith("ERR")):
        bad += 1; print("    падіння", n, r.returncode, (r.stdout + r.stderr)[:150])
    elif first.startswith("SIZE"): nok += 1
ok("фазинг: 240 мутацій WebP (%d ще розбираються) - без падінь і зависань (%.0f с)" % (nok, time.time() - t0), bad == 0, bad)

# --- кодування JPEG ---
def psnr(a, b):
    st = ImageStat.Stat(ImageChops.difference(a, b)); m = sum(st.sum2) / (a.size[0] * a.size[1] * 3)
    return 99.0 if m == 0 else 10 * math.log10(255 ** 2 / m)
def flat(im):
    im = im.convert("RGBA"); bg = Image.new("RGBA", im.size, (255, 255, 255, 255)); bg.alpha_composite(im); return bg.convert("RGB")
def enc(im, q, sub=None, api=None):
    p = os.path.join(T, "e.png"); im.save(p); out = os.path.join(T, "e.jpg")
    if os.path.exists(out): os.remove(out)
    r = run("encode.nx", IMG_FILE=p, IMG_OUT=out, IMG_Q=str(q), IMG_SUB=str(sub or ""), IMG_API=api or "")
    if not os.path.exists(out): return r, b""
    with open(out, "rb") as f: return r, f.read()
smooth = photo(257, 193).filter(__import__("PIL.ImageFilter", fromlist=["x"]).GaussianBlur(2))
cases = [("гладке фото 257x193", smooth), ("текст 131x77", text(131, 77)), ("шум 40x40", noise(40, 40)), ("1x1", grad(1, 1)), ("1x17", grad(1, 17)), ("17x1", grad(17, 1)), ("9x9", grad(9, 9)), ("альфа 64x48", alpha(64, 48))]
for nm, im in cases:
    for sub, ps in ((420, 2), (444, 0)):
        for q in (50, 90):
            r, data = enc(im, q, sub)
            good = r.stdout.startswith("OK") and data[:2] == b"\xff\xd8" and data[-2:] == b"\xff\xd9"
            if not good: ok("JPEG-кодування %s %d q=%d" % (nm, sub, q), False, (r.stdout + r.stderr)[:200]); continue
            try:
                j = Image.open(io.BytesIO(data)); j.load()        # попередження = помилка (simplefilter error)
            except Exception as e:
                ok("JPEG-кодування %s %d q=%d: Pillow відкриває без попереджень" % (nm, sub, q), False, repr(e)); continue
            ref = flat(im); p1 = psnr(j.convert("RGB"), ref)
            b = io.BytesIO(); ref.save(b, "JPEG", quality=q, subsampling=ps); pj = Image.open(io.BytesIO(b.getvalue())); pj.load(); p2 = psnr(pj.convert("RGB"), ref)
            # наш розбір нашого файла: близько до Pillow (він згладжує колір, ми - найближчий сусід)
            sz, px = dump(data); mine = px is not None and sz == im.size
            d2 = argb(j.convert("RGB")); e = sum(abs(((a >> s) & 255) - ((c >> s) & 255)) for a, c in zip(px or [], d2) for s in (0, 8, 16)) / (3 * max(1, len(d2))) if mine else 999
            sub_ok = j.layer[0][1:3] == ((2, 2) if sub == 420 else (1, 1)) if hasattr(j, "layer") else True
            thr = 35.0 if (q == 90 and sub == 444 and nm.startswith("гладке")) else 0.0
            ok("JPEG-кодування %s %d q=%d: %d Б, PSNR %.1f дБ (Pillow на тому ж: %.1f), наш розбір ~ Pillow (%.1f)" % (nm, sub, q, len(data), p1, p2, e),
               j.size == im.size and sub_ok and p1 >= p2 - 1.5 and p1 >= thr and mine and e < ((14.0 if nm.startswith("шум") else 8.0) if sub == 420 else 2.5) and len(data) < len(b.getvalue()) * 1.15 + 700, (p1, p2, e, len(data), len(b.getvalue())))
r, data = enc(smooth, 90, None, "save")
ok("imageSaveJpeg(path, img, quality): файл як imageEncodeJpeg (4:2:0)", r.stdout.startswith("OK") and Image.open(io.BytesIO(data)).size == smooth.size, r.stdout + r.stderr)
j = Image.open(io.BytesIO(data)); j.load()
ok("JPEG-кодування: q=90 4:2:0 гладке фото PSNR %.1f > 35 дБ" % psnr(j.convert("RGB"), smooth), psnr(j.convert("RGB"), smooth) > 35.0)
r1, d1 = enc(smooth, 1, 420); r2, d2 = enc(smooth, 100, 444)
ok("JPEG-кодування: q=1 (%d Б) і q=100 (%d Б) - обидва валідні" % (len(d1), len(d2)), r1.stdout.startswith("OK") and r2.stdout.startswith("OK") and len(d1) < len(d2) and Image.open(io.BytesIO(d1)).size == smooth.size and Image.open(io.BytesIO(d2)).size == smooth.size)
for q, sub in [(0, 420), (101, 420), (50, 422)]:
    r, data = enc(smooth, q, sub)
    ok("JPEG-кодування: якість %d, підвибірка %d -> помилка, не файл" % (q, sub), not r.stdout.startswith("OK") and data == b"", (r.stdout + r.stderr)[:200])
# WebP -> JPEG (прев'ю скріншотів) і швидкість 2000x1500
p = os.path.join(T, "big2.png"); big.save(p); out = os.path.join(T, "big.jpg")
t0 = time.time(); r = run("encode.nx", IMG_FILE=p, IMG_OUT=out, IMG_Q="85", IMG_SUB=""); dt = time.time() - t0
j = Image.open(out); j.load()
ok("JPEG-кодування 2000x1500 q=85: %d КБ, %.1f с (разом із розбором PNG і запуском), PSNR %.1f" % (os.path.getsize(out) // 1024, dt, psnr(j.convert("RGB"), big)), r.stdout.startswith("OK 2000 1500") and dt < 15 and j.size == (2000, 1500))
import shutil; shutil.rmtree(T, ignore_errors=True)
print("WebP і кодування JPEG: %d OK, %d провалів" % (passes, fails))
sys.exit(1 if fails else 0)
