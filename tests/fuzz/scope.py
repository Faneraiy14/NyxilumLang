#!/usr/bin/env python3
"""scope.py NX [СКІЛЬКИ=300] [ПЕРШЕ_ЗЕРНО=1] - чиї змінні на верхньому рівні: випадкові програми з for, catch, var і
присвоєннями кількох спільних імен проти маленького тлумача нижче. NX - nx або nyxvm.

Правило: ім'я, яке верхній рівень десь оголошує через var, - одна змінна на всю програму, і функції бачать її ж.
for x і catch (x) пишуть у неї. Лічильник for i in a..b зсуває «i = ...» у тілі, а «var i» у тілі - ні.
Чого тлумач не описує (for i у for i, catch (e) у for e, var у такому тілі) - там ім'я живе в слоті й мусить
поводитись точно як у функції: такі програми, з одним іменем, порівнюємо з тим самим текстом у функції.
(27.12.2026: «var i = 1» після «for i in 0..3 { }» мовчки не діяв, а try без помилки з catch (e) обнуляв e.)
"""
import os
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

NAMES = ['i', 'j', 'x', 'e']


class Break(Exception):
    pass


class Continue(Exception):
    pass


class Thrown(Exception):
    pass


class TooLong(Exception):
    """for i in 0..5 { i = 0 } - нескінченна програма, її не порівнюємо"""


class Gen:
    """оператори - кортежі: ('print', x) ('set', x, вираз) ('var', x, вираз) ('if', умова, тіло, інакше) ('for', x, a, b, тіло)
    ('each', x, [числа], тіло) ('while', t, n, тіло) ('try', тіло, x, catch) ('throw', n) ('break',) ('continue',) ('w', x, n) ('r', x)"""

    def __init__(self, seed, names=NAMES):
        self.r = random.Random(seed)
        self.n = 0
        self.names = names
        self.free = len(names) == 1

    def expr(self):
        r = self.r
        return (r.randint(0, 9),) if r.random() < 0.6 else (r.choice(self.names), r.randint(1, 50))

    def block(self, d, loop, held, deep, n=None):
        return [self.stmt(d, loop, held, deep) for _ in range(n or self.r.randint(1, 4))]

    # held - імена for і catch навколо; deep - ті з них, між якими й цим місцем є ще цикл: там «var» - уже інша історія
    def stmt(self, d, loop, held, deep):
        r = self.r
        x = r.choice(self.names)
        kinds = ['print', 'print', 'set', 'var', 'var', 'w', 'r'] + (['if', 'for', 'each', 'while', 'try', 'try'] if d < 3 else [])
        k = r.choice(kinds + (['break', 'continue'] if loop else []))
        if self.free:
            k = 'print' if k in ('w', 'r') else k
        elif (k == 'var' and x in deep) or (k in ('for', 'each', 'try', 'w') and x in held):
            k = 'print'
        if k in ('print', 'r'):
            return (k, x)
        if k == 'w':
            return (k, x, r.randint(50, 99))
        if k in ('set', 'var'):
            return (k, x, self.expr())
        if k == 'if':
            c = r.choice([True, False, (x, r.randint(0, 9))])
            return ('if', c, self.block(d + 1, loop, held, deep), self.block(d + 1, loop, held, deep) if r.random() < 0.3 else [])
        if k == 'for':
            return ('for', x, r.randint(0, 2), r.randint(0, 5), self.block(d + 1, True, held | {x}, held))
        if k == 'each':
            return ('each', x, [r.randint(0, 9) for _ in range(r.randint(0, 3))], self.block(d + 1, True, held | {x}, held))
        if k == 'while':
            self.n += 1
            return ('while', 't%d' % self.n, r.randint(0, 3), self.block(d + 1, True, held, held))
        if k == 'try':
            body = self.block(d + 1, loop, held, deep)
            if r.random() < 0.6:
                body.append(('throw', r.randint(10, 40)))
            return ('try', body, x, self.block(d + 1, loop, held | {x}, deep))
        return (k,) if r.random() < 0.5 else ('if', (x, r.randint(0, 5)), [(k,)], [])

    # усе - у тілі одного for чи catch, ім'я теж одне
    def nested(self):
        x = self.names[0]
        kind = self.r.choice(['for', 'each', 'try'])
        body = self.block(1, kind != 'try', frozenset([x]), frozenset(), self.r.randint(2, 6))
        last = {'for': ('for', x, 0, 3, body), 'each': ('each', x, [4, 5], body), 'try': ('try', [('throw', 7)], x, body)}[kind]
        return [('var', x, (self.r.randint(0, 9),)), last, ('print', x)]

    def program(self):
        return [('var', n, (self.r.randint(0, 9),)) if self.r.random() < 0.6 else ('for', n, 0, self.r.randint(0, 3), []) for n in NAMES] + \
            self.block(0, False, frozenset(), frozenset(), self.r.randint(3, 8)) + [('print', n) for n in NAMES] + [('r', n) for n in NAMES]


