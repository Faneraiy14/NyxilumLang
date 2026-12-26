#!/usr/bin/env python3
"""Випадкові програми для гарячих циклів (nyxvm-nx/fast.nx): gen.py ВІД ДО ТЕКА -> ТЕКА/<зерно>.nx

Переважно числа, масиви й цикли, але з домішкою всього, на чому машинний код має вийти у VM: рядки, null,
print, try, append, вихід за межі, зміна типу змінної посеред циклу. Парні зерна - щільно числові (без
домішок), щоб помилка виконання не обривала програму на самому початку.
"""
import os
import random
import sys

NUMS = ['0', '1', '2', '3', '7', '10', '0.5', '1.5', '255', '65535', '1000003', '4294967296',
        '2147483648', '0.1', '1000000000000000000', '16', '100']
FN1 = ['abs', 'sqrt', 'floor', 'ceil', 'round', 'sin', 'cos', 'sign', 'exp', 'log']
FN2 = ['min', 'max', 'pow', 'atan2']
PLAIN = ['abs', 'sqrt', 'floor', 'ceil']      # рахуються на місці, без виклику
JUNK = ['"5"', 'null', 'true', '"q"', '[1, 2]']
KINDS = ('num', 'mut', 'bool', 'mutbool', 'arr', 'barr', 'mat', 'str', 'nul', 'idx')


class Scope:
    def __init__(self, other=None):
        for k in KINDS:
            setattr(self, k, list(getattr(other, k)) if other else [])
        self.loop = other.loop if other else ''       # '', 'for' або 'while'
        self.fn = other.fn if other else False


