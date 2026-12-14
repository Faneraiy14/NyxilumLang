#!/usr/bin/env python3
# Генератор двох крихітних шрифтів-фікстур для tests/nxhost/emoji_check.sh (запуск: python3 -I gen_fonts.py ТЕКА):
#   emoji_cbdt.ttf - CBDT/CBLC (PNG 16x16) + GSUB ligature: шкіра, ZWJ, прапор (як Noto Color Emoji)
#   emoji_colr.ttf - COLR v0 + CPAL: червоний квадрат + синій квадрат у куті (як Segoe UI Emoji)
# Результат детермінований; бінарні файли лежать у репо, щоб тест не залежав від системних шрифтів.
import struct, sys, zlib, os

def be(fmt, *a): return struct.pack('>' + fmt, *a)

def png(w, h, px):  # px(x, y) -> (r, g, b, a)
    raw = b''
    for y in range(h):
        raw += b'\0' + b''.join(bytes(px(x, y)) for x in range(w))
    def ch(t, d):
        c = t + d
        return be('I', len(d)) + c + be('I', zlib.crc32(c) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', be('IIBBBBB', w, h, 8, 6, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 9)) + ch(b'IEND', b'')

def table_dir(tables):
    tags = sorted(tables)
    n = len(tags)
    out = be('IHHHH', 0x00010000, n, 0, 0, 0)
    off = 12 + 16 * n
    body = b''
    for t in tags:
        d = tables[t]
        out += t.encode() + be('III', 0, off + len(body), len(d))
        body += d + b'\0' * (-len(d) % 4)
    return out + body

def head(loc_fmt=0):
    return be('IIII HH', 0x00010000, 0x00010000, 0, 0x5F0F3CF5, 0, 1000) + b'\0' * 16 + be('hhhh', 0, -200, 1000, 800) + be('HHhhh', 0, 8, 2, loc_fmt, 0)

def hhea(nh):
    return be('Ihhh', 0x00010000, 800, -200, 0) + b'\0' * 22 + be('hH', 0, nh)

def maxp(n): return be('IH', 0x00010000, n) + b'\0' * 26

def cmap(pairs):  # {cp: gid}
    ps = sorted(pairs.items())
    sub = be('HHIII', 12, 0, 16 + 12 * len(ps), 0, len(ps)) + b''.join(be('III', c, c, g) for c, g in ps)
    return be('HH', 0, 1) + be('HHI', 3, 10, 12) + sub

def square(x0, y0, x1, y1):
    pts = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    d = be('hhhhh', 1, x0, y0, x1, y1) + be('H', 3) + be('H', 0) + bytes([1] * 4)
    px = py = 0
    xs = ys = b''
    for x, y in pts:
        xs += be('h', x - px); ys += be('h', y - py); px, py = x, y
    return d + xs + ys

def loca_glyf(glyphs):
    loca = b''; glyf = b''
    for g in glyphs:
        loca += be('H', len(glyf) // 2)
        glyf += g + b'\0' * (len(g) % 2)
    loca += be('H', len(glyf) // 2)
    return loca, glyf

def cbdt_font():
    # gid: 0 .notdef, 1 red(1F600), 2 blue(1F44D), 3 skin(1F3FD), 4 RI-U, 5 RI-A, 6 flag UA, 7 blue+skin, 8 family(ZWJ-ліг.), 9 ZWJ
    def solid(c): return png(16, 16, lambda x, y: c)
    bm = {
        1: solid((255, 0, 0, 255)), 2: solid((0, 0, 255, 255)), 3: solid((200, 160, 100, 255)),
        4: solid((0, 0, 0, 255)), 5: solid((0, 0, 0, 255)),
        6: png(16, 16, lambda x, y: (0, 87, 183, 255) if y < 8 else (255, 215, 0, 255)),
        7: solid((140, 90, 40, 255)), 8: solid((0, 200, 0, 255)),
    }
    cbdt = be('HH', 3, 0); offs = [0]; data = b''
    for g in range(1, 10):
        if g in bm:
            data += bytes([16, 16, 0, 14, 16]) + be('I', len(bm[g])) + bm[g]
        offs.append(len(data))
    cbdt += data
    n = 9
    idx = be('HHI', 1, 17, 4) + b''.join(be('I', o) for o in offs)
    arr = be('HHI', 1, n, 8)
    size = be('IIII', 56, len(arr) + len(idx), 1, 0) + b'\0' * 24 + be('HHBBBb', 1, n, 16, 16, 32, 1)
    cblc = be('HHI', 3, 0, 1) + size + arr + idx
    cps = {0x1F600: 1, 0x1F44D: 2, 0x1F3FD: 3, 0x1F1FA: 4, 0x1F1E6: 5, 0x200D: 9}
    # GSUB: ccmp -> lookup 0 (ligature)
    sets = {  # перший гліф -> [(лігатура, [решта компонентів])]
        1: [(8, [9, 2])], 2: [(7, [3])], 4: [(6, [5])]}
    cov = sorted(sets)
    lig = b''
    set_tabs = []
    for g in cov:
        ls = [be('HH', lg, 1 + len(c)) + b''.join(be('H', x) for x in c) for lg, c in sets[g]]
        t = be('H', len(ls)); o = 2 + 2 * len(ls)
        for l in ls: t += be('H', o); o += len(l)
        set_tabs.append(t + b''.join(ls))
    sub = be('HHH', 1, 0, len(cov))  # coverage offset patched below
    hdr_len = 6 + 2 * len(cov)
    pos = hdr_len; offs2 = []
    for t in set_tabs: offs2.append(pos); pos += len(t)
    covt = be('HH', 1, len(cov)) + b''.join(be('H', g) for g in cov)
    sub = be('HHH', 1, pos, len(cov)) + b''.join(be('H', o) for o in offs2) + b''.join(set_tabs) + covt
    lookup = be('HHHH', 4, 0, 1, 8) + sub
    ll = be('HH', 1, 4) + lookup
    ft = be('HHH', 0, 1, 0)
    fl = be('H', 1) + b'ccmp' + be('H', 8) + ft
    sl = be('H', 0)
    gsub = be('IHHH', 0x00010000, 10, 10 + len(sl), 10 + len(sl) + len(fl)) + sl + fl + ll
    glyphs = [b''] * 10
    loca, glyf = loca_glyf(glyphs)
    hm = b''.join(be('Hh', 1000, 0) for _ in range(10))
    return table_dir({'head': head(), 'hhea': hhea(10), 'maxp': maxp(10), 'hmtx': hm, 'cmap': cmap(cps),
                      'loca': loca, 'glyf': glyf, 'CBLC': cblc, 'CBDT': cbdt, 'GSUB': gsub})

def colr_font():
    # gid: 0 .notdef, 1 великий квадрат, 2 малий квадрат (правий нижній кут), 3 база (1F600)
    glyphs = [b'', square(0, 0, 800, 800), square(400, 0, 800, 400), b'']
    loca, glyf = loca_glyf(glyphs)
    colr = be('HHIIH', 0, 1, 14, 20, 2) + be('HHH', 3, 0, 2) + be('HH', 1, 0) + be('HH', 2, 1)
    cpal = be('HHHHIH', 0, 2, 1, 2, 14, 0) + bytes([0, 0, 255, 255]) + bytes([255, 0, 0, 255])
    hm = b''.join(be('Hh', 1000, 0) for _ in range(4))
    return table_dir({'head': head(), 'hhea': hhea(4), 'maxp': maxp(4), 'hmtx': hm, 'cmap': cmap({0x1F600: 3}),
                      'loca': loca, 'glyf': glyf, 'COLR': colr, 'CPAL': cpal})

out = sys.argv[1]
open(os.path.join(out, 'emoji_cbdt.ttf'), 'wb').write(cbdt_font())
open(os.path.join(out, 'emoji_colr.ttf'), 'wb').write(colr_font())
