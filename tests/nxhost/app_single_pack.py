#!/usr/bin/env python3
# tests/nxhost/app_single_pack.py - незалежний пакувальник «програми одним файлом» (еталон формату з
# nxhost-nx/apppkg.nx) для app_single_check.sh:  OUT NX MAIN.nxb [ім'я=файл | ім'я/ (тека)]...
# Ключі для зіпсованих варіантів: --bad-hash, --bad-len, --name0=ІМ'Я (ім'я головного файлу як є).
import hashlib, struct, sys
args = sys.argv[1:]
flags = [a for a in args if a.startswith("--")]
args = [a for a in args if not a.startswith("--")]
out, nx, main = args[0], args[1], args[2]
name0 = "app.nxb"
for f in flags:
    if f.startswith("--name0="):
        name0 = f[8:]
def ent_file(name, data):
    n = name.encode()
    return bytes([1]) + struct.pack("<H", len(n)) + n + struct.pack("<Q", len(data)) + data
def ent_dir(name):
    n = name.encode()
    return bytes([2]) + struct.pack("<H", len(n)) + n
p = ent_file(name0, open(main, "rb").read())
for e in args[3:]:
    if e.endswith("/"):
        p += ent_dir(e[:-1])
    else:
        k, v = e.split("=", 1)
        p += ent_file(k, open(v, "rb").read())
p += bytes([0])
h = hashlib.sha256(p).digest()
if "--bad-hash" in flags:
    p = p[:-2] + bytes([p[-2] ^ 1]) + p[-1:]
ln = len(p)
if "--bad-len" in flags:
    ln = 1 << 40
with open(out, "wb") as f:
    f.write(open(nx, "rb").read() + p + h + struct.pack("<Q", ln) + b"NXAPPK01")
