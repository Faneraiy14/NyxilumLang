#!/usr/bin/env python3
"""tests/image/ttf_test.py NXC - системні lib/sys/ttf.nx і lib/sys/pngenc.nx.
Текст звіряється з Pillow (FreeType): Pillow малює в 8 разів більшим (там хінтинг непомітний) і зменшує; ширина - та сама.
PNG: Pillow читає піксель у піксель. Зіпсовані шрифти: мутації байтів і обрізання - без падінь і зависань.
Запуск: python3 tests/image/ttf_test.py шлях/до/nxc"""
import os, random, struct, subprocess, sys, tempfile
from PIL import Image, ImageChops, ImageDraw, ImageFont, ImageStat, features
NXC = os.path.abspath(sys.argv[1]); HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(os.path.dirname(HERE))
T = tempfile.mkdtemp(prefix="nxttf-", dir=os.environ.get("TMPDIR"))
FONT = os.path.join(ROOT, "src/NyxilumLang/Runtime/Canvas/Fonts/NotoSans-Regular.ttf")
passes = fails = 0; RAQM = features.check("raqm")
Image.MAX_IMAGE_PIXELS = None
def ok(name, cond, info=""):
    global passes, fails
    if cond: passes += 1; print("  OK    " + name)
    else: fails += 1; print("  ПРОВАЛ " + name + "  " + str(info)[:300])

def native(tool):
    return lambda *a, timeout=60: subprocess.run([os.path.join(T, tool)] + [str(x) for x in a], capture_output=True, text=True, timeout=timeout)
for tool in ("ttf_tool", "png_tool"):
    r = subprocess.run([NXC, os.path.join(HERE, tool + ".nx"), "-o", os.path.join(T, tool), "--elf", "--safe",
                        "--prelude", os.path.join(ROOT, "selfhost/prelude/X64Prelude.nx"), "--lib", os.path.join(ROOT, "lib")],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout + r.stderr); print("ttf: 0 добре, 1 погано"); sys.exit(1)
_ttf, png = native("ttf_tool"), native("png_tool")
def ttf(font, size, out, s, *a, **kw):
    """розмір, x і y програма бере в сотих частках пікселя"""
    if a: a = (a[0], a[1], int(a[2] * 100), int(a[3] * 100))
    return _ttf(font, int(size * 100), out, s, *a, **kw)

