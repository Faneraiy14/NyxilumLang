#!/usr/bin/env python3
# Список вбудованих функцій для розширення (builtins.json) - з самих джерел мови, а не вручну:
#   nyxvm-nx/builtins.nx  natReg("...")       - ядро VM
#   nxhost-nx/*.nx        hReg(vm, "...", ...) - господар nx (мережа, файли, вікна, процеси...)
#   selfhost/lexer.nx     слова-вбудовані (print, readLine, sqrt...)
#   selfhost/bytecode.nx  bcAddNames(bcBuiltins, "...") - імена, які знає компілятор; ті з них, яких немає
#                         в рантаймі nx (старе полотно й gui* з C#-рантайму), позначені "legacy": true
# Підпис і опис - перший рядок GUIDE.uk.md, де трапляється `ім'я(` (якщо є). Модулі lib/*.nx - для import "...".
#   python3 vscode-nyxilum/scripts/gen_builtins.py          - перезаписати vscode-nyxilum/builtins.json
#   python3 vscode-nyxilum/scripts/gen_builtins.py --check  - код 1, якщо файл застарів (тест)
import json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
EXT = os.path.dirname(HERE)
ROOT = os.path.dirname(EXT)
OUT = os.path.join(EXT, "builtins.json")


def read(p):
    with open(os.path.join(ROOT, p), encoding="utf-8") as f:
        return f.read()


def names():
    out = set(re.findall(r'natReg\("([A-Za-z_][A-Za-z0-9_]*)"\)', read("nyxvm-nx/builtins.nx")))
    for fn in sorted(os.listdir(os.path.join(ROOT, "nxhost-nx"))):
        if fn.endswith(".nx"):
            out |= set(re.findall(r'hReg\(vm, "([A-Za-z_][A-Za-z0-9_]*)"', read("nxhost-nx/" + fn)))
    m = re.search(r'var words = "([^"]*)"', read("selfhost/lexer.nx"))
    keywords = set("func extern var if else while for return break continue true false null in struct self "
                   "import extends super try catch throw".split())
    out |= set(m.group(1).split()) - keywords
    # службові імена господаря (__nx_..., _внутрішні) - не для користувача
    return sorted(n for n in out if not n.startswith("_"))


def compiler_names():
    out = set()
    for m in re.finditer(r'bcAddNames\(bcBuiltins, "([^"]*)"\)', read("selfhost/bytecode.nx")):
        out |= set(m.group(1).split())
    return {n for n in out if not n.startswith("_")}


def clean(s):
    s = re.sub(r"\s+", " ", s).strip()
    return s if len(s) <= 600 else s[:597].rstrip() + "..."


def docs(all_names):
    guide = read("GUIDE.uk.md").splitlines()
    res = {}
    for n in all_names:
        pat = re.compile(r"`(" + re.escape(n) + r"\([^`]*\))`")
        for line in guide:
            m = pat.search(line)
            if m:
                text = line.strip()
                if text.startswith("- "):
                    text = text[2:]
                res[n] = {"signature": m.group(1), "doc": clean(text)}
                break
    return res


def modules():
    lib = os.path.join(ROOT, "lib")
    mods = []
    for fn in sorted(os.listdir(lib)):
        if fn.endswith(".nx"):
            first = ""
            with open(os.path.join(lib, fn), encoding="utf-8") as f:
                for line in f:
                    line = line.strip()
                    if line.startswith("//"):
                        first = clean(line.lstrip("/ "))
                        break
                    if line:
                        break
            mods.append({"name": fn[:-3], "doc": first})
    return mods


def build():
    live = set(names())
    legacy = compiler_names() - live
    ns = sorted(live | legacy)
    d = docs(ns)
    return {
        "_": "згенеровано scripts/gen_builtins.py - не правити вручну",
        "builtins": [dict({"name": n}, **d.get(n, {}), **({"legacy": True} if n in legacy else {})) for n in ns],
        "modules": modules(),
    }


def main():
    text = json.dumps(build(), ensure_ascii=False, indent=1) + "\n"
    if "--check" in sys.argv:
        try:
            cur = open(OUT, encoding="utf-8").read()
        except OSError:
            cur = ""
        if cur != text:
            print("builtins.json застарів: python3 vscode-nyxilum/scripts/gen_builtins.py")
            sys.exit(1)
        print("builtins.json актуальний")
        return
    with open(OUT, "w", encoding="utf-8") as f:
        f.write(text)
    b = json.loads(text)
    print("builtins.json: %d вбудованих (%d з описом, %d лише в C#-рантаймі), %d модулів lib/" % (
        len(b["builtins"]), sum(1 for x in b["builtins"] if "doc" in x),
        sum(1 for x in b["builtins"] if x.get("legacy")), len(b["modules"])))


main()
