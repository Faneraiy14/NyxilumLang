# H8 — аудит: що ще вимагає .NET (30.11.2026)

Лише читання коду (нічого не запускалось). Мета H8 — репо збирається й тестується без .NET,
C# заморожено як еталон, основний компілятор байткоду — компілятор у VM (E8), CI звіряє
дві реалізації фронтенду (E8 у VM і нативний `nxc`).

## 0. Головне

1. **Без .NET уже зараз працює лише job `selfhost-seed`** (і `windows-nxc`, але він бере артефакт
   від `test-linux`, де nxc1.exe і `nxc_cs.s` зроблено C#). Усі інші кроки CI спершу роблять
   `dotnet build`, і майже кожен тестовий скрипт за замовчуванням шукає
   `src/NyxilumLang/bin/Release/net10.0/Nx`.
2. Що C# робить у скриптах, зводиться до 5 ролей:
   | Роль | Де | Заміна без .NET | Статус |
   |---|---|---|---|
   | **A. Компілятор байткоду** `nx build --bytecode` | ~15 скриптів, CI (C API, cube, MSVC) | `nx-next build --bytecode` (той самий E8, повний `lib/`, `NX_PATH`), `nxc --bytecode --lib`, `nyxvm[-nx] --build` (лише вшита частина stdlib, без `NX_PATH`: перевірити) | **є**, можна перевести механічно |
   | **B. Нативний компілятор** `nx compile-native --target linux-x64/windows-x64 [--obj]` | tests/systems/*, nyxvm-nx/*, win_cross, CI | `nxc --elf` / `--pe` / `--obj` (+`as`) — `.s` уже побайтово = C# на всіх драйверах | **є**, лише скрипт має отримати `nxc` (насіння → bootstrap) |
   | **C. Еталон виконання** (C#-VM запускає `.nx`/`.nxb`) | run_nyxvm, gc_stress, run_diff, run_compare, nxhost/*_cross, test_bytecode, run_all | C nyxvm / nx-next як «живий» еталон + **заморожені золоті виводи** від C# | треба згенерувати золото один раз |
   | **D. Еталон бібліотек .NET** (Regex, ZipFile, System.Text.Json, HttpClient, `double.ToString`, Formatter/Linter) | regex_cross, regex_fuzz (`dotnet run`), zip_*cross, json_cross, tools/*_cross, dump-tokens/ast | золото; де є — сторонні оракули (OpenSSL, Python zipfile, unzip, Info-ZIP) і `nxhost/regex.c` | рішення: заморозити корпус |
   | **E. Функції лише в C#** | `dump-ast-json`, `ast`, JIT, `NX_SANDBOX`, GUI/полотно/pty/notify, ARM64/i386/NyxOS-бекенди | немає | див. §6 (рішення власника) |
3. **Залежність nxc від дерева C#**: прелюдії `X64Prelude.nx`, `X64WinPrelude.nx` (+`Arm64Prelude.nx`)
   і `mkwinprelude.py` лежать у `src/NyxilumLang/Native/`; `nxc.nx` за замовчуванням читає
   `src/NyxilumLang/Native/X64Prelude.nx` (рядок 11), `bootstrap.sh`, `build_lib.sh` і ~12 інших місць —
   теж. Перед заморозкою `src/` їх треба винести (C# бере їх як EmbeddedResource — у csproj
   досить змінити `Include`).
   **Зроблено (крок 1, 30.11.2026):** `X64Prelude.nx`, `X64WinPrelude.nx`, `mkwinprelude.py` —
   у `selfhost/prelude/`; `Arm64Prelude.nx` лишився в `src/` (його читає лише C#-бекенд ARM64, роль E).
4. Стандартна бібліотека: скрипти беруть `LIB="$(dirname "$NX")/lib"` (копія `lib/` у виході
   dotnet build) — замінити на `$ROOT/lib`.
5. Ядро для H8 («дві реалізації фронтенду») вже фактично є транзитивно: `compiler/test_e2e.sh`
   (E8 = C#, 138/138) і `selfhost/test_bytecode.sh` (nxc = C#, 308/308). Треба лише прибрати
   середню ланку: **E8 (`nx-next build` / `nyxvm --build`) = `nxc --bytecode`** напряму.

## 1. Тестові скрипти

Позначки: **A–E** — роль C# (§0); вердикт: **П** — перевести зараз (заміна є), **З** — золото
(одноразово згенерувати C#, далі порівнювати з файлом; живе порівняння з C# — за `NX=…`),
**Ф** — заморозити/лишити тільки для C#.

| Скрипт | Що кличе з C# | Навіщо | Заміна | Вердикт |
|---|---|---|---|---|
| tests/run_all.sh | `$EXE f.nx` (усі tests/*.nx), REPL, `install`, `ast`, `NX_SANDBOX`, `NX_JIT=0` | раннер тестів мови (успіх = нема «Runtime Error»; `.expected` нема) | `nx-next` (той самий набір уже порівнюється в run_compare.sh); REPL → nxrepl, install → nxpkg | П (основне), окремо Ф: JIT, sandbox, `ast` |
| tests/run_bytecode_equiv.sh | `build --bytecode` + C#-VM `.nx` vs `.nxb` | що кеш/файл байткоду C# = прямий запуск | у nx-next один компілятор — тест вироджується | Ф (або `nx-next a.nx` = `nx-next a.nxb`, дешево) |
| tests/nyxvm/run_nyxvm.sh | A + C (C#-VM — еталон виводу) | nyxvm = C#-VM на 68 тестах | A → nx-next/nxc; еталон → золото або nyxvm-nx (run_equiv уже C = Nyx) | П+З |
| tests/nyxvm/gc_stress.sh | A + C (`ref=$EXE short.nxb`) | GC під навантаженням | A → nxc; ref → золото/C nyxvm без стресу | П |
| tests/fuzz/run_diff.sh | C#-VM `.nx`, `.nxb`, A | 4 шляхи диференційного тесту | шляхи: C nyxvm (.nxb від nxc), C nyxvm `.nx` (E8), nyxvm-nx, nx-next | П (C# — опційний 5-й шлях) |
| tests/fuzz/run_fuzz.sh | A (лише насіннєвий корпус `.nxb`) | libFuzzer | nxc --bytecode | П (тривіально) |
| tests/bench/q1/run_bench.sh | C#-VM стовпчик, A, `compile-native` | бенчмарк | nyxvm/nyxvm-nx/nxc; C# — заморожена базова лінія (baseline.txt) | П |
| tests/native/run_native.sh | C#-VM + `compile-native` (i386 `linux`) + `--target linux-arm64` | старі бекенди x86-32/ARM64 = VM | **нема** (nxc лише x86-64 SysV/Win64) | Ф / рішення (§6) |
| tests/nxhost/run_regex.sh | C#-VM `regex_test.nx` (уже **необов'язково**: без nx пропускає) | regex.c = .NET | золото | З |
| tests/nxhost/regex_fuzz.sh | **`dotnet run regex_fuzz.cs`** | диференційний фазинг проти System.Text.RegularExpressions | заморожений корпус випадків + вивід .NET; або лише regex.c = lib/sys/regex.nx | З/Ф |
| tests/nxhost/db_cross.sh, zip_cross.sh, net_cross.sh | C# `nx` як друга сторона (cs ↔ nx-next) | сумісність файлів БД/zip і протоколів з C# | для формату — золоті файли (БД, архіви від C#); для мережі — nx-next ↔ nx-next(nyxvm-nx) | З (живий C# — опція) |
| tests/nxhost/zip_fuzz.sh | — | — | — | вже без .NET |
| tests/systems/run_systems.sh | B (усі тести), `dump-tokens`/`dump-ast` (еталон лексера/парсера), цикл «.s nxc = C#» | системний діалект | B → nxc (bootstrap.sh уже ганяє 13/15 стадією 3); dump-* → золото; «.s = C#» → золото `.s` або прибрати | П+З |
| aead/sha2/x25519/rsa/sig/x509/tls_cross.sh, tls_evil.sh | лише B | оракул — OpenSSL, не C# | nxc --elf | **П** (тривіально) |
| json_cross.sh | B + C#-VM `json_cross_cs.nx` (System.Text.Json через nx) | JSON = C# | nx-next з тим самим `json_cross_cs.nx` (lib на Nyx) або золото на фіксованих зернах | П/З |
| regex_cross.sh | B + C# `regex_cross_cs.nx` (.NET Regex, `DOTNET_GCHeapHardLimit`), `log_test.nx` | regex = .NET і regex.c | regex.c (nx-next) лишається живим оракулом; .NET → золото | П+З |
| sys_net_cross.sh | B + C# `dyn_client/dyn_server.nx` | lib/sys/http,ws проти динамічної реалізації | nx-next (має TCP/HTTP/WS) | П |
| zip_sys_cross.sh | B + C# `zip_*.nx` (ZipFile .NET) | оракули: .NET, unzip, Python, Info-ZIP | прибрати сторону `cs` або nx-next | П |
| win_cross.sh, zip_win_cross.sh | B для Linux-nxc і **`.s` від C# для windows-x64** | nxc.exe = C#, wine | nxc; порівняння `.s` з C# → золото або лише стадії 1=2=3 | П+З |
| selfhost/test_bytecode.sh | B (збирає nxc), A як еталон байтів, C#-VM як еталон запуску | nxc --bytecode = C# | **E8 (nx-next build / nyxvm --build) = nxc --bytecode**; запуск — C nyxvm | П (це і є H8-перевірка) |
| selfhost/bootstrap.sh | — | — | — | вже без .NET |
| compiler/test_e2e.sh | A (еталон байтів і збірка cli.nxb), C#-VM для тексту помилки | E8 у VM = C# | еталон → `nxc --bytecode`; cli.nxb — `nyxvm --build` | П (злити з test_bytecode) |
| compiler/test_codegen.sh | **`dump-ast-json`** (C# AST у JSON → compiler/codegen.nx), A, C#-VM | перевірка codegen.nx на дереві C# (історичний шлях E8) | немає (і не треба: test_e2e покриває) | Ф |
| nxhost/run_compare.sh | C#-VM на всіх tests/*.nx | nx-next = nx | золото (вивід C# на кожен тест) або вважати nx-next еталоном | З |
| nyxvm-nx/run_equiv.sh | A (еталонні `.nxb`), B (без BUILD=nxc), `gen_compiler_blob.py --check` (типово C#) | C nyxvm = nyxvm-nx | A → nxc/nx-next; `BUILD=nxc` зробити типовим; `--check --nyxvm` уже вміє без C# | П |
| nyxvm-nx/multi_test.sh, api_test.sh, nxhost_test.sh | B (збирає nxc через `compile-native`), A (тестові `.nxb`), «.s nxc = C#» | кілька VM, C API, nxhost з libnyxvm-nx.a | nxc з насіння; A → nxc | П |
| nyxvm-nx/build_lib.sh | режим `cs` — `compile-native --obj`; режим `nxc` уже є | libnyxvm-nx.a | зробити `nxc` типовим | П (тривіально) |
| tools/nxfmt/nxlint/nxpkg/nxrepl_cross.sh | C# `format`, `lint`, `install…`, REPL як еталон; nxc вже береться з `$NXC` | інструменти = C# | золото (235/240 файлів, 36 кроків, 78 сценаріїв) | З |
| android/build-apk.sh | **`compile-native --target android-arm64`** | збірка APK | **нема** (нема ARM64 у nxc) | рішення (§6) |
| gen_compiler_blob.py (nyxvm/tools і nyxvm-nx) | типово `nx build --bytecode` | генерація вшитого компілятора | обидва вже мають `--nyxvm X` (самозбірка) | П (змінити типове) |

## 2. CI (.github/workflows/ci.yml)

| Job / крок | .NET? | Що робить C# | Перевести на |
|---|---|---|---|
| test-linux: checkout NyxilumDb, setup-dotnet, Build | так | збірка `Nx` (NyxilumDb потрібен лише C#) | прибрати з основного job; новий job `csharp-reference` (вручну/щотижня) |
| Run test suite (run_all) + Postgres/MySQL | так | раннер | nx-next (перевірити lib/postgres, lib/mysql на nx-next — TLS у nx-next поки OpenSSL) |
| bytecode file tests | так | C# | Ф |
| Concurrency stress (20 runs) | так | C#-VM | лишити крок nx-next concurrency (там уже 20 запусків + TSan, еталон — вивід C# → золото) |
| nyxvm = C#-VM, GC torture, built-in compiler (E8) | так | A + C | §1 run_nyxvm / gc_stress / test_e2e |
| nx-next = nx, db+zip, net, regex | так | C | §1 (золото) |
| nxc --bytecode = C# (H2) | так | A, B | **E8 = nxc** (головний H8-тест) |
| Differential + fuzz (Q3) | так | C | §1 |
| nyxvm C API + sandbox + reload + cube (Linux) | так | лише A (`build --bytecode`, `NX_PATH=api` для cube) | nx-next build --bytecode / nxc --bytecode |
| native backend tests (VM = x86 = ARM64) | так | E | Ф у `csharp-reference` |
| systems backend tests, lib/sys cross, TLS vs OpenSSL | так | B (+C для json/regex/zip/net) | nxc з насіння |
| Windows target — nxc1.exe і test .exe | так | B (збирає /tmp/nxc), `.s` C# для windows-x64 | nxc з насіння; `nxc_cs.s` → золото / прибрати |
| nyxvm-nx (H6) vs C nyxvm | так | B, A | nxc (BUILD=nxc вже) |
| tools (H7) nxfmt vs nx format | так | еталон | золото |
| **windows-nxc** | ні | — (бере артефакт) | залежить від кроку вище; після переводу — повністю без .NET |
| **build-windows**: Build net10.0-windows, PTY (ConPTY), nyxvm = C#-VM (MSVC), C API (MSVC), nx-next = nx (MSVC) | так | WinForms-збірка, pty, A, C | MSVC-кроки: `nyxvm.exe --build` / `nxc.exe --bytecode`; WinForms і ConPTY → `csharp-reference` (Ф) |
| **selfhost-seed** | ні | — | зразок для нового job `no-dotnet` |

## 3. Підкоманди `nx` (src/NyxilumLang/Runtime/Nx.cs; Program.cs — мертвий `OldMain`)

| `nx …` | Відповідник без .NET | Відмінності / чого бракує |
|---|---|---|
| `файл.nx`, `файл.nxb`, `run` | **`nx-next`** (C-господар; з C nyxvm або libnyxvm-nx.a) | нема: pty, GUI/`surface*`/канвас 2D/3D, clipboard, `notify`, `NX_SANDBOX`, кеш байткоду (і не треба), `NX_EXIT_WITH_PARENT`; TLS — OpenSSL/SChannel (на Windows до TLS 1.2); дрібні: typeOf хендлів, `osMemory`. `nyxvm-nx a.nx` — лише ядро без модулів господаря |
| (без аргументів) REPL | `tools/nxrepl` (nxc-компілятор + nyxvm-nx у процесі) | лише ядро VM: файли/ОС/regex/мережа недоступні (29 файлів відрізняються лише цим) |
| `build --bytecode` | `nx-next build --bytecode`, `nxc --bytecode`, `nyxvm[-nx] --build` | байти = C#; `nyxvm --build` — лише вшита stdlib (перевірити `NX_PATH`) |
| `compile-native --target linux-x64 / windows-x64 [--obj]` | `nxc --elf` / `--pe` / `--obj` (`--asm` для `.s`→exe) | `--obj` дає `.s` → потрібен `as` |
| `compile-native --target linux` (i386), `nyxos`, `nyxos-kernel`, `linux-arm64`/`android-arm64` | **нема** | старі бекенди C# (інший, ширший діалект з VM-семантикою); NyxOS-репо їх зараз не кличе, Android — так |
| `format` | `tools/nxfmt` | = C# на 235/235 |
| `lint` | `tools/nxlint` | = на 240/240 |
| `check` (лише лексер+парсер, «OK»/«Parse Error: …») | **нема окремої** | легко: прапор `--check` у nxlint чи nxc (парсер selfhost уже є); потрібен VS Code-розширенню |
| `ast` (JSON для anylint) | **нема** | порт AstJsonDumper.cs на дерево selfhost (~день) або відмовитись |
| `dump-ast`, `dump-tokens` | `selfhost/dump_ast.nx`, `dump_tokens.nx` | = C# на всіх файлах (run_systems) |
| `dump-ast-json` | нема | потрібне лише compiler/test_codegen.sh → не переносити |
| `install` / `uninstall` / `update` | `tools/nxpkg` | 36/36; не відтворено тексти помилок System.Text.Json |
| `ide` | **нема** | NyxilumIDE (`ide.nx`) живе на gui*/surface*/pty → лише C#-nx |
| `update-self` | **нема** | SelfUpdate.cs тягне NyxilumNode releases (C#-архіви); залежить від нового формату релізу |
| `--version` | nx-next/nxc — перевірити, чи є | дрібниця |
| debugger, LSP | нема й у C# | — |

## 4. Інсталятори, релізи, розширення

- **Релізи** робить не цей репо, а `~/Projects/NyxilumNode/.github/workflows/release.yml`: матриця
  win-x64 / linux-x64 / osx-x64 / osx-arm64, `dotnet publish` self-contained single-file +
  `lib/` + NyxilumIDE (`ide/`). Плюс `installer/` (build-deb.sh, build-pkg.sh, nyx.iss). Без .NET
  треба: зібрати nx-next (CMake: GCC/MSVC/Clang-macOS), nxc (насіння, лише Linux/Windows —
  користувачу не обов'язковий), tools (nxfmt/nxlint/nxpkg/nxrepl — ELF/PE від nxc; **на macOS
  їх нема**, бо nxc не пише Mach-O), `lib/`. nx-next має гілки `__APPLE__`, але в CI на macOS не
  збирався.
- **Насіння nxc** — окремий реліз `nxc-seed-1` (selfhost/SEED); процесу оновлення насіння нема.
- **install-nx.sh / .ps1** (і копії в NyxilumNode): шукають бінарник `Nx`/`Nx.exe` поруч або в
  `bin/…/publish`, підказують `dotnet build`. Переписати на `nx-next` (+ інструменти).
- **vscode-nyxilum/extension.js**: кличе лише `execFile('nx', ['check', файл])` і розбирає
  «на рядку N, стовпець M». Працюватиме, коли `nx` = nx-next з підкомандою `check`
  (і тим самим текстом помилки).
- **android/**: `build-apk.sh` → `nx compile-native --target android-arm64` (C# ARM64-бекенд).
  Без .NET неможливо, доки nxc не має ARM64.
- Зовні: NyxilumIDE кличе `nxPath()` (той самий бінарник) і `lint`; anylint — `nx ast`;
  NyxilumMcp-інструменти (`nyxilum_run/format/lint/check/repl`) — перевірити окремо.

**Зроблено (крок 2, 30.11.2026):** `tests/common.sh` — `nx_need_nxc` (env → кеш за sha256 selfhost/*.nx+прелюдії → насіння + 2 стадії, ~2 с; запасний — C#), `nxb`, `LIB=$ROOT/lib`, `NX` необов'язковий (`NX_NO_CS=1`). Перевірено: кеш == стадія 3 розкрутки; `nxb` = C# `build --bytecode` на tests/*.nx 101/101; працює з sh і bash. Скрипти переводяться на нього в кроках 3–4.

**Зроблено (крок 3, 30.11.2026):** усе з ролі B компілює nxc (`nxc_elf` у common.sh); «= C#» — лише коли C#-nx є. Без .NET (`NX_NO_CS=1`, dotnet прибрано з PATH): 8 крипто-тестів з OpenSSL зелені; run_systems 48/48 (з C# 52/52 — 4 порівняння «= C#» пропускаються); nyxvm-nx run_equiv 66/66, multi_test 261/261, api_test 13/13 (з C# 14/14), nxhost_test 95/95 (крос db/zip/net з C# пропущено); win_cross 28/28 (.s розкрутки під wine = Linux-nxc), zip_win_cross 15/15 (з C# 17/17). `build_lib.sh` типово nxc; `BUILD=nxc` у CI лишився сумісним (типове), C#-шлях — `BUILD=cs`.

**Зроблено (крок 4, 30.11.2026):** `nxb` у common.sh (не на Linux без NXC — C#, бо насіння — Linux ELF); нова функція `golden КЛЮЧ cmd…` (C# наживо / `tests/golden/КЛЮЧ.out`, `NX_GOLDEN_WRITE=1` пише, `NX_USE_GOLDEN=1` — золото навіть з C#) — фундамент кроку 7. Переведено: run_nyxvm (65/65 без .NET, і SOURCE=1; золото tests/golden/nyxvm/, 65 файлів), gc_stress (золото короткого прогону), run_fuzz (насіння від nxc), run_diff (шляхи nyxvm.nxb / nyxvm.nx / nyxvm-nx / nx-next / C# — якщо є; 30/30 з чотирма шляхами без C#), обидва gen_compiler_blob.py типово nxc (`--check` зелений), CI-крок «C API + cube (Linux)» і reload_check.sh — nxb. reload_check: пауза 1.5 → 2.5 с (з миттєвим nxc xvfb-run інколи стартував пізніше за перезбірку — тест був нестабільний, з C# це ховала повільна збірка); 5/5. Windows-кроки CI поки на C# (крок 6/9).

**Зроблено (крок 5, 30.11.2026):** `selfhost/test_frontends.sh` — E8 через `nx-next build --bytecode` (з `NX_PATH=lib`, як `nxc --lib`) = `nxc --bytecode` на всіх .nx репо: **413/413** (байти й тексти помилок — нормалізація тексту виявилась непотрібною, вистачило NX_PATH); вшитий E8 (`nyxvm --build`) = nxc там, де nyxvm збирає: 212/212. Без .NET, 28 с. test_bytecode.sh і compiler/test_e2e.sh лишаються як C#-еталон (піде в csharp-reference, крок 9).

**Зроблено (крок 6, 30.11.2026):** CI job `no-dotnet` (контейнер ubuntu:24.04, перший крок падає, якщо dotnet є): nxc з насіння → test_frontends (413/413, 212/212) → run_systems + 8 OpenSSL-тестів → gen_compiler_blob --check, run_nyxvm (золото, і SOURCE=1), run_diff 100 (з nx-next) → nyxvm-nx run_equiv/multi/api/nxhost → Windows-артефакт `win-pe-nxc` (без C#). `windows-nxc` тепер `needs: no-dotnet`, .s звіряє з Linux-nxc. Перевірено локально в Docker тим самим контейнером — усі кроки зелені. gc_stress у контейнері нестабільний (паузи збирача довші: 1.8% кроків понад бюджет при межі 1%), тому лишився в test-linux. Пакети: + bc (час в aead_cross), libx11-dev (cube в api_test).

**Зроблено (крок 7, 30.11.2026, тег `cs-final`):** `tests/golden/` (≈6 МБ, README.txt там же); у common.sh `golden`/`golden_gz` (+`GOLDEN_FILTER`, `NX_GOLDEN_WRITE`, `NX_USE_GOLDEN`). Заморожено й перевірено без .NET: run_nyxvm 65, gc_stress (короткий), run_compare 91 (`TZ=UTC` — test_date залежав від поясу), regex_test 784 рядки, regex_fuzz 45000 (.NET, gz), json_cross 3 зерна (**хешами рядків** — 160 КБ замість 23 МБ), regex_cross 9 наборів, db_cross (sha256 файлів бази + дамп, без 9-МБ файлів), net_cross (логи C#/C# + 7 TLS), nxfmt 238, nxlint 243, nxrepl 78 (+30 відомих; test_bad_utf8 додано в KNOWN_PATH), nxpkg 36 кроків, dump-tokens/ast 413 файлів (індекс **з ключем за вмістом** — зміна файлу після заморозки = «без золота», не провал). Без золота, свідомо: zip_cross/zip_sys_cross/sys_net_cross — архіви з випадкових даних і живі сервери, тож друга сторона без C# — nx-next (+ unzip/Python/curl як сторонні еталони); **«.s = C#» не заморожено** — після заморозки еталон .s — сам nxc, золото .s блокувало б його розвиток (перевірка лишається при живому C#). Відомий ризик: золото за назвою тесту застаріває, якщо тест змінять, — тоді еталоном стає nx-next (README.txt).

**Зроблено (крок 8):** `tests/run_all.sh` типово на nx-next (`NX_NEXT`, інакше `nxhost/build/nx-next`, збирає cmake), `NX_EXE=...` — старий режим C#. Без .NET: 91 успішно / 0 / 17 пропущено (пропуски: SKIP + NEXT_SKIP — полотно surface* і pty, яких у nx-next свідомо нема). REPL — через tools/nxrepl.nx, `install` (обхід через `..`) — через tools/nxpkg.nx. JIT, NX_SANDBOX (symlink, dbOpen), `nx ast` → `tests/csharp_only/checks.sh` (підключається в режимі C#) і `tests/csharp_only/run.sh` (+ полотно/pty) для майбутнього job csharp-reference: 8/8. Попутно: кеш .nxb C#-nx переживав зміну компілятора (застарілий байткод test_operators після E5) → `NX_NO_CACHE=1` у run_all. Postgres/MySQL на nx-next: без сервера тести самі пропускаються (`NX_TEST_PG_URL` не задано); з живими сервісами nx-next уже перевіряється в test-linux (крок «nx-next = nx (C#)», run_compare — драйвери lib/postgres.nx і lib/mysql.nx з TLS). У CI job no-dotnet: run_all + run_compare + nxfmt/nxlint/nxrepl/nxpkg_cross.

**Зроблено (крок 10, + `ast` за рішенням власника 30.11):** `tools/nxcheck.nx` — `nxcheck файл` = `nx check` (OK / «Parse Error: …» у stdout, код 1), `nxcheck --ast файл` = `nx ast` (JSON для anylint, з екрануванням System.Text.Json: не-ASCII → `\uXXXX`). Звірено: `tools/nxcheck_cross.sh` — 817 однакових, 0 різних (золото tests/golden/nxcheck/, JSON — sha256). 11 файлів — **хиба C#**: на довгих ланцюжках else-if System.Text.Json падає «maximum allowed depth of 64», nxcheck дає валідний JSON. Відома розбіжність лексера nxc (була й раніше, не nxcheck): будь-який не-ASCII байт — «літера», тож емодзі/«—» в іменах nxc приймає, а C# і E8 (nx-next) — «Невідомий символ». У CI no-dotnet. Підкоманди `nx check`/`nx ast` з'являться в кроці 11 (диспетчер).

**Зроблено (крок 11; рішення власника 30.11: nx-next = типовий nx, NX_SANDBOX і `nx ast` — переносити):** nx-next — диспетчер підкоманд: без аргументів → nxrepl; `format/lint/check/ast` → nxfmt/nxlint/nxcheck; `install/uninstall/update` → nxpkg; `compile-native` → nxc (`--target linux-x64|windows-x64`, `--obj`; старі цілі C# — зрозуміла помилка); `help`, `--version` = «Nx v2.0.0-dev (nyxvm)». Інструменти шукаються в `$NX_TOOLS`, `tools/` поруч із nx, поруч із nx; збирає їх `tools/build_tools.sh [тека] [--pe]` (+ nxc і prelude/). **Пісочниця** — `nxhost/sandbox.c`: `nyx_register` у модулях nxhost через макрос стає `nxh_register`, що обгортає функції з таблиці (шляхи / мережа / процеси); 6 файлових функцій ядра nyxvm у пісочниці перереєстровуються господарем (затуляють вбудовані). Лише публічний C API — працює і з nyxvm-nx (nxhost_test 95/95). Тексти помилок = C# (перевірено поряд); symlink розкривається як у C# (POSIX), на Windows — лише текстовий шлях. Перевірки пісочниці (symlink, dbOpen) — `tests/sandbox_checks.sh`, у run_all для обох виконавців. run_all у режимі nx-next: REPL і install — через сам nx (93/0/17). Бінарник у дереві поки `nxhost/build/nx-next` (скрипти); у релізі (крок 12) — `nx`.

**Зроблено (крок 12, 01.12.2026; реліз NyxilumNode v2.0.0-beta — prerelease, Latest лишається v1.10.5):** NyxilumNode `.github/workflows/release-v2.yml` (тег v2.* → реліз з однойменного тегу NyxilumLang; вручну — суха збірка): інструменти nxc з насіння (ELF+PE), nxhost під linux-x64 (ubuntu-22.04, glibc 2.34+), win-x64 (MSVC, статичний CRT — лише системні DLL), macOS arm64/x64 (лише nx; після релізу, не блокують його); кожен архів перевіряється (--version, stdlib, check/format/lint, compile-native); `.sha256` біля архівів. `installer/package-nx.sh`, install-nx.sh/.ps1, `install.sh --beta` (~/.nyx2). `nx update-self` — скрипт мови `tools/update-self.nx` (curl, sha256, відкат, гілка v2.*, зі стабільної — лише стабільні або `--beta`). Версія — `cmake -DNX_VERSION`. `nx compile-native` передає `--lib` (lib/ поруч із nx). Насіння: `selfhost/new_seed.sh N [--publish]` (зараз не потрібне). Попутно: nxc.exe розуміє `D:/x`, `D:\x`; macOS — `_NSGetExecutablePath`, `_DARWIN_C_SOURCE`; CI job macos (Intel-раннер); золото без CRLF (.gitattributes), `КЛЮЧ.win.out` для математики MSVC (test_math_game, test_vec), test_date без поточної дати. Незалежний аудит (агент) двічі: знайшов 10 вад (найсерйозніші — new_seed.sh публікував після провалу, реліз чекав би macOS-раннер, кривий тег валив update-self, заміна без відкату) — усі виправлено, крім відносних шляхів з «\» у nxc на Windows (ЗРОБИТИ.txt).

**Зроблено (крок 9):** основний CI без .NET — jobs `linux` (раннер без dotnet: живі Postgres/MySQL, ASan/TSan, C API, кубик, золото), `no-dotnet` (чистий контейнер), `windows` (MSVC: nyxvm і nx-next проти золота, C API, кубик, підкоманди нового nx з PE-інструментами від nxc), `windows-nxc`, `selfhost-seed`. C# — `csharp-reference` і `build-windows` лише щопонеділка/вручну (+ перевірка «золото = живий C#»). run_nyxvm на Windows проти золота знімає \r (nyxvm пише \r\n).

## 5. План H8 (від дешевого й цінного)

| # | Крок | Перевірка | Обсяг |
|---|---|---|---|
| 1 ✅ | Винести прелюдії (`X64Prelude.nx`, `X64WinPrelude.nx`, `Arm64Prelude.nx`) і `mkwinprelude.py` з `src/NyxilumLang/Native/` у `selfhost/prelude/`; оновити nxc.nx (типовий шлях), bootstrap.sh, build_lib.sh, csproj (EmbeddedResource Include), CI-крок «прелюдія не застаріла» | `.s` nxc = C# як і раніше; bootstrap стадія 2 = 3 | 1–2 год |
| 2 ✅ | Спільний `tests/common.sh`: `NXC` (env → кеш → `selfhost/bootstrap.sh` з насіння), `nxb()` (= `nxc --bytecode --lib $ROOT/lib`, або nx-next), `LIB=$ROOT/lib`; `NX` стає **необов'язковим** | скрипти стартують у контейнері без dotnet | 2–3 год |
| 3 ✅ | Перевести роль B: tests/systems/*_cross.sh з OpenSSL-оракулом (8 шт.), run_systems (основний цикл), nyxvm-nx/{run_equiv, multi_test, api_test, nxhost_test, build_lib} (`BUILD=nxc`/`nxc` типово), win_cross/zip_win_cross (без C#-`.s`) | ті самі лічильники «N з N», що в ROADMAP | 3–5 год |
| 4 ✅ | Перевести роль A: run_nyxvm, gc_stress, run_fuzz, run_diff (шляхи без C#), CI-кроки C API/cube (Linux і MSVC), gen_compiler_blob `--nyxvm` типово | 68/68, 150/150, ASan-кроки зелені | 3–4 год |
| 5 ✅ | **Головна H8-перевірка** `selfhost/test_frontends.sh`: на всіх `.nx` репо (tests, compiler, selfhost, lib, tools) байти `.nxb` і текст помилки від E8 (`nx-next build`/`nyxvm --build`) = `nxc --bytecode`; замінює test_bytecode.sh + test_e2e.sh (C#-частини) | 308/308 як зараз | 3–4 год (нормалізація тексту помилок) |
| 6 ✅ | Новий CI job `no-dotnet` (контейнер як `selfhost-seed`, перевірка «нема dotnet»): насіння → nxc → кроки 3–5, nx-next з тестами, nyxvm-nx; `windows-nxc` бере артефакт звідси | job зелений без setup-dotnet | 0.5–1 день |
| 7 ✅ | **Золото від C#** (одноразово, на тегу `cs-final`): виводи tests/*.nx (run_compare), tests/nyxvm, regex_test, json/regex/zip-кейси з фіксованими зернами, корпус regex_fuzz + вивід .NET, dump-tokens/ast, nxfmt/nxlint/nxrepl/nxpkg; скрипти порівнюють із файлами, живий C# — лише при `NX=…` | золото = C# сьогодні; повторна генерація дає ті самі файли | 1–2 дні |
| 8 ✅ | run_all.sh на nx-next (типово), C#-специфічне (JIT, `NX_SANDBOX`, `ast`, pty) — у `tests/csharp_only/`; REPL/install — через nxrepl/nxpkg; Postgres/MySQL на nx-next | 0 «Runtime Error» на nx-next; лише відомі пропуски | 0.5–1 день |
| 9 ✅ | Job `csharp-reference` (workflow_dispatch/щотижня): збирає C#, ганяє золото проти C# (дрейф еталону = 0) + native ARM64/i386, WinForms-збірку, ConPTY. З основного CI .NET прибрати | основний CI без dotnet; reference зелений | 2–3 год |
| 10 ✅ | `check` (і, за рішенням, `ast`) без C#: `nxlint --check` або `nxc --check` з текстом «Parse Error: … на рядку N, стовпець M» | vscode-розширення показує помилку; = C# на всіх файлах | 2–4 год (`ast` — ще ~1 день) |
| 11 ✅ | *(після «так» власника)* `nx` = nx-next: диспетчер підкоманд (`format/lint/check/install/uninstall/update` → nxfmt/nxlint/nxpkg; без аргументів → nxrepl; `compile-native` → nxc), `--version` | run_all через `nx`; vscode `nx check` | 1 день |
| 12 ✅ | Релізи й інсталятори: release.yml у NyxilumNode без `dotnet publish` (nx-next + tools + lib; macOS — лише nx-next); install-nx.sh/.ps1, `update-self` на новий формат архіву; процес оновлення насіння nxc | чиста машина: інсталятор → `nx file.nx`, `nx format` | 1–2 дні |
| 13 ✅ | Заморозка: `src/README` «історичний еталон, не змінювати», ROADMAP H8 ✅, документація (INSTALL, README) — nx-next як основний | — | 2–3 год |

Разом без рішень власника: **≈ 4–6 днів**. Кроки 1–6 (≈ 2 дні) уже дають «CI зелений без .NET» для
всього, крім еталонних порівнянь.

## 6. Не перенести без рішення власника

| Що | Чому | Варіанти |
|---|---|---|
| `nx` → nx-next за замовчуванням | ROADMAP H3.2: лише з явного «так» | так / тримати `nx-next` поруч |
| **GUI**: WinForms (`net10.0-windows`), `gui*`, `surface*`, канвас 2D/3D, X11, clipboard, `notify`, **NyxilumIDE** (`nx ide`) | у nx-next нема зовсім; IDE без цього не працює | (а) лишити заморожений C#-nx як «nx-gui» для IDE; (б) GUI-господар на C у nxhost (X11/Win32) — тижні; (в) IDE на іншому рендері |
| **pty** (`pty*`, ConPTY) | потрібен IDE-терміналу | разом із GUI |
| **TLS у nx-next — OpenSSL/SChannel** | власник: «залиш»; H4.3 останній крок (свій TLS) відкладено | на .NET не впливає; net_cross з C# → золото |
| **ARM64 / i386 / NyxOS-бекенди** `compile-native` | у nxc лише x86-64; від ARM64 залежить **android/build-apk.sh** | (а) заморозити (Android лише з C#); (б) ARM64-бекенд у nxc — тижні |
| `NX_SANDBOX=1` (пісочниця файлів C#) | у nx-next «дозволено все»; `nyxvm --sandbox` — інша модель (без господаря) | відмовитись / портувати в nxhost |
| `nx ast` (JSON для anylint) | нема заміни | порт ~1 день / відмова |
| Еталони .NET (Regex, ZipFile, System.Text.Json, HttpClient) | після заморозки живого оракула не буде | заморожений корпус (рекомендую) / тримати `dotnet` лише в `csharp-reference` |
| macOS у релізах | nx-next на macOS не перевірено; tools (ELF/PE) на macOS не запустяться | лише nx-next на macOS / прибрати macOS |
| JIT superops, BytecodeCache, `run_bytecode_equiv` | деталі C#-VM | просто прибрати |
