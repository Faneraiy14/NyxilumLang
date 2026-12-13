#!/usr/bin/env python3
# tar_cross.sh: зловмисні й зіпсовані архіви для tarExtract/tarEntries. Запуск:
#   python3 -I tar_gen.py ТЕКА_АРХІВІВ ШЛЯХ_ПОЗА_ТЕКОЮ_ПРИЗНАЧЕННЯ
# Пише ТЕКА/<випадок>.tar[.gz] і ТЕКА/cases.txt: "випадок<TAB>ключове слово помилки<TAB>ліміт байтів (0 - типовий)<TAB>прапорець (nocs - C#-nx може не відхиляти; any - будь-яка помилка, виводи не порівнюються)".
# Другий аргумент - абсолютний шлях, який архіви намагаються створити (не має з'явитись).
import gzip, io, os, struct, sys

out, victim = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)


def octf(v, n):
    return ("%0*o" % (n - 1, v)).encode() + b"\0"


def header(name, size=0, typ=b"0", link=b"", mode=0o644, prefix=b"", magic=b"ustar\0", sizefield=None, fix=True):
    h = bytearray(512)
    nb = name if isinstance(name, bytes) else name.encode()
    h[0:len(nb[:100])] = nb[:100]
    h[100:108] = octf(mode, 8)
    h[108:116] = octf(0, 8)
    h[116:124] = octf(0, 8)
    h[124:136] = sizefield if sizefield is not None else octf(size, 12)
    h[136:148] = octf(0, 12)
    h[148:156] = b" " * 8
    h[156:157] = typ
    lb = link if isinstance(link, bytes) else link.encode()
    h[157:157 + len(lb[:100])] = lb[:100]
    h[257:263] = magic
    h[263:265] = b"00"
    h[345:345 + len(prefix)] = prefix
    if fix:
        h[148:156] = ("%06o" % sum(h)).encode() + b"\0 "
    return bytes(h)


def pad(b):
    return b + b"\0" * (-len(b) % 512)


def entry(name, data=b"", **kw):
    return header(name, len(data), **kw) + pad(data)


END = b"\0" * 1024


def pax(rec):
    body = b""
    for k, v in rec.items():
        r = b" %s=%s\n" % (k.encode(), v if isinstance(v, bytes) else v.encode())
        n = len(r) + 1
        while len(str(n)) + len(r) != n:
            n = len(str(n)) + len(r)
        body += str(n).encode() + r
    return body


cases = []


def put(case, blob, keyword, limit=0, gz=True, flag=""):
    fn = case + (".tar.gz" if gz else ".tar")
    if gz:
        blob = gzip.compress(blob, 6, mtime=0)
    open(os.path.join(out, fn), "wb").write(blob)
    cases.append((fn, keyword, limit, flag))


PATH = "підозрілий шлях"
LINK = "символічне посилання"
THRU = "проходить крізь"
V = victim.encode()

