#!/usr/bin/env python3
"""Випадкові програми для гарячих циклів (nyxvm-nx/fast.nx), частина 5: gen_lam.py ВІД ДО ТЕКА -> ТЕКА/<зерно>.nx

Лямбди: захоплені змінні всіх типів (і null, і ще не оголошені), запис у них, лямбди в масивах, у лямбдах і з функцій,
виклики назад (sort, mapArr, filter, reduce), різні типи на тому самому місці, помилки всередині (індекс, null) і try.
"""
import os
import random
import sys

TYPES = ('num', 'str', 'arr', 'box', 'map', 'bool')


class Gen:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.wild = seed % 3 == 0       # бувають помилки й null
        self.out, self.ind, self.uid = [], 0, 0

    def p(self, line):
        self.out.append('    ' * self.ind + line)

    def new(self, prefix):
        self.uid += 1
        return prefix + str(self.uid)

    def one(self, *xs):
        return self.r.choice(xs)

    def pick(self, s, t, *more):
        return self.r.choice([n for n, k in s if k == t] + list(more))

    def ex(self, s, t, d=0):
        r = self.r.random()
        if t == 'num':
            if d > 2 or r < 0.35:
                return self.pick(s, 'num', '1', '3', '0.5')
            if r < 0.65:
                return '(%s %s %s)' % (self.ex(s, 'num', d + 1), self.one('+', '-', '*', '%'), self.ex(s, 'num', d + 1))
            if r < 0.75:
                return 'len(%s)' % self.ex(s, self.one('str', 'arr'), d + 1)
            if r < 0.85:
                i = self.ex(s, 'num', d + 1)
                return '%s[%s]' % (self.pick(s, 'arr', 'g_arr'), i if self.wild and self.r.random() < 0.15 else 'idx(%s)' % i)
            if r < 0.92:
                return self.pick(s, 'box', 'g_box') + self.one('.x', '.y', '.sum(1)')
            f = [n for n, k in s if k in ('f0', 'f1', 'f2')]
            if f:
                n = self.r.choice(f)
                k = dict(s)[n]
                a = int(k[1]) or self.one(0, 0, 1, 2)
                return '%s(%s)' % (n, ', '.join(self.ex(s, 'num', d + 1) for _ in range(a)))
            return 'n0(mapGet(%s, "a"))' % self.pick(s, 'map', 'g_map')
        if t == 'str':
            if d > 2 or r < 0.5:
                return self.pick(s, 'str', '"ю"', '"слово"')
            return 'cut(%s + %s)' % (self.ex(s, 'str', d + 1), self.ex(s, self.one('num', 'str'), d + 1))
        if t == 'arr':
            return self.pick(s, 'arr', 'g_arr', '[%s, 2, 1]' % self.ex(s, 'num', 2))
        if t == 'box':
            return self.pick(s, 'box', 'g_box', 'Box { x: %s, y: 2 }' % self.ex(s, 'num', 2))
        if t == 'map':
            return self.pick(s, 'map', 'g_map')
        return self.one('%s %s %s' % (self.ex(s, 'num', 2), self.one('<', '>', '=='), self.ex(s, 'num', 2)),
                        '%s == %s' % (self.ex(s, 'str', 2), self.ex(s, 'str', 2)), self.pick(s, 'bool', 'true'))

    def lam(self, s, ptypes, ret, depth):
        """текст лямбди; s - що вона бачить"""
        if not ptypes and self.r.random() < 0.5:
            # перша інструкція - одразу виклик
            return 'func() { return seven() %s %s }' % (self.one('+', '*'), self.ex(s, 'num', 2))
        ps = [self.new('p') for _ in ptypes]
        inner = s + list(zip(ps, ptypes))
        if self.r.random() < 0.4:
            return 'func(%s) { return %s }' % (', '.join(ps), self.ex(inner, ret))
        save, self.out = self.out, []
        self.ind += 1
        if ps and self.wild and self.r.random() < 0.3:
            self.p('if %s == null { return %s }' % (ps[0], self.ex(s, ret, 1)))
        self.body(inner, depth + 1, ret)
        self.p('return %s' % self.ex(inner, ret))
        self.ind -= 1
        text = '\n'.join(self.out)
        self.out = save
        return 'func(%s) {\n%s\n%s}' % (', '.join(ps), text, '    ' * self.ind)

    def body(self, s, depth, ret=None):
        s = list(s)
        for _ in range(self.r.randint(1, 4)):
            k = self.r.random()
            if k < 0.25:
                t = self.one(*TYPES)
                n = self.new(t[0])
                self.p('var %s = %s' % (n, 'null' if self.wild and self.r.random() < 0.1 else self.ex(s, t)))
                s.append((n, t))
            elif k < 0.4:
                t = self.one('num', 'str', 'num', 'bool')
                v = [n for n, q in s if q == t and n != 'i']
                if v:
                    self.p('%s = %s' % (self.r.choice(v), self.ex(s, t)))
            elif k < 0.45 and depth < 3:
                # без параметрів; зайві аргументи така бере
                n = self.new('f')
                self.p('var %s = %s' % (n, self.lam(s, [], 'num', depth)))
                s.append((n, 'f0'))
            elif k < 0.55 and depth < 3:
                n, a = self.new('f'), self.one(1, 1, 2)
                self.p('var %s = %s' % (n, self.lam(s, ['num'] * a, 'num', depth)))
                s.append((n, 'f%d' % a))
            elif k < 0.75 and depth < 3:
                self.back(s, depth)
            elif k < 0.85:
                self.p('if %s {' % self.ex(s, 'bool'))
                self.ind += 1
                t = self.one('num', 'str')
                self.p('total = total + n0(%s)' % self.ex(s, 'num') if depth == 0 else 'g_n = n0(%s) %% 1000' % self.ex(s, 'num'))
                if ret and self.r.random() < 0.4:
                    self.p('return %s' % self.ex(s, ret if self.r.random() < 0.9 else t))
                self.ind -= 1
                self.p('}')
            else:
                self.p('%s = %s' % ('total' if depth == 0 else 'g_n', ('n0(%s)' if depth == 0 else 'n0(%s) %% 1000') % self.ex(s, 'num')))

    def back(self, s, depth):
        """виклик назад із вбудованої"""
        k = self.r.random()
        src = self.one('g_arr', 'g_long', self.pick(s, 'arr', 'g_arr'))
        n = self.new('a')
        if k < 0.3:
            text = 'sort(%s, func(q1, q2) { return %s })' % (src, self.one(
                'q1 - q2', 'q2 - q1', 'abs(q1 - %s) - abs(q2 - 3)' % self.pick(s, 'num', 'g_n'),
                '(q1 * %s) %% 7 - (q2 * 3) %% 7' % self.pick(s, 'num', '3')))
        elif k < 0.6:
            f0 = [n for n, q in s if q == 'f0']
            text = 'mapArr(%s, %s)' % (src, self.r.choice(f0) if f0 and self.r.random() < 0.5 else self.lam(s, ['num'], 'num', depth))
        elif k < 0.8:
            text = 'filter(%s, %s)' % (src, self.lam(s, ['num'], 'bool', depth))
        else:
            self.p('total = total + n0(reduce(%s, %s, %s))' % (src, self.lam(s, ['num', 'num'], 'num', depth), self.ex(s, 'num', 2))
                   if depth == 0 else 'g_n = len(mapArr(%s, func(x) { return "" + x }))' % src)
            return
        if depth == 0 and self.r.random() < 0.6:
            self.p('total = total + n0(sumOf(%s))' % text)
        else:
            self.p('var %s = %s' % (n, text))
            s.append((n, 'arr'))

    def program(self):
        self.out += '''struct Box { x: f64 y: f64 func sum(k) { return self.x + self.y * k } }
func n0(x) { if x == null || !isNumber(x) || x != x || abs(x) > 1000000000 { return 1 }  return x }
func idx(x) { if x != x || abs(x) > 1000000 { return 0 }  return floor(abs(x)) % 3 }
func cut(s) { if len(s) > 30 { return "довге" }  return s }
func sumOf(a) { var s = 0  for x in a { s = s + n0(x) }  return s }
var g_arr = [5, 2, 9]
var g_long = []
for i in 0..60 { append(g_long, (i * 37) % 53) }
var g_box = Box { x: 3, y: 4 }
var g_map = newMap()
mapSet(g_map, "a", 11)
var g_n = 7
func seven() { return g_n % 9 }
var g_plain = func() { return seven() + 1 }'''.split('\n')
        fns = []
        for _ in range(self.r.randint(1, 3)):
            # функція, що віддає лямбду із захопленим параметром
            n, t = self.new('make'), self.one(*TYPES)
            self.p('func %s(z) {' % n)
            self.ind += 1
            a = self.one(1, 2, 0)
            self.p('return %s' % self.lam([('z', t)], ['num'] * a, 'num', 1))
            self.ind -= 1
            self.p('}')
            fns.append((n, t, a))
        self.p('func work(n) {')
        self.ind += 1
        self.p('var total = 0')
        s = [('g_plain', 'f0')]
        for t in TYPES:
            v = self.new(t[0])
            self.p('var %s = %s' % (v, self.ex(s, t, 1)))
            s.append((v, t))
        outer = []
        for n, t, a in fns:
            v = self.new('f')
            other = self.one(*TYPES) if self.wild and self.r.random() < 0.3 else t
            self.p('var %s = %s(%s)' % (v, n, self.ex(s, other, 1)))
            outer.append((v, 'f%d' % a))
        s += outer
        self.p('for i in 0..n {')
        self.ind += 1
        if self.wild:
            self.p('try {')
            self.ind += 1
        self.body(s + [('i', 'num')], 0)
        f, a = self.r.choice(outer)
        self.p('total = n0(total) + n0(%s(%s))' % (f, ', '.join(['i'] * int(a[1]))))
        if self.wild:
            self.ind -= 1
            self.p('} catch (e) { total = n0(total) + len("" + e) }')
        self.ind -= 1
        self.p('}')
        self.p('return total')
        self.ind -= 1
        self.p('}')
        for n in (40, 150):
            self.p('print(work(%d))' % n)
        self.p('print(g_n)')
        # помилка без try: рядки, traceback
        if self.wild:
            self.p('for k in 0..50 { mapArr([k %% 3, 1], func(x) { return g_arr[x + floor(k / %d)] }) }' % self.one(20, 45, 80))
        return '\n'.join(self.out) + '\n'


def main():
    a, b, out = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
    for seed in range(a, b):
        with open(os.path.join(out, '%d.nx' % seed), 'w', encoding='utf-8') as f:
            f.write(Gen(seed).program())


if __name__ == '__main__':
    main()
