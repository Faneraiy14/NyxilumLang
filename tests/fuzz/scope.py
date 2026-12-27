#!/usr/bin/env python3
"""scope.py NX [СКІЛЬКИ=300] [ПЕРШЕ_ЗЕРНО=1] - чиї змінні на верхньому рівні: випадкові програми з for, catch, var,
присвоєннями й функціями над кількома спільними іменами проти маленького тлумача нижче. NX - nx або nyxvm.

Правило: ім'я, яке верхній рівень файлу десь оголошує через var, - одна змінна, і функції бачать її ж. for x і
catch (x) пишуть у неї. Окремо живе лише лічильник for i in a..b: його зсуває «i = ...» прямо в тілі, але не «var i»,
не вкладений for i чи catch (i) і не функція; після вкладеного for i (хоч і порожнього) i - знову лічильник зовнішнього,
після самого циклу - теж. Лямбда в тілі for x чи catch (x) бере копію x, якою вона є тоді; деінде - бачить саму змінну.
(27.12.2026: «var i = 1» після «for i in 0..3 { }» мовчки не діяв, а try без помилки з catch (e) обнуляв e.)

NXC=nxc - ще й байткод: nxc --bytecode і компілятор, вшитий у NX (NX --build), мають дати ті самі байти.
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
    ('each', x, [числа], тіло) ('while', t, n, тіло) ('try', тіло, x, catch) ('throw', n) ('break',) ('continue',) ('w', x, n) ('r', x)
    ('keep', x) - held = func() { return x }, ('call',) - print(held())"""

    def __init__(self, seed):
        self.r = random.Random(seed)
        self.n = 0

    def expr(self):
        r = self.r
        return (r.randint(0, 9),) if r.random() < 0.6 else (r.choice(NAMES), r.randint(1, 50))

    def block(self, d, loop, n=None):
        return [self.stmt(d, loop) for _ in range(n or self.r.randint(1, 4))]

    def stmt(self, d, loop):
        r = self.r
        x = r.choice(NAMES)
        kinds = ['print', 'print', 'set', 'var', 'var', 'w', 'r', 'keep', 'call'] + (['if', 'for', 'each', 'while', 'try', 'try'] if d < 4 else [])
        k = r.choice(kinds + (['break', 'continue'] if loop else []))
        if k in ('print', 'r', 'keep'):
            return (k, x)
        if k == 'call':
            return (k,)
        if k == 'w':
            return (k, x, r.randint(50, 99))
        if k in ('set', 'var'):
            return (k, x, self.expr())
        if k == 'if':
            c = r.choice([True, False, (x, r.randint(0, 9))])
            return ('if', c, self.block(d + 1, loop), self.block(d + 1, loop) if r.random() < 0.3 else [])
        if k == 'for':
            end = (r.randint(0, 5),) if r.random() < 0.9 else (r.choice(NAMES), r.randint(1, 3))
            return ('for', x, r.randint(0, 2), end, self.block(d + 1, True))
        if k == 'each':
            return ('each', x, [r.randint(0, 9) for _ in range(r.randint(0, 3))], self.block(d + 1, True))
        if k == 'while':
            self.n += 1
            return ('while', 't%d' % self.n, r.randint(0, 3), self.block(d + 1, True))
        if k == 'try':
            body = self.block(d + 1, loop)
            if r.random() < 0.6:
                body.append(('throw', r.randint(10, 40)))
            return ('try', body, x, self.block(d + 1, loop))
        return (k,) if r.random() < 0.5 else ('if', (x, r.randint(0, 5)), [(k,)], [])

    def program(self):
        r = self.r
        first = [('var', n, (r.randint(0, 9),)) if r.random() < 0.6 else ('for', n, 0, (r.randint(0, 3),), []) for n in NAMES]
        return first + self.block(0, False, r.randint(3, 8)) + [('print', n) for n in NAMES] + [('r', n) for n in NAMES]


