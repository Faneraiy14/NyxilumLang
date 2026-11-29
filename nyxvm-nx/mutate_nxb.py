#!/usr/bin/env python3
"""Псує .nxb для перевірки завантажувача й VM на зіпсованих файлах (H6):
   python3 mutate_nxb.py вхід.nxb вихід.nxb ЗЕРНО
Випадково: обрізання, заміна байтів, запис граничних u32 (0, -1, 2^31, великі) у
випадкові місця, вставка/видалення байтів. Детерміновано від зерна."""
import random
import struct
import sys

src, dst, seed = sys.argv[1], sys.argv[2], int(sys.argv[3])
r = random.Random(seed)
b = bytearray(open(src, 'rb').read())
for _ in range(r.randint(1, 4)):
    k = r.randint(0, 5)
    if not b:
        break
    if k == 0:
        del b[r.randint(0, len(b) - 1):]
    elif k == 1:
        for _ in range(r.randint(1, 8)):
            b[r.randrange(len(b))] = r.randrange(256)
    elif k == 2 and len(b) >= 4:
        p = r.randrange(len(b) - 3)
        v = r.choice([0, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 1, 65536, 1 << 20, r.randrange(1 << 32)])
        b[p:p + 4] = struct.pack('<I', v)
    elif k == 3:
        p = r.randrange(len(b))
        b[p:p] = bytes(r.randrange(256) for _ in range(r.randint(1, 16)))
    elif k == 4:
        p = r.randrange(len(b))
        del b[p:p + r.randint(1, 16)]
    else:
        # байт коду: випадковий опкод у ділянці коду (після заголовка)
        if len(b) > 20:
            b[r.randrange(16, min(len(b), 400))] = r.randrange(70)
open(dst, 'wb').write(bytes(b))
