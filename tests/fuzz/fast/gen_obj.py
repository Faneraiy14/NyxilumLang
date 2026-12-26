#!/usr/bin/env python3
"""Випадкові програми для гарячих циклів (nyxvm-nx/fast.nx), частина 2: gen_obj.py ВІД ДО ТЕКА -> ТЕКА/<зерно>.nx

gen.py - числа й масиви, а тут усе інше: рядки (символи, порівняння, склеювання, вбудовані), структури (поля всіх
типів, спільні посилання, різний порядок полів), мапи, append, і функції, що щось змінюють поза собою (глобальні,
поля, елементи), зокрема рекурсивні й з помилкою посередині. Значення завжди друкуються повністю (toJson).
"""
import os
import random
import sys

STRS = ['""', '"a"', '"b"', '"ab"', '"так"', '"довгий рядок, понад вісім"', '" "', '"\\u4e2d"', '"12"', '"x,y,z"']
NUMS = ['0', '1', '2', '3', '7', '0.5', '10', '100', '(-1)', '1000003', '0.1']
TYPES = ['num', 'str', 'bool', 'obj', 'arr', 'sarr', 'oarr', 'map']
FIELDS = [('n', 'num'), ('m', 'num'), ('s', 'str'), ('b', 'bool'), ('a', 'arr'), ('q', 'obj')]


class Scope:
    def __init__(self, other=None, fn=False):
        self.v = {t: list(other.v[t]) if other else [] for t in TYPES}     # видимі змінні
        self.w = {t: list(other.w[t]) if other else [] for t in TYPES}     # у які можна писати
        self.loop = other.loop if other else False
        self.idx = other.idx if other else None
        self.fn = other.fn if other else fn


