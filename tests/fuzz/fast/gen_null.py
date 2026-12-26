#!/usr/bin/env python3
"""Випадкові програми для гарячих циклів (nyxvm-nx/fast.nx), частина 3: gen_null.py ВІД ДО ТЕКА -> ТЕКА/<зерно>.nx

Усе, де поруч зі структурою, масивом чи мапою буває null: дерева, ланцюжки, «найкраще досі - null», масиви з
дірками, функції, що повертають вузол або null, звертання до поля в null (помилка, яку ловить try, або кінець).
"""
import os
import random
import sys


class Gen:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.wild = seed % 3 == 0       # звертання до поля без перевірки на null
        self.out, self.ind, self.uid = [], 0, 0
        self.fns = []

    def p(self, line):
        self.out.append('    ' * self.ind + line)

    def new(self, prefix):
        self.uid += 1
        return prefix + str(self.uid)

    def one(self, *xs):
        return self.r.choice(xs)

    # s: {'num': [...], 'node': [...], 'arr': [...]} - видимі змінні; node й arr можуть бути null
    def num(self, s, d=0):
        k = self.r.random()
        if d > 2 or k < 0.3:
            return self.one(*(s['num'] + ['1', '2', '0.5', '7']))
        if k < 0.55:
            return '(%s %s %s)' % (self.num(s, d + 1), self.one('+', '-', '*', '%'), self.num(s, d + 1))
        if k < 0.7:
            return 'size(%s)' % self.node(s, d + 1)
        if k < 0.8:
            return 'count(%s)' % self.arr(s, d + 1)
        if self.wild and k < 0.9:
            return self.one('%s.v' % self.node(s, 3), 'len(%s)' % self.arr(s, 3), '%s[0].v' % self.arr(s, 3), '%s.l.v' % self.node(s, 3))
        f = [x for x in self.fns if x[2] == 'num']
        if f and d < 2:
            return self.call(self.r.choice(f), s, d)
        return 'val(%s)' % self.node(s, d + 1)

    def node(self, s, d=0):
        k = self.r.random()
        if d > 2 or k < 0.45:
            return self.one(*(s['node'] * 3 + ['root', 'null'] if self.r.random() < 0.3 else s['node'] + ['root']))
        if k < 0.6:
            return 'left(%s)' % self.node(s, d + 1)
        if k < 0.7:
            return 'N { v: %s, l: %s, r: %s, k: %s, s: "ю" }' % (self.num(s, 3), self.node(s, 3), self.node(s, 3), self.arr(s, 3))
        if k < 0.8:
            return 'at(%s, %s)' % (self.arr(s, d + 1), self.num(s, 3))
        if k < 0.86:
            return 'mapGet(box, %s)' % self.one('"a"', '"b"', '"нема"')
        if self.wild and k < 0.94:
            return self.one('%s.l' % self.node(s, 3), '%s.r' % self.node(s, 3), '%s[gi %% 2]' % self.arr(s, 3), 'odd(%s)' % self.node(s, 3))
        f = [x for x in self.fns if x[2] == 'node']
        if f and d < 2:
            return self.call(self.r.choice(f), s, d)
        return 'root.%s' % self.one('l', 'r')

    def arr(self, s, d=0):
        k = self.r.random()
        if d > 2 or k < 0.5:
            return self.one(*(s['arr'] + ['pool']))
        if k < 0.6:
            return 'null'
        if k < 0.75:
            return '[%s]' % ', '.join(self.node(s, 3) for _ in range(self.r.randint(1, 3)))
        f = [x for x in self.fns if x[2] == 'arr']
        if f and d < 2:
            return self.call(self.r.choice(f), s, d)
        return 'kids(%s)' % self.node(s, d + 1)

    def ex(self, t, s, d=0):
        return {'num': self.num, 'node': self.node, 'arr': self.arr}[t](s, d)

    def call(self, f, s, d):
        args = [self.ex(t, s, d + 1) for t in f[1]]
        if f[3] and self.r.random() < 0.5:
            v = self.one(*(s['node'] + ['root']))
            if v == 'root' or self.wild:
                return '%s.m%s(%s)' % (v, f[0], ', '.join(args[1:]))
        return '%s(%s)' % (f[0], ', '.join(args))

    def cond(self, s, d=0):
        k = self.r.random()
        if k < 0.55:
            return '%s %s null' % (self.one(self.node, self.arr)(s, 2), self.one('==', '!='))
        if k < 0.65:
            return 'null %s %s' % (self.one('==', '!='), self.node(s, 2))
        if k < 0.7:
            return 'half(%s) %s null' % (self.num(s, 2), self.one('==', '!='))
        if k < 0.85 or d > 1:
            return '%s %s %s' % (self.num(s, 2), self.one('<', '>', '==', '!='), self.num(s, 2))
        return '(%s) %s (%s)' % (self.cond(s, d + 1), self.one('&&', '||'), self.cond(s, d + 1))

    def stmt(self, s, w, fn, depth):
        k = self.r.random()
        if k < 0.2:
            t = self.one('num', 'node', 'node', 'arr')
            n = self.new(t[0])
            self.p('var %s = %s' % (n, 'null' if t != 'num' and self.r.random() < 0.4 else self.ex(t, s)))
            s[t].append(n)
            w[t].append(n)
        elif k < 0.45:
            t = self.one(*[t for t in w if w[t]] or ['none'])
            if t != 'none':
                self.p('%s = %s' % (self.r.choice(w[t]), 'null' if t != 'num' and self.r.random() < 0.2 else self.ex(t, s)))
        elif k < 0.6 and s['node']:
            o = self.r.choice(s['node'])
            f, t = self.one(('v', 'num'), ('l', 'node'), ('r', 'node'), ('k', 'arr'))
            val = 'null' if t != 'num' and self.r.random() < 0.3 else self.ex(t, s, 1)
            line = '%s.%s = %s' % (o, f, val)
            self.p(line if self.wild and self.r.random() < 0.5 else 'if %s != null { %s }' % (o, line))
        elif k < 0.7:
            a = self.one(*(s['arr'] + ['pool']))
            line = self.one('if len(%s) < 30 { append(%s, %s) }' % (a, a, self.node(s, 1)),
                            'if len(%s) > 0 { %s[%s %% len(%s)] = %s }' % (a, a, 'gi', a, self.node(s, 1)))
            if self.wild and self.r.random() < 0.3:
                line = 'append(%s, %s)' % (a, self.node(s, 1))
            self.p(line if a == 'pool' or (self.wild and self.r.random() < 0.5) else 'if %s != null { %s }' % (a, line))
            if self.wild and w['num'] and self.r.random() < 0.3:
                self.p('if gi %% 19 == 18 { %s = null }' % self.r.choice(w['num']))
        elif k < 0.85 and depth < 3:
            self.p('if %s {' % self.cond(s))
            self.block(s, w, fn, depth + 1)
            if self.r.random() < 0.4:
                self.p('} else {')
                self.block(s, w, fn, depth + 1)
            self.p('}')
        elif k < 0.95 and depth < 2:
            # іти ланцюжком, доки не null (межа - бо вузли бувають замкнені в коло)
            c, i = self.new('c'), self.new('i')
            self.p('var %s = %s' % (c, self.node(s, 1)))
            self.p('var %s = 0' % i)
            self.p('while %s != null && %s < %d {' % (c, i, self.one(5, 20)))
            inner = {t: list(s[t]) for t in s}
            inner['node'].append(c)
            inner['num'].append(i)
            self.block(inner, w, fn, depth + 1)
            self.p('    %s = %s + 1' % (i, i))
            self.p('    %s = %s.%s' % (c, c, self.one('l', 'r')))
            self.p('}')
        elif fn:
            self.p('if %s { return %s }' % (self.cond(s), 'null' if fn != 'num' and self.r.random() < 0.6 else self.ex(fn, s, 1)))

    def block(self, s, w, fn, depth):
        s = {t: list(s[t]) for t in s}
        w = {t: list(w[t]) for t in w}
        self.ind += 1
        for _ in range(self.r.randint(1, 3)):
            self.stmt(s, w, fn, depth)
        self.ind -= 1

    def func(self):
        name, ret = self.new('f'), self.one('num', 'node', 'node', 'arr')
        types = [self.one('num', 'node', 'node', 'arr') for _ in range(self.r.randint(1, 3))]
        names = [self.new('p') for _ in types]
        s = {'num': ['gi'], 'node': [], 'arr': []}
        w = {'num': [], 'node': [], 'arr': []}
        for n, t in zip(names, types):
            s[t].append(n)
            w[t].append(n)
        self.p('func %s(%s) {' % (name, ', '.join(names)))
        self.p('    fuel = fuel - 1')
        self.p('    if fuel < 0 { return %s }' % ('0' if ret == 'num' else 'null'))
        fns = self.fns
        if self.r.random() < 0.4:
            self.fns = fns + [(name, types, ret, False)]        # і сама себе
        self.block(s, w, ret, 0)
        self.block(s, w, ret, 1)
        self.p('    return %s' % self.ex(ret, s))
        self.p('}')
        self.fns = fns + [(name, types, ret, types[0] == 'node')]
        self.methods.append('    func m%s(%s) { return %s(self%s) }' % (name, ', '.join(names[1:]), name, ''.join(', ' + n for n in names[1:]))
                            if types[0] == 'node' else '')

    def program(self):
        self.methods = []
        for _ in range(self.r.randint(1, 4)):
            self.func()
        fns, self.out = self.out, []
        self.out += ['struct N {', '    v: f64', '    l: f64', '    r: f64', '    k: f64', '    s: string'] + [m for m in self.methods if m] + ['}']
        self.out += '''func size(n) { return sizeTo(n, 6) }
func sizeTo(n, d) { if n == null || d == 0 { return 0 }  return 1 + sizeTo(n.l, d - 1) + sizeTo(n.r, d - 1) }
func count(a) { if a == null { return 0 }  var c = 0  for x in a { if x != null { c = c + 1 } }  return c }
func val(n) { if n == null { return 0 - 1 }  return n.v }
func left(n) { if n != null { return n.l }  return null }
func odd(n) { if gi % 17 == 16 { return 5 }  if gi % 17 == 15 { return "ні" }  return n }
func half(k) { if k % 2 == 0 { return k / 2 }  return null }
func kids(n) { if n == null { return null }  return n.k }
func at(a, i) { if a == null || len(a) == 0 { return null }  return a[floor(abs(i)) % len(a)] }
func make(d) { if d == 0 { return null }  return N { v: d, l: make(d - 1), r: make(d - 2 + d % 2), k: null, s: "т" + d } }
func fresh() { var t = make(3)  t.k = [null, t, t.l]  return t }
func show(n, d) {
    if n == null { return "-" }
    if d == 0 { return "." }
    var o = "" + n.v + n.s + "(" + show(n.l, d - 1) + show(n.r, d - 1)
    if n.k != null { for x in n.k { o = o + "," + show(x, 0) } }
    return o + ")"
}
var fuel = 0
var gi = 0
var root = fresh()
var pool = [null, root, make(2), null, make(1)]
var box = newMap()
mapSet(box, "a", root)
mapSet(box, "b", null)'''.split('\n')
        self.out += fns
        top = self.r.random() < 0.4
        self.ind = 0
        if not top:
            self.p('func main() {')
            self.ind = 1
        s = {'num': ['gi'], 'node': ['cur', 'best'], 'arr': ['pool', 'some']}
        w = {'num': [], 'node': ['cur', 'best'], 'arr': ['some']}
        self.p('var cur = %s' % self.one('null', 'root', 'make(2)'))
        self.p('var best = null')
        self.p('var some = %s' % self.one('null', '[null]', '[root, null]'))
        for f in self.fns:
            i = self.new('i')
            self.p('for %s in 0..%d {' % (i, self.one(8, 30, 60)))
            self.p('    gi = %s' % i)
            self.p('    fuel = 60')
            self.p('    if %s %% 10 == 0 { root = fresh()  pool = [null, root, make(2), null, make(1)] }' % i)
            self.p('    try {')
            self.ind += 1
            inner = {t: list(s[t]) for t in s}
            inner['num'].append(i)
            self.block(inner, w, None, 1)
            g = self.new('g')
            self.p('    var %s = %s' % (g, self.call(f, inner, 0)))
            self.p('    print(%s)' % {'num': g, 'node': 'show(%s, 3)' % g, 'arr': 'count(%s)' % g}[f[2]])
            self.ind -= 1
            self.p('    } catch (e) { print(e) }')
            self.p('    if best == null || (cur != null && val(cur) > val(best)) { best = cur }')
            self.p('}')
            self.p('print(show(cur, 3) + show(best, 3) + count(some))')
        self.p('for x in pool { print(show(x, 3)) }')
        if not top:
            self.ind = 0
            self.p('}')
            self.p('main()')
        return '\n'.join(self.out) + '\n'


def main():
    lo, hi, where = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
    for seed in range(lo, hi):
        with open(os.path.join(where, '%d.nx' % seed), 'w', encoding='utf-8', newline='\n') as f:
            f.write(Gen(seed).program())


main()
