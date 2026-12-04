#!/usr/bin/env python3
"""Генерує _екосистема/реєстр-авто.txt з того, що вже лежить в architecture-backup: опис — перший абзац README.txt
(після заголовка), дата — останнє оновлення з .meta.json, родина — за назвою. Ручний реєстр (реєстр.txt) не чіпає.
Запуск: python3 _екосистема/зробити-реєстр.py"""
import datetime
import json
import os
import re

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SKIP = {"_без-проєкту", "_про-мене", "_ідеї", "_екосистема", ".git"}
HEAD = re.compile(r"^(опис|назва й суть|назва і суть|що це|проєкт:.*|project:.*|description|про проєкт|"
                  r"дві версії.*|суть|ідея)\s*:?\s*$", re.I)

FAMILIES = [  # (родина, як упізнати за назвою теки)
    ("Nyx: ОС і навколо (NyxCore/NyxOS/NyxTone...)", r"^nyx(os|tone|core|server|pause)?$|^nyx-|^NyxTone$|^NyxOS$"),
    ("Nyxilum: мова, IDE, CMS, двигун, MCP", r"^nyxilum|^Nyxilum"),
    ("Іскра і ШІ з нуля", r"^mini-llm$|^gpt-from-scratch$|^iskra"),
    ("FL: Minecraft-лаунчер і моди", r"^fl-|^FL-|^flectron$|^rpgmod-fl"),
    ("Minecraft (інше)", r"minecraft|^fabric-server$|^mc-|^Mod`sForMinecraft$|^MyStoryMod$"),
    ("Hexfall", r"^hexfall"),
    ("Voxelin", r"^voxelin"),
    ("Лучезарик (сайт дитячого центру)", r"luchezarik|^sunshine|^Luchezarik|^Sunshine|^tap-site"),
    ("Боти", r"bot|^mayak|^vault-bot$"),
    ("MCP-сервери й інструменти розробки", r"mcp$|-mcp|^anylint|^secretscan$|^envcheck$|^ci-watch|^smart-cline|^workspace"),
    ("Ігри", r"^CursorNinja$|^DesktopCat$|^game-|^survivors|^traitors|^noAltf4"),
]


# Де README починається з журналу чи стану, а не з опису, — опис вручну (коротко; «уточнити» — коли README не каже).
OVERRIDES = {
    "NyxTone": "Програма для створення музики (DAW): запис, інструменти, ефекти, мікшер, експорт; C++20, рушій без Qt, "
               "вікно Qt 6; Linux, Windows, NyxOS. Бета.",
    "NyxilumNode": "Середовище виконання NyxilumLang поза браузером — те саме, що Node.js для JavaScript, тільки для власної мови.",
    "nyxilum-memory-mcp": "MCP-сервер пам'яті для AI-асистента, на чистій NyxilumLang (ще не на GitHub).",
    "fl-hub-php": "Сайт і API хабу FL (PHP + MySQL на VPS): сторінка лаунчера, резервні копії БД (і для Обрію); "
                  "замінив fl-hub-server.",
    "fl-hub-server": "Перша версія хабу FL на Node.js; замінена на fl-hub-php (Render призупинив воркспейс).",
    "fl-launcher": "Публічний репо FL Launcher (лаунчер Minecraft): релізи й FEATURES.md (генеруються з fl-launcher-code).",
    "fl-launcher-code": "Код FL Launcher: збірки Minecraft, ніки, косметика, моди FL Loader; тести.",
    "fl-mods": "Публічний репозиторій релізів модів FL Loader (код модів приватний); релізів ще нема.",
    "hexfall-engine": "HX — власний рушій гри HEXFALL на C++ (2D-графіка пачками, SDF-світіння, UTF-8 шрифт); закритий, "
                      "гра підключає його як бібліотеку.",
    "Luchezarikcentr_bot": "Telegram-бот дитячого центру «Лучезарик»: меню з частими питаннями батьків і контакти.",
    "anylint": "Лінтер коду для кількох мов, зокрема NyxilumLang; розширення для VS Code — anylint-vscode.",
    "wordpress-mcp": "MCP-сервер для WordPress на офіційному PHP SDK (публічний).",
    "workspace-status-mcp": "MCP-сервер стану робочого простору для Claude (створив Claude 27.08.2026); його ж "
                            "arch-backup копіює .arch проєктів сюди, в architecture-backup.",
    "survivors-co-op": "Початок кооперативної survival-гри: сервер Node.js + Socket.IO з авторитетним станом світу; рання стадія.",
    "KidsTube": "«МультиСвіт» — Android-застосунок мультиків для дітей: пошук YouTube зі строгим safeSearch і фільтрами, "
                "власний плеєр.",
    "OpenSourceBikeShare": "Форк відкритої системи велошерингу (прокат велосипедів, PHP): вивчення й виправлення справжнього чужого коду.",
    "KMAN": "Робота для Київської МАН (інформатика): подолання думскролінгу, застосунок NyxPause (репо Faneraiy14/NyxPause).",
}
FAMILY_OVERRIDES = {
    "tap-site": "Ігри", "tap-site-flask": "Ігри",
    "obriy": "Обрій (приватний месенджер)", "obriycipher": "Обрій (приватний месенджер)",
    "KMAN": "Навчання, МАН і практика", "cs-practise": "Навчання, МАН і практика",
    "php-practise": "Навчання, МАН і практика", "Practise_Scripts": "Навчання, МАН і практика",
    "OpenSourceBikeShare": "Навчання, МАН і практика",
}


