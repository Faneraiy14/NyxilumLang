#!/usr/bin/env python3
"""Випадкові програми для гарячих циклів (nyxvm-nx/fast.nx), частина 4: gen_map.py ВІД ДО ТЕКА -> ТЕКА/<зерно>.nx

Мапи: newMap, mapSet, mapGet, mapHas, mapRemove, mapKeys, mapValues з ключами всіх типів, мапи в мапах, null серед
значень і ключів, нові мапи в циклі, функції, що беруть і повертають мапи, помилки (null-ключ, null замість мапи).
"""
import os
import random
import sys

TYPES = ('num', 'str', 'mn', 'ms', 'mm')


class Gen:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.wild = seed % 3 == 0       # без перевірок на null
        self.out, self.ind, self.uid = [], 0, 0
        self.fns = []

    def p(self, line):
        self.out.append('    ' * self.ind + line)

    def new(self, prefix):
        self.uid += 1
        return prefix + str(self.uid)

    def one(self, *xs):
        return self.r.choice(xs)

    def call(self, t, s, d):
        f = [x for x in self.fns if x[2] == t]
        if not f:
            return None
        f = self.r.choice(f)
        return '%s(%s)' % (f[0], ', '.join(self.ex(a, s, d + 1) for a in f[1]))

    def key(self, s, d=0):
        k = self.r.random()
        n = self.num(s, 2)
        if k < 0.35:
            return '%s %% %d' % (n, self.one(3, 7, 40))
        if k < 0.55:
            return self.one('"a"', '"б"', '"довгий ключ"', '"x" + %s %% 5' % n)
        if k < 0.65:
            return 'text[abs(floor(%s)) %% len(text)]' % n
        if k < 0.75:
            return self.str(s, 2)
        if k < 0.82:
            return self.one('%s > 2' % n, 'true')
        if k < 0.9:
            return self.one('arrs[gi % 3]', 'box', '0.5', '0 - 0')
        if self.wild and k < 0.95:
            return self.one('null', 'maybe[gi % 4]', 'mapGet(%s, "a")' % self.ex('mn', s, 3))
        return n

    def num(self, s, d=0):
        k = self.r.random()
        if d > 2 or k < 0.35:
            return self.one(*(s['num'] + ['1', '3', '0.5', '11']))
        if k < 0.55:
            return '(%s %s %s)' % (self.num(s, d + 1), self.one('+', '-', '*', '%'), self.num(s, d + 1))
        if k < 0.75:
            g = 'mapGet(%s, %s)' % (self.ex('mn', s, d + 1), self.key(s, d + 1))
            return g if self.wild and self.r.random() < 0.4 else 'or0(%s)' % g
        if k < 0.85:
            return 'len(%s(%s))' % (self.one('mapKeys', 'mapValues'), self.ex(self.one('mn', 'ms', 'mm'), s, d + 1))
        if k < 0.9:
            return 'len(%s)' % self.str(s, d + 1)
        return self.call('num', s, d) if d < 2 and self.call('num', s, 3) else 'gi'

    def str(self, s, d=0):
        k = self.r.random()
        if d > 2 or k < 0.4:
            return self.one(*(s['str'] + ['"ю"', '"слово"']))
        if k < 0.6:
            return '("%s" + %s)' % (self.one('n', 'к', ''), self.num(s, d + 1))
        if k < 0.85:
            return 'orS(mapGet(%s, %s))' % (self.ex('ms', s, d + 1), self.key(s, d + 1))
        return (self.call('str', s, d) if d < 2 else None) or '"кінець"'

    def ex(self, t, s, d=0):
        if t == 'num':
            return self.num(s, d)
        if t == 'str':
            return self.str(s, d)
        k = self.r.random()
        if d > 2 or k < 0.6:
            return self.one(*(s[t] + ['g_' + t]))
        if k < 0.72:
            return self.one('newMap()', {'mn': 'with2(gi, 1)', 'ms': 'with2("т", "у")', 'mm': 'with2(g_mn, with2(1, 2))'}[t])
        if t == 'mn' and k < 0.88:
            g = 'mapGet(%s, %s)' % (self.ex('mm', s, d + 1), self.key(s, d + 1))
            return g if self.wild and self.r.random() < 0.3 else 'orM(%s)' % g
        return (self.call(t, s, d) if d < 2 else None) or 'g_' + t

    def cond(self, s):
        k = self.r.random()
        if k < 0.45:
            return '%smapHas(%s, %s)' % (self.one('', '!'), self.ex(self.one('mn', 'ms', 'mm'), s, 2), self.key(s, 2))
        if k < 0.6:
            return 'mapGet(%s, %s) %s null' % (self.ex(self.one('mn', 'ms', 'mm'), s, 2), self.key(s, 2), self.one('==', '!='))
        if k < 0.75:
            return 'mapRemove(%s, %s)' % (self.ex(self.one('mn', 'ms', 'mm'), s, 2), self.key(s, 2))
        return '%s %s %s' % (self.num(s, 2), self.one('<', '>', '==', '!='), self.num(s, 2))

    def stmt(self, s, w, fn, depth):
        k = self.r.random()
        if k < 0.18:
            t = self.one(*TYPES)
            n = self.new(t[0])
            self.p('var %s = %s' % (n, self.ex(t, s)))
            s[t].append(n)
            w[t].append(n)
        elif k < 0.3:
            t = self.one(*TYPES)
            if w[t]:
                self.p('%s = %s' % (self.r.choice(w[t]), self.ex(t, s)))
        elif k < 0.62:
            t = self.one('mn', 'mn', 'ms', 'mm')
            v = self.ex({'mn': 'num', 'ms': 'str', 'mm': 'mn'}[t], s, 1)
            if self.r.random() < 0.1:
                v = self.one('null', 'none')
            m, key = self.ex(t, s, 2), self.key(s)
            # мапа мап не має містити саму себе, а решта - рости без кінця
            self.p('if len(mapKeys(%s)) < 60 { mapSet(%s, %s, %s) }' % (m, m, key, v) if '(' not in m else 'mapSet(%s, %s, %s)' % (m, key, v))
        elif k < 0.7:
            self.p('mapRemove(%s, %s)' % (self.ex(self.one('mn', 'ms', 'mm'), s, 2), self.key(s)))
        elif k < 0.84 and depth < 3:
            self.p('if %s {' % self.cond(s))
            self.block(s, w, fn, depth + 1)
            if self.r.random() < 0.4:
                self.p('} else {')
                self.block(s, w, fn, depth + 1)
            self.p('}')
        elif k < 0.94 and depth < 2:
            i = self.new('i')
            self.p('for %s in 0..%d {' % (i, self.one(4, 9)))
            inner = {t: list(s[t]) for t in s}
            inner['num'].append(i)
            self.block(inner, w, fn, depth + 1)
            self.p('}')
        elif fn:
            self.p('if %s { return %s }' % (self.cond(s), self.ex(fn, s, 1)))

    def block(self, s, w, fn, depth):
        s = {t: list(s[t]) for t in s}
        w = {t: list(w[t]) for t in w}
        self.ind += 1
        for _ in range(self.r.randint(1, 4)):
            self.stmt(s, w, fn, depth)
        self.ind -= 1

    def func(self):
        name, ret = self.new('f'), self.one(*TYPES)
        types = [self.one(*TYPES) for _ in range(self.r.randint(1, 3))]
        names = [self.new('p') for _ in types]
        s = {t: [] for t in TYPES}
        w = {t: [] for t in TYPES}
        s['num'].append('gi')
        for n, t in zip(names, types):
            s[t].append(n)
            w[t].append(n)
        self.p('func %s(%s) {' % (name, ', '.join(names)))
        self.block(s, w, ret, 1)
        self.p('    return %s' % self.ex(ret, s, 1))
        self.p('}')
        self.fns.append((name, types, ret))

    def program(self):
        for _ in range(self.r.randint(1, 4)):
            self.func()
        fns, self.out = self.out, []
        self.out += '''struct Box { v: f64 }
func or0(x) { if x == null || !isNumber(x) { return 0 }  return x }
func orS(x) { if x == null || !isString(x) { return "-" }  if len(x) > 40 { return "довге" }  return x }
func orM(x) { if x == null { return newMap() }  return x }
func show(m) {
    var o = ""
    var vs = mapValues(m)
    var i = 0
    for k in mapKeys(m) {
        var v = vs[i]
        i = i + 1
        if isNumber(k) || isString(k) || isBool(k) { o = o + k } else { o = o + "?" }
        if v == null || isNumber(v) || isString(v) { o = o + "=" + v + ";" } else { o = o + "=(" + len(mapKeys(v)) + ");" }
    }
    return o
}
var none
var gi = 0
var text = "мапаabc"
var box = Box { v: 1 }
var arrs = [[1], [1], [2]]
var maybe = [1, "a", null, 3]
func with2(a, b) {
    var m = newMap()
    mapSet(m, "a", a)
    mapSet(m, 2, b)
    return m
}
func fill() {
    g_mn = with2(1, 5)
    g_ms = with2("один", "два")
    g_mm = with2(with2(3, 4), with2(0, 7))
}
var g_mn = null
var g_ms = null
var g_mm = null
fill()'''.split('\n')
        self.out += fns
        top = self.r.random() < 0.3
        self.ind = 0
        if not top:
            self.p('func main() {')
            self.ind = 1
        for f in self.fns:
            i = self.new('i')
            self.p('for %s in 0..%d {' % (i, self.one(20, 60, 150)))
            self.p('    gi = %s' % i)
            self.p('    if %s %% %d == 0 { fill() }' % (i, self.one(7, 20)))
            self.p('    try {')
            self.ind += 1
            s = {t: [] for t in TYPES}
            s['num'] += ['gi', i]
            self.block(s, {t: [] for t in TYPES}, None, 1)
            g = self.new('g')
            self.p('    var %s = %s(%s)' % (g, f[0], ', '.join(self.ex(a, s, 1) for a in f[1])))
            self.p('    print(%s)' % (g if f[2] in ('num', 'str') else 'show(%s)' % g))
            self.ind -= 1
            self.p('    } catch (e) { print(e) }')
            self.p('}')
            self.p('print(show(g_mn) + show(g_ms) + show(g_mm))')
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
