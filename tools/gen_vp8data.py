#!/usr/bin/env python3
"""tools/gen_vp8data.py rfc6386.txt > lib/sys/vp8data.nx - таблиці VP8 (RFC 6386) для lib/sys/webp.nx.
Береться з тексту специфікації (розділ 20: vp8_prob_data.h, modemv_data.h, dequant_data.h)."""
import re, sys
t = open(sys.argv[1], encoding="utf-8").read()
t = "\n".join(l for l in t.split("\n") if not re.match(r"^(Bankoski, et al\.|RFC 6386 )", l) and "\f" not in l)

def arr(name, start=0):
    i = t.index(name, start)
    i = t.index("=", i)
    j = t.index("};", i)
    body = re.sub(r"/\*.*?\*/", "", t[i:j], flags=re.S)
    return [int(x) for x in re.findall(r"-?\d+", body)]

sec = t.rindex("20.18.  vp8_prob_data.h")
upd = arr("k_coeff_entropy_update_probs[BLOCK_TYPES]", sec)
dflt = arr("k_default_coeff_probs [BLOCK_TYPES]", sec)
sec2 = t.rindex("20.13.  modemv_data.h")
bm = arr("kf_b_mode_probs[10][10][9]", sec2)
sec3 = t.rindex("20.3.  dequant_data.h")
dcq = arr("dc_q_lookup[128]", sec3)
acq = arr("ac_q_lookup[128]", sec3)
assert len(upd) == 1056 and len(dflt) == 1056 and len(bm) == 900 and len(dcq) == 128 and len(acq) == 128, (len(upd), len(dflt), len(bm), len(dcq), len(acq))

def h8(a): return "".join("%02x" % v for v in a)
def h16(a): return "".join("%04x" % v for v in a)
def chunks(s, n=120):
    return [s[i:i + n] for i in range(0, len(s), n)]

out = ["// згенеровано tools/gen_vp8data.py з RFC 6386 (розділ 20) - не редагувати.",
       "// Таблиці VP8: ймовірності коефіцієнтів (типово й оновлення), ймовірності підблоків ключового кадру, квантування.",
       "// Кожна таблиця - рядок з шістнадцяткових цифр, розкладається при першому використанні."]
# кожна таблиця - функція _v8HexNAME(k), що повертає k-й шматок рядка, і _v8NpNAME() - кількість шматків
for name, data, wide in [("Coef", dflt, 0), ("Upd", upd, 0), ("BMode", bm, 0), ("Dcq", dcq, 1), ("Acq", acq, 1)]:
    s = (h16 if wide else h8)(data)
    parts = chunks(s, 240)
    out.append("")
    out.append("// %s: %d значень" % (name, len(data)))
    out.append("func _v8Hex%s(k: int64) -> ptr<uint8> {" % name)
    for k, p in enumerate(parts):
        out.append("    if k == %d {" % k)
        out.append("        return \"%s\"" % p)
        out.append("    }")
    out.append("    return \"\"")
    out.append("}")
    out.append("")
    out.append("func _v8Np%s() -> int64 {" % name)
    out.append("    return %d" % len(parts))
    out.append("}")
print("\n".join(out))
