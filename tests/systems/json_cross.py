#!/usr/bin/env python3
# Перехресна перевірка sys/json (системний режим) проти toJson(fromJson(...)) динамічної мови (C#-VM).
#   json_cross.py gen  cases.txt kinds.txt [seed]  - тексти JSON (по одному в рядку) і їхні класи
#   json_cross.py cmp  kinds.txt ours.txt cs.txt   - порівняти вивід двох реалізацій
#   json_cross.py hash < cs.txt > cs.sha           - стиснути вивід C# до хешів рядків (H8: золото
#                                                    tests/golden/json_cross/ - 100 КБ замість 13 МБ);
#                                                    cmp розпізнає такий файл за першим рядком "#sha1"
# Класи: ok - правильний JSON (запис має збігтися побайтово); bad - неправильний (наш розбір мусить
# відхилити; C# поблажливий і часто приймає - лише рахуємо); fuzz - зіпсований правильний текст
# (якщо наш розбір прийняв - C# мусить дати те саме).
# Відома різниця запису: керівні символи U+0000-U+001F (крім \n \r \t) ми пишемо як \b \f \u00XX,
# C# - сирими; такі рядки порівнюються після заміни наших послідовностей на сирі символи.
import hashlib
import random
import re
import sys

HAND_OK = [
    '0', '-0', '1', '-1', '0.5', '-0.0', '1e0', '1E2', '1e+2', '1e-2', '123.456', '0.1', '0.30000000000000004',
    '1e14', '1e15', '1e16', '1e17', '1e21', '0.001', '0.0001', '0.00001', '1.5e300', '1e308', '1e309', '-1e400',
    '5e-324', '2e-324', '3e-324', '1e-400', '4.9406564584124654e-324', '2.2250738585072014e-308',
    '2.2250738585072011e-308', '1.7976931348623157e308', '1.7976931348623158e308', '9007199254740993',
    '9007199254740992', '18446744073709551616', '123456789012345678901234567890', '0.000000000000000000000000000001',
    '100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000',
    '3.141592653589793238462643383279502884197169399375105820974944592307816406286',
    '0.1000000000000000055511151231257827021181583404541015625',
    '0.1000000000000000055511151231257827021181583404541015624', '2.5', '1.25e-1', '7e22', '7e23', '1e23',
    '8.98846567431158e307', '4503599627370497.5', '4503599627370496.5',
    'true', 'false', 'null', ' true ', '\t null', '[]', '{}', ' [ ] ', ' { } ', '[[[]]]', '[{}]', '[1,2,3]',
    '[ 1 , 2 , 3 ]', '{"a":1}', '{"a":1,"b":[true,false,null],"c":{"d":"e"}}', '{"a":1,"a":2}',
    '{"a":1,"b":2,"a":3}', '{"":""}', '""', '"abc"', '"привіт, світ"', '"😀"', '"\\u0041"', '"\\u00e9"',
    '"\\u0454\\u0432\\u0440\\u043e"', '"\\ud83d\\ude00"', '"\\uD83D\\uDE00"', '"\\ud800"', '"\\udc00"',
    '"\\ud800\\ud800"', '"\\ud83d\\ud83d\\ude00"', '"\\ud800x"', '"\\ude00\\ud83d"', '"\\"\\\\\\/"',
    '"\\n\\r\\t"', '"a\\/b"', '"tab\\there"', '"\\u000a"', '"\\u0022"', '"\\u005c"', '"\\uffff"', '"\\uFEFF"',
    '{"ключ":"значення","😀":[1,"два",{"три":3.0}]}', '[0.1,0.2,0.30000000000000004,1e-7,123e45]',
    '{"k0":0,"k1":1,"k2":2,"k3":3,"k4":4,"k5":5,"k6":6,"k7":7,"k8":8,"k9":9,"k3":33,"k10":10}',
    '[-0,0,-0.0,0.0,-1e-400]',
    # керівні символи - відома різниця запису (див. вище)
    '"\\b\\f"', '"\\u0001\\u001f"', '"\\u0000"', '"a\\u0000b"',
]

HAND_BAD = [
    '', ' ', '1 2', '[1] [2]', '{} x', '"abc', '"abc\\', '"\\x"', '"\\u12"', '"\\u12g4"', '"\\', '+1', '.5', '01',
    '-01', '1.', '1.e5', '1e', '1e+', '-', '--1', '0x10', 'NaN', 'Infinity', '-Infinity', 'tru', 'nul', 'falsee',
    'True', '[1,]', '[,1]', '[1 2]', '[', ']', '[1', '{', '}', '{"a"}', '{"a":}', '{"a" 1}', '{a:1}', "{'a':1}",
    '{"a":1,}', '{"a":1 "b":2}', '{,}', '{"a":1', '"a\tb"', '[1,2,]', '["a",]', '[1]]', '{"a":1}}', '  1',
    ' 1', '1 ', '/* */ 1', '// x', '[1e999999999999999999]x', "'a'",
]


