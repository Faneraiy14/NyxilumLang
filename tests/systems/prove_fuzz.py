#!/usr/bin/env python3
"""Випадкові програми з контрактами проти доводжувача nxc (selfhost/prove.nx).

  python3 tests/systems/prove_fuzz.py NXC КОРІНЬ_РЕПО [перше насіння] [скільки програм]

Кожну програму збираємо двічі: звичайно (доведені ensures не перевіряються) і з NX_DIAG_PLAIN=1 (доведення вимкнено -
перевіряється все) - і запускаємо з випадковими й крайніми аргументами. Вада - це коли:
  - умову названо доведеною, а повна програма її порушила;
  - місце названо порушенням, а виконання пройшло його без помилки;
  - дві збірки поводяться по-різному (вивід, stderr, код).
Програма сама друкує, де вона: mark(рядок) перед викликом, done(рядок) після; lastRet - рядок останнього return.
"""
import os
import random
import re
import subprocess
import sys
import tempfile

TY = {'int64': (-2**63, 2**63 - 1), 'uint64': (0, 2**64 - 1), 'int32': (-2**31, 2**31 - 1),
      'uint32': (0, 2**32 - 1), 'int8': (-128, 127), 'uint8': (0, 255)}
CMP = ['<', '<=', '>', '>=', '==', '!=', '<', '>=']
EXTREME = [0, 1, -1, 2, 3, 5, 7, -5, 10, 16, 50, 100, 127, 128, -128, 255, 256, -200, 1000, 2**31 - 1, -2**31, 2**31,
           2**63 - 1, 2**63 - 2, -2**63 + 1, -2**63, 2**62, -2**62]
HEAD = '''// friendly-only: C# не знає
import "sys/std"
var lastRet: int64 = 0
var glob: int64 = 0
func mark(n: int64) {
    print(n)
}
func done(n: int64) {
    print(0 - n)
    print(0 - 1000000 - lastRet)
}
func touch(p: ptr<int64>) {
    p[0] = p[0] * 3 - 1
}'''