class Gen:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.wild = seed % 3 == 0       # з помилками й зміною типів
        self.plain = False      # функція, в якій нема жодного виклику: її локальні живуть лише в регістрах
        self.out, self.ind, self.uid, self.loops, self.budget = [], 0, 0, 0, 0
        self.fns = []
        self.methods = []
        self.twins = []
        self.mixes = []

    def p(self, line):
        self.out.append('    ' * self.ind + line)

    def new(self, prefix):
        self.uid += 1
        return prefix + str(self.uid)

    def pick(self, *pairs):
        """(вага, що) або (вага, що, True) - останнє робить виклик, у plain такого не беремо"""
        pairs = [x for x in pairs if x[0] > 0 and not (self.plain and len(x) > 2)]
        k = self.r.random() * sum(x[0] for x in pairs)
        for w, f, *_ in pairs:
            k -= w
            if k < 0:
                return f()
        return pairs[-1][1]()

    # ---------- вирази ----------
    def ex(self, t, s, d=0):
        return getattr(self, 'e_' + t)(s, d)

    def val(self, t, s, d=0):
        """те, що десь збережуть: рядок - обрізаний, бо s = s + s у циклі з'їло б усю пам'ять"""
        e = self.ex(t, s, d)
        return 'cut(%s)' % e if t == 'str' and '(' in e and not self.plain else e

    def var(self, t, s):
        return self.r.choice(s.v[t])

    def call(self, t, s, d):
        f = self.r.choice([x for x in self.fns if x[2] == t])
        if f[1][0] == 'obj' and s.v['obj'] and self.r.random() < 0.7 and f[3]:
            return '%s.%s(%s)' % (self.var('obj', s), f[3], ', '.join(self.ex(x, s, d + 1) for x in f[1][1:]))
        name = f[0] if self.r.random() < 0.7 else 'v' + f[0]       # напряму чи через змінну з функцією
        return '%s(%s)' % (name, ', '.join(self.ex(x, s, d + 1) for x in f[1]))

    def has(self, t, d):
        return 1.5 if d < 2 and any(x[2] == t for x in self.fns) else 0

    def at(self, a, s, d):
        """індекс, який майже завжди в межах (масив не порожній)"""
        if self.wild and self.r.random() < 0.004:
            return self.r.choice(['(-1)', 'len(%s)' % a, '5000'])
        return self.pick((4, lambda: '%s %% len(%s)' % (s.idx or '1', a)), (1, lambda: '0'),
                         (1, lambda: 'len(%s) - 1' % a),
                         (1, lambda: 'floor(abs(%s)) %% len(%s)' % (self.ex('num', s, d + 2), a), True))

    def e_num(self, s, d):
        if d > 3:
            return self.var('num', s) if s.v['num'] else self.r.choice(NUMS)
        n = d + 1
        return self.pick(
            (4 if s.v['num'] else 0, lambda: self.var('num', s)),
            (1.5, lambda: self.r.choice(NUMS)),
            (3, lambda: '(%s %s %s)' % (self.ex('num', s, n), self.r.choice(['+', '-', '*', '+', '%', '/', '&', '^']), self.ex('num', s, n))),
            (2 if s.v['obj'] else 0, lambda: '%s.%s' % (self.var('obj', s), self.r.choice('nm'))),
            (0.6 if s.v['obj'] else 0, lambda: '%s.q.n' % self.var('obj', s)),
            (1.5 if s.v['arr'] else 0, lambda: (lambda a: '%s[%s]' % (a, self.at(a, s, d)))(self.var('arr', s))),
            (0.8 if s.v['oarr'] else 0, lambda: (lambda a: '%s[%s].m' % (a, self.at(a, s, d)))(self.var('oarr', s))),
            (1, lambda: 'len(%s)' % self.ex(self.r.choice(['str', 'str', 'arr', 'sarr', 'map']), s, n)),
            (0.5, lambda: 'charCode("я" + %s)' % self.ex('str', s, n), True),
            (0.5, lambda: 'indexOf(%s, %s)' % (self.ex('str', s, n), self.ex('str', s, n)), True),
            (0.5 if s.v['map'] else 0, lambda: 'mapGet(%s, "k")' % self.var('map', s), True),
            (0.3, lambda: 'toInt(toString(floor(%s)))' % self.ex('num', s, n), True),
            (0.5, lambda: '%s(%s)' % (self.r.choice(['abs', 'floor', 'round', 'sqrt']), self.ex('num', s, n)), True),
            (0.5, lambda: '%s(%s)' % (self.r.choice(['abs', 'floor']), self.ex('num', s, n))),
            (self.has('num', d), lambda: self.call('num', s, d), True))

    def e_str(self, s, d):
        if d > 3:
            return self.var('str', s) if s.v['str'] else self.r.choice(STRS)
        n = d + 1
        return self.pick(
            (3 if s.v['str'] else 0, lambda: self.var('str', s)),
            (1.5, lambda: self.r.choice(STRS)),
            (1.5 if s.v['obj'] else 0, lambda: '%s.s' % self.var('obj', s)),
            (2 if s.v['sarr'] else 0, lambda: (lambda a: '%s[%s]' % (a, self.at(a, s, d)))(self.var('sarr', s))),
            (1.5 if s.idx else 0, lambda: 'letters[%s %% 12]' % s.idx),
            (0.7, lambda: 'substring(%s + "abcd", %s, 3)' % (self.ex('str', s, n), self.r.choice('012')), True),
            (0.8, lambda: '(%s + %s)' % (self.ex('str', s, 3), self.ex(self.r.choice(['str', 'num', 'bool']), s, 3)), True),
            (0.4, lambda: 'toString(%s)' % self.ex(self.r.choice(['num', 'bool', 'str']), s, n), True),
            (0.3, lambda: '(%s + gx)' % self.ex('str', s, 3), True),
            (0.4 if s.v['obj'] else 0, lambda: '(%s + %s.half())' % (self.ex('str', s, 3), self.var('obj', s)), True),
            (0.4, lambda: '%s(%s)' % (self.r.choice(['toUpper', 'toLower', 'trim', 'reverse']), self.ex('str', s, n)), True),
            (0.3, lambda: 'typeOf(%s)' % self.ex(self.r.choice(TYPES), s, 4), True),
            (self.has('str', d), lambda: self.call('str', s, d), True))

    def e_bool(self, s, d):
        n = d + 1
        if d > 3:
            return '(%s < %s)' % (self.ex('num', s, 4), self.r.choice(NUMS))
        return self.pick(
            (1 if s.v['bool'] else 0, lambda: self.var('bool', s)),
            (1 if s.v['obj'] else 0, lambda: '%s.b' % self.var('obj', s)),
            (2, lambda: '(%s %s %s)' % (self.ex('num', s, n), self.r.choice(['<', '>', '<=', '==', '!=']), self.ex('num', s, n))),
            (3, lambda: '(%s %s %s)' % (self.ex('str', s, n), self.r.choice(['==', '!=']), self.ex('str', s, n))),
            (1, lambda: '(%s %s %s)' % (self.ex('bool', s, n), self.r.choice(['&&', '||']), self.ex('bool', s, n))),
            (0.5, lambda: '(!%s)' % self.ex('bool', s, n)),
            (0.3, lambda: '%s(%s, %s)' % (self.r.choice(['contains', 'startsWith', 'endsWith']), self.ex('str', s, n), self.ex('str', s, n)), True),
            (0.4 if s.v['map'] else 0, lambda: 'mapHas(%s, %s)' % (self.var('map', s), self.ex(self.r.choice(['str', 'str', 'num']), s, n)), True),
            (0.2, lambda: '(%s == null)' % self.ex(self.r.choice(['str', 'num', 'arr']), s, 4)),
            (0.3, lambda: '(gx %s %s)' % (self.r.choice(['==', '!=']), self.ex(self.r.choice(['num', 'str']), s, 4))),
            (self.has('bool', d), lambda: self.call('bool', s, d), True))

    def e_obj(self, s, d):
        return self.pick(
            (5 if s.v['obj'] else 0, lambda: self.var('obj', s)),
            (1 if s.v['obj'] else 0, lambda: '%s.q' % self.var('obj', s)),
            (1.5 if s.v['oarr'] else 0, lambda: (lambda a: '%s[%s]' % (a, self.at(a, s, d)))(self.var('oarr', s))),
            (0.5, lambda: self.struct(s, d), True),
            (0.1, lambda: 'root'),
            (self.has('obj', d), lambda: self.call('obj', s, d), True))

    def struct(self, s, d):
        f = list(FIELDS)
        if self.r.random() < 0.3:
            self.r.shuffle(f)
        inner = {'num': lambda: self.ex('num', s, max(d, 2) + 1), 'str': lambda: self.val('str', s, max(d, 2) + 1),
                 'bool': lambda: self.r.choice(['true', 'false']), 'arr': lambda: '[1, 2, 3]',
                 'obj': lambda: self.var('obj', s) if s.v['obj'] else 'root'}
        return self.r.choice(['P { ', 'P { ', 'P { ', 'Q { ']) + ', '.join('%s: %s' % (n, inner[t]()) for n, t in f) + ' }'

    def e_arr(self, s, d):
        return self.pick(
            (5 if s.v['arr'] else 0, lambda: self.var('arr', s)),
            (1.5 if s.v['obj'] else 0, lambda: '%s.a' % self.var('obj', s)),
            (0.5, lambda: '[%s]' % ', '.join(self.ex('num', s, max(d, 2) + 1) for _ in range(self.r.randint(1, 3))), True),
            (0.1, lambda: 'root.a'),
            (0.3, lambda: 'slice(%s, 0, 2)' % (self.var('arr', s) if s.v['arr'] else 'root.a'), True))

    def e_sarr(self, s, d):
        return self.pick(
            (5 if s.v['sarr'] else 0, lambda: self.var('sarr', s)),
            (0.1, lambda: 'words'),
            (0.7, lambda: 'split("q,w,e,ї", ",")', True),
            (0.7, lambda: '[%s, "z"]' % self.ex('str', s, max(d, 2) + 1), True))

    def e_oarr(self, s, d):
        return self.var('oarr', s) if s.v['oarr'] else '[%s]' % self.ex('obj', s, d + 1)

    def e_map(self, s, d):
        return self.var('map', s) if s.v['map'] else 'box'

    # ---------- інструкції ----------
    def declare(self, s):
        t = self.r.choice(['num', 'num', 'str', 'str', 'bool', 'obj', 'arr', 'sarr'])
        n = self.new(t[0] if t != 'sarr' else 'z')
        if self.r.random() < 0.05 and t == 'num':
            self.p('var %s' % n)
        else:
            self.p('var %s = %s' % (n, self.val(t, s)))
        s.v[t].append(n)
        s.w[t].append(n)

    def swap(self, s):
        """рухає об'єкти між місцями, які збирач уже переглянув і ще ні"""
        a = self.r.choice(s.v['oarr'] or ['pool'])
        if self.r.random() < 0.5:
            a = 'pool'
        t = self.new('t')
        i, j = self.at(a, s, 1), self.at(a, s, 1)
        self.p('var %s = %s[%s]' % (t, a, i))
        self.p('%s[%s] = %s[%s]' % (a, i, a, j))
        self.p('%s[%s] = %s' % (a, j, t))
        if self.r.random() < 0.5 and not self.plain:
            self.p('%s.q = P { n: %s.n, m: 1, s: "нова", b: true, a: [7], q: null }' % (t, t))

    def twin(self, s):
        """та сама змінна - то одна функція, то інша; глобальна, якій функція міняє тип; змінна без значення"""
        k = self.r.random()
        if k < 0.4 and self.twins:
            f = self.r.choice(self.twins)
            self.p('if %s { v%s = %sb } else { v%s = %s }' % (self.ex('bool', s, 2), f, f, f, f))
        elif k < 0.7 and not self.plain:
            self.p('gx = %s' % (s.idx or '3'))
            if self.r.random() < 0.5:
                self.p('gn = gn + retype(%s)' % self.ex('num', s, 2))
            else:
                self.p('gn = gn + setgx(%s)' % self.r.choice(['"ю"', self.ex('str', s, 3), self.ex('num', s, 3), 'true']))
            self.p(self.r.choice(['seen = cut(seen + gx)', 'seen = cut(seen + (gx + 1))', 'try { gn = gn + gx * 2 } catch (e) { gn = 1 }']))
        else:
            t = self.new('t')
            self.p('var %s' % t)
            self.p('if %s { %s = %s }' % (self.ex('bool', s, 2), t, self.ex('num', s, 2)))
            s.v['num'].append(t)
            s.w['num'].append(t)

    def assign(self, s):
        t = self.r.choice([x for x in TYPES if s.w[x] and x != 'map'] or ['none'])
        if t == 'none':
            return self.declare(s)
        self.p('%s = %s' % (self.r.choice(s.w[t]), self.val(t, s)))

    def field(self, s):
        if not s.v['obj']:
            return self.assign(s)
        n, t = self.r.choice(FIELDS)
        o = self.var('obj', s)
        self.p('%s.%s = %s' % (o if self.r.random() < 0.85 else o + '.q', n, self.val(t, s, 1)))

    def element(self, s):
        t, e = self.r.choice([('arr', 'num'), ('sarr', 'str'), ('oarr', 'obj')])
        if not s.v[t]:
            return self.field(s)
        a = self.var(t, s)
        if self.r.random() < 0.5:
            self.p('if len(%s) < 60 { append(%s, %s) }' % (a, a, self.val(e, s, 1)))
        else:
            self.p('%s[%s] = %s' % (a, self.at(a, s, 1), self.val(e, s, 1)))

    def mapping(self, s):
        if not s.v['map']:
            return self.field(s)
        m = self.var('map', s)
        self.p(self.pick((3, lambda: 'mapSet(%s, %s, %s)' % (m, self.r.choice(['"k"', '"k"', '"j"', self.ex('str', s, 2)]), self.ex('num', s, 1))),
                         (1, lambda: 'mapRemove(%s, "j")' % m)))

    def mess(self, s):
        """те, після чого машинний код має вийти чи помилитись"""
        k = self.r.randrange(7)
        c = '(%s %% %d == %d)' % (s.idx, self.r.choice([5, 9, 13]), self.r.randrange(5)) if s.idx else self.ex('bool', s, 2)
        if k == 0:
            self.p('if %s { print(%s) }' % (c, self.ex('str', s, 2)))
        elif k == 1 and s.w['num']:
            n = self.r.choice(s.w['num'])
            self.p('if %s { %s = "рядок"  %s = 5 }' % (c, n, n))
        elif k == 2 and s.v['obj']:
            o = self.var('obj', s)
            self.p('if %s { %s.%s = %s }' % (c, o, self.r.choice(['n', 's', 'extra']), self.r.choice(['null', '"з"', '4'])))
        elif k == 3:
            self.p('try {')
            self.body(s, 3)
            if self.r.random() < 0.5:
                self.p('    if %s { throw "кинуто" }' % c)
            self.p('} catch (e) { print(e) }')
        elif k == 4 and s.v['arr']:
            self.p('if %s { print(%s[%s]) }' % (c, self.var('arr', s), self.r.choice(['0', '1000'])))
        elif k == 5 and s.w['num']:
            # помилка всередині вбудованої: важить і рядок, на якому вона сталась
            t = '%s = charCode(substring(%s, %s, 1))' % (self.r.choice(s.w['num']), self.ex('str', s, 3), self.r.choice('0012'))
            self.p(t if self.r.random() < 0.2 else 'if %s { %s }' % (c, t))
        elif s.v['oarr']:
            self.p('if %s { append(%s, root) }' % (c, self.var('oarr', s)))

    def stmt(self, s, depth):
        self.budget -= 1
        if self.budget < 0:
            return self.assign(s)
        self.pick(
            (2, lambda: self.declare(s)),
            (3, lambda: self.assign(s)),
            (3, lambda: self.field(s)),
            (2, lambda: self.element(s)),
            (0.7, lambda: self.mapping(s), True),
            (0.7, lambda: self.swap(s)),
            (0.6, lambda: self.twin(s)),
            (0.6 if self.mixes else 0, lambda: self.usemix(s), True),
            (0.3, lambda: self.p('gx = %s' % self.r.choice(['5', '"х"', '6.5', '"ю"']))),
            (2 if depth < 4 else 0, lambda: self.branch(s, depth)),
            (1.2 if self.loops < 2 else 0, lambda: self.loop(s, depth)),
            (0.4 if s.loop else 0, lambda: self.p('if %s { %s }' % (self.ex('bool', s, 1), self.r.choice(['break', 'continue'])))),
            (0.5 if s.fn else 0, lambda: self.p('if %s { return %s }' % (self.ex('bool', s, 1), self.ex(s.fn, s, 2)))),
            (1.2 if self.wild else 0.3 if self.plain else 0.05, lambda: self.mess(s)))

    def body(self, s, depth):
        self.ind += 1
        self.block(Scope(s), depth)
        self.ind -= 1

    def block(self, s, depth):
        for _ in range(self.r.randint(1, 4)):
            self.stmt(s, depth)

    def branch(self, s, depth):
        self.p('if %s {' % self.ex('bool', s, 1))
        self.body(s, depth + 1)
        if self.r.random() < 0.5:
            self.p('} else {')
            self.body(s, depth + 1)
        self.p('}')

    def loop(self, s, depth):
        self.loops += 1
        inner = Scope(s)
        inner.loop = True
        i = self.new('i')
        k = self.r.random()
        n = self.r.choice([3, 6, 12]) if self.loops > 1 or s.fn else self.r.choice([20, 50, 90])
        if k < 0.2 and s.v['str']:
            w = self.var('str', s)
            self.p('for %s in 0..len(%s) {' % (i, w))
            c = self.new('c')
            self.p('    var %s = %s[%s]' % (c, w, i))
            if w in s.w['str']:
                inner.w['str'] = [x for x in inner.w['str'] if x != w]
            inner.v['str'] += [c, '%s[%s]' % (w, i)] if w not in self.globs else [c]
            inner.w['str'].append(c)
        else:
            self.p('for %s in 0..%d {' % (i, n))
        inner.v['num'].append(i)
        inner.idx = i
        self.ind += 1
        self.block(inner, depth + 1)
        self.ind -= 1
        self.p('}')
        self.loops -= 1

    def mixed(self, g):
        """функція, що повертає то один тип, то інший"""
        name = self.new('mix')
        a, b = self.r.sample(['num', 'str', 'bool', 'obj', 'arr', 'sarr', 'map', 'null'], 2)
        val = lambda t: {'null': 'null', 'map': self.r.choice(['box', 'newMap()']), 'arr': self.r.choice(['[]', 'ga', '[k, 2]'])}.get(t) or self.ex(t, g, 2)
        c = 'k %% %d %s %d' % (self.r.choice([2, 7, 11]), self.r.choice(['==', '!=', '>']), self.r.randrange(2))
        self.p('func %s(k) {' % name)
        self.p('    if %s { return %s }' % (c, val(a)))
        self.p('    return %s' % val(b))
        self.p('}')
        self.mixes.append(name)

    def usemix(self, s):
        """відповідь такої функції - за справжнім типом"""
        t = self.new('t')
        self.p('var %s = %s(%s)' % (t, self.r.choice(self.mixes), s.idx or self.ex('num', s, 2)))
        for ty, do in self.r.sample([
                ('number', 'gn = gn + %s'), ('string', 'seen = cut(seen + %s)'), ('bool', 'gb = %s'),
                ('struct', 'gn = gn + %s.m'), ('struct', 'gs = cut(%s.s)'), ('struct', 'gn = gn + %s.a[0]'),
                ('array', 'gn = gn + len(%s)'), ('array', 'if len(%s) > 1 { seen = cut(seen + {0}[1]) }'),
                ('map', 'gn = gn + len(mapKeys(%s))'), ('map', 'if mapHas(%s, "k") { gn = mapGet({0}, "k") }')], 4):
            do = do.replace('{0}', t)
            self.p('if typeOf(%s) == "%s" { %s }' % (t, ty, do % t))

    def func(self, globs):
        name = self.new('f')
        ret = self.r.choice(['num', 'num', 'str', 'bool', 'obj'])
        types = [self.r.choice(['num', 'num', 'str', 'obj', 'arr', 'sarr', 'bool']) for _ in range(self.r.randint(1, 4))]
        s = Scope(globs)
        s.fn = ret
        names = [self.new('p') for _ in types]
        for n, t in zip(names, types):
            s.v[t].append(n)
            s.w[t].append(n)
        method = 'do' + name if types[0] == 'obj' else ''
        if method:
            # той самий метод у P і в Q, але в Q він робить іще дещо: переплутаний тип видно одразу
            call = 'return %s(self%s) }' % (name, ''.join(', ' + n for n in names[1:]))
            head = '    func %s(%s) { ' % (method, ', '.join(names[1:]))
            self.methods.append((head + call, head + 'gn = gn + 1  ' + call))
        self.p('func %s(%s) {' % (name, ', '.join(names)))
        self.ind = 1
        self.budget = 9
        deep = types[0] == 'num' and self.r.random() < 0.35
        if deep:
            self.p('if !(%s > 0) || steps > 40 { return %s }' % (names[0], self.ex(ret, s, 2)))
            self.p('steps = steps + 1')
        self.loops = 1
        self.plain = not deep and self.r.random() < 0.45
        self.block(s, 2)
        self.block(s, 2)
        self.loops = 0
        self.plain, plain = False, self.plain
        if plain:
            # інколи - на друк: print виганяє у VM, а всі локальні щойно були лише в регістрах
            self.p('steps = steps + 1')
            self.p('if steps %% %d == 0 {' % self.r.choice([3, 5]))
            for t in ('num', 'str', 'bool', 'arr', 'sarr'):
                for x in dict.fromkeys(s.v[t]):
                    self.p('    print(%s)' % x)
            self.p('}')
        if deep and ret in ('num', 'str'):
            args = ['(%s %% 7) - 1' % names[0]] + names[1:]
            self.p('var back = %s(%s)' % (name, ', '.join(args)))
            self.p('return ' + ('cut(back + %s)' if ret == 'str' else 'back + %s') % self.ex(ret, s, 2))
        else:
            self.p('return %s' % self.val(ret, s, 1))
        self.ind = 0
        self.p('}')
        if self.r.random() < 0.3:
            self.p('var v%s = func(%s) { return %s(%s) }' % (name, ', '.join(names), name, ', '.join(names)))
        else:
            self.p('var v%s = %s' % (name, name))
        if self.r.random() < 0.6:
            self.p('func %sb(%s) { gn = gn + 2  return %s(%s) }' % (name, ', '.join(names), name, ', '.join(names)))
            self.twins.append(name)
        self.fns.append((name, types, ret, method))

    def program(self):
        self.globs = ['gs', 'gt', 'go', 'ga', 'gn', 'gb']
        self.out += ['STRUCTS', 'var steps = 0', 'var letters = "abвг ,яюxyz1"',
                     'var root = P { n: 1, m: 2, s: "корінь", b: true, a: [5, 6], q: null }', 'root.q = root', 'var box = newMap()', 'var gx = 1', 'var seen = ""', 'var words = ["раз", "два"]',
                     'mapSet(box, "k", 1)', 'var gn = 3', 'func retype(k) { if k % 7 == 5 { gx = "ж" + k }  return 1 }', 'func setgx(v) { gx = v  return 1 }', 'var gs = "г"', 'var gb = false', 'var ga = [1, 2, 3, 4]',
                     'var go = P { n: 0, m: 1, s: "go", b: false, a: ga, q: root }', 'var pool = []',
                     'for k in 0..%d { append(pool, P { n: k, m: k * 2, s: "п" + k, b: true, a: [k], q: root }) }' % self.r.choice([3, 20, 90])]
        g = Scope()
        for t, n in (('num', 'gn'), ('str', 'gs'), ('bool', 'gb'), ('arr', 'ga'), ('obj', 'go')):
            g.v[t].append(n)
            g.w[t].append(n)
        g.v['obj'].append('root')
        g.v['map'].append('box')
        for _ in range(self.r.choice([0, 1, 2])):
            self.mixed(g)
        for _ in range(self.r.randint(1, 4)):
            self.func(g)
        top = self.r.random() < 0.4
        if not top:
            self.p('func main() {')
            self.ind = 1
        s = Scope(g)
        s.fn = False
        self.p('var o0 = %s' % self.struct(s, 0))
        self.p('var l0 = [o0, root, %s]' % self.struct(s, 0))
        self.p('var w0 = ["a", "б", "довше"]')
        for t, n in (('obj', 'o0'), ('oarr', 'l0'), ('sarr', 'w0')):
            s.v[t].append(n)
            s.w[t].append(n)
        self.budget = 50
        for _ in range(self.r.randint(1, 2)):
            self.declare(s)
        for f, types, ret, m in self.fns:
            i, t = self.new('i'), Scope(s)
            safe = self.r.random() < 0.7     # помилка - ще не кінець програми
            if safe:
                self.p('try {')
            t.v['num'] = [i, i] + t.v['num']
            t.idx = i
            self.p('for %s in 0..%d {' % (i, self.r.choice([8, 25])))
            self.p('    steps = %s' % i)
            self.p('    seen = ""')
            if m and self.r.random() < 0.7:
                self.p('    var got = %s.%s(%s)' % (self.var('obj', t), m, ', '.join(self.ex(x, t, 2) for x in types[1:])))
            else:
                self.p('    var got = %s(%s)' % (f, ', '.join(self.ex(x, t, 2) for x in types)))
            self.p('    print(%s)' % ('got.n' if ret == 'obj' else 'got'))
            self.p('    print(seen)')
            self.p('}')
            if safe:
                self.p('} catch (e) { print(e) }')
        for _ in range(self.r.randint(1, 3)):
            self.p('steps = 0')
            safe = self.r.random() < 0.7
            if safe:
                self.p('try {')
            self.loop(s, 0)
            if safe:
                self.p('} catch (e) { print(e) }')
        for t in ('num', 'str', 'bool'):
            for x in s.v[t]:
                self.p('print(%s)' % x)
        for x in s.v['arr'] + s.v['sarr'] + ['box']:
            self.p('print(toJson(%s))' % x)
        for x in ('o0', 'go', 'root', 'l0[len(l0) - 1]'):
            self.p('print(show(%s))' % x)
        self.p('for k in 0..len(pool) { print(show(pool[k])) }')
        if not top:
            self.ind = 0
            self.p('}')
            self.p('main()')
        self.out.insert(1, 'func show(o) { return o.n + "|" + o.m + "|" + o.s + "|" + o.b + "|" + toJson(o.a) + "|" + o.q.n + "|" + toJson(mapKeysOf(o)) }')
        self.out.insert(1, 'func cut(s) { if len(s) > 40 { return substring(s, 0, 40) }  return s }')
        self.out.insert(1, 'func mapKeysOf(o) { return [isNull(o), typeOf(o.n), typeOf(o.s)] }')
        body = ['    n: i32', '    m: i32', '    s: string', '    b: bool', '    a: i32', '    q: i32']
        self.methods.append(('    func half() { return self.n / 2 }', '    func half() { return self.n + "/2" }'))
        self.out[self.out.index('STRUCTS')] = '\n'.join(['struct P {'] + body + [m[0] for m in self.methods] + [
            '}', 'struct Q {'] + body + [m[1] for m in self.methods] + ['}'])
        return '\n'.join(self.out) + '\n'


def main():
    lo, hi, where = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
    for seed in range(lo, hi):
        with open(os.path.join(where, '%d.nx' % seed), 'w', encoding='utf-8', newline='\n') as f:
            f.write(Gen(seed).program())


main()