def paragraph(lines, start):
    """Перший змістовний абзац, починаючи з рядка start (пропускаючи заголовки, підкреслення, записи журналу)."""
    para, started = [], False
    for i in range(start, len(lines)):
        s = lines[i].strip()
        if not started:
            if (not s or re.fullmatch(r"[=\-_*#~]{3,}", s) or HEAD.match(s) or (s.isupper() and len(s) < 40)
                    or s.startswith("#") or re.match(r"^\d{1,2}\.\d{1,2}\.\d{4}", s)):
                continue
            if i + 1 < len(lines) and re.fullmatch(r"[=\-]{3,}", lines[i + 1].strip()):
                continue                                       # підкреслений заголовок
            started = True
        if not s:
            break
        para.append(s)
    return re.sub(r"\s+", " ", " ".join(para)).strip()


def describe(d):
    if d in OVERRIDES:
        return OVERRIDES[d]
    p = os.path.join(BASE, d, "README.txt")
    if not os.path.exists(p):
        txts = sorted(f for f in os.listdir(os.path.join(BASE, d)) if f.endswith(".txt"))
        if not txts:
            return ""
        p = os.path.join(BASE, d, txts[0])
    lines = open(p, encoding="utf-8", errors="ignore").read().splitlines()
    text = ""
    for i, ln in enumerate(lines):                             # 1) розділ «Опис / Назва й суть» будь-де
        if HEAD.match(ln.strip()) and not ln.strip().lower().startswith(("дві версії", "проєкт:", "project:")):
            text = paragraph(lines, i + 1)
            if text:
                break
    if not text:                                               # 2) перший абзац після заголовка
        text = paragraph(lines, 1)
    m = re.search(r"^(.{40,180}?[.!?])(\s|$)", text)
    if m:
        return m.group(1)
    return text[:180].rsplit(" ", 1)[0] + ("…" if len(text) > 180 else "")


def updated(d):
    try:
        t = json.load(open(os.path.join(BASE, d, ".meta.json")))["writtenAt"]
        return datetime.datetime.fromtimestamp(t).strftime("%Y-%m-%d")
    except Exception:
        return "—"


def family(d):
    if d in FAMILY_OVERRIDES:
        return FAMILY_OVERRIDES[d]
    for name, rx in FAMILIES:
        if re.search(rx, d):
            return name
    return "Інше"


def statuses():
    st, path = {}, os.path.join(BASE, "_екосистема", "статуси.txt")
    if os.path.exists(path):
        for ln in open(path, encoding="utf-8"):
            if ln.startswith("#"):
                continue
            parts = [p.strip() for p in ln.split("|")]
            if len(parts) >= 4 and "->" in parts[2]:
                st[parts[1]] = parts[2].split("->")[1].strip()
    return st


ST = statuses()
dirs = sorted(d for d in os.listdir(BASE) if os.path.isdir(os.path.join(BASE, d)) and d not in SKIP)
groups = {}
for d in dirs:
    groups.setdefault(family(d), []).append(d)
order = [f for f, _ in FAMILIES] + ["Обрій (приватний месенджер)", "Навчання, МАН і практика", "Інше"]
out = ["РЕЄСТР ПРОЄКТІВ — АВТОМАТИЧНИЙ (з README і .meta.json; не правити вручну, а перегенерувати:",
       "python3 _екосистема/зробити-реєстр.py). Точніші рядки з етапом, залежностями й ліцензією — реєстр.txt.",
       f"Згенеровано: {datetime.date.today()}, проєктів: {len(dirs)}; статуси — статус.py "
       f"(живий {sum(v == 'живий' for v in ST.values())}, пауза {sum(v == 'пауза' for v in ST.values())}, "
       f"архів {sum(v == 'архів' for v in ST.values())}, без статусу {len(dirs) - len(ST)})", ""]
for f in order:
    if f not in groups:
        continue
    out.append(f"## {f} ({len(groups[f])})")
    for d in groups[f]:
        out.append(f"  {d}  [{ST.get(d, 'без статусу')}; оновлено {updated(d)}]")
        desc = describe(d)
        if desc:
            out.append(f"      {desc}")
    out.append("")
open(os.path.join(BASE, "_екосистема", "реєстр-авто.txt"), "w", encoding="utf-8").write("\n".join(out))

# окремі списки «пауза» і «архів» — з причинами з журналу статусів
reasons = {}
path = os.path.join(BASE, "_екосистема", "статуси.txt")
if os.path.exists(path):
    for ln in open(path, encoding="utf-8"):
        if ln.startswith("#"):
            continue
        parts = [p.strip() for p in ln.split("|")]
        if len(parts) >= 4:
            reasons[parts[1]] = (parts[0], parts[3])
