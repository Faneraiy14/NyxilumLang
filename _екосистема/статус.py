#!/usr/bin/env python3
"""Статуси проєктів: живий / пауза / архів. Нічого не видаляє й не переносить — лише позначка; будь-який статус
можна повернути. Кожна зміна — рядок у _екосистема/статуси.txt (дата | проєкт | звідки -> куди | причина) — це й є
журнал рішень для статусів. Реєстр (зробити-реєстр.py) бере звідси останній статус.
Пауза/архів: стара документація НЕ переписується («старий зразок» — як думав тоді); поруч з'являється
<проєкт>/ЗАМОРОЖЕНО.txt — капсула часу (причина, на чому зупинився, що знати, якщо повертатись; повернення теж туди).
Теки НЕ переносяться: автобекап пише в теку за назвою проєкту.

  python3 _екосистема/статус.py                  показати всі статуси коротко
  python3 _екосистема/статус.py <проєкт>         змінити статус одного (спитає куди й чому)
  python3 _екосистема/статус.py огляд            пройти по проєктах БЕЗ статусу (Enter — погодитись з підказкою)
"""
import datetime
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BASE = os.path.dirname(HERE)
LOG = os.path.join(HERE, "статуси.txt")
SKIP = {"_без-проєкту", "_про-мене", "_ідеї", "_екосистема", ".git"}
STATES = {"ж": "живий", "п": "пауза", "а": "архів"}


def projects():
    return sorted(d for d in os.listdir(BASE) if os.path.isdir(os.path.join(BASE, d)) and d not in SKIP)


def load():
    """Останній статус кожного проєкту з журналу."""
    st = {}
    if os.path.exists(LOG):
        for ln in open(LOG, encoding="utf-8"):
            if ln.startswith("#"):
                continue
            parts = [p.strip() for p in ln.split("|")]
            if len(parts) >= 4 and "->" in parts[2]:
                st[parts[1]] = parts[2].split("->")[1].strip()
    return st


def updated(d):
    try:
        return datetime.date.fromtimestamp(json.load(open(os.path.join(BASE, d, ".meta.json")))["writtenAt"])
    except Exception:
        return None


def hint(d):
    u = updated(d)
    if u and (datetime.date.today() - u).days <= 30:
        return "ж", f"оновлювався {u}"
    if u:
        return "п", f"не оновлювався з {u}"
    return "п", "дата оновлення невідома"


def capsule(d, old, new, why, stop="", know=""):
    """«Капсула часу»: стара документація лишається як є, поруч — ЗАМОРОЖЕНО.txt (історія заморожувань/повернень)."""
    path = os.path.join(BASE, d, "ЗАМОРОЖЕНО.txt")
    new_file = not os.path.exists(path)
    with open(path, "a", encoding="utf-8") as f:
        if new_file:
            f.write(f"{d} — капсула часу. Документація в цій теці збережена ЯК БУЛА на момент заморожування\n"
                    "(«старий зразок»: як думав тоді); не переписувати, нове — нижче записами.\n")
        f.write(f"\n=== {datetime.date.today()}: {old or '—'} -> {new}\n")
        f.write(f"Причина: {why or '—'}\n")
        if stop:
            f.write(f"На чому зупинився: {stop}\n")
        if know:
            f.write(f"Що знати, якщо повертатись: {know}\n")


def write(d, old, new, why):
    if not os.path.exists(LOG):
        open(LOG, "w", encoding="utf-8").write(
            "# Журнал статусів проєктів: дата | проєкт | звідки -> куди | причина. Пише статус.py; не видаляти рядки.\n")
    with open(LOG, "a", encoding="utf-8") as f:
        f.write(f"{datetime.date.today()} | {d} | {old or '—'} -> {new} | {why or '—'}\n")


def ask_state(prompt, default=None):
    while True:
        a = input(prompt).strip().lower()
        if not a and default:
            return STATES[default]
        if a in ("q", "й", "вихід"):
            return None
        if a[:1] in STATES:
            return STATES[a[:1]]
        print("  ж — живий, п — пауза, а — архів, q — вийти")


def describe(d):
    try:
        import importlib.util
        spec = importlib.util.spec_from_file_location("reg", os.path.join(HERE, "зробити-реєстр.py"))
        reg = importlib.util.module_from_spec(spec)
        src = open(os.path.join(HERE, "зробити-реєстр.py"), encoding="utf-8").read()
        src = src.split("\ndirs = sorted(")[0]          # лише функції, без генерації файла
        exec(compile(src, "reg", "exec"), reg.__dict__)
        return reg.describe(d)
    except Exception:
        return ""


def main():
    ps, st = projects(), load()
    if len(sys.argv) == 1:
        for s in ("живий", "пауза", "архів"):
            names = [p for p in ps if st.get(p) == s]
            print(f"{s} ({len(names)}): {', '.join(names) or '—'}")
        rest = [p for p in ps if p not in st]
        print(f"без статусу ({len(rest)}): {', '.join(rest) or '—'}")
        return
    if sys.argv[1] == "огляд":
        todo = [p for p in ps if p not in st]
        print(f"Без статусу: {len(todo)}. Для кожного: ж/п/а, Enter — підказка, q — вийти (зроблене збережеться).\n")
        for i, d in enumerate(todo, 1):
            h, why = hint(d)
            print(f"[{i}/{len(todo)}] {d} — {describe(d)}")
            new = ask_state(f"  підказка: {STATES[h]} ({why}). Статус? ", h)
            if new is None:
                break
            reason = input("  причина (Enter — без): ").strip() or why
            write(d, None, new, reason)
            if new in ("пауза", "архів"):
                stop = input("  на чому зупинився (Enter — пропустити): ").strip()
                know = input("  що знати, якщо повертатись (Enter — пропустити): ").strip()
                capsule(d, None, new, reason, stop, know)
            print()
        return
    d = sys.argv[1]
    if d not in ps:
        near = [p for p in ps if d.lower() in p.lower()]
        sys.exit(f"нема проєкту «{d}». Схожі: {', '.join(near) or '—'}")
    old = st.get(d)
    print(f"{d}: зараз — {old or 'без статусу'}. {describe(d)}")
    new = ask_state("Куди (ж — живий, п — пауза, а — архів)? ")
    if new is None or new == old:
        return print("без змін")
    why = input("Причина: ").strip()
    write(d, old, new, why)
    if new in ("пауза", "архів"):
        capsule(d, old, new, why, input("На чому зупинився: ").strip(), input("Що знати, якщо повертатись: ").strip())
    elif old in ("пауза", "архів"):
        capsule(d, old, new, why)                    # повернення теж в історію капсули
    print(f"{d}: {old or '—'} -> {new}. Записано в статуси.txt" + ("" if new == "живий" and old not in ("пауза", "архів")
          else f" і {d}/ЗАМОРОЖЕНО.txt"))


if __name__ == "__main__":
    main()