put("dotdot", entry("ok.txt", b"ok") + entry("../evil.txt", b"x") + END, PATH)
put("dotdot_deep", entry("a/b/../../../evil.txt", b"x") + END, PATH)
put("dotdot_dir", header("../evildir/", typ=b"5") + END, PATH)
put("absolute", entry(V + b"/evil.txt", b"x") + END, PATH)
put("absolute_slash", entry("/evil_abs.txt", b"x") + END, PATH)
put("drive", entry("C:/evil.txt", b"x") + END, PATH)
put("drive_rel", entry("c:evil.txt", b"x") + END, PATH)
put("backslash", entry("a\\..\\..\\evil.txt", b"x") + END, PATH)
put("nul_in_pax", entry("p", pax({"path": b"a\0b"}), typ=b"x") + entry("x", b"x") + END, "нуль-байт")
put("pax_dotdot", entry("p", pax({"path": "../../evil_pax.txt"}), typ=b"x") + entry("x", b"x") + END, PATH)
put("gnu_longname_dotdot", entry("././@LongLink", b"../" * 40 + b"evil_long.txt\0", typ=b"L") + entry("x", b"x") + END, PATH)
put("prefix_dotdot", entry("evil.txt", b"x", prefix=b"../..") + END, PATH)
put("link_abs", header("a", typ=b"2", link=V) + entry("a/passwd", b"root::0:0") + END, LINK)
put("link_rel_out", header("a", typ=b"2", link="../..") + entry("a/passwd", b"root::0:0") + END, LINK)
put("link_rel_out2", header("d/l", typ=b"5") + header("d/l", typ=b"2", link="../../x") + END, LINK)
put("link_dotdot_after_name", header("a", typ=b"2", link="sub/../..") + END, LINK)
put("link_empty_target", header("a", typ=b"2", link="") + END, LINK)
# посилання на "." дозволене, але крізь нього не пишемо
put("file_through_link", header("a", typ=b"2", link=".") + entry("a/b/x.txt", b"x") + END, THRU)
put("link_through_link", header("a", typ=b"2", link=".") + header("a/l", typ=b"2", link="x") + END, THRU)
put("dir_through_link", header("a", typ=b"2", link=".") + header("a/sub/", typ=b"5") + END, THRU)
put("hard_abs", entry("f", b"data") + header("h", typ=b"1", link=V + b"/f") + END, PATH)
put("hard_dotdot", header("h", typ=b"1", link="../f") + END, PATH)
put("hard_missing", header("h", typ=b"1", link="nema") + END, "не є розпакованим")
put("hard_to_symlink", header("s", typ=b"2", link=".") + header("h", typ=b"1", link="s") + END, "не є розпакованим")
put("file_over_dir", header("d/", typ=b"5") + entry("d", b"x") + END, "тека")
put("empty_name", entry(".", b"x", typ=b"0") + END, "порожнє ім'я")
# бомби
put("bomb_limit", entry("big.bin", b"\0" * (6 * 1024 * 1024)) + END, "ліміт", limit=1000000)
put("bomb_many_small", b"".join(entry("f%d" % i, b"x" * 100) for i in range(40)) + END, "ліміт", limit=3000)
put("bomb_empty_headers", b"".join(header("g%d" % i, typ=b"g") for i in range(500)) + END, "ліміт", limit=100000)
put("bomb_header_size", header("big", 1 << 40) + b"\0" * 512, "ліміт")
put("bomb_meta_size", header("././@LongLink", 5 * 1024 * 1024, typ=b"L") + b"\0" * 512, "завеликий")
put("bomb_entries", b"".join(header("p%d" % i, typ=b"6") for i in range(200001)) + END, "забагато записів")
# розміри
put("size_base256_overflow", header("f", sizefield=b"\x80" + b"\xff" * 11) + END, "розмір")
put("size_base256_negative", header("f", sizefield=b"\xff" + b"\xff" * 11) + END, "розмір")
put("size_garbage", header("f", sizefield=b"12x45670000\0") + END, "розмір")
put("pax_size_garbage", entry("p", pax({"size": "99z"}), typ=b"x") + entry("f", b"") + END, "розмір")
put("pax_bad_record", entry("p", b"99 path=a\n", typ=b"x") + entry("f", b"") + END, "pax")
# зіпсоване
bad = bytearray(entry("f.txt", b"hello") + END)
bad[0] ^= 0x55
put("bad_checksum", bytes(bad), "контрольна сума")
good = entry("f.txt", b"hello" * 1000) + entry("g.txt", b"world" * 1000) + END
put("truncated_tar_in_data", good[:512 + 2000], "обрізано")
put("truncated_tar_in_header", good[:512 * 12 + 100], "обрізано")
put("no_end_blocks", entry("f.txt", b"hello"), "обрізано")
put("one_zero_block", entry("f.txt", b"hello") + b"\0" * 512, "обрізано")
gzfull = gzip.compress(good + b"\0" * 20000, 6, mtime=0)
open(os.path.join(out, "truncated_gz.tar.gz"), "wb").write(gzfull[:len(gzfull) // 2])
cases.append(("truncated_gz.tar.gz", "обрізано", 0, ""))
import random
rnd = random.Random(5)
words = [b"func", b"var", b"return", b"if", b"while", b"nyx"]
body = b" ".join(rnd.choice(words) for _ in range(100000))
tarbig = entry("big.txt", body) + entry("g.txt", b"tail") + END + b"\0" * 10240
g6 = gzip.compress(tarbig, 6, mtime=0)
g0 = gzip.compress(tarbig, 0, mtime=0)


def flip(data, pos, n=1):
    x = bytearray(data)
    for i in range(n):
        x[pos + i] ^= 0xA5
    return bytes(x)


def putgz(case, raw, keyword, flag=""):
    open(os.path.join(out, case + ".tar.gz"), "wb").write(raw)
    cases.append((case + ".tar.gz", keyword, 0, flag))


putgz("gz_crc_flipped", flip(g6, len(g6) - 8), "пошкоджені дані gzip")
putgz("gz_isize_flipped", flip(g6, len(g6) - 2), "пошкоджені дані gzip")
putgz("gz_stored_body_flipped", flip(g0, 20000), "пошкоджені дані gzip")
# .NET GZipStream не помічає відсутній хвіст gzip (nocs: cs не зобов'язаний відхиляти)
putgz("gz_trailer_missing", g6[:-8], "обрізано", "nocs")
# зіпсований deflate: zlib і наш inflate по-різному ловлять, але помилка (будь-яка) має бути
putgz("gz_deflate_flipped", flip(g6, len(g6) // 2, 20), ".", "any")
open(os.path.join(out, "garbage.tar"), "wb").write(os.urandom(5000))
cases.append(("garbage.tar", "контрольна сума", 0, ""))
open(os.path.join(out, "empty.tar"), "wb").write(b"")
cases.append(("empty.tar", "обрізано", 0, ""))
open(os.path.join(out, "tiny.tar"), "wb").write(b"abc")
cases.append(("tiny.tar", "обрізано", 0, ""))

# pre.tar: не в cases.txt - tar_cross.sh кладе в теку призначення посилання "a" назовні й розпаковує його
open(os.path.join(out, "pre.tar"), "wb").write(entry("a/passwd", b"pwned") + header("a/d/", typ=b"5") + END)

with open(os.path.join(out, "cases.txt"), "w") as f:
    for c in cases:
        f.write("%s\t%s\t%d\t%s\n" % c)