def rand_str(rng, key=False):
    parts = []
    for _ in range(rng.randint(0, 12)):
        r = rng.random()
        if r < 0.35:
            parts.append(rng.choice('abcxyz019 _-.,:'))
        elif r < 0.5:
            parts.append(rng.choice('привітсвЄЇґ'))
        elif r < 0.55:
            parts.append(rng.choice(['😀', '🎉', '中', 'é', '€']))
        elif r < 0.7:
            if rng.random() < 0.995:
                parts.append(rng.choice(['\\"', '\\\\', '\\/', '\\n', '\\r', '\\t']))
            else:
                parts.append(rng.choice(['\\b', '\\f', '\\u0001', '\\u001F']))
        elif r < 0.8:
            parts.append('\\u%04x' % rng.choice([0x41, 0x7f, 0x80, 0x3b1, 0x454, 0x20ac, 0xfeff, 0xffff, 0x7ff, 0x800]))
        elif r < 0.85:
            c = 0x10000 + rng.randrange(0x100000)
            hi = 0xD800 + ((c - 0x10000) >> 10)
            lo = 0xDC00 + ((c - 0x10000) & 0x3FF)
            parts.append(rng.choice(['\\u%04x\\u%04x', '\\u%04X\\u%04X']) % (hi, lo))
        elif r < 0.88:
            # самотня половинка пари: у C# різні половинки - різні рядки, у нас обидві - U+FFFD,
            # тож у ключах об'єкта їх не генеруємо (дубль ключа злився б лише в нас)
            if not key:
                parts.append('\\u%04x' % rng.choice([0xd800, 0xdbff, 0xdc00, 0xdfff]))
        else:
            parts.append(rng.choice(['a', ' ', '{', '}', '[', ']', ',', ':']))
    return '"' + ''.join(parts) + '"'


def rand_num(rng):
    r = rng.random()
    if r < 0.2:
        return str(rng.randint(-10 ** 6, 10 ** 6))
    if r < 0.3:
        return str(rng.randint(-10 ** 25, 10 ** 25))
    if r < 0.5:
        return repr(rng.uniform(-1e6, 1e6))
    if r < 0.6:
        return repr(rng.random() * 10.0 ** rng.randint(-330, 307))
    if r < 0.7:
        # довгі цифри - повільний шлях розбору
        s = ''.join(rng.choice('0123456789') for _ in range(rng.randint(17, 60)))
        s = s.lstrip('0') or '0'
        if rng.random() < 0.5 and len(s) > 1:
            k = rng.randint(1, len(s) - 1)
            s = s[:k] + '.' + s[k:]
        return rng.choice(['', '-']) + s + rng.choice(['', 'e%d' % rng.randint(-340, 320), 'E+%d' % rng.randint(0, 30)])
    if r < 0.8:
        m = rng.randint(1, 9999)
        return '%d%s%d' % (m, rng.choice(['e', 'E', 'e+', 'e-', 'E-']), rng.randint(0, 25))
    if r < 0.9:
        return '0.' + '0' * rng.randint(0, 8) + str(rng.randint(1, 999999))
    return rng.choice(['0', '-0', '0.0', '1e-7', '1e17', '1e16', '123456789012345678', '5e-324', '1e-323'])


def rand_ws(rng):
    if rng.random() < 0.7:
        return ''
    return ''.join(rng.choice(' \t') for _ in range(rng.randint(1, 3)))


def rand_val(rng, depth):
    r = rng.random()
    if depth > 5 or r < 0.45:
        r2 = rng.random()
        if r2 < 0.4:
            return rand_num(rng)
        if r2 < 0.8:
            return rand_str(rng)
        return rng.choice(['true', 'false', 'null'])
    w = rand_ws
    if r < 0.7:
        items = [w(rng) + rand_val(rng, depth + 1) + w(rng) for _ in range(rng.randint(0, 6))]
        return '[' + ','.join(items) + (w(rng) if not items else '') + ']'
    n = rng.randint(0, 6) if rng.random() < 0.9 else rng.randint(8, 40)
    keys = [rand_str(rng, True) for _ in range(n)]
    if n > 1 and rng.random() < 0.3:
        for _ in range(rng.randint(1, 3)):
            keys[rng.randrange(n)] = keys[rng.randrange(n)]  # дублі ключів
    items = [w(rng) + k + w(rng) + ':' + w(rng) + rand_val(rng, depth + 1) + w(rng) for k in keys]
    return '{' + ','.join(items) + (w(rng) if not items else '') + '}'


