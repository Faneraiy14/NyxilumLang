#!/usr/bin/env python3
"""ОДИН СПИСОК СПРАВ — architecture-backup/ЗРОБИТИ.txt (з 28.11.2026).

Навіщо: справи розкидані по файлах (laptop-session.txt, архітектура.txt, tags-to-push.txt...), і С забуває, де що.
Тепер одне місце. Скрипт збирає:
  1. ТВОЇ СПРАВИ — пишуться вручну у ЗРОБИТИ.txt між позначками; скрипт їх НЕ чіпає (переносить як є).
     Зроблене — просто видалити рядок (або «[x]» — такі скрипт сам прибирає наступного разу).
  2. ВІДКРИТЕ В ПЛАНАХ — рядки «[ ]» / «[~]» з _екосистема/архітектура.txt.
  3. НЕЗАПУШЕНІ ТЕГИ — NyxOS/.arch/tags-to-push.txt звіряється з GitHub (git ls-remote). Хмара теги пушити не може,
     тож їх пушить ноутбук; без них NyxOS збирається зі старим ядром. Сам push — лише після «так» С.
  4. ЗАСТАРІЛІ ФАКТИ — числа з документів NyxCore/NyxOS проти #define у коді (напр. «MAX_PROCESSES 16»), плюс кілька
     відомих фраз («програми ≤64 сторінок»). Ловить лише те, що названо; прозу без імені — ні.

  python3 _екосистема/справи.py            оновити ЗРОБИТИ.txt (з мережею, ~2 с)
  python3 _екосистема/справи.py --hook     для SessionStart-хука Claude: коротко з ГОТОВОГО файла (без мережі),
                                           а свіже оновлення запускає у фоні — наступна сесія побачить його
"""
import glob
import json
import os
import re
import subprocess
import sys
from datetime import datetime

HERE = os.path.dirname(os.path.abspath(__file__))
BACKUP = os.path.dirname(HERE)
PROJECTS = os.path.dirname(BACKUP)
OUT = os.path.join(BACKUP, "ЗРОБИТИ.txt")
MANUAL_START = "=== ТВОЇ СПРАВИ (пиши сюди вручну; скрипт цей розділ не чіпає) ==="
MANUAL_END = "=== КІНЕЦЬ ТВОЇХ СПРАВ ==="
SEED = """- [ ] Після vstanovyty.sh: вийти з системи й зайти знову (docker, dialout)
- [ ] gcloud auth login
- [ ] Пароль ноута — змінити (Налаштування → Користувачі)
- [ ] Перевірки на залізі (laptop-session.txt п.1-3): NyxTone на справжньому звуці, NyxTone на Windows, NyxOS з флешки на Lenovo
- [ ] Правило «Хто це?» у CLAUDE.md Nyx-репо — вирішити заміну, коли мама доробить книги
- [ ] Arduino Keyestudio — на потім (іграшка від вчителя)"""


def manual_section():
    try:
        text = open(OUT, encoding="utf-8").read()
    except FileNotFoundError:
        return SEED
    if MANUAL_START not in text or MANUAL_END not in text:
        return SEED
    body = text.split(MANUAL_START, 1)[1].split(MANUAL_END, 1)[0].strip("\n")
    return "\n".join(l for l in body.split("\n") if not re.match(r"\s*-?\s*\[x\]", l, re.I))


def open_plan_items():
    items = []
    p = os.path.join(HERE, "архітектура.txt")
    for i, l in enumerate(open(p, encoding="utf-8"), 1):
        if re.match(r"\s*(-\s*)?\[( |~)\]", l):
            items.append(f"- {l.strip()}   (архітектура.txt:{i})")
    return items


def remote_tags(repo):
    try:
        out = subprocess.run(["git", "-C", os.path.join(PROJECTS, repo), "ls-remote", "--tags", "--refs", "origin"],
                             capture_output=True, text=True, timeout=8)
        if out.returncode:
            return None
        return {l.rsplit("/", 1)[-1] for l in out.stdout.split("\n") if l}
    except Exception:
        return None


def unpushed_tags():
    f = os.path.join(PROJECTS, "NyxOS", ".arch", "tags-to-push.txt")
    if not os.path.exists(f):
        return ["- (нема NyxOS/.arch/tags-to-push.txt)"]
    want = {}
    for l in open(f, encoding="utf-8"):
        m = re.match(r'git tag -a (v[\d.]+) ([0-9a-f]{7,}) -m "(NyxCore|NyxOS)', l.strip())
        if m:
            want.setdefault("nyxcore" if m[3] == "NyxCore" else "NyxOS", {})[m[1]] = m[2]
    res = []
    for repo, tags in want.items():
        have = remote_tags(repo)
        if have is None:
            res.append(f"- {repo}: не вдалося спитати GitHub (нема мережі?) — перевірити пізніше")
            continue
        miss = sorted((t for t in tags if t not in have), key=lambda t: [int(x) for x in t[1:].split(".")])
        if miss:
            res.append(f"- {repo}: {len(miss)} тег(ів) не на GitHub: {', '.join(miss)}  → команди в NyxOS/.arch/tags-to-push.txt")
    return res