class Gen:
    def __init__(self, r):
        self.r, self.lines, self.funcs = r, HEAD.split('\n'), []
        self.count, self.keep, self.ret = 0, set(), 'int64'

    # ---------- вирази ----------
    def lit(self, t):
        r = self.r
        if t == 'bool':
            return r.choice(['true', 'false'])
        lo, hi = TY[t]
        v = r.choice([0, 1, 2, 3, 5, 7, 10, 16, 100, r.randint(-20, 20), r.randint(-200, 200)])
        if r.random() < .08:
            v = r.choice([hi, hi - 1, hi // 2, -(hi // 2), lo + 1])
        return str(max(lo + 1 if lo < 0 else lo, min(hi, 2**63 - 1, v)))

    def atom(self, t, env):
        r = self.r
        same = [n for n, q in env.items() if q == t]
        if same and r.random() < .75:
            return r.choice(same)
        other = [n for n, q in env.items() if q != t and q in TY]
        if other and t != 'bool' and r.random() < .3:
            return '%s(%s)' % (t, r.choice(other))
        return self.lit(t)

    def var(self, t, env, d):
        """не літерал (тип літерала залежить від сусіда)"""
        r = self.r
        same = [n for n, q in env.items() if q == t]
        if same and d > 0 and r.random() < .5:
            return '(%s %s %s)' % (r.choice(same), r.choice('+-'), self.expr(t, env, d - 1))
        if same:
            return r.choice(same)
        return '%s(%s)' % (t, r.choice([n for n, q in env.items() if q in TY]))

    def expr(self, t, env, d=2):
        r = self.r
        if t == 'bool':
            return self.cond(env, 0)
        if d == 0 or r.random() < .3:
            return self.atom(t, env)
        op = r.choice(['+', '+', '-', '-', '*', '/', '%', '&', '|', '^', '>>', '<<', 'neg', 'cast'])
        if op == 'cast':
            return '%s(%s)' % (t, self.var(r.choice(list(TY)), env, d - 1))
        a = self.var(t, env, d - 1)
        if op == 'neg':
            return '(-%s)' % a
        if op in ('>>', '<<'):
            return '(%s %s %d)' % (a, op, r.randint(0, 6))
        if op in ('*', '/', '%') and r.random() < .75:
            return '(%s %s %d)' % (a, op, r.choice([1, 2, 3, 4, 7, 10, 16, 100]))
        return '(%s %s %s)' % (a, op, self.expr(t, env, d - 1))

    def cond(self, env, d=1):
        r = self.r
        if d > 0 and r.random() < .35:
            return '(%s %s %s)' % (self.cond(env, d - 1), r.choice(['&&', '||']), self.cond(env, d - 1))
        if r.random() < .12:
            return '!(%s)' % self.cond(env, 0)
        bools = [n for n, q in env.items() if q == 'bool']
        if bools and r.random() < .25:
            return r.choice(['', '!']) + r.choice(bools)
        t = r.choice([q for q in env.values() if q in TY])
        return '%s %s %s' % (self.var(t, env, r.choice([0, 0, 1])), r.choice(CMP), self.expr(t, env, r.choice([0, 0, 0, 1])))

    # ---------- оператори ----------
    def out(self, ind, text):
        self.lines.append('    ' * ind + text)

    def name(self):
        self.count += 1
        return 'v%d' % self.count

    def give(self, ind, value):
        self.out(ind, 'lastRet = %d' % (len(self.lines) + 2))
        self.out(ind, 'return ' + value)

    def giveAny(self, env, ind):
        self.give(ind, self.atom(self.ret, env) if self.r.random() < .6 else self.expr(self.ret, env, 1))

    def call(self, env, ind):
        r = self.r
        fn, types, ret = r.choice(self.funcs)
        line = len(self.lines) + 2
        args = ', '.join(self.atom(t, env) if r.random() < .7 else self.expr(t, env, 1) for t in types)
        v = self.name()
        self.out(ind, 'mark(%d)' % line)
        self.out(ind, 'var %s = %s(%s)' % (v, fn, args))
        self.out(ind, 'done(%d)' % line)
        env[v] = ret
        if ret == self.ret and r.random() < .25:
            self.out(ind, 'if %s {' % self.cond(env, 0))
            self.give(ind + 1, v)
            self.out(ind, '}')

    def forLoop(self, env, ind, d):
        r = self.r
        t = r.choice(['int64', 'int64', 'uint8', 'int32'])
        a, b = self.atom(t, env), self.expr(t, env, 1)
        v, fuel = self.name(), self.name()
        inner = dict(env)
        inner[v] = t
        self.keep.add(fuel)
        if r.random() < .8:
            self.keep.add(v)
        self.out(ind, 'var %s: int64 = 0' % fuel)
        self.out(ind, 'for %s in %s..%s {' % (v, a, b))
        self.out(ind + 1, '%s = %s + 1' % (fuel, fuel))
        self.out(ind + 1, 'if %s > 6 {' % fuel)
        self.out(ind + 2, 'break')
        self.out(ind + 1, '}')
        if r.random() < .5:
            self.out(ind + 1, 'if %s {' % (self.cond(inner, 0) if r.random() < .3 else '%s > %d' % (fuel, r.randint(1, 4))))
            self.give(ind + 2, v if t == self.ret else '%s(%s)' % (self.ret, v))
            self.out(ind + 1, '}')
        self.block(inner, ind + 1, d - 1, True)
        self.out(ind, '}')

    def whileLoop(self, env, ind, d):
        fuel = self.name()
        self.keep.add(fuel)
        self.out(ind, 'var %s: int64 = 0' % fuel)
        env[fuel] = 'int64'
        self.out(ind, 'while %s < %d && %s {' % (fuel, self.r.randint(1, 7), self.cond(env)))
        self.out(ind + 1, '%s = %s + 1' % (fuel, fuel))
        self.block(env, ind + 1, d - 1, True)
        self.out(ind, '}')

    def block(self, env, ind, d, loop):
        r, env = self.r, dict(env)
        for _ in range(r.randint(1, 3)):
            k = r.random()
            mut = [n for n, q in env.items() if q in TY and n not in self.keep]
            if k < .25:
                t, v = r.choice(list(TY)) if r.random() < .4 else 'int64', self.name()
                self.out(ind, 'var %s: %s = %s' % (v, t, self.expr(t, env)))
                env[v] = t
            elif k < .45 and mut:
                v = r.choice(mut)
                step = '%s %s %s' % (v, r.choice('+-'), self.lit(env[v]).replace('-', ''))
                self.out(ind, '%s = %s' % (v, step if r.random() < .5 else self.expr(env[v], env)))
            elif k < .65 and d > 0:
                self.out(ind, 'if %s {' % self.cond(env))
                self.block(env, ind + 1, d - 1, loop)
                if r.random() < .4:
                    self.out(ind, '} else {')
                    self.block(env, ind + 1, d - 1, loop)
                self.out(ind, '}')
            elif k < .75 and self.funcs:
                self.call(env, ind)
            elif k < .85 and d > 0:
                (self.forLoop if r.random() < .5 else self.whileLoop)(env, ind, d)
            elif k < .9 and loop:
                self.out(ind, 'if %s {' % self.cond(env, 0))
                self.out(ind + 1, r.choice(['break', 'continue']))
                self.out(ind, '}')
            elif k < .93:
                v = self.name()
                self.out(ind, 'var %s = %s' % (v, self.cond(env, 0)))
                env[v] = 'bool'
            elif k < .95:
                self.out(ind, 'touch(addr(%s))' % r.choice([m for m in mut if env[m] == 'int64'] or ['glob']))
            elif k < .97 and mut:
                v = r.choice(mut)
                self.out(ind, 'defer {')
                self.out(ind + 1, '%s = %s' % (v, self.lit(env[v])))
                self.out(ind, '}')
            elif r.random() < .5:
                self.giveAny(env, ind)
                return

    # ---------- функції ----------
    def contracts(self, ps, env):
        r = self.r
        for _ in range(r.randint(0, 3)):
            if r.random() < .15:
                self.out(1, 'requires ' + self.cond(env))
                continue
            n, t = r.choice([p for p in ps if p[1] != 'bool'])
            if r.random() < .5:
                self.out(1, 'requires %s %s %d' % (n, r.choice(['<', '<=']), min(TY[t][1], r.choice([10, 100, 1000, 10**6]))))
            else:
                self.out(1, 'requires %s %s %d' % (n, r.choice(['>', '>=']), max(TY[t][0], r.choice([-1, 0, 0, -10, -1000]))))
        same = [n for n, t in ps if t == self.ret]
        for _ in range(r.randint(1, 5)):
            k = r.random()
            if k < .15:
                self.out(1, 'ensures ' + self.cond(env, 0))
            elif k < .5:
                easy = ['0', '0', '1', '10', '100', ps[0][0]] if same and r.random() < .4 else [self.atom(self.ret, env)]
                self.out(1, 'ensures result %s %s' % (r.choice(CMP), r.choice(easy)))
            elif k < .7 and same:
                self.out(1, 'ensures result %s old(%s) %s %s' % (r.choice(['>=', '<=', '==', '!=']), r.choice(same),
                                                                 r.choice('+-'), self.lit(self.ret).replace('-', '')))
            else:
                self.out(1, 'ensures ' + self.cond(dict(env, result=self.ret)))

    def func(self, i):
        r = self.r
        self.count, self.keep = 0, set()
        ps = [('p%d' % j, r.choice(['int64', 'int64', 'int64', 'int32', 'uint8', 'uint64', 'int8'])) for j in range(r.randint(1, 3))]
        if r.random() < .15:
            ps.append(('q', 'bool'))
        self.ret = r.choice([ps[0][1], 'int64'])
        self.out(0, 'func f%d(%s) -> %s' % (i, ', '.join('%s: %s' % p for p in ps), self.ret))
        self.contracts(ps, dict(ps))
        self.out(0, '{')
        self.block(dict(ps), 1, 2, False)
        self.giveAny(dict(ps), 1)
        self.out(0, '}')
        self.funcs.append(('f%d' % i, [t for _, t in ps], self.ret))

    def program(self):
        for i in range(4):
            self.func(i)
        self.out(0, 'func main() {')
        self.out(1, 'var w = parseInt(arg(1))')
        for i, (fn, types, _) in enumerate(self.funcs):
            self.out(1, 'if w == %d {' % i)
            for j, t in enumerate(types):
                v = 'parseInt(arg(%d))' % (j + 2)
                self.out(2, 'var a%d = %s' % (j, v if t == 'int64' else v + ' != 0' if t == 'bool' else '%s(%s)' % (t, v)))
            line = len(self.lines) + 2
            self.out(2, 'mark(%d)' % line)
            self.out(2, 'var z = %s(%s)' % (fn, ', '.join('a%d' % j for j in range(len(types)))))
            self.out(2, 'done(%d)' % line)
            self.out(1, '}')
        self.out(0, '}')
        return '\n'.join(self.lines) + '\n'


def check(old, new, left, bad):
    """текст вади або None: old - перевіряє все, left/bad - (рядок, умова) зі звіту --prove"""
    seen = [int(x) for x in old.stdout.split()]
    badLines, badEns = {x for x, _ in bad}, {c for _, c in bad if c.startswith('ensures')}
    for x in seen:
        line = -x - 1000000 if x <= -1000000 else -x
        if x < 0 and str(line) in badLines:
            return '«порушено» в рядку %d, а виконання пройшло' % line
    m = re.search(r'рядок (\d+)\): порушено (перед|після)умову функції \S+: (.*)', old.stderr)
    if m and m[2] == 'після' and (m[1], m[3]) not in left and m[3] not in badEns:
        return 'доведено, а порушилось: рядок %s, %s' % (m[1], m[3])
    if m and m[2] == 'перед':
        site = (str([x for x in seen if x > 0][-1]), m[3])
        if site not in left and site not in bad:
            return 'доведено, а порушилось: виклик у рядку %s, %s' % site
    if (old.returncode, old.stdout, old.stderr) != (new.returncode, new.stdout, new.stderr):
        return 'збірки поводяться по-різному'
    return None


def main():
    nxc, root = sys.argv[1], sys.argv[2]
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    count = int(sys.argv[4]) if len(sys.argv) > 4 else 100
    w = tempfile.mkdtemp()
    src, tail = w + '/p.nx', ['--elf', '--prelude', root + '/selfhost/prelude/X64Prelude.nx', '--lib', root + '/lib']

    def build(out, *flags, plain=False):
        env = dict(os.environ, NX_DIAG_PLAIN='1') if plain else {k: v for k, v in os.environ.items() if k != 'NX_DIAG_PLAIN'}
        return subprocess.run([nxc, src, '-o', w + out, *flags, *tail], capture_output=True, text=True, timeout=60, env=env)

    def report():
        err = build('/x', '--prove').stderr
        total = re.search(r'доведено: (\d+), порушено: (\d+), \D*(\d+)', err)
        left = set(re.findall(r'^  p\.nx:(\d+): .*?: ((?:requires|ensures) .*)$', err, re.M))
        bad = set(re.findall(r'^p\.nx:(\d+): помилка: .*?: ((?:requires|ensures) .*)$', err, re.M))
        return err, total, left, bad

    programs = runs = proven = refuted = bugs = 0
    for seed in range(first, first + count):
        r = random.Random(seed)
        g = Gen(r)
        text = g.program()
        open(src, 'w').write(text)
        if build('/old', plain=True).returncode:
            continue      # генератор інколи дає те, чого мова не дозволяє
        if seed % 4:
            # недоведені ensures лише спиняють програму раніше - прибираємо, щоб дійти до доведених
            for line, cond in report()[2]:
                if cond.startswith('ensures'):
                    g.lines[int(line) - 1] = '    ensures true'
            text = '\n'.join(g.lines) + '\n'
            open(src, 'w').write(text)
            build('/old', plain=True)
        new = build('/new', *(['-O'] if seed % 2 else []))
        err, total, left, bad = report()
        what = None
        if new.returncode or not total:
            what = 'не зібралось: ' + (new.stdout + new.stderr + err)[-400:]
        else:
            programs, proven, refuted = programs + 1, proven + int(total[1]), refuted + int(total[2])
        near = [int(x) + d for x in re.findall(r'(?<!\w)-?\d{1,19}(?!\w)', text) for d in (-1, 0, 1)]
        near = [x for x in near if -2**63 <= x < 2**63]
        for _ in range(0 if what else 40):
            i = r.randrange(4)
            n = len(g.funcs[i][1])
            if r.random() < .5:
                args = [r.choice(near) for _ in range(n)] if r.random() < .6 else [r.choice(near)] * n
            else:
                args = [r.choice(EXTREME) if r.random() < .35 else r.randint(-12, 30) for _ in range(n)]
            argv = [str(x) for x in [i] + args]
            try:
                a, b = (subprocess.run([w + p] + argv, capture_output=True, text=True, timeout=10) for p in ('/old', '/new'))
            except subprocess.TimeoutExpired:
                continue
            runs += 1
            what = check(a, b, left, bad)
            if what:
                what += ' (аргументи: %s)' % ' '.join(argv)
                break
        if what:
            bugs += 1
            keep = os.path.join(tempfile.gettempdir(), 'prove_fuzz_%d.nx' % seed)
            open(keep, 'w').write(text)
            print('ВАДА, насіння %d: %s\n  програма: %s' % (seed, what, keep), flush=True)
    print('програм %d, запусків %d, доведено %d, порушено %d, вад %d' % (programs, runs, proven, refuted, bugs))
    sys.exit(bugs > 0 or programs < count // 2)


main()