for state, fname in (("пауза", "пауза.txt"), ("архів", "архів.txt")):
    names = [d for d in dirs if ST.get(d) == state]
    lines = [f"{state.upper()} — {len(names)} проєктів (генерується з статуси.txt; повернути: статус.py <проєкт>).",
             "Документація кожного — ЯК БУЛА («старий зразок»); капсула часу — <проєкт>/ЗАМОРОЖЕНО.txt.", ""]
    for d in names:
        when, why = reasons.get(d, ("—", "—"))
        lines.append(f"  {d} — з {when}: {why}")
        lines.append(f"      {describe(d)}")
    open(os.path.join(BASE, "_екосистема", fname), "w", encoding="utf-8").write("\n".join(lines) + "\n")
print(f"{len(dirs)} проєктів, {len(groups)} родин")


# ---------- карта.json для сторінки «Карта екосистеми» ----------
# Зв'язки «що з чого виросло» (дитина: [батьки]); проєкти, яких нема серед тек architecture-backup, — EXTRA.
GROWS = {
    "NyxOS": ["NyxCore"], "NyxServer": ["NyxCore"], "nyx-sdk": ["NyxCore"], "NyxTone": ["NyxOS"],
    "Іскра-zip": ["iskra"], "iskra": ["mini-llm", "gpt-from-scratch"], "rozbir": ["iskra"], "korin (до кореня)": ["Іскра-zip"],
    "NyxPause": ["KMAN"],
    "nyxilum-assert": ["NyxilumLang"], "nyxilum-chat": ["NyxilumLang"], "nyxilum-paste": ["NyxilumLang"],
    "nyxilum-control-center": ["NyxilumLang"], "NyxilumNode": ["NyxilumLang"],
    "NyxilumIDE": ["NyxilumLang"], "NyxilumMcp": ["NyxilumLang"], "nyxilum-memory-mcp": ["NyxilumLang"],
    "nyxilum-cms-mcp": ["NyxilumCMS"], "mayak-bot": ["NyxilumLang"],
    "voxelin-nx": ["voxelin-java", "NyxilumLang"], "Practise_Scripts": ["NyxilumLang"],
    "fl-launcher": ["fl-launcher-code"], "fl-launcher-native": ["fl-launcher-code", "flectron"],
    "fl-qol-mods": ["fl-loader"], "fl-mods": ["fl-loader"], "rpgmod-fl-loader": ["fl-loader", "Mod`sForMinecraft"],
    "fl-hub-php": ["fl-hub-server"], "fl-cosmetics-models": ["fl-launcher-code"], "FL-Skin-Studio": ["fl-launcher-code"],
    "hexfall": ["hexfall-engine"], "hexfall-releases": ["hexfall"],
    "obriycipher": ["obriy"], "anylint-vscode": ["anylint"], "tap-site-flask": ["tap-site"],
    "wordpress-mcp": ["php-sdk"], "Luchezarikcentr_bot": ["sunshine-edit-magic"], "Sunshine-Uptime": ["sunshine-edit-magic"],
}
EXTRA = {   # назва: (родина, статус-підказка, опис)
    "NyxCore": ("Nyx: ОС і навколо (NyxCore/NyxOS/NyxTone...)", "Ядро ОС з нуля: C + асемблер, x86 32/64 біти; одне ядро для всіх дистрибутивів."),
    "NyxServer": ("Nyx: ОС і навколо (NyxCore/NyxOS/NyxTone...)", "Серверний дистрибутив на NyxCore; заморожений, доки не готова NyxOS."),
    "nyx-sdk": ("Nyx: ОС і навколо (NyxCore/NyxOS/NyxTone...)", "Публічний SDK програм для NyxCore (zlib)."),
    "NyxPause": ("Навчання, МАН і практика", "Android-застосунок проти думскролінгу — робота МАН; без жодних дозволів."),
    "iskra": ("Іскра і ШІ з нуля", "Іскра — мовна модель з нуля на чистому C, без бібліотек; MoE, BPE, чат."),
    "Іскра-zip": ("Іскра і ШІ з нуля", "Архіватор, де передбачає Іскра: удвічі краще за xz; izip, nyxzip, карта несподіванки."),
    "rozbir": ("Іскра і ШІ з нуля", "Розбір — токенізатор для української: основа|закінчення (морфологія з корпусу) + BPE всередині; чистий C, без втрат; для Іскри-6."),
    "korin (до кореня)": ("Навчання, МАН і практика", "Лабораторія «до кореня»: Busy Beaver і вирішувачі, Ландауер, Бекенштейн."),
}
nodes = []
for d in dirs:
    nodes.append({"name": d, "family": family(d), "updated": updated(d), "status": ST.get(d, ""),
                  "desc": describe(d), "from": GROWS.get(d, [])})
for name, (fam, desc) in EXTRA.items():
    nodes.append({"name": name, "family": fam, "updated": str(datetime.date.today()), "status": ST.get(name, ""),
                  "desc": desc, "from": GROWS.get(name, []), "extra": True})
json.dump({"generated": str(datetime.date.today()), "families": order, "projects": nodes},
          open(os.path.join(BASE, "_екосистема", "карта.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=0)