class Gen:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.dense = seed % 2 == 0
        self.out, self.ind, self.uid = [], 0, 0
        self.fns, self.loops, self.budget = [], 0, 0
        self.plain = False       # функція без жодного виклику: її змінні живуть лише в регістрах

    def p(self, line):
        self.out.append('    ' * self.ind + line)

    def new(self, prefix):
        self.uid += 1
        return prefix + str(self.uid)

    def body(self, scope, depth):
        self.ind += 1
        self.block(Scope(scope), depth)
        self.ind -= 1

    # ---------- вирази ----------
    def leaf(self, s):
        r = self.r
        if not self.dense:
            if s.bool and r.random() < 0.05:
                return r.choice(s.bool)
            if s.str and r.random() < 0.03:
                return r.choice(s.str)
            if s.nul and r.random() < 0.05:
                return r.choice(s.nul)
        k = r.choice(['c'] * 2 + (['v'] * 5 if s.num else []) + (['a'] * 2 + ['l'] if s.arr else []))
        if k == 'v':
            return r.choice(s.num)
        if k == 'c':
            return r.choice(NUMS)
        a = r.choice(s.arr)
        return 'len(%s)' % a if k == 'l' else '%s[%s]' % (a, self.index(s, a, 1))

    def num(self, s, d=0):
        r = self.r
        if d > 3 or r.random() < 0.25:
            return self.leaf(s)
        x = self.num(s, d + 1)
        k = r.random()
        if k < 0.02:
            return '(0 / 0)'
        if k < 0.03:
            return '(%s / 0)' % x
        if k < 0.55:
            return '(%s %s %s)' % (x, r.choice('+-*+-*/%'), self.num(s, d + 1))
        if k < 0.62:
            return '(%s %% %s)' % (x, r.choice(['2', '3', '8', '10', '1000', '0.5', '7', '1048576', '2147483648']))
        if k < 0.74:
            return '(%s %s %s)' % (x, r.choice('&|^'), self.num(s, d + 1))
        if k < 0.78:
            return '(%s %s %s)' % (x, r.choice(['<<', '>>']), r.choice(['1', '3', '31', '33', self.num(s, d + 2)]))
        if k < 0.80:
            return '(~%s)' % x
        if k < 0.83:
            return '(-%s)' % x
        if self.plain:
            return '%s(%s)' % (r.choice(PLAIN), x)
        if k < 0.94 or not self.fns:
            f = r.choice(FN1 + FN2 + ['clamp'])
            n = 1 if f in FN1 else 2 if f in FN2 else 3
            return '%s(%s)' % (f, ', '.join([x] + [self.num(s, d + 2) for _ in range(n - 1)]))
        f, params = r.choice(self.fns)
        return '%s(%s)' % (f, ', '.join(self.arg(t, s, d + 1) for t in params))

    def arg(self, t, s, d):
        if t == 'arr' and s.arr:
            return self.r.choice(s.arr)
        return self.cond(s, d + 1) if t == 'bool' else self.num(s, d + 1)

    def index(self, s, a, d):
        r = self.r
        k = r.random()
        if not self.dense and k < 0.005:
            return r.choice(['len(%s)' % a, '(len(%s) - 1)' % a, '(-1)', '(-0.5)'] + (s.idx or ['0']))
        if k < 0.6:
            return '(abs(floor(%s)) %% len(%s))' % (self.num(s, d + 1), a)
        if k < 0.9 and s.idx:
            i = r.choice(s.idx)
            return ('(abs(%s) %% len(%s))' if r.random() < 0.7 else '(%s %% len(%s))') % (i, a)
        if k < 0.998 or self.dense:
            return r.choice(['0', '(len(%s) - 1)' % a, '(-0.5)'])
        return self.num(s, d + 1)

    def cond(self, s, d=0):
        r = self.r
        if d > 3 or r.random() < 0.5:
            if s.bool and r.random() < 0.4:
                return r.choice(s.bool)
            if s.barr and r.random() < 0.2:
                a = r.choice(s.barr)
                return '%s[%s]' % (a, self.index(s, a, d + 1))
            if s.nul and r.random() < 0.1:
                return '(%s %s null)' % (r.choice(s.nul + s.num), r.choice(['==', '!=']))
            return '(%s %s %s)' % (self.num(s, d + 1), r.choice(['<', '<=', '>', '>=', '==', '!=']), self.num(s, d + 1))
        k = r.random()
        if k < 0.8:
            return '(%s %s %s)' % (self.cond(s, d + 1), '&&' if k < 0.4 else '||', self.cond(s, d + 1))
        if k < 0.95:
            return '(!%s)' % self.cond(s, d + 1)
        return '(%s %s %s)' % (self.cond(s, d + 1), r.choice(['==', '!=']), self.cond(s, d + 1))

    # ---------- інструкції ----------
    def declare(self, s, what):
        n = self.new(what[0])
        if what == 'num':
            self.p('var %s = %s' % (n, self.num(s)))
            s.num.append(n)
            s.mut.append(n)
        elif what == 'bool':
            self.p('var %s = %s' % (n, self.cond(s)))
            s.bool.append(n)
            s.mutbool.append(n)
        elif what == 'unset':
            self.p('var %s' % n)      # ціле 0
            s.nul.append(n)
            s.num.append(n)
            s.mut.append(n)
        else:
            self.p('var %s = null' % n)
            s.nul.append(n)

    def assign(self, s):
        n = self.r.choice(s.mut)
        op = self.r.choice(['+=', '-=', '*=']) if self.r.random() < 0.3 else '='
        self.p('%s %s %s' % (n, op, self.num(s)))

    def mixture(self, s):
        """те, на чому машинний код зупиняється"""
        r = self.r
        k = r.randrange(6)
        if k == 0 and s.num:
            self.p('if %s { print(%s) }' % (self.cond(s), r.choice(s.num)))
        elif k == 1 and s.mut:
            self.p('if %s { %s = %s }' % (self.cond(s), r.choice(s.mut), r.choice(JUNK)))
        elif k == 2 and s.arr:
            self.p('append(%s, %s)' % (r.choice(s.arr), self.num(s)))
        elif k == 3 and s.arr:
            self.p('if %s { %s[0] = %s }' % (self.cond(s), r.choice(s.arr), r.choice(JUNK[:3])))
        elif k == 4:
            self.p('try {')
            self.body(s, 3)
            self.p('} catch (e) {')
            self.p('    print(e)')
            self.p('}')
        elif s.fn:
            self.p('if %s { return %s }' % (self.cond(s), self.num(s)))
        elif s.mut:
            self.assign(s)

    def stmt(self, s, depth):
        r = self.r
        self.budget -= 1
        k = r.random() if self.budget >= 0 else 0.3
        if k < 0.15:
            self.declare(s, 'num' if k < 0.12 else 'bool')
        elif k < 0.17 and not self.dense:
            self.declare(s, 'unset' if k < 0.16 else 'zilch')
        elif k < 0.45 and s.mut:
            self.assign(s)
        elif k < 0.50 and s.mutbool:
            self.p('%s = %s' % (r.choice(s.mutbool), self.cond(s)))
        elif k < 0.60 and s.arr:
            a = r.choice(s.arr)
            self.p('%s[%s] = %s' % (a, self.index(s, a, 1), self.num(s)))
        elif k < 0.63 and s.barr:
            a = r.choice(s.barr)
            self.p('%s[%s] = %s' % (a, self.index(s, a, 1), self.cond(s)))
        elif k < 0.66 and s.mat:
            m = r.choice(s.mat)
            row = '%s[%s %% len(%s)]' % (m, 'abs(%s)' % r.choice(s.idx) if s.idx else '1', m)
            self.p('%s[abs(floor(%s)) %% len(%s)] = %s[0] + 1' % (row, self.num(s, 2), row, row))
        elif k < 0.80:
            self.p('if %s {' % self.cond(s))
            self.body(s, depth + 1)
            if r.random() < 0.5:
                self.p('} else {')
                self.body(s, depth + 1)
            self.p('}')
        elif k < 0.91 and self.loops < 3:
            self.loop(s, depth)
        elif k < 0.93 and s.loop:
            word = r.choice(['break', 'continue'])
            self.p('if %s { %s }' % (self.cond(s), word))
        elif not self.dense:
            self.mixture(s)
        elif s.mut:
            self.assign(s)

    def block(self, s, depth):
        for _ in range(self.r.randint(1, 4)):
            self.stmt(s, depth)

    def loop(self, s, depth):
        r = self.r
        self.loops += 1
        n = r.choice([3, 5, 8, 20] if self.loops > 1 or s.fn else [20, 50, 120])
        inner = Scope(s)
        i = self.new('i')
        if r.random() < 0.6:
            inner.loop = 'for'
            lo = '-3' if not self.dense and r.random() < 0.05 else r.choice('001')
            hi = str(n)
            if s.arr and r.random() < 0.4 and self.dense:
                hi = 'len(%s)' % r.choice(s.arr)
            self.p('for %s in %s..%s {' % (i, lo, hi))
            self.ind += 1
        else:
            inner.loop = 'while'
            self.p('var %s = 0' % i)
            self.p('while %s < %d%s {' % (i, n, '' if r.random() < 0.7 else ' && ' + self.cond(s)))
            self.ind += 1
            self.p('%s = %s + 1' % (i, i))
            s.num.append(i)
        inner.num.append(i)
        inner.idx = [i]
        self.block(inner, depth + 1)
        self.ind -= 1
        self.p('}')
        self.loops -= 1

    def crowd(self, s):
        """змінних більше, ніж регістрів; частина оголошена без значення (ціле 0), є копії y = x"""
        r = self.r
        for _ in range(r.randint(8, 13)):
            n = self.new('w')
            k = r.random()
            if k < 0.25:
                self.p('var %s' % n)
                if r.random() < 0.7:
                    self.p('%s = %s' % (n, r.choice(s.num)))
            elif k < 0.5:
                self.p('var %s = %s' % (n, r.choice(s.num)))
            else:
                self.p('var %s = %s + %s' % (n, r.choice(s.num), r.choice(NUMS)))
            s.num.append(n)
            s.mut.append(n)
        for _ in range(r.randint(2, 9)):
            if r.random() < 0.6:
                self.p('%s = %s' % (r.choice(s.mut), r.choice(s.num)))
            else:
                n = r.choice(s.mut)
                self.p('%s = %s' % (n, ' + '.join([n] * r.randint(2, 5))))

    def func(self, globs):
        r = self.r
        name = self.new('f')
        types = [r.choice(['num'] * 4 + ['arr', 'bool']) for _ in range(r.randint(1, 4))]
        s = Scope()
        s.fn = True
        names = []
        for t in types:
            n = self.new('p')
            names.append(n)
            getattr(s, t).append(n)
            if t == 'num':
                s.mut.append(n)
        self.plain = r.random() < 0.5
        s.num += globs
        if not s.num:
            s.num.append('1')
        self.budget = 14
        self.p('func %s(%s) {' % (name, ', '.join(names)))
        self.ind = 1
        deep = types[0] == 'num' and not self.plain and r.random() < 0.4
        if deep:
            self.p('if %s < 1 { return %s }' % (names[0], self.num(s, 2)))
        wide = r.random() < (0.8 if self.plain else 0.35)
        if wide:
            self.crowd(s)
        self.block(s, 1)
        self.block(s, 1)
        e = self.num(s, 1)
        if wide:
            # усі до одної - у відповідь: хибне значення не сховається
            e = ' + '.join([e] + ['%s * %d' % (v, k + 2) for k, v in enumerate(s.mut)])
        if deep:
            e += ' + %s(%s)' % (name, ', '.join(['(%s %% 6) - 1' % names[0]] + names[1:]))
        self.p('return ' + (e if self.dense or r.random() < 0.95 else self.cond(s)))
        self.ind = 0
        self.plain = False
        self.p('}')
        self.fns.append((name, types))

    def program(self):
        r = self.r
        globs = [self.new('g') for _ in range(r.randint(0, 2))]
        for g in globs:
            self.p('var %s = %s' % (g, r.choice(NUMS)))
        for _ in range(r.randint(0, 3)):
            self.func(globs)
        top = r.random() < 0.4        # цикл просто в програмі чи у функції
        if not top:
            self.p('func main() {')
            self.ind = 1
        s = Scope()
        s.num, s.mut = list(globs), list(globs)
        self.budget = 60
        for _ in range(r.randint(1, 3)):
            n = self.new('v')
            self.p('var %s = %s' % (n, r.choice(NUMS)))
            s.num.append(n)
            s.mut.append(n)
        if r.random() < 0.8:
            s.arr.append(self.new('a'))
            self.p('var %s = [%s]' % (s.arr[0], ', '.join(r.choice(NUMS) for _ in range(r.randint(1, 9)))))
        if r.random() < 0.3:
            s.barr.append(self.new('t'))
            self.p('var %s = [%s]' % (s.barr[0], ', '.join(r.choice(['true', 'false']) for _ in range(5))))
        if r.random() < 0.3:
            s.mat.append(self.new('m'))
            self.p('var %s = [[1, 2, 3], [4, 5], [6]]' % s.mat[0])
        if r.random() < 0.3 and not self.dense:
            s.str.append(self.new('s'))
            self.p('var %s = %s' % (s.str[0], r.choice(['"12"', '"abc"'])))
        for f, params in self.fns:
            i, n = self.new('i'), self.new('q')
            self.p('var %s = 0' % n)
            self.p('for %s in 0..%d {' % (i, r.choice([6, 20])))
            t = Scope(s)
            t.num = [i, i, i] + t.num
            self.p('    %s = %s(%s)' % (n, f, ', '.join(self.arg(x, t, 2) for x in params)))
            if r.random() < 0.5:
                self.p('    print(%s)' % n)
            self.p('}')
            self.p('print(%s)' % n)
        for _ in range(r.randint(1, 3)):
            self.loop(s, 0)
            for x in list(s.num):
                self.p('print(%s)' % x)
        for x in s.arr + s.barr + s.mat + s.bool:
            self.p('print(%s)' % x)
        if not top:
            self.ind = 0
            self.p('}')
            self.p('main()')
        return '\n'.join(self.out) + '\n'


def main():
    lo, hi, where = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
    for seed in range(lo, hi):
        s = seed
        while True:
            try:
                text = Gen(s).program()
                break
            except RecursionError:      # надто глибокий випадковий вираз
                s += 1000004
        with open(os.path.join(where, '%d.nx' % seed), 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)


main()