def ref(font, size, s, w, h, x, y):
    """еталон: FreeType у k разів більшим (хінтинг і округлення кроку зникають), HarfBuzz - кернінг, якщо він є в Pillow"""
    k = max(8, 960 // size); big = Image.new("L", (w * k, h * k), 0)
    f = ImageFont.truetype(font, size * k, layout_engine=ImageFont.Layout.RAQM if RAQM else ImageFont.Layout.BASIC)
    kw = {"features": ["-liga"] + (["-kern"] if "Noto" in font else [])} if RAQM else {}   # у NotoSans кернінг лише в GPOS
    ImageDraw.Draw(big).text((x * k, y * k), s, fill=255, font=f, anchor="ls", **kw)
    return big.resize((w, h), Image.BOX), f.getlength(s, **kw) / k

skipped = 0
def text(name, font, size, s, limit=0.05, worst=255):
    global skipped
    if not os.path.exists(font) or not RAQM and "Noto" not in font: skipped += 1; print("  ПРОПУЩЕНО " + name); return
    w, h = int(size * len(s) * 0.9) + 20, size * 2
    out = os.path.join(T, "t.png")
    r = ttf(font, size, out, s, w, h, 5, int(size * 1.4))
    if r.returncode != 0: return ok(name, False, (r.returncode, r.stdout, r.stderr))
    exp, width = ref(font, size, s, w, h, 5, int(size * 1.4))
    got = Image.open(out).convert("L")
    d = ImageChops.difference(got, exp); ink = ImageStat.Stat(exp).sum[0]; off = ImageStat.Stat(d).sum[0]
    ok(name, ink > 0 and off / ink < limit and d.getextrema()[1] <= worst and abs(float(r.stdout) - width) < max(1.0, width * 0.01),
       "різниця %.3f, найбільша %s, ширина %s / %.2f" % (off / max(ink, 1), d.getextrema(), r.stdout.strip(), width))

D = "/usr/share/fonts/truetype/dejavu/"
for size in (12, 20, 48, 120): text("NotoSans %d" % size, FONT, size, "Привіт, Їжак! Ґава &@8")
text("NotoSans: складені гліфи", FONT, 40, "ÀÉîõüçŻŘ йїё")
text("DejaVu з кернінгом", D + "DejaVuSans.ttf", 40, "AVAToWaTeLTYo")
text("DejaVuSans-Bold", D + "DejaVuSans-Bold.ttf", 32, "Острів і Рама")
text("DejaVuSansMono", D + "DejaVuSansMono.ttf", 24, "if x == 5 { print(x) }")

text("великий розмір: криві без граней", FONT, 2400, "O@", 0.002, worst=48)
# по одному гліфу: зсунутий чи зниклий знак не сховається за рештою рядка
for c in "їґЇÅộ½ﬃỗ": text("гліф " + c, FONT, 60, c, 0.03)
for c in "їґÅ½@Щ": text("DejaVu, гліф " + c, D + "DejaVuSans.ttf", 60, c, 0.03)

two = ttf(FONT, 20, "-", "ab\nabcd").stdout; ok("«\\n»: ширина найдовшого рядка", two == ttf(FONT, 20, "-", "abcd").stdout, two)
ok("порожній рядок", ttf(FONT, 20, "-", "").stdout.strip() in ("0", "0.0"))
for name, a in (("текст за краями", (30, 10, -40, 5)), ("текст далеко", (30, 10, 1e18, -1e18)), ("1x1", (1, 1, 0, 1))):
    ok(name, ttf(FONT, 60, "-", "Щось довге", *a).returncode == 0)
ok("розмір 0 і від'ємний", all(ttf(FONT, z, "-", "а", 9, 9, 1, 8).returncode == 0 for z in (0, -5)))

rnd = random.Random(26); bad = []; p = os.path.join(T, "m.ttf")
for fz in [f for f in (FONT, D + "DejaVuSans.ttf") if os.path.exists(f)]:
  data = open(fz, "rb").read()
  tabs = {data[12 + i * 16:16 + i * 16].decode(): struct.unpack(">II", data[20 + i * 16:28 + i * 16]) for i in range(struct.unpack(">H", data[4:6])[0])}
  for i in range(300):
      b = bytearray(data)
      if i % 10 == 0: b = b[:rnd.randrange(len(b))]
      else:
          off, ln = tabs[rnd.choice(["head", "hhea", "maxp", "cmap", "loca", "glyf", "hmtx"] + (["kern"] if "kern" in tabs else []))] if i % 10 != 1 else (0, 300)
          for _ in range(rnd.choice([1, 3, 20, 400])): b[off + rnd.randrange(min(ln, len(b) - off))] = rnd.choice([0, 1, 127, 128, 255, rnd.randrange(256)])
      open(p, "wb").write(b)
      try: c = ttf(p, 30, "-", "Привіт Їжак ÀÉ", 300, 60, 5, 40, timeout=20).returncode
      except subprocess.TimeoutExpired: c = "зависло"
      if c not in (0, 2): bad.append((os.path.basename(fz), i, c)); open(os.path.join(T, "bad%d.ttf" % i), "wb").write(b)
ok("по 300 зіпсованих шрифтів", not bad, bad)

def font(glyphs, cmap=None, upem=1000, **over):
    """мінімальний TrueType: гліф 0 - для «A»; over - підмінені таблиці"""
    loca, glyf = [0], b""
    for g in glyphs: glyf += g + b"\0" * (-len(g) % 4); loca.append(len(glyf))
    n = len(glyphs)
    t = {"head": struct.pack(">18xH30xhh", upem, 1, 0), "hhea": struct.pack(">4xhhh24xH", 800, -200, 0, 1),
         "maxp": struct.pack(">IH", 0x10000, n), "hmtx": struct.pack(">Hh", 500, 0) + b"\0\0" * (n - 1),
         "cmap": struct.pack(">HHHHI", 0, 1, 3, 10, 12) + (cmap or struct.pack(">HHIIIIII", 12, 0, 28, 0, 1, 65, 65, 0)),
         "loca": struct.pack(">%dI" % len(loca), *loca), "glyf": glyf}
    t.update(over); out = struct.pack(">IHHHH", 0x10000, len(t), 0, 0, 0); body = b""
    for k, v in t.items(): out += k.encode() + struct.pack(">III", 0, 12 + 16 * len(t) + len(body), len(v)); body += v + b"\0" * (-len(v) % 4)
    return out + body
def simple(pts, ends=None):
    """простий гліф з точок на кривій, координати по 2 байти"""
    ends = ends or [len(pts) - 1]; b = struct.pack(">hhhhh", len(ends), 0, 0, 1000, 1000) + struct.pack(">%dH" % len(ends), *ends) + b"\0\0" + b"\1" * len(pts)
    for k in (0, 1): b += b"".join(struct.pack(">h", q[k] - (pts[m - 1][k] if m else 0)) for m, q in enumerate(pts))
    return b
def comp(parts):
    return struct.pack(">hhhhh", -1, 0, 0, 1000, 1000) + b"".join(struct.pack(">HHhh", 3 | (32 if m < len(parts) - 1 else 0), g, 0, 0) for m, g in enumerate(parts))
box = simple([(0, 0), (0, 700), (700, 700), (700, 0)])
def hostile(name, data, want=(0, 2), size=500, ink=None):
    """ink - чи має щось намалюватись (інакше тест міг би пройти, не дійшовши до контуру)"""
    open(p, "wb").write(data); out = os.path.join(T, "h.png"); drawn = None
    if os.path.exists(out): os.remove(out)
    try: c = ttf(p, size, out, "AAA", 1600, 900, 5, 700, timeout=8).returncode
    except subprocess.TimeoutExpired: c = "зависло"
    if os.path.exists(out): drawn = Image.open(out).convert("L").getextrema()[1] > 0
    ok("ворожий: " + name, c in want and (ink is None or drawn == ink), (c, drawn))
hostile("звичайний квадрат", font([box]), (0,), ink=True)
hostile("пилка на 19999 точок", font([simple([(20000 - k, (k & 1) * 1500 - 300) for k in range(19999)])]), size=1000, ink=True)
hostile("пилка впоперек", font([simple([((k & 1) * 1500, k // 14) for k in range(19999)])]), size=1000, ink=True)
hostile("складений з циклом", font([comp([0, 0, 0, 0])]))
hostile("складені: 60 частин у 5 рівнів", font([comp([k + 1] * 60) for k in range(5)] + [box]))
hostile("складений з двох квадратів", font([comp([1, 1]), box]), (0,), ink=True)
bad_lsb = font([box], hmtx=struct.pack(">Hh", 500, 100)); hostile("lsb не дорівнює xMin", bad_lsb, (0,), ink=True)
open(p, "wb").write(bad_lsb); ttf(p, 100, os.path.join(T, "l.png"), "A", 200, 120, 5, 100)
ok("зсув за hmtx: лівий край 5 + 10", Image.open(os.path.join(T, "l.png")).convert("L").getbbox()[0] == 15)
hostile("кінці контурів спадають", font([simple([(0, 0), (9, 900), (900, 0), (5, 5)], [3, 1])]))
hostile("upem 0", font([box], upem=0)); hostile("upem 1", font([box], upem=1), ink=True)
hostile("cmap 12: мільярд груп", font([box], struct.pack(">HHIII", 12, 0, 28, 0, 1 << 30)))
hostile("cmap 4: rangeOffset за файлом", font([box], struct.pack(">HHHHHHHHHHHH", 4, 32, 0, 2, 0, 0, 0, 0xFFFF, 0, 0, 0, 0xFFFE)))
hostile("kern: довжина 0", font([box], kern=struct.pack(">HHHHHHHHH", 0, 9, 0, 0, 0, 5, 0, 0, 0)))
hostile("kern: пар більше, ніж файлу", font([box], kern=struct.pack(">HHHHHHHHH", 0, 1, 0, 14, 1, 65535, 0, 0, 0)))
hostile("порожній файл", b"", (2,)); hostile("11 байтів", b"\0\1\0\0\0\7\0\0\0\0\0", (2,))

def pngcase(name, im):
    im = im.convert("RGBA"); raw = os.path.join(T, "p.raw"); out = os.path.join(T, "p.png")
    r_, g, b, a = im.split(); open(raw, "wb").write(Image.merge("RGBA", (b, g, r_, a)).tobytes())
    r = png(raw, im.width, im.height, out); back = Image.open(out); back.load()
    want = "RGB" if a.getextrema() == (255, 255) else "RGBA"
    ref_ = os.path.join(T, "ref.png"); im.convert(want).save(ref_)
    ok(name, r.returncode == 0 and back.mode == want and back.convert("RGBA").tobytes() == im.tobytes(), (r, back.mode))
    ok(name + ": розмір як у Pillow", os.path.getsize(out) <= os.path.getsize(ref_) * 1.1 + 50, (os.path.getsize(out), os.path.getsize(ref_)))
pngcase("PNG 1x1", Image.new("RGBA", (1, 1), (1, 2, 3, 4)))
pngcase("PNG градієнт", Image.merge("RGB", [Image.linear_gradient("L"), Image.radial_gradient("L"), Image.linear_gradient("L").rotate(90)]))
pngcase("PNG шум з альфою", Image.frombytes("RGBA", (97, 61), rnd.randbytes(97 * 61 * 4)))
pngcase("PNG велика", Image.effect_mandelbrot((1500, 900), (-2, -1, 1, 1), 60))
pngcase("PNG однотонна", Image.new("RGB", (640, 480), (20, 200, 90)))
ok("PNG неправильний розмір", png(os.path.join(T, "p.raw"), 0, 5, os.path.join(T, "z.png")).returncode == 1)
print("ttf: %d добре, %d погано, %d пропущено (нема DejaVu чи raqm)" % (passes, fails, skipped)); sys.exit(1 if fails else 0)