def text(body, ind=0):
    out = []
    ex = lambda e: str(e[0]) if len(e) == 1 else '%s + %d' % e
    for s in body:
        k = s[0]
        if k == 'print':
            lines = ['print(%s)' % s[1]]
        elif k == 'r':
            lines = ['print(read_%s())' % s[1]]
        elif k == 'w':
            lines = ['write_%s(%d)' % s[1:]]
        elif k == 'set':
            lines = ['%s = %s' % (s[1], ex(s[2]))]
        elif k == 'var':
            lines = ['var %s = %s' % (s[1], ex(s[2]))]
        elif k == 'if':
            c = str(s[1]).lower() if isinstance(s[1], bool) else '%s > %d' % s[1]
            lines = ['if %s {' % c] + text(s[2], 1) + (['} else {'] + text(s[3], 1) if s[3] else []) + ['}']
        elif k == 'for':
            lines = ['for %s in %d..%d {' % s[1:4]] + text(s[4], 1) + ['}']
        elif k == 'each':
            lines = ['for %s in %s {' % s[1:3]] + text(s[3], 1) + ['}']
        elif k == 'while':
            lines = ['var %s = 0' % s[1], 'while %s < %d {' % s[1:3], '    %s = %s + 1' % (s[1], s[1])] + text(s[3], 1) + ['}']
        elif k == 'try':
            lines = ['try {'] + text(s[1], 1) + ['} catch (%s) {' % s[2]] + text(s[3], 1) + ['}']
        else:
            lines = ['throw %d' % s[1]] if k == 'throw' else [k]
        out += lines
    return ['    ' * ind + l for l in out]


class Run:
    def __init__(self):
        self.v, self.out, self.steps = {}, [], 0
        self.count = {}         # лічильники for навколо: ім'я -> число
        self.own = set()        # ... у тілі яких вище за текстом уже був «var» з цим іменем: він - окрема змінна

    def ex(self, e):
        return e[0] if len(e) == 1 else self.v[e[0]] + e[1]

    def block(self, body):
        for s in body:
            self.stmt(s)

    # «var x» у тілі відокремлює x від лічильника для всього тексту нижче, навіть якщо його гілку не пройдено
    def skipped(self, body):
        for s in body:
            if s[0] == 'var' and s[1] in self.count:
                self.own.add(s[1])
            for part in s[1:]:
                if isinstance(part, list) and part and isinstance(part[0], tuple):
                    self.skipped(part)

    def tick(self):
        self.steps += 1
        if self.steps > 3000:
            raise TooLong

    def stmt(self, s):
        self.tick()
        k = s[0]
        if k in ('print', 'r'):
            self.out.append(str(self.v[s[1]]))
        elif k in ('set', 'var', 'w'):
            self.v[s[1]] = s[2] if k == 'w' else self.ex(s[2])
            if k == 'var' and s[1] in self.count:
                self.own.add(s[1])
            elif s[1] in self.count and s[1] not in self.own:
                self.count[s[1]] = self.v[s[1]]
        elif k == 'if':
            yes = s[1] if isinstance(s[1], bool) else self.v[s[1][0]] > s[1][1]
            if yes:
                self.block(s[2])
                self.skipped(s[3])
            else:
                self.skipped(s[2])
                self.block(s[3])
        elif k == 'for':
            x = s[1]
            self.count[x] = self.v[x] = s[2]
            while self.count[x] < s[3]:
                self.tick()
                self.v[x] = self.count[x]
                self.own.discard(x)
                try:
                    self.block(s[4])
                except Break:
                    break
                except Continue:
                    pass
                self.count[x] += 1
            self.v[x] = self.count.pop(x)
            self.own.discard(x)
        elif k in ('each', 'while'):
            for q in s[2] if k == 'each' else range(s[2]):
                if k == 'each':
                    self.v[s[1]] = q
                try:
                    self.block(s[3])
                except Break:
                    break
                except Continue:
                    pass
        elif k == 'try':
            try:
                self.block(s[1])
                self.skipped(s[3])
            except Thrown as t:
                self.v[s[2]] = t.args[0]
                self.block(s[3])
        else:
            raise {'throw': Thrown, 'break': Break, 'continue': Continue}[k](*s[1:])


def main():
    nx = os.path.abspath(sys.argv[1])
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    funcs = ['func read_%s() { return %s }\nfunc write_%s(v) { %s = v }' % (a, a, a, a) for a in NAMES]

    def run(path, src, seed):
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(src)
        env = dict(os.environ, NX_NO_CACHE='1', NX_HEADLESS='1', NX_FAST=str(seed % 3))
        try:
            p = subprocess.run([nx, path], capture_output=True, stdin=subprocess.DEVNULL, timeout=3, env=env)
        except subprocess.TimeoutExpired:
            return None
        return (p.stdout + p.stderr).decode('utf-8', 'replace').split('Traceback')[0].split()

    with tempfile.TemporaryDirectory() as tmp:
        def model(seed):
            body = Gen(seed).program()
            # кожне ім'я десь оголошено: хоч би в гілці, якої не проходять
            src = '\n'.join(funcs + text(body) + ['if false { var %s = 0 }' % a for a in NAMES]) + '\n'
            r = Run()
            try:
                r.block(body)
            except TooLong:
                return seed, src, None, None
            return seed, src, r.out, run(os.path.join(tmp, '%d.nx' % seed), src, seed)

        def func(seed):
            body = text(Gen(seed, ['i']).nested())
            src = '\n'.join(body) + '\n'
            want = run(os.path.join(tmp, '%df.nx' % seed), 'func all() {\n' + src + '}\nall()\n', seed)
            return seed, src, want, want and run(os.path.join(tmp, '%dt.nx' % seed), src, seed)

        bad = 0
        with ThreadPoolExecutor(4) as pool:
            for name, one in (('проти тлумача', model), ('проти функції', func)):
                same = long = 0
                for seed, src, want, got in pool.map(one, range(first, first + n)):
                    if want is None:
                        long += 1
                    elif want == got:
                        same += 1
                    else:
                        bad += 1
                        if bad <= 3:
                            print('РІЗНЕ, зерно %d: мало %s, є %s\n%s' % (seed, ' '.join(want)[:300], ' '.join(got or ['зависло'])[:300], src))
                print('чиї змінні, %s: однаково %d, різне %d (нескінченних пропущено %d)' % (name, same, n - same - long, long))
    sys.exit(1 if bad else 0)


main()
