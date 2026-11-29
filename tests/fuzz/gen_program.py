#!/usr/bin/env python3
"""Генератор випадкових коректних програм NyxilumLang (SELFHOST_ROADMAP Q3,
диференційне тестування): python3 gen_program.py ЗЕРНО > prog.nx

Програма детермінована (без часу й випадковості), скінченна (цикли з
лічильником, функції викликають лише раніше оголошені) і друкує багато
проміжних значень. Помилки виконання навмисно трапляються всередині
try/catch - текст помилки теж має збігатися в усіх реалізаціях.
Генерує: числа (цілі й дробові), рядки (зокрема кирилицю), масиви, мапи,
структури з методами, функції, замикання, sort/mapArr/filter/reduce,
if/while/for, try/catch/throw, порівняння рядків."""
import random
import sys

WORDS = ["кіт", "пес", "abc", "Zed", "яблуко", "ґанок", "", "x", "10", "9", "Ящик", "a b", "ї", "end"]


class Gen:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.out = []
        self.ind = 0
        self.funcs = []      # (ім'я, [типи параметрів], тип результату)
        self.n = 0

    def name(self, p):
        self.n += 1
        return "%s%d" % (p, self.n)

    def line(self, s):
        self.out.append("    " * self.ind + s)

    # ---------- вирази за типом ----------
    def num(self, sc, d=0):
        r = self.r
        opts = ["lit", "lit"]
        if sc["num"]:
            opts += ["var", "var"]
        if d < 3:
            opts += ["bin", "bin", "len", "call", "idx", "neg"]
        k = r.choice(opts)
        if k == "lit":
            return r.choice([str(r.randint(0, 20)), str(r.randint(-5, 100)), "%d.%d" % (r.randint(0, 9), r.randint(1, 99)), "0.1", "1e3"])
        if k == "var":
            return r.choice(sc["num"])
        if k == "neg":
            return "-(" + self.num(sc, d + 1) + ")"
        if k == "bin":
            op = r.choice(["+", "-", "*", "/", "%", "+", "*"])
            return "(%s %s %s)" % (self.num(sc, d + 1), op, self.num(sc, d + 1))
        if k == "len":
            return "len(%s)" % (self.str_(sc, d + 1) if r.random() < 0.5 else self.arr(sc, d + 1))
        if k == "idx" and sc["arr"]:
            a = r.choice(sc["arr"])
            return "%s[%s %% len(%s)]" % (a, r.randint(0, 7), a)
        fs = [f for f in self.funcs if f[2] == "num"]
        if k == "call" and fs:
            return self.call(r.choice(fs), sc, d + 1)
        return str(r.randint(1, 9))

    def str_(self, sc, d=0):
        r = self.r
        opts = ["lit", "lit"]
        if sc["str"]:
            opts += ["var", "var"]
        if d < 3:
            opts += ["cat", "catn", "upper", "join", "tostr", "sub", "call", "interp"]
        k = r.choice(opts)
        if k == "lit":
            return '"%s"' % r.choice(WORDS)
        if k == "var":
            return r.choice(sc["str"])
        if k == "cat":
            return "(%s + %s)" % (self.str_(sc, d + 1), self.str_(sc, d + 1))
        if k == "catn":
            return "(%s + %s)" % (self.str_(sc, d + 1), self.num(sc, d + 1))
        if k == "upper":
            return "%s(%s)" % (r.choice(["toUpper", "toLower", "trim"]), self.str_(sc, d + 1))
        if k == "join":
            if r.random() < 0.4:
                return 'join(split("%s", ","), "%s")' % (",".join(r.choice(WORDS) for _ in range(r.randint(1, 4))), r.choice([";", "-", ""]))
            return 'join(%s, "%s")' % (self.arr(sc, d + 1), r.choice([",", "-", ""]))
        if k == "tostr":
            return "toString(%s)" % self.num(sc, d + 1)
        if k == "sub":
            s = self.str_(sc, d + 1)
            return "substring(%s, 0, %d)" % (s, r.randint(0, 2))
        if k == "interp" and sc["num"]:
            return '"знач ${%s}!"' % r.choice(sc["num"])
        fs = [f for f in self.funcs if f[2] == "str"]
        if k == "call" and fs:
            return self.call(r.choice(fs), sc, d + 1)
        return '"%s"' % r.choice(WORDS)

    def bool_(self, sc, d=0):
        r = self.r
        k = r.choice(["ncmp", "ncmp", "scmp", "eq", "not", "and"] if d < 3 else ["ncmp", "scmp"])
        if k == "ncmp":
            return "(%s %s %s)" % (self.num(sc, d + 1), r.choice(["<", ">", "<=", ">=", "==", "!="]), self.num(sc, d + 1))
        if k == "scmp":
            return "(%s %s %s)" % (self.str_(sc, d + 1), r.choice(["<", ">", "<=", ">=", "==", "!="]), self.str_(sc, d + 1))
        if k == "eq":
            return "(%s == %s)" % (self.arr(sc, d + 1), self.arr(sc, d + 1))
        if k == "not":
            return "!" + self.bool_(sc, d + 1)
        return "(%s %s %s)" % (self.bool_(sc, d + 1), r.choice(["&&", "||"]), self.bool_(sc, d + 1))

    def arr(self, sc, d=0):
        r = self.r
        opts = ["lit", "lit"]
        if sc["arr"]:
            opts += ["var", "var"]
        if d < 2:
            opts += ["map", "filter", "sort", "rev"]
        k = r.choice(opts)
        if k == "var":
            return r.choice(sc["arr"])
        if k == "map":
            return "mapArr(%s, func(v) { return v %s %s })" % (self.arr(sc, d + 1), r.choice(["+", "*", "-"]), r.randint(1, 5))
        if k == "filter":
            return "filter(%s, func(v) { return v %s %d })" % (self.arr(sc, d + 1), r.choice(["<", ">", "!="]), r.randint(0, 10))
        if k == "sort":
            return "sort(%s, func(a, b) { return %s })" % (self.arr(sc, d + 1), r.choice(["a - b", "b - a"]))
        if k == "split":
            return 'split("%s", ",")' % ",".join(r.choice(WORDS) for _ in range(r.randint(1, 4)))
        if k == "rev":
            return "reverse(%s)" % self.arr(sc, d + 1)
        return "[%s]" % ", ".join(str(r.randint(-3, 12)) for _ in range(r.randint(1, 5)))

    def call(self, f, sc, d):
        args = [self.num(sc, d) if t == "num" else self.str_(sc, d) for t in f[1]]
        return "%s(%s)" % (f[0], ", ".join(args))

    # ---------- інструкції ----------
    def block(self, sc, depth, n):
        for _ in range(n):
            self.stmt(sc, depth)

    def stmt(self, sc, depth):
        r = self.r
        opts = ["var", "var", "print", "print", "assign", "if"]
        if depth < 2:
            opts += ["while", "for", "try", "map", "struct", "closure"]
        k = r.choice(opts)
        if k == "var":
            t = r.choice(["num", "num", "str", "arr"])
            v = self.name("v")
            e = {"num": self.num, "str": self.str_, "arr": self.arr}[t](sc)
            self.line("var %s = %s" % (v, e))
            sc[t].append(v)
        elif k == "print":
            e = r.choice([self.num, self.str_, self.bool_, self.arr])(sc)
            self.line("print(%s)" % e)
        elif k == "assign" and [x for x in sc["num"] if x not in sc["ro"]]:
            v = r.choice([x for x in sc["num"] if x not in sc["ro"]])
            self.line("%s = %s" % (v, self.num(sc)))
        elif k == "assign" and [x for x in sc["arr"] if x not in sc["ro"]]:
            self.line("append(%s, %s)" % (r.choice([x for x in sc["arr"] if x not in sc["ro"]]), self.num(sc)))
        elif k == "if":
            self.line("if %s {" % self.bool_(sc))
            self.sub(sc, depth, r.randint(1, 3))
            if r.random() < 0.5:
                self.line("} else {")
                self.sub(sc, depth, r.randint(1, 2))
            self.line("}")
        elif k == "while":
            c = self.name("i")
            self.line("var %s = 0" % c)
            self.line("while %s < %d {" % (c, r.randint(0, 4)))
            self.ind += 1
            inner = self.copy(sc)
            inner["num"].append(c)
            inner["ro"].append(c)
            self.block(inner, depth + 1, r.randint(1, 3))
            if r.random() < 0.3:
                self.line("if %s == 1 { %s }" % (c, r.choice(["break", "%s = %s + 1  continue" % (c, c)])))
            self.line("%s = %s + 1" % (c, c))
            self.ind -= 1
            self.line("}")
        elif k == "for":
            v = self.name("e")
            src = self.arr(sc)
            self.line("for %s in %s {" % (v, src))
            self.ind += 1
            inner = self.copy(sc)
            inner["ro"].append(src)   # append у масив, по якому йде for, - нескінченний цикл
            inner["num"].append(v)
            inner["ro"].append(v)
            self.block(inner, depth + 1, r.randint(1, 2))
            self.ind -= 1
            self.line("}")
        elif k == "try":
            self.line("try {")
            self.ind += 1
            inner = self.copy(sc)
            self.block(inner, depth + 1, r.randint(1, 2))
            bad = r.choice([
                'throw "кинуто " + %s' % self.num(sc),
                "var %s = [1, 2]\nprint(%s[%d])" % ((self.name("z"),) * 2 + (r.randint(2, 5),)),
                "var %s = null\nprint(%s.поле)" % ((self.name("n"),) * 2),
                "print(%s(%s))" % ("toInt", '"не число"'),
                "print(%s + 1)" % self.str_(sc),
            ])
            if r.random() < 0.7:
                for ln in bad.split("\n"):
                    self.line(ln)
            self.ind -= 1
            self.line("} catch (err) {")
            self.line('    print("зловив: " + err)')
            self.line("}")
        elif k == "map":
            m = self.name("m")
            self.line("var %s = newMap()" % m)
            for _ in range(r.randint(1, 4)):
                self.line('mapSet(%s, "%s", %s)' % (m, r.choice(WORDS), self.num(sc)))
            if r.random() < 0.4:
                self.line('mapRemove(%s, "%s")' % (m, r.choice(WORDS)))
            self.line("print(mapKeys(%s))" % m)
            self.line('print(mapHas(%s, "%s"))' % (m, r.choice(WORDS)))
            self.line("print(%s)" % m)
        elif k == "struct":
            p = self.name("p")
            self.line("var %s = Точка { x: %s, y: %s }" % (p, self.num(sc), self.num(sc)))
            self.line("print(%s.сума() + %s.x)" % (p, p))
            self.line("%s.y = %s" % (p, self.num(sc)))
            self.line("print(%s.опис())" % p)
        elif k == "closure":
            f = self.name("f")
            base = self.num(sc)
            self.line("var %s = func(q) { return q * 2 + %s }" % (f, base))
            self.line("print(%s(%s))" % (f, self.num(sc)))
            self.line("print(reduce(%s, func(acc, v) { return acc + v }, 0))" % self.arr(sc))
        else:
            self.line("print(%s)" % self.num(sc))

    def sub(self, sc, depth, n):
        self.ind += 1
        self.block(self.copy(sc), depth + 1, n)
        self.ind -= 1

    @staticmethod
    def copy(sc):
        return {k: list(v) for k, v in sc.items()}

    def program(self):
        r = self.r
        self.line("// згенеровано tests/fuzz/gen_program.py")
        self.line("struct Точка {")
        self.line("    x: f64")
        self.line("    y: f64")
        self.line("}")
        self.line("func Точка.сума() { return self.x + self.y }")
        self.line('func Точка.опис() { return "(" + self.x + "; " + self.y + ")" }')
        self.line("func фіб(n) {")
        self.line("    if n < 2 { return n }")
        self.line("    return фіб(n - 1) + фіб(n - 2)")
        self.line("}")
        for _ in range(r.randint(2, 5)):
            name = self.name("ф")
            params = [r.choice(["num", "str"]) for _ in range(r.randint(0, 3))]
            ret = r.choice(["num", "str"])
            pn = ["a%d" % i for i in range(len(params))]
            sc = {"num": [p for p, t in zip(pn, params) if t == "num"], "str": [p for p, t in zip(pn, params) if t == "str"], "arr": [], "ro": []}
            self.line("func %s(%s) {" % (name, ", ".join(pn)))
            self.ind += 1
            self.block(sc, 0, r.randint(1, 5))
            self.line("return %s" % (self.num(sc) if ret == "num" else self.str_(sc)))
            self.ind -= 1
            self.line("}")
            self.funcs.append((name, params, ret))
        self.line("func main() {")
        self.ind += 1
        self.line("print(фіб(%d))" % r.randint(0, 12))
        sc = {"num": [], "str": [], "arr": [], "ro": []}
        self.block(sc, 0, r.randint(5, 15))
        for f in self.funcs:
            self.line("try {")
            self.line("    print(%s)" % self.call(f, sc, 0))
            self.line("} catch (err) {")
            self.line('    print("помилка: " + err)')
            self.line("}")
        self.ind -= 1
        self.line("}")
        return "\n".join(self.out) + "\n"


if __name__ == "__main__":
    sys.stdout.write(Gen(int(sys.argv[1]) if len(sys.argv) > 1 else 1).program())
