# src/ — заморожена реалізація NyxilumLang на C# (H8)

Із тегу `cs-final` (30.11.2026) цей код **не розвивається**. Новий `nx` — `nxhost/` (C, на
віртуальній машині `nyxvm/`) + інструменти на самій мові (`tools/`, компілятор `selfhost/nxc.nx`).

Навіщо лишився:
- **еталон** — його виводи заморожені в `tests/golden/`; CI-job `csharp-reference` щотижня
  перевіряє, що золото досі збігається з живим C#;
- те, чого новий `nx` поки не має: Nx IDE, `gui*`/`surface*`, `pty*`, нативні цілі i386 /
  ARM64 / NyxOS (`compile-native --target ...`).

Зміни сюди — лише виправлення, без яких не працює одне з двох вище. Нова поведінка мови
спершу з'являється в `nxhost/`/`nyxvm/`/`compiler/`, а золото тоді оновлюється з нової
реалізації (див. `tests/golden/README.txt`). Подробиці — `H8_AUDIT.md`.

---

# src/ — the frozen C# implementation (H8)

Since tag `cs-final` this code is no longer developed; the new `nx` is `nxhost/` + `nyxvm/` +
tools written in NyxilumLang. Kept as the test reference (`tests/golden/`) and for features the
new `nx` lacks (Nx IDE, `gui*`/`surface*`, `pty*`, old native targets). See `H8_AUDIT.md`.
