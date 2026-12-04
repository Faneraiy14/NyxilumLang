#!/usr/bin/env python3
# Згенерувати nxhost-nx/fonts_data.nx: шрифти Terminus (src/NyxilumLang/Runtime/Canvas/Fonts/*.psf.gz,
# ті самі, що вшиті в C#-nx) як base64-рядки. --check - лише перевірити, що файл актуальний.
import base64, os, sys, zlib
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = ["Uni2-Terminus12x6", "Uni2-Terminus14", "Uni2-Terminus16", "Uni2-Terminus20x10",
         "Uni2-Terminus24x12", "Uni2-Terminus28x14", "Uni2-Terminus32x16",
         "Uni2-TerminusBold14", "Uni2-TerminusBold16", "Uni2-TerminusBold20x10",
         "Uni2-TerminusBold24x12", "Uni2-TerminusBold28x14", "Uni2-TerminusBold32x16"]
out = ["// Згенеровано nxhost-nx/gen_fonts.py - не редагувати.",
       "// Шрифти Terminus (OFL 1.1, src/NyxilumLang/Runtime/Canvas/Fonts/LICENSE-TerminusFont.txt) - .psf.gz",
       "// у base64: sfFontGz(i, sb) дописує в sb текст base64 шрифту i (порядок - sfFontName).",
       'import "../lib/sys/std.nx"', "",
       "func sfFontName(i: int64) -> ptr<uint8> {"]
for i, f in enumerate(FONTS):
    out.append(f"    if i == {i} {{\n        return \"{f}\"\n    }}")
out += ["    return \"\"", "}", "", "func sfFontGz(i: int64, sb: ptr<StrBuf>) {"]
for i, f in enumerate(FONTS):
    b = base64.b64encode(open(os.path.join(ROOT, "src/NyxilumLang/Runtime/Canvas/Fonts", f + ".psf.gz"), "rb").read()).decode()
    out.append(f"    if i == {i} {{")
    for k in range(0, len(b), 96):
        out.append(f'        sb.add("{b[k:k+96]}")')
    out.append("    }")
out += ["}", ""]
# TTF (Noto, OFL 1.1, LICENSE-NotoFonts.txt): сирий deflate рівня 9, base64 рядками по 4000
TTF = ["NotoSans-Regular", "NotoSans-Bold", "NotoSansMono-Regular", "NotoSansMono-Bold"]
out += ["// TTF: 0 sans, 1 sans bold, 2 mono, 3 mono bold; sfTtfZ - base64 сирого deflate, sfTtfLen - розмір .ttf",
        "func sfTtfLen(i: int64) -> int64 {"]
datas = []
for i, f in enumerate(TTF):
    d = open(os.path.join(ROOT, "src/NyxilumLang/Runtime/Canvas/Fonts", f + ".ttf"), "rb").read()
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    datas.append(base64.b64encode(c.compress(d) + c.flush()).decode())
    out.append(f"    if i == {i} {{\n        return {len(d)}\n    }}")
out += ["    return 0", "}", "", "func sfTtfZ(i: int64, sb: ptr<StrBuf>) {"]
for i, b in enumerate(datas):
    out.append(f"    if i == {i} {{")
    for k in range(0, len(b), 4000):
        out.append(f'        sb.add("{b[k:k+4000]}")')
    out.append("    }")
out += ["}", ""]
text = "\n".join(out)
path = os.path.join(ROOT, "nxhost-nx/fonts_data.nx")
if "--check" in sys.argv:
    ok = os.path.exists(path) and open(path, encoding="utf-8").read() == text
    print("fonts_data.nx актуальний" if ok else "fonts_data.nx застарів: python3 nxhost-nx/gen_fonts.py")
    sys.exit(0 if ok else 1)
open(path, "w", encoding="utf-8").write(text)
print(path, len(text))