def code_defines():
    pats = ["nyxcore/src/**/*.[ch]", "nyxcore/programs/**/*.[ch]", "NyxOS/shell/**/*.[ch]", "NyxOS/shell/**/*.inc"]
    d = {}
    for pat in pats:
        for f in glob.glob(os.path.join(PROJECTS, pat), recursive=True):
            if "/lib/" in f:
                continue
            for m in re.finditer(r"^\s*#\s*define\s+([A-Z][A-Z0-9_]{3,})\s+\(?(\d+)\)?[uUlL]*\s*(?:/[*/].*)?$",
                                 open(f, errors="ignore").read(), re.M):
                d.setdefault(m[1], set()).add(int(m[2]))
    return {k: next(iter(v)) for k, v in d.items() if len(v) == 1 and "_" in k}


# Відомі фрази без імені константи: (регулярка в документі, константа, як з її значення отримати те, що в документі)
PHRASES = [
    (r"≤\s*(\d+)\s*сторін", "MAX_CODE_PAGES", lambda v: v),
    (r"програми[^.]{0,40}?до (\d+) сторінок", "MAX_CODE_PAGES", lambda v: v),
    (r"MAX_PROCESSES\s*=\s*(\d+)", "MAX_PROCESSES", lambda v: v),
]
UNITS = {"млн": 10**6, "тис": 10**3}


def stale_facts():
    D = code_defines()
    docs = ["nyxcore/CLAUDE.md", "nyxcore/docs/*.txt", "NyxOS/CLAUDE.md", "NyxOS/ROADMAP.md", "NyxOS/README.md",
            "NyxOS/Architecture/features.txt", "NyxOS/.arch/*.txt"]
    files = []
    for pat in docs:
        files += [f for f in glob.glob(os.path.join(PROJECTS, pat))
                  if not re.search(r"changelog|tags-to-push|history|decisions|brief-", os.path.basename(f))]
    res = []
    for f in files:
        rel = os.path.relpath(f, PROJECTS)
        for i, l in enumerate(open(f, errors="ignore"), 1):
            if re.search(r"було|раніше|тоді|was\b", l):   # рядок свідомо згадує старе значення
                continue
            for m in re.finditer(r"`?\b([A-Z][A-Z0-9_]{3,})\b`?\s*(?:=|:)?\s*`?(\d+)\s*(млн|тис)?", l):
                n, v = m[1], int(m[2]) * UNITS.get(m[3] or "", 1)
                if n in D and D[n] != v:
                    res.append(f"- {rel}:{i}: {n} = {v}, а в коді {D[n]}")
            for rx, name, conv in PHRASES:
                if name not in D:
                    continue
                for m in re.finditer(rx, l):
                    if int(m[1]) != conv(D[name]) and name not in l:
                        res.append(f"- {rel}:{i}: «{m[0]}», а в коді {name} = {D[name]}")
    return sorted(set(res))


def build():
    manual = manual_section()
    plan, tags, facts = open_plan_items(), unpushed_tags(), stale_facts()
    n_manual = sum(1 for l in manual.split("\n") if re.match(r"\s*-\s*\[ \]", l))
    total = n_manual + len(plan) + len(tags) + len(facts)
    out = [f"ЗРОБИТИ — один список справ (оновлено {datetime.now():%d.%m.%Y %H:%M}; відкрито: {total})",
           "Генерує _екосистема/справи.py; на початку кожної розмови Claude бачить короткий підсумок.", "",
           MANUAL_START, manual, MANUAL_END, "",
           "=== ВІДКРИТЕ В ПЛАНАХ (з _екосистема/архітектура.txt) ===", *(plan or ["- нічого"]), "",
           "=== НЕЗАПУШЕНІ ТЕГИ (NyxOS/.arch/tags-to-push.txt проти GitHub) ===", *(tags or ["- усі на GitHub"]), "",
           "=== ЗАСТАРІЛІ ФАКТИ (документи NyxCore/NyxOS проти #define у коді) ===", *(facts or ["- розбіжностей не знайдено"]), ""]
    open(OUT, "w", encoding="utf-8").write("\n".join(out))
    return total, n_manual, plan, tags, facts


def hook():
    lines = []
    try:
        text = open(OUT, encoding="utf-8").read()
        head = text.split("\n", 1)[0]
        opened = [l.strip() for l in text.split("\n") if re.match(r"\s*-\s*(\[ \]|\[~\]|nyxcore:|NyxOS:|\S+:\d+:)", l)]
        lines = [head, *opened[:12]]
        if len(opened) > 12:
            lines.append(f"... ще {len(opened) - 12} — повністю в {OUT}")
    except FileNotFoundError:
        lines = [f"Список справ ще не створено ({OUT})."]
    subprocess.Popen([sys.executable, os.path.abspath(__file__)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                     start_new_session=True)
    ctx = ("СПИСОК СПРАВ С (architecture-backup/ЗРОБИТИ.txt). Якщо С питає «що там у нас», «список справ», «що лишилось» — "
           "це він. Нову справу С — дописати в розділ «ТВОЇ СПРАВИ»; зроблене — видалити рядок.\n" + "\n".join(lines))
    print(json.dumps({"hookSpecificOutput": {"hookEventName": "SessionStart", "additionalContext": ctx}}, ensure_ascii=False))


if __name__ == "__main__":
    if "--hook" in sys.argv:
        hook()
    else:
        total, n_manual, plan, tags, facts = build()
        print(f"{OUT}: відкрито {total} (твоїх {n_manual}, у планах {len(plan)}, тегів {len(tags)}, фактів {len(facts)})")