def text(body, ind=0):
    out = []
    ex = lambda e: str(e[0]) if len(e) == 1 else '%s + %d' % e
    for s in body:
        k = s[0]
        if k == 'print':
            lines = ['print(%s)' % s[1]]
        elif k == 'r':
            lines = ['print(read_%s())' % s[1]]
        elif k == 'keep':
            lines = ['held = func() { return %s }' % s[1]]
        elif k == 'call':
            lines = ['print(held())']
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
            lines = ['for %s in %d..%s {' % (s[1], s[2], ex(s[3]))] + text(s[4], 1) + ['}']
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
        # лічильники for x in a..b навколо, внутрішній - останній: ім'я -> [[лічильник, окремо], ...]; окремо - вище за
        # текстом тіла x уже оголошено ще раз, і «x = ...» лічильника не чіпає
        self.count = {n: [] for n in NAMES}
        self.inside = {n: 0 for n in NAMES}     # у скількох тілах for x і catch (x) ми зараз
        self.held = lambda: 0

    def ex(self, e):
        return e[0] if len(e) == 1 else self.v[e[0]] + e[1]

    def block(self, body):
        for s in body:
            self.stmt(s)

    def apart(self, x):
        if self.count.get(x):
            self.count[x][-1][1] = True

    # оголошення відокремлює x для всього тексту нижче, навіть якщо до нього не дійшли
    def skipped(self, body):
        for s in body:
            if s[0] == 'var':
                self.apart(s[1])
            if s[0] in ('for', 'each') and self.count.get(s[1]):
                keep = self.count[s[1]][-1][1]
                self.skipped(s[-1])
                self.count[s[1]][-1][1] = keep
                continue
            if s[0] == 'try':
                self.skipped(s[1])
                self.apart(s[2])
                self.skipped(s[3])
                continue
            for part in s[1:]:
                if isinstance(part, list) and part and isinstance(part[0], tuple):
                    self.skipped(part)

    def tick(self):
        self.steps += 1
        if self.steps > 3000:
            raise TooLong

    # «окремо» - властивість місця в тексті, а не часу: кожен оберт починає з того, що було перед циклом, а після циклу
    # (і після тіла try, з якого вилетіла помилка) діє все, що там написано
    def place(self):
        return {n: (len(c), c[-1][1] if c else False) for n, c in self.count.items()}

    def back(self, place):
        for n, (size, apart) in place.items():
            del self.count[n][size:]
            if size:
                self.count[n][-1][1] = apart

    def within(self, x, body):
        if x:
            self.inside[x] += 1
        try:
            self.block(body)
        finally:
            if x:
                self.inside[x] -= 1

    # тіло одного оберту; False - break
    def turn(self, place, body, x=None):
        self.back(place)
        try:
            self.within(x, body)
        except Break:
            return False
        except Continue:
            pass
        return True

    def stmt(self, s):
        self.tick()
        k = s[0]
        if k in ('print', 'r'):
            self.out.append(str(self.v[s[1]]))
        elif k == 'keep':
            now, x = self.v[s[1]], s[1]
            self.held = (lambda: now) if self.inside[x] else (lambda: self.v[x])
        elif k == 'call':
            self.out.append(str(self.held()))
        elif k == 'w':
            self.v[s[1]] = s[2]
        elif k in ('set', 'var'):
            x = s[1]
            self.v[x] = self.ex(s[2])
            if k == 'var':
                self.apart(x)
            elif self.count.get(x) and not self.count[x][-1][1]:
                self.count[x][-1][0] = self.v[x]
        elif k == 'if':
            yes = s[1] if isinstance(s[1], bool) else self.v[s[1][0]] > s[1][1]
            if yes:
                self.block(s[2])
                self.skipped(s[3])
            else:
                self.skipped(s[2])
                self.block(s[3])
        elif k in ('for', 'each'):
            x, outer = s[1], self.count[s[1]]
            inside = outer[-1] if outer else None
            if k == 'for':
                end = self.ex(s[3])
                here = self.place()
                outer.append([s[2], False])
                inner = self.place()
                self.v[x] = s[2]
                while outer[-1][0] < end:
                    self.tick()
                    self.v[x] = outer[-1][0]
                    if not self.turn(inner, s[4], x):
                        break
                    outer[-1][0] += 1
                self.v[x] = outer[-1][0]
                self.back(here)
            else:
                here = self.place()
                self.apart(x)
                inner = self.place()
                for q in s[2]:
                    self.v[x] = q
                    if not self.turn(inner, s[3], x):
                        break
                self.back(here)
            self.skipped([s])
            if inside and not inside[1]:
                self.v[x] = inside[0]       # знову лічильник зовнішнього for
        elif k == 'while':
            here = self.place()
            for _ in range(s[2]):
                if not self.turn(here, s[3]):
                    break
            self.back(here)
            self.skipped(s[3])
        elif k == 'try':
            here = self.place()
            try:
                self.block(s[1])
                self.apart(s[2])
                self.skipped(s[3])
            except Thrown as t:
                self.back(here)
                self.skipped(s[1])
                self.v[s[2]] = t.args[0]
                self.apart(s[2])
                self.within(s[2], s[3])
        else:
            raise {'throw': Thrown, 'break': Break, 'continue': Continue}[k](*s[1:])


def main():
    nx, nxc = os.path.abspath(sys.argv[1]), os.environ.get('NXC')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    funcs = ['func read_%s() { return %s }\nfunc write_%s(v) { %s = v }' % (a, a, a, a) for a in NAMES]
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

    def read(path):
        with open(path, 'rb') as f:
            return f.read()

    with tempfile.TemporaryDirectory() as tmp:
        def one(seed):
            body = Gen(seed).program()
            # кожне ім'я десь оголошено: хоч би в гілці, якої не проходять
            src = '\n'.join(funcs + ['var held = func() { return 0 }'] + text(body) + ['if false { var %s = 0 }' % a for a in NAMES]) + '\n'
            r = Run()
            try:
                r.block(body)
            except TooLong:
                return seed, src, None, None
            path = os.path.join(tmp, '%d.nx' % seed)
            with open(path, 'w', encoding='utf-8', newline='\n') as f:
                f.write(src)
            env = dict(os.environ, NX_NO_CACHE='1', NX_HEADLESS='1', NX_FAST=str(seed % 3))
            p = subprocess.run([nx, path], capture_output=True, stdin=subprocess.DEVNULL, timeout=60, env=env)
            got = (p.stdout + p.stderr).decode('utf-8', 'replace').split()
            if nxc and got == r.out:
                a = subprocess.run([nxc, '--bytecode', path, '-o', path + '.a', '--lib', os.path.join(root, 'lib')], capture_output=True)
                b = subprocess.run([nx, '--build', path, '-o', path + '.b'], capture_output=True, env=env)
                if a.returncode or b.returncode or read(path + '.a') != read(path + '.b'):
                    got = ['байткод', 'nxc', 'і', 'вшитого', 'компілятора', 'різний']
            return seed, src, r.out, got

        bad = long = 0
        with ThreadPoolExecutor(4) as pool:
            for seed, src, want, got in pool.map(one, range(first, first + n)):
                if want is None:
                    long += 1
                elif want != got:
                    bad += 1
                    if bad <= 3:
                        print('РІЗНЕ, зерно %d: мало %s, є %s\n%s' % (seed, ' '.join(want)[:400], ' '.join(got)[:400], src))
    print('чиї змінні: однаково %d, різне %d (нескінченних пропущено %d)' % (n - bad - long, bad, long))
    sys.exit(1 if bad else 0)


main()