def mutate(rng, s):
    if not s:
        return '['
    i = rng.randrange(len(s))
    op = rng.random()
    if op < 0.4:
        return s[:i] + s[i + 1:]
    if op < 0.7:
        return s[:i] + rng.choice('{}[],:"\\0123456789.eE+-tfn ') + s[i:]
    return s[:i] + rng.choice('{}[],:"\\0-.e x') + s[i + 1:]


def gen(cases_path, kinds_path, seed):
    rng = random.Random(seed)
    cases = [('ok', c) for c in HAND_OK] + [('bad', c) for c in HAND_BAD]
    for _ in range(3000):
        cases.append(('ok', rand_ws(rng) + rand_val(rng, 0) + rand_ws(rng)))
    for _ in range(3000):
        cases.append(('fuzz', mutate(rng, rand_val(rng, 1))))
    with open(cases_path, 'w', encoding='utf-8', newline='\n') as f:
        for _, c in cases:
            assert '\n' not in c and '\r' not in c
            f.write(c + '\n')
    with open(kinds_path, 'w') as f:
        for k, _ in cases:
            f.write(k + '\n')


CTRL = re.compile(rb'\\(b|f|u00[01][0-9a-f])')


def raw_ctrl(m):
    t = m.group(1)
    if t == b'b':
        return b'\x08'
    if t == b'f':
        return b'\x0c'
    return bytes([int(t[3:], 16)])


def unescape_ctrl(line):
    # наші \b \f \u00XX усередині рядків -> сирі байти, як пише C# (лише поза \\-парами)
    out = bytearray()
    i = 0
    while i < len(line):
        if line[i:i + 1] == b'\\':
            m = CTRL.match(line, i)
            if m:
                out += raw_ctrl(m)
                i = m.end()
                continue
            out += line[i:i + 2]
            i += 2
            continue
        out += line[i:i + 1]
        i += 1
    return bytes(out)


def h1(line):
    return hashlib.sha1(line).hexdigest()[:20].encode()


def hash_cs():
    out = [b'#sha1']
    for line in sys.stdin.buffer.read().split(b'\n')[:-1]:
        out.append(b'ERR' if line == b'ERR' else h1(line))
    sys.stdout.buffer.write(b'\n'.join(out) + b'\n')


def cmp(kinds_path, ours_path, cs_path):
    kinds = open(kinds_path).read().split('\n')[:-1]
    ours = open(ours_path, 'rb').read().split(b'\n')[:-1]
    cs = open(cs_path, 'rb').read().split(b'\n')[:-1]
    hashed = bool(cs) and cs[0] == b'#sha1'
    if hashed:
        cs = cs[1:]
    same = (lambda o, c: h1(o) == c) if hashed else (lambda o, c: o == c)
    if not (len(kinds) == len(ours) == len(cs)):
        print('різна кількість рядків: класів %d, наших %d, C# %d' % (len(kinds), len(ours), len(cs)))
        return 1
    stat = {'ok': 0, 'ctrl': 0, 'bad': 0, 'bad_cs_ok': 0, 'fuzz_ok': 0, 'fuzz_err': 0, 'fuzz_err_cs_ok': 0}
    fails = []
    for i, (k, o, c) in enumerate(zip(kinds, ours, cs)):
        oerr = o.startswith(b'ERR')
        cerr = c == b'ERR'
        if k == 'bad':
            if not oerr:
                fails.append((i, 'неправильний JSON прийнято', o, c))
            else:
                stat['bad'] += 1
                if not cerr:
                    stat['bad_cs_ok'] += 1
            continue
        if k == 'fuzz' and oerr:
            stat['fuzz_err'] += 1
            if not cerr:
                stat['fuzz_err_cs_ok'] += 1
            continue
        if oerr or cerr or (not same(o, c) and not same(unescape_ctrl(o), c)):
            fails.append((i, 'різниця', o, c))
            continue
        if not same(o, c):
            stat['ctrl'] += 1
        elif k == 'ok':
            stat['ok'] += 1
        if k == 'fuzz':
            stat['fuzz_ok'] += 1
    for i, why, o, c in fails[:15]:
        print('рядок %d (%s): %s\n  наш: %r\n  C#:  %r' % (i + 1, kinds[i], why, o[:300], c[:300]))
    print(('правильних однаково: %(ok)d (ще %(ctrl)d - різниця лише в керівних символах); '
           'неправильних відхилено: %(bad)d (C# з них прийняв %(bad_cs_ok)d); '
           'зіпсованих: прийнято й однаково %(fuzz_ok)d, відхилено %(fuzz_err)d (C# з них прийняв %(fuzz_err_cs_ok)d)') % stat)
    if fails:
        print('ПРОВАЛІВ: %d' % len(fails))
        return 1
    return 0


if __name__ == '__main__':
    if sys.argv[1] == 'gen':
        gen(sys.argv[2], sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    elif sys.argv[1] == 'hash':
        hash_cs()
    else:
        sys.exit(cmp(sys.argv[2], sys.argv[3], sys.argv[4]))
