# План: NyxilumLang, написана сама собою (без C#, згодом і без C)

Мета (29.11.2026): уся мова — компілятор, VM, стандартна бібліотека, інструменти — написана
на NyxilumLang і збирається сама собою. C#-реалізація лишається лише як **еталон для тестів**,
поки кожну її частину не замінено, потім іде в архів.

Що вже є: `selfhost/nxc.nx` — компілятор на самій мові зі своїм асемблером x86-64 і записом
ELF; розкрутка пройдена (стадія 2 == стадія 3 == C#, етап S8). `nyxvm` — VM на C
(EMBED_ROADMAP.md, фази E1–E9).

Правило на кожному кроці: той самий `.nx` → той самий вивід, що в C#-реалізації, на всіх
тестах. Розбіжність = баг однієї зі сторін.

## H1 — «Насіння»: компілятор без C#
- Готовий бінарник `nxc` (Linux x86-64) публікується в релізах; нова версія компілятора
  збирається попередньою (як Go з 2015 і Rust).
- CI: збирає `nxc` насінням, потім сам собою ще раз — стадія 2 == стадія 3 побайтово.
- Готово, коли: на чистій машині без .NET `nxc` збирає сам себе і проходить тести.
- **Зроблено (29.11.2026)**: реліз `nxc-seed-1` (статичний ELF 215 КБ, стадія 1 == 2 == 3),
  `selfhost/SEED` — адреса й sha256, `selfhost/bootstrap.sh` — насіння → стадії 1–3,
  стадія 2 == 3, тести `tests/systems` (13 з 15; два лінкуються з C) стадією 3. CI: job
  `selfhost-seed` у чистому контейнері `ubuntu:24.04` (перевіряє, що немає .NET, as, ld, Python).

## H2 — Байткод з `nxc`
- `nxc --bytecode` видає той самий `.nxb`, що й C#-компілятор: збирати байткод можна без .NET.
- Компілятор, що працює **всередині** `nyxvm` (моди сирими `.nx`), — окремо, фаза E8 з
  EMBED_ROADMAP: `nxc.nx` написано на системному діалекті (`ptr`, `asptr`, `free`), а VM його
  не виконує, тож для VM компілятор пишеться на звичайному діалекті й вшивається в `nyxvm`
  (рішення С 29.11.2026: спершу E8, потім цей бекенд `nxc`).
- **Зроблено (29.11.2026)**: `selfhost/bytecode.nx` (порт compiler/codegen.nx + nxbfile.nx на
  дерево `nxc`) і `selfhost/bcmodules.nx` (імпорт модулів як ModuleResolver.cs); `nxc --bytecode`
  (стандартна бібліотека: `--lib`, `$NX_LIB`, `lib/` поруч із `nxc` або в поточній теці).
  `selfhost/test_bytecode.sh`: байти `.nxb` = C# на всіх `.nx` репо (308 з 308, зокрема тексти
  помилок), `.nxb` від `nxc` у `nyxvm` = C#-VM (64 з 64). Старе насіння збирає новий `nxc`.
  Відомі розбіжності поза тестами: невалідний UTF-8 у рядкових літералах (C# — U+FFFD),
  не-ASCII цифри, регістронезалежне порівняння шляхів модулів лише для ASCII.

## H3 — NyxilumNode на `nyxvm`
- `nx файл.nx` запускає скрипти на `nyxvm` замість C#-VM; .NET у бінарнику більше немає.
- Модулі, яких немає в ядрі `nyxvm` (файли, процеси, мережа), дає NyxilumNode як господар
  через C API (E4) — та сама модель, що в грі, лише з ширшим набором дозволів.
- **H3.1 (29.11.2026)**: окремий бінарник `nx-next` (тека `nxhost/`, C11 + POSIX/Win32),
  поруч із C#-`nx`, який лишається типовим. Файли й теки, ОС/середовище/аргументи,
  час і дати (формати .NET), процеси, regex, криптовипадковість і PBKDF2; import як у
  `nx` (`nyx_compile_file_fs`). `nxhost/run_compare.sh` у CI: тести мови — вивід і код
  як у C#. Мережа, БД, zip, spawn/канали — H3.2; список «ще не підтримано» —
  `nxhost/README.md`.
- **H3.2 (29.11.2026)**: `nyxvm` потокобезпечна (кілька VM у різних потоках, обмін
  глибокими копіями); у `nx-next` — `spawn`/канали, NyxilumDb (той самий формат файлів),
  zip, мережа (TCP/TLS, HTTP-клієнт і сервер, WebSocket; TLS — системний OpenSSL /
  SChannel). Крос-тести з C#-`nx` у CI. Не підтримано лише GUI/полотно, `notify` (pty — з кроку 3.16).
  Перемкнути `nx` на `nx-next` за замовчуванням — лише з явного «так» С.

## H4 — Стандартна бібліотека на Nyx
- Файли, процеси, TCP, HTTP, WebSocket, JSON, regex, архіви — у «статичному режимі як C».
- TLS (HTTPS) — **свій, на Nyx**, без OpenSSL, SChannel чи іншої бібліотеки (рішення С
  29.11.2026: мова без чужих залежностей). Рамки: лише TLS 1.3; X25519, AES-128/256-GCM,
  ChaCha20-Poly1305, SHA-256/384, HKDF; підписи сертифікатів RSA-PSS/PKCS#1, ECDSA P-256,
  Ed25519; розбір X.509, перевірка ланцюжка й імені хоста. Кожен примітив — офіційні тестові
  вектори (NIST, RFC 7748/8439/5869, RFC 8448 для рукостискання); у CI — підключення до
  кількох справжніх HTTPS-сайтів. Кореневі CA — з системного файлу
  (/etc/ssl/certs/ca-certificates.crt: дані, не бібліотека). Модуль «експериментальний»,
  доки його не перевірить хтось сторонній.
- Розбивка (29.11.2026). Бібліотека — `lib/sys/*.nx`, `import "sys/<модуль>"` у
  системному режимі (і C# `compile-native`, і `nxc`); файли, теки, час, потоки й TCP уже є
  в прелюдії X64Prelude.nx. Кожен модуль — тести в `tests/systems/` (вивід побайтово; `.s`
  від `nxc` = C#, як для решти).
  - **H4.1**: розв'язання `import "sys/…"`; `sys/proc` (процеси: запуск, канали, код
    виходу, kill); `sys/json` (розбір і запис); `sys/dns`, `sys/http` (клієнт і сервер),
    `sys/ws` (WebSocket) — без TLS; перехресні тести з C#-`nx`.
  - **H4.2**: `sys/regex` (підмножина .NET, як `nxhost/regex.c`), `sys/zip` (deflate/inflate).
    **Зроблено (30.11.2026)**: `lib/sys/regex.nx`, `lib/sys/zip.nx`, `lib/sys/deflate.nx`.
    `tests/systems/regex_cross.sh` — проти .NET Regex (C#-nx) і `nxhost/regex.c` на ~80 тис.
    випадків фазингу, тестах `regex_test`, таблицях Юнікоду й ліміті кроків (18 з 18);
    `zip_sys_cross.sh` — проти ZipFile .NET, unzip, Python zipfile й Info-ZIP, зокрема ZIP64,
    zip-slip і зіпсовані архіви (20 з 20). `nxc` дає той самий `.s`, що C#, і на драйверах
    тестів `lib/sys` (run_systems). Урок: на одному випадковому шаблоні сам .NET Regex їсть
    пам'ять без меж (з'їв 11 ГБ, OOM-killer убив сесію разом із терміналом) — купа C#-еталону
    тепер обмежена `DOTNET_GCHeapHardLimit`, такі випадки не рахуються.
  - **H4.3**: `sys/tls` — свій TLS 1.3 у рамках вище (примітиви з векторами → рукостискання
    за RFC 8448 → X.509 і ланцюжок → HTTPS у `sys/http`/`sys/ws`). Після нього TLS у
    `nx-next` (зараз — системний OpenSSL/SChannel як перехідний крок C-господаря) теж
    перейде на свій. **Готово**, коли `nx-next` працює на своєму TLS, код OpenSSL/SChannel
    видалено, а CI перевіряє, що dlopen libssl ніде не лишився. Нових залежностей від
    системних бібліотек до того не додавати.
    **Хід (30.11.2026)**: `sys/sha2` (SHA-256/384/512, HMAC, HKDF), `sys/x25519`,
    `sys/tls13` (розклад ключів: HKDF-Expand-Label, секрети, ключі записів, Finished, nonce).
    Вектори FIPS 180-4 / RFC 4231 / 5869 / 7748 (тести 20, 23) і вся траса RFC 8448 §3 —
    24 значення від спільного секрету X25519 до resumption PSK (тест 24); звіряння з OpenSSL
    (`sha2_cross.sh` — 6000 випадків, `x25519_cross.sh` — 3414 пар). AEAD: `sys/chacha`
    (ChaCha20-Poly1305, RFC 8439 з додатком A) і `sys/aesgcm` (AES-128/256-GCM без таблиць за
    секретом: S-блок арифметично, GHASH масками), тести 21, 22, `aead_cross.sh` (9000 операцій
    на зерно = OpenSSL). Наскрізно: справжній зашифрований запис сервера з RFC 8448
    розшифровано нашими ключами й AES-GCM (тест 24). Підписи RSA: `sys/bignum` (Монтгомері),
    `sys/rsa` — PKCS#1 v1.5 (EM будується й порівнюється цілком — без «гнучкого» ASN.1, тож
    підробка Bleichenbacher 2006 для e=3 не проходить) і PSS; справжній CertificateVerify з
    RFC 8448 перевіряється (тест 25), `rsa_cross.sh` = OpenSSL (2800+ випадків; виняток —
    PSS-підпис, коротший за модуль: OpenSSL приймає, ми за RFC 8017 §8.1.2 — ні). X.509:
    `sys/asn1` (суворий DER) і `sys/x509` (розбір, розширення, ім'я хоста за RFC 6125 лише з
    SAN), тест 26, `x509_cross.sh` — 300 сертифікатів і ~1000 перевірок імені = OpenSSL
    (`openssl x509 -checkhost`), фазинг 5000 зіпсованих копій: без падінь і не приймаємо
    того, що відкидає OpenSSL (на 30 000 копіях — 0; знайдено й закрито 6 прогалин: OID,
    uniqueID, параметри RSA, UniversalString/BMPString, немінімальний INTEGER, 31 лютого).
    ECDSA P-256/P-384 і Ed25519 (`sys/ecmod`, `sys/ecdsa`, `sys/ed25519`; вектори RFC 6979 і
    RFC 8032, тести 27–28, `sig_cross.sh` = OpenSSL на 4400+ перевірках). **Клієнт TLS 1.3**
    (`sys/tls`): записи, рукостискання з X25519, HelloRetryRequest, усі три набори шифрів,
    CertificateVerify (RSA-PSS, ECDSA, Ed25519), ланцюжок до кореневих CA системи
    (строки, basicConstraints/pathLen, keyUsage, EKU, SAN), KeyUpdate. `tls_cross.sh` проти
    `openssl s_server`: 15 сценаріїв, з них 7 — правильні відмови. Вручну: github.com,
    google.com, example.com, letsencrypt.org, cloudflare.com — працює. Обмеження: лише TLS 1.3
    (сервери тільки з TLS 1.2, як badssl.com, — відмова), без відновлення сесій і 0-RTT, без
    сертифіката клієнта. HTTPS у `sys/http` (`httpGet("https://…")`, переспрямування http→https)
    і WSS у `sys/ws`. **ШІ-аудит** (два незалежні агенти, 30.11): знайдено й закрито критичну
    діру (close_notify замість рукостискання = «успіх», далі дані відкритим текстом), а також
    nameConstraints (CA з ними тепер відкидається), IP проти dNSName (IP — лише з iPAddress
    SAN), витік пам'яті на KeyUpdate, CCS після рукостискання, порожній HRR, DoS через RSA з
    величезним e (e ≤ 32 біти, ліміт перевірок на ланцюжок), біти keyUsage. Кожна знахідка —
    сценарій у `tls_evil.sh` (зловмисний сервер). Підробки підпису чи читання за межами
    буфера аудит не знайшов (160 тис. структурних мутацій біля захисної сторінки).
    Далі: прибрати OpenSSL/SChannel з nx-next (H4.3, останній крок).
    Перевірка свого TLS — трьома способами (рішення С 29.11.2026):
    1. офіційні тестові вектори для кожного примітива й рукостискання;
    2. звіряння з OpenSSL **лише в тестах і CI** як з еталоном (як C# для `nxc`): та сама
       задача — шифрування, підпис, рукостискання з тим самим ключем і випадковістю — той
       самий результат; розбіжність — привід розібратися, а не доказ, що правий OpenSSL;
    3. ШІ-аудит: агенти всередині сесії навмисно шукають вразливості (таймінги, розбір
       X.509, перевірка ланцюжка, переповнення, обхід перевірки імені) і пишуть експлойти;
       кожна знахідка — регресійний тест.
  - Лише Linux x86-64; Windows — разом з H5.

## H5 — Windows-ціль `nxc`
- Запис PE/COFF (`.exe`), правила викликів Win64, системні виклики через kernel32.
- Готово, коли: `nxc` на Windows збирає сам себе.
- ✅ **ГОТОВО (30.11.2026)**: CI job `windows-nxc` на справжній Windows (windows-latest) -
  nxc.exe збирає сам себе (стадії 1 = 2 = 3, `.s` = C#) і проходить 27 системних тестів
  (`.exe` записані власним асемблером на Linux). Подробиці нижче.
- **Зроблено (30.11.2026)**: `--target windows-x64` і в C# (`compile-native`, дає `.s`), і в
  `nxc` (`--pe` - `.exe` власним асемблером: PE32+ за сталою адресою 0x400000, без
  переміщень, таблиця імпорту kernel32, стек 32 МБ закомічений одразу - без `__chkstk`).
  Свій код лишається на правилах SysV, а Win64 - лише на межі з ОС: вбудоване
  `wincall("Функція", ...)` (rcx/rdx/r8/r9, тіньові 32 байти, вирівнювання), точка входу
  потоку `__nx_winthread_asm` зберігає rdi/rsi. Прелюдія `X64WinPrelude.nx` (у `selfhost/prelude/`; той самий API:
  файли, теки, пам'ять, потоки, час, аргументи, оточення; шляхи - UTF-8, всередині
  `/X:/...`) генерується з `X64Prelude.nx` скриптом `mkwinprelude.py` (CI перевіряє, що не
  застаріла). TLS потоку - `gs:0x28`. Нові функції обох прелюдій: `cwd()`, `exePath()`,
  `fileSetExec()` - nxc більше не кличе syscall сам. `tests/systems/win_cross.sh` (wine):
  nxc.exe збирає сам себе - стадії 1 = 2 = 3, `.s` = C#; 22 системні тести на Windows
  дають `.expected` (зокрема потоки й усю криптографію TLS). У CI - job `windows-nxc`:
  справжня Windows запускає `.exe`, записані на Linux, і розкрутку nxc.exe. Попутно знайдено
  й виправлено баг генератора (мітка memcpy `{done}0`). Мережа на Windows (теж 30.11): tcp*/pollIn
  на ws2_32 (лінивий WSAStartup, коди WSA -> -errno Linux; fdRead/fdWrite/fdClose самі
  впізнають сокет через SO_TYPE), DNS - свій резолвер (hosts Windows, сервери з
  GetNetworkParams), випадковість - BCryptGenRandom, корені CA - caFile / NX_CA_FILE /
  системне сховище ROOT (crypt32 дає лише DER-байти, перевіряє наш x509). HTTPS через свій
  TLS під wine працює. win_cross: 26 з 26. Перший запуск CI на справжній Windows: nxc.exe
  зібрав сам себе (стадії 1 = 2 = 3, .s = C#). Ще нема: процеси (CreateProcess) - тест 16.

## H6 — `nyxvm` на Nyx
- VM переписується з C на Nyx (вказівники, структури, ручна пам'ять уже є в мові).
- Готово, коли: `nyxvm`, зібрана `nxc`, дає той самий вивід, що C-версія, на всіх тестах.
  Після цього в ланцюжку збірки немає ні C#, ні C — лише Nyx і трохи асемблера.
- **Крок 1 (30.11.2026)**: тека `nyxvm-nx/` - порт `nyxvm/src` (vm, value, load, builtins,
  gc, корутини) на системний діалект. Значення NaN-boxing як `nx.h`, рядки UTF-16, словник із
  порядком .NET Dictionary, текстова форма double - алгоритм C-версії (найкоротше n, за якого
  правильно заокруглений запис читається назад), toFixed - точне десяткове значення. Збирається
  і C# `compile-native`, і `nxc` (`.s` однаковий - у списку драйверів `run_systems.sh`; є й `--pe`).
  `nyxvm-nx/run_equiv.sh`: C nyxvm = nyxvm-nx на всіх 64 тестах `tests/nyxvm/tests.txt`, з
  `--sandbox` і `--max-insn` теж; +`GEN=N` (gen_program.py), `MUTATE=N` (зіпсовані `.nxb`:
  чесна помилка, без падінь), `COMPILER=1` (компілятор мови E8 працює в nyxvm-nx: 138 з 138
  `.nxb` = C#). Математика (sin..pow) - своя, у double-double з правильним заокругленням: на
  випадкових аргументах ~0.08% результатів відрізняються від glibc на 1 ULP, і в усіх 144
  перевірених (sin, cos, tan, atan, exp, pow; еталон - Python decimal) неправа glibc. Ще нема: компілятора `.nx` усередині (E8-блоб), C API
  господаря (E4), `--profile`, гарячого перезавантаження (E7).
- **Крок 2 (30.11.2026)**: вшитий компілятор (`nyxvm-nx/compiler_blob.nx` - base64-літерали,
  генерує `gen_compiler_blob.py`, `--check` у run_equiv; `nyxvm-nx a.nx`, `--build`), `--profile`,
  інкрементальний збирач як у gc.c (бюджет `NX_GC_BUDGET_US`, бар'єр, шматки по 64 елементи,
  нові об'єкти чорні, борг за виділення; `NX_GC_STRESS=1|2`, `NX_GC_STATS`/`NX_GC_TRACE`).
  Усі скрипти, що ганяють C nyxvm як програму, проходять з `NYXVM=nyxvm-nx`: run_nyxvm.sh 64/64
  (звичайний, SOURCE=1, NX_GC_STRESS=1/2), gc_stress.sh (понад бюджет ~0.05%, як у C),
  run_diff.sh 150/150, compiler/test_e2e.sh 138/138, test_codegen.sh 114/114; run_equiv
  SOURCE=1 ALL=1 BUILD=nxc 76/76, з GEN/MUTATE/BUILDS/PROFILE 468/468. **До «Готово» H6
  лишився C API господаря** (E4, і з ним share.c, E7): стан VM з глобальних - у struct VM,
  api.nx (~72 функції nyxvm.h), аргументи понад 6 на стеку в обох генераторах, `.a`/`.so`, і
  тести tests/nyxvm/{api,sandbox,reload,source,threads}/*_test.c та nxhost.
- **Крок 3a (30.11.2026)**: стан VM - у `struct VM` (`nyxvm-nx/vmdef.nx`, 140 полів, `vmNew()`),
  явний параметр `vm: ptr<VM>` (а не TLS: у потоках господаря через C API `fs`/`gs` належать
  glibc/TEB, `tls()` псував би чужу пам'ять). Глобальні - лише константи, таблиці, вшитий
  компілятор, `PROC_LOCK` (одноразова ініціалізація). `vmSlice(vm, n)` - покрокове виконання.
  `multi_test.sh`: кілька VM в одному процесі - по черзі по 1000 і по 1 інструкції, у 2-3
  потоках (і з компіляцією `.nx` у кожній), 6 потоків з gc_stress і компілятором - 257/257
  (і зібрана nxc). Швидкість не впала: fib -15% часу, решта на рівні (швидкі шляхи в exec).
  Також (того ж дня) компілятори приймають понад 6 цілих / 8 дробових параметрів (стек за
  SysV, тест 30). Лишилось до C API: api.nx (~72 функції nyxvm.h), `nyx_free` (звільнити купу
  й постійні об'єкти), колбек виводу, `nyx_register`, share.c, E7, режим `.so` у прелюдії
  (без `__nx_tls_init`, `__nx_threaded` з першого виклику), вивід `.a`/`.so`.
- **Крок 3b (30.11.2026)**: C API господаря - `nyxvm-nx/api.nx`, усі 72 функції
  `nyxvm/include/nyxvm.h` (+ `nyx_exit_code`) з тією самою поведінкою; C-програма лінкується з
  `libnyxvm-nx.a` замість `nyxvm/src/*.c` без змін у коді. Збирання - `nyxvm-nx/build_lib.sh`:
  `compile-native api.nx --obj` (або `nxc --obj`, `.s` однаковий - api.nx у списку
  `run_systems.sh`), `objcopy --keep-global-symbol='nyx_*'` (прелюдія й модулі VM - `alloc`,
  `free`, `exit`, `memcpy`... - не перекривають libc господаря), `ar`. Режим прелюдії не
  знадобився: `_start` з `__nx_tls_init` у `--obj` нема, nyxvm-nx не вживає `tls()`, глобальні -
  сталі в `.data`, а `nyx_new` вмикає `__nx_threaded` (аллокатор із замком). Нове в модулях:
  `host.nx` (C-функції й об'єкти програми: тег FFFF як у корутини, тип купи 6; виклик
  `NyxCFunction` через `callptr`), `share.nx` (NyxPack між VM, порт share.c), постійні об'єкти в
  списку `PERM_ALL` (`nyx_free` звільняє все: купу, константи, кадри, буфери, класи), версія коду
  `GEN` у Func/Coro (Фаза E7: `nyx_reload_*`; `Func.ncap` став int32, розмір 48 як у C),
  компілятор `.nx` - в окремій VM (`compileText`, режим fs для `nyx_compile_file_fs`), буфер
  рядка не росте понад 2x ліміту пам'яті (як sb_grow у C). `nyxvm-nx/api_test.sh`: tests/nyxvm/
  {api, api stress, sandbox, reload, reload stress, source, threads, threads 8x2} з C nyxvm і з
  nyxvm-nx - вивід і код однакові, ASan/UBSan господаря, `api_leak.c` (купа nyxvm-nx після кожного
  кола nyx_new..nyx_free - та сама до байта), embed-examples/cube лише збирається - 13/13
  (BUILD=nxc 14/14). Відмінності: вивід скрипта йде прямо у fd 1 (C nyxvm - через stdio, тож при
  змішуванні з printf господаря у файл/канал порядок може різнитись - господар робить
  fflush(stdout)); NX_GC_TRACE у бібліотеці не читається.
- **Крок 4 ✅ (01.12.2026) — `.so`; H6 ГОТОВО.** `libnyxvm-nx.so` з того самого `.o`, що й `.a`:
  код nxc і так позиційно-незалежний (лише RIP-відносні PC32/PLT32), тож перекомпіляції не треба;
  `ld -shared -Bsymbolic -z text -z defs` (без TEXTREL, без залежностей — навіть libc, назовні
  лише `nyx_*`). api_test.sh: усі C-тести господаря ще й з `.so` = C nyxvm, `api_dlopen.c` —
  dlopen/dlsym, 2 потоки × 20 VM, dlclose (24/24, і з ASan). Контракт: усі `nyx_free` до `dlclose`;
  купа (mmap) після `dlclose` лишається (~4 МБ адресного простору на цикл dlopen..dlclose).
- **Крок 3c (30.11.2026)**: nxhost (nx-next) з nyxvm-nx. Господар уживав нутрощі C nyxvm
  (`flush_out`, `str_from_utf8`, `str_to_utf8`, `str_from_utf16`, `net_to_string`, поля `Str` з
  nx.h - у nyxvm-nx інший розклад `Str`), тож межу API зроблено чесною: у nyxvm.h додано
  `nyx_string_n` (UTF-8 з довжиною, U+0000 усередині), `nyx_string_utf16`, `nyx_string_chars`
  (одиниці UTF-16 без копії) і `nyx_flush` (буфер print; господар спершу fflush(stdout)) - в обох
  VM (api.c, api.nx), перевіряє tests/nyxvm/api/api_test.c (обидві VM, і через api_test.sh).
  nxhost більше не включає nyxvm/src/nx.h; `cmake -DNYXVM_NX_LIB=libnyxvm-nx.a` - збірка з
  nyxvm-nx. Знайдено й баг господаря: програму від `nyx_program_bytes` звільняв `free`, а не
  `nyx_bytes_free` (з C nyxvm збігалось випадково). `nyxvm-nx/nxhost_test.sh`: набір
  run_compare.sh, regex, spawn/канали (5 запусків), db/zip/net_cross з C# - nx-next(nyxvm-nx) =
  nx-next(C nyxvm) побайтово, 98/98 (BUILD=nxc CROSS=0 95/95); api_test.sh 13/13 (nxc 14/14).

## H7 — Інструменти
- IDE (вже на Nyx), форматер, лінтер, REPL, пакетний менеджер — на Nyx, без C#.
- **Зроблено (30.11.2026)**: тека `tools/`, усе - системний діалект (збирають і C# `compile-native`,
  і `nxc`; `.s` однаковий - окремий цикл у `run_systems.sh`). `nxfmt` (= `nx format`) і `nxlint`
  (= `nx lint`) - на лексері й парсері `nxc` (selfhost/), разом з особливостями оригіналу (дамп
  AST там, де Formatter.cs не друкує вузол текстом, `object.ToString()` = ім'я класу C#, числа як
  .NET `double.ToString()`); помилка розбору - через fork. `nxpkg` (= `nx install/uninstall/update`):
  свій TLS, sys/zip, nx.json як System.Text.Json; проксі (CONNECT) і SSL_CERT_FILE - як HttpClient.
  `nxrepl` (= `nx` без аргументів): компілятор байткоду `nxc` (+ `bcKnownGlobals` у bytecode.nx -
  knownGlobals з C#) і VM nyxvm-nx у тому самому процесі. Перехресні тести `tools/*_cross.sh`:
  формат 235/235 файлів, лінт 240/240, пакети 36/36 кроків (локальний «GitHub» за проксі -
  tools/pkgtest/fakehub.py, лише тест), REPL 78/78 на tests/*.nx + сценарії; ще 29 файлів
  відрізняються лише виконавцем (у ядрі nyxvm нема модулів господаря - файли, ОС, regex, мережа...).
  Відомо: лексер `nxc` вважає будь-який не-ASCII символ літерою (C# - `char.IsLetter`); тексти
  помилок зіпсованого nx.json (System.Text.Json) не відтворено.

## H8 — Прощання з C#
- **Аудит (30.11.2026)**: [H8_AUDIT.md](H8_AUDIT.md) — що ще вимагає .NET (5 ролей C# у скриптах),
  план із 13 кроків (≈4–6 днів без рішень власника; перші 6 — CI без .NET) і питання до власника.
- **Крок 1 ✅ (30.11.2026)**: прелюдії системного режиму (`X64Prelude.nx`, `X64WinPrelude.nx`,
  `mkwinprelude.py`) — у `selfhost/prelude/`; C# вбудовує їх звідти (csproj), nxc шукає
  `--prelude` → `$NX_PRELUDE` → `prelude/` поруч із nxc → `selfhost/prelude/` у поточній теці.
- **Кроки 2–11 і 13 ✅ (30.11.2026)**: CI без .NET (jobs linux, no-dotnet, windows; C# — лише
  щотижневий `csharp-reference`), золото C# у `tests/golden/` (тег `cs-final`), `run_all` на
  nx-next, `check`/`ast` (tools/nxcheck.nx), nx-next — типовий `nx` з підкомандами й пісочницею
  NX_SANDBOX, `src/` заморожено (src/README.md), README — збірка без .NET.
- **Крок 12 ✅ (01.12.2026)**: релізи без .NET — NyxilumNode `release-v2.yml`, перший реліз
  **v2.0.0-beta** (prerelease; Latest лишається v1.10.5 з Nx IDE, поки нема свого GUI), `nx update-self`
  на самій мові, інсталятори, процес нового насіння (`selfhost/new_seed.sh`). **H8 ГОТОВО.**
- C#-реалізацію заморожено як історичний еталон; репо збирається й тестується без .NET.
- Компілятор у VM (E8) замінює C#-компілятор як **основний компілятор байткоду**. Далі
  тримати в ладу треба дві реалізації фронтенду (компілятор у VM і нативний `nxc`), а не
  три: CI звіряє, що обидві дають той самий `.nxb`.

## Порядок
H1 і H2 — найближчі (E8, компілятор у VM, — перед бекендом `nxc` з H2). H3 — коли `nyxvm` пройде E4. H4–H7 — довгі,
місяці. H6 — наостанок, бо C-версія `nyxvm` тим часом служить еталоном.

## Що далі — порядок після H (рішення С 30.11.2026)

Спершу доробити план, потім уся бібліотека на Nyx, і лише потім нове.

**Етап 1 — доробити H. ✅ (01.12.2026)** H6 (`.so`) і H8 (кроки 2–13, реліз v2.0.0-beta) готові.

**Етап 2 — уся стандартна бібліотека на Nyx (без C# і без C).** Головне правило: **одна
реалізація — два входи.** Кожна річ (regex, zip, HTTP, TLS, файли, час, БД…) реалізована ОДИН раз
у `lib/sys/` (системний режим); нативні програми імпортують її напряму, а програми на VM
отримують її через тонку обгортку у nyxvm-nx (VM сама на системному діалекті, тож бере
`lib/sys` прямо — кілька рядків на функцію). C#- і C-модулі (Runtime/Modules, nxhost) після
цього зникають; `lib/` лишається для того, що природно без типів (боти, драйвери БД, утиліти).
Причина: зараз те саме зроблено двічі-тричі (lib/sys, C#, C) — різні баги в копіях (як UTF-8
30.11.2026). Зараз три місця: `lib/`
(14 модулів, уже Nyx), `lib/sys/` (24 модулі, Nyx), а на C# — `Runtime/Modules/` і вбудовані
функції C#-VM; модулі nx-next (nxhost) — на C, їх теж переносимо.
| Що | Стан |
|---|---|
| Файли й теки (listDir, copyFile, movePath, fileModified…) | є в прелюдії системного режиму — з'єднати |
| Час (now, sleep, formatDate, parseDate) | частково — `lib/datetime.nx` |
| HTTP, TCP, WebSocket, TLS, regex, zip, процеси | ✅ `lib/sys/` |
| ОС (osCpuCount, пам'ять, диск, список процесів) | ❌ |
| БД NyxilumDb (db*) | ❌ — лише C# і C |
| Потоки й канали (spawn, channel*) у звичайному режимі | ❌ (у системному є) |
| Графіка, GUI, звук, сповіщення | ❌ — разом з етапом 3 (pty — ✅ крок 3.16, `surface*` — 3.13–3.15) |

Кроки Етапу 2 (план 01.12.2026). Шлях: **`nxhost-nx/` — `nx` на самій мові** (nxhost/main.c
перенесено на системний діалект поверх nyxvm-nx); функції господаря реєструються тим самим
`nyx_register` (funcaddr), тож кожен модуль `nxhost/*.c` переноситься один в один і звіряється
тими самими тестами (`nxhost/run_compare.sh`, крос-тести БД/zip/мережі). Сама робота — у `lib/sys`
(одна реалізація), у nxhost-nx — тонкі обгортки. Після кожного кроку — незалежний аудит.
| Крок | Що | Стан |
|---|---|---|
| 2.1 | каркас nxhost-nx (CLI, імпорти, lib/, tools) + os, fs, time, crypto | ✅ (01.12.2026) os, fs, time (свій TZif), crypto; аудит ✅ |
| 2.2 | процеси (proc.c → lib/sys/proc), regex (→ lib/sys/regex), zip/deflate (→ lib/sys/zip) | ✅ (01.12.2026); аудит ✅ (0074f53: витоки hpStart, release() без UAF, EINTR, ENOTDIR). Відомо: regex ~4× повільніша за C |
| 2.3 | мережа: tcp, http (клієнт і сервер), ws, tls (→ lib/sys/http, ws, tls13 — свій TLS) | ✅ (07f87b6); аудит ✅ (6846466: віддалений крах через розмір chunk — і в C; TLS caFile ексклюзивний). Відкрито: ліміт тіла, квадратичний chunked, busy-loop при EMFILE, slowloris (DoS, як у C); TLS лише 1.3; dns лише IPv4 |
| 2.4 | БД NyxilumDb (порт db.c; формат = C#/C, db_cross.sh) | ✅ (4197742, lib/sys/db.nx); аудит ✅ (fe12baa). Windows — «поки не підтримано» (2.6) |
| 2.4b | пісочниця NX_SANDBOX=1 (nxhost/sandbox.c → nxhost-nx/sandbox.nx) | ✅ (9cdb55a); аудит ✅ (e1bae09: дві втечі через symlink — і в C, і в C#; закрито в C і nx). Рішення за автором: import поза текою, osEnv/nxPath у пісочниці. Витоки обгорток ✅ (57a4015, leak_test.sh) |
| 2.5 | spawn і канали у звичайному режимі (потоки lib/sys, воркер-VM) | ✅ (25e6e87, hostconc.nx; глобальний стан під замками/out-параметри); run_compare 84 однаково, 4 не підтримано (pty, surface*). Аудит — у роботі |
| 2.6 | Windows: nxhost-nx як PE (X64WinPrelude, wincall), CI | ✅ (1e0b7c0, 57f11d4; format/lint/REPL на Windows — 13.12, toolTry у tools/util.nx): win_compare 84/3/4/0 і під wine, і на справжній Windows у CI (job windows блокуючий). Аудит ✅: виправлено перекриття буферів у tmWinOffset (time.nx) і витоки nhCompileFs/nhStdlibDir (main.nx); аудит перед релізом зловив double free у моєму ж виправленні (__nx_unixpath звільняє аргумент) — прибрано. Відкрито на Windows: шлях /Z:/ у помилках db/zip, коди помилок db, procKill 137 проти -1, polling замість futex, sandbox лише текстова перевірка, разовий витік lib у compile-native, застарілий коментар envGet у mkwinprelude.py |
| 2.7 | реліз: `nx` = nxhost-nx на Linux і Windows (macOS — C nxhost до Mach-O в Етапі 3) | ✅ NyxilumNode v2.1.0-beta (02.12.2026, prerelease; Latest лишається v1.10.5): release-v2.yml збирає nx через nxhost-nx/build.sh; аудит перед релізом ✅ (зловив double free, виправлено в 29cbd27); перевірено install.sh --beta, update-self, архіви Linux/Windows. C nxhost НЕ прибираємо: еталон диференціальних тестів і nx для macOS (.arch/decisions.txt) |

**Етап 3 — нове.**
Порядок решти (рішення С 04.12.2026, .arch/decisions.txt): хвости ARM64 (macOS /proc-диск і процеси,
pty, сигнали; швидкість перекладу; релізи linux-arm64/osx-arm64) → GUI macOS (Cocoa) → LEARN_ROADMAP.
- **GUI свій**: Linux — перенести наш X11-клієнт (C# `Runtime/X11/` — уже свій протокол, без
  Xlib) на Nyx; Windows — Win32 (user32/gdi32) через `wincall` замість WinForms; macOS — Cocoa
  через рантайм Objective-C (наостанок). З GUI — IDE без C#.
- **ARM64 у nxc**: перенести наявний C#-бекенд (`NativeCodegenArm64.cs`). Потрібен для Android,
  Mac на Apple Silicon, Raspberry Pi. План (02.12.2026; C#-бекенд компілює динамічну мову, а nxc —
  системний діалект, тож бекенд пишеться наново, C# — довідка для прелюдії й syscall):
  1. ✅ асемблер AArch64 + ELF ARM64 (крок 3.18);
  2. ✅ кодогенерація для AArch64 (крок 3.19) — не окремий codegen, а переклад x86-тексту, який
     уже видає кодогенератор (selfhost/x86_a64.nx): словник замкнений (~90 мнемонік), x86-шлях не
     змінюється, прелюдія й `asm`-вставки перекладаються тим самим механізмом. Рішення й модель
     (регістри, емульований стек у x28, call/ret, прапорці) — у заголовку x86_a64.nx;
  3. ✅ syscall (там само): номери x86-64 перекладає рантайм `__nx_sys` (таблиця + open/stat/pipe/
     fork/clone/rename/… через *at-виклики, struct stat → розмітка x86-64, прапорці open), тож
     lib/sys і nxhost-nx не роздвоюються;
  4. ✅ nxhost-nx (`nx`) на ARM64 Linux (крок 3.20): `nxhost-nx/build.sh тека --elf-arm64`; CI job
     `linux-arm64` — справжній ARM (ubuntu-24.04-arm), не qemu: системні тести, nxc збирає сам себе,
     мовні тести nx (run_all, compare). Лишилось: швидкість (переклад поки ≥2,5× повільніший за x86:
     call/ret і переходи через емульований стек — test_chacha20 не вкладається в 5 с), реліз
     linux-arm64, Android/Termux;
  5. ✅ macOS на ARM64 (крок 3.20): `nxc файл.nx -o прог --macho` — Mach-O (selfhost/macho.nx) з
     ad-hoc підписом (свій SHA-256), dyld + libSystem; виклики ОС — сирі svc #0x80 (рантайм XNU у
     x86_a64.nx: номери, прапорці, struct stat/dirent/sockaddr, errno), потоки — pthread_create
     (єдиний імпорт, bind у Mach-O). `nx` для osx-arm64: `nxhost-nx/build.sh тека --macho`. CI job
     `macos-arm64` (Apple Silicon). Лишилось: список процесів і диск (/proc → sysctl), pty, REPL-
     перевірка, реліз osx-arm64. Список процесів, диск, пам'ять — ✅ крок 3.21 (`lib/sys/macos.nx`); pty — ✅ крок 3.22; сигнали й MONOTONIC — ✅ крок 3.23.
- **macOS** — див. ARM64 крок 5 вище (зроблено через сирі svc #0x80, а не libSystem: Apple їх
  офіційно не гарантує, тож при оновленнях macOS це перше місце для перевірки).
- **Бібліотеки, яких бракує зовсім**: шляхи (pathJoin, dirname, basename, розширення); розбір
  аргументів командного рядка; CSV, INI/TOML, gzip поверх свого deflate; PNG і WAV (читання й
  запис — для Korin); шум Perlin/Simplex, генератор випадкових чисел із seed, матриці 4×4;
  множина (set), черга з пріоритетом; таймери/цикл подій; UUID, логування.
  Найперше — шляхи, аргументи командного рядка, формати.

| Крок | Що | Стан |
|---|---|---|
| 3.1 | `lib/path.nx` — шляхи як рядки (join, base, dir, ext, normalize, relative; диски Windows) | ✅ аудит ✅ (5 зауважень виправлено: диск лише A-Z, `C:`+`a`, провідні крапки в ext, `..` у from для relative - помилка; UNC свідомо не підтримано) |
| 3.2 | `lib/args.nx` — розбір аргументів командного рядка (без опису і з описом argsOpt: bool/string/int/list, довідка argsHelp) | ✅ аудит ✅ (виправлено: завеликі цілі - помилка замість обрізання, цифри лише ASCII, перевірки argsOpt; path: той самий диск у pathJoin, /C:/ + корінь) |
| 3.3 | формати: `lib/csv.nx` (RFC 4180), `lib/ini.nx` | ✅ аудит ✅ (виправлено: туди-й-назад для [""], заборонені роздільники, iniStringify кидає помилку на ключах/секціях, які не прочитаються; лінійна збірка рядків: 1 МБ CSV - 0,2 с запис, 1 с розбір замість 39 с) |
| 3.4 | `lib/random.nx` (генератор із seed, L'Ecuyer) і `lib/noise.nx` (Perlin 2002) | ✅ аудит ✅ (виправлено: seed і межі rngInt без toInt - той насичувався на 2^31, усі великі seed давали один світ; нелінійне змішування seed - сусідні seed давали арифметичну прогресію; NaN/нескінченність - помилка). Обидва звірено з еталоном на Python |
| 3.5 | `lib/mat4.nx` — матриці 4x4 (column-major, perspective/ortho/lookAt, inverse) | ✅ аудит ✅ (звірено з формулами GLM до 2e-16; виправлено: w = 0 ділиться як у GLM і задокументовано, перевірки mat4FromArray/get/NaN у perspective) |
| 3.6 | `lib/set.nx`, `lib/pqueue.nx` (купа, FIFO за рівних), `lib/uuid.nx` (v4) | ✅ аудит ✅ (pqueue звірено з Python heapq на 300 послідовностях; виправлено: setHas/setRemove перевіряють тип ключа, NaN - помилка, setSize O(1)) |
| 3.7 | `lib/gzip.nx` — deflate/inflate, zlib, gzip, crc32, adler32 на самій мові (у пам'яті; файли — 3.8) | ✅ аудит ✅ (стиснення як zlib -6, звірено з Python zlib на ~3 МБ і фазингом; виправлено: ліміт розпакованого 64 МБ замість «бомби» на гігабайти, перевірка байтів 0..255 на вході всіх функцій, межі crc32Update, сміття після zlib) |
| 3.8 | вбудовані `readFileBytes`/`writeFileBytes`/`appendFileBytes` (C#, nxhost C, nxhost-nx, пісочниця, вшиті компілятори) — без них PNG/WAV не прочитати з диска | ✅ аудит ✅ (24 крайні випадки однакові в C#, C, nxhost-nx; пісочниця й symlink-втечі заблоковані; витоків 0. Виправлено: /dev/zero і великі файли спершу сирими байтами - пік 264 МБ замість 2 ГБ, C# читає до кінця потоку (/proc), порожній шлях у пісочниці C#; нові функції - у leak_test). Лише в `nx`, не в compile-native |
| 3.9 | `lib/png.nx` (усі стандартні PNG: типи кольору, 1–16 біт, Adam7, tRNS; запис RGBA/RGB) і `lib/wav.nx` (PCM 8–32, float 32/64, EXTENSIBLE) | ✅ аудит ✅ (38 PNG звірено з PIL і зі специфікацією — PIL сам відхиляється для 16 біт і tRNS; 13 WAV — з Python/ffmpeg. Виправлено: округлення до парного для від'ємних половинок у WAV, картинка виділяється лише після перевірки розміру даних (малий IDAT при 4096x4096), data розміру 0, межі каналів і byteRate; deflate отримав евристики zlib рівня 6 — кодування PNG 512x512 у 1,4 раза швидше) |
| 3.10 | `lib/timers.nx` — цикл подій: after/every/cancel, задачі-корутини (taskSleep), віртуальний час для тестів | ✅ аудит ✅ (виправлено: скасовані записи прибираються з черги, межа ms 10^12 — every не «застигає» в точності double, справжній loopRunFor чекає кінця вікна, вкладений loopRun — помилка, задача, що впала, не лишається живою) |
| 3.11 | `lib/log.nx` — рівні, файл, текст чи JSON-рядки, свій годинник, захоплення для тестів | ✅ аудит ✅ (виправлено: ключі полів та ім'я логера не підробляють запис, JSON завжди валідний — керівні символи й NaN, колізії службових ключів, годинник екранується, перевірка bool-аргументів) |
| 3.12 | GUI крок 1: `surface*` у новому `nx` (nxhost-nx) без вікна — полотно, фігури, прозорість, clip, масштаб, події, PNG; вшиті Terminus і Noto (власний розбір і растеризація TrueType на мові). Вікно (X11, Win32), `surfaceDrawFrame`, буфер обміну — наступні кроки | ✅ піксель-у-піксель як C# (хеші всіх пікселів у 4 сценах, Linux і Windows/wine); попутно виправлено nxc: ELF більше 2 МБ — сегмент даних накривав кінець сталих і тихо псував рядки |
| 3.13 | GUI крок 2: вікно X11 у новому `nx` на Linux — `lib/sys/x11.nx` (свій клієнт протоколу: Unix-сокет, MIT-cookie, запити, без фонового потоку) і `nxhost-nx/hostx11.nx` (показ змінених рядків PutImage, клавіші з розкладкою, миша, колесо, resize, WM_DELETE_WINDOW) | ✅ звірено з C#-nx у Xvfb: пікселі вікна й вивід подій однакові; автотест `tests/nxhost/x11_check.sh` (Xvfb, у CI) |
| 3.14 | GUI крок 3: вікно Win32 у новому `nx` на Windows — `nxhost-nx/hostwin32.nx` (user32/gdi32 через `wincall`, без WinForms: кадр SetDIBitsToDevice, клавіші за VK як у C#, WM_CHAR із сурогатами, миша з SetCapture, колесо, WM_SIZE, WM_CLOSE). Віконна процедура — функція nx: у nxc додано трамплін `__nx_wndproc()` (Win64 → конвенція nx) | ✅ під wine у Xvfb зі справжнім введенням XTEST: пікселі вікна = полотно, події як у WinForms-бекенді C# (`tests/nxhost/win32_wine_check.sh`, локально); на справжній Windows — `win32_smoke.nx` у CI |
| 3.15 | GUI крок 4: сцена Nx IDE (`NX_STAGE_DIR`: кадр у frame.raw, події з input.txt), `surfaceDrawFrame` (кадр сцени, вписаний із пропорціями) — `nxhost-nx/hoststage.nx`; буфер обміну — `nxhost-nx/hostclip.nx` (Linux: wl-copy/xclip/xsel, Windows: user32 напряму; без них — буфер процесу) | ✅ звірено з C#-nx: події, frame.raw побайтово, пікселі drawFrame (з масштабом і clip), буфер обміну на Linux (xclip у Xvfb, без утиліт) і Windows (wine); автотест `tests/nxhost/stage_check.sh` (у CI) |
| 3.16 | `pty*` у новому `nx` (термінал Nx IDE) — `nxhost-nx/hostpty.nx`: Linux /dev/ptmx + `lib/sys/proc.nx` (нове поле `ptySlave`: setsid, slave — керівний термінал), Windows ConPTY; UTF-8 з U+FFFD як Decoder у C#. Без фонового читача: вивід береться в `ptyRead` (поки не читають, дитина чекає на повному буфері терміналу — у C# дочитував потік); перед `ptyKill` вивід дочитується | ✅ Linux звірено з C#-nx (`tests/nxhost/pty_check.sh`, у CI: розмір, tty, env, ESC, ввід, коди виходу, SIGHUP, Ctrl+C, помилки); Windows — `pty_win.nx` у CI на справжній Windows (під wine ConPTY не працює). Тести Nx IDE на новому `nx`: 19 з 21 (лишились налагоджувач NX_DEBUG і перевірка історії bash, яка падає й на C# у цьому середовищі) |
| 3.17 | Налагоджувач `NX_DEBUG=1` у новому `nx` (покроковий запуск Nx IDE) — `nyxvm-nx/debug.nx`: рукостискання, s/n/o/c/q, точки зупинки, локальні (назви змінних з `.nxb`) і глобальні, JSON як System.Text.Json (усе поза ASCII — `\uXXXX`). Перевірка лише на повільному шляху `vmSlice` (`vm.GUARD`) — звичайний запуск не сповільнюється | ✅ події збігаються з C#-nx байт у байт (`tests/nxhost/debug_check.sh`, 5 сценаріїв; у CI no-dotnet і windows; під wine теж). **Nx IDE повністю на новому `nx`: усі 20 наборів тестів зелені** (`NX=nx bash tests/run_all.sh` у NyxilumIDE) |
| 3.18 | ARM64 крок 1: асемблер AArch64 у nxc — `selfhost/asm_a64.nx` (`nxc --asm файл.s -o програма --elf --arch arm64`): синтаксис GNU as, ~150 мнемонік (цілі, логічні з бітовими масками, пам'ять усіх режимів, пари, атомарні, бар'єри, рухома кома, переходи/літерали, adrp + `:lo12:`), статичний ELF64 EM_AARCH64 (секції з межі 4 КБ, сегменти з вирівнюванням 64 КБ). Секції/мітки/дані — спільні з asm.nx. Підмножина (перелік того, чого нема, — у заголовку asm_a64.nx); поза нею — помилка, а не хибні біти | ✅ `tests/a64/asm_check.sh` (у CI linux): `.text` (224 інструкції) і `.data` (escape-и, вісімкові, заповнювачі) побайтово як у aarch64-linux-gnu-as; 124 хибні рядки (ширина й клас регістрів, sp/zr, діапазони, зайві операнди) відкидаються; три аудити з масовим порівнянням проти GNU (~110 тис. згенерованих рядків), знайдене виправлено й додано в тест; програма з власного ELF у qemu-aarch64 — вивід і код як у GNU as + ld |
| 3.19 | ARM64 крок 2: `nxc файл.nx -o програма --elf --arch arm64` — переклад x86-тексту кодогенератора в AArch64 (`selfhost/x86_a64.nx`): емульований стек x28 зі слотами по 8, call/ret як у x86, jcc з довгим переходом, атомарні через ldaxr/stlxr, `rep movsb/stosb`, x87 fmod (точний `__nx_fprem`), ділення на нуль — SIGFPE як у x86; syscall — рантайм `__nx_sys` (номери, *at-виклики, struct stat, прапорці open). `nx` для linux-arm64: `nxhost-nx/build.sh тека --elf-arm64` | ✅ `tests/a64/systems_check.sh` (CI linux): 29 системних тестів у qemu-aarch64 — вивід і код як .expected; nxc на ARM64 дає той самий .s, що x86-nxc, і збирає сам себе для ARM64 побайтово; div0. `nx` ARM64: run_all у qemu (CI) і compare — як x86 (окрім перевірки швидкості pbkdf2 під емуляцією) |
| 3.20 | ARM64 кроки 4–5: `nx` на справжньому ARM64 Linux і macOS. macOS — `nxc файл.nx -o прог --macho`: Mach-O arm64 (`selfhost/macho.nx`: PIE, rebase/bind через LC_DYLD_INFO_ONLY, ad-hoc підпис зі своїм SHA-256, стек 64 МБ), рантайм XNU у `x86_a64.nx` (сирі svc #0x80, переклад прапорців, struct stat/dirent/sockaddr, errno, SO_NOSIGPIPE; потоки — pthread_create, futex — __ulock), `atomicLoad` — `ldar` лише за міткою `# acquire`; `nxhost-nx/build.sh --elf-arm64 / --macho`; CI jobs `linux-arm64` і `macos-arm64` | ✅ на справжньому залізі CI: Linux ARM64 і macOS ARM64 — системні 29/29, nxc збирає сам себе, `nx` run_all 102/0, compare 98 однаково (лишились /proc-диск, pty, швидкість chacha20); x86/Windows вихід побайтово як до змін; аудит ✅ (0 блокерів, 3 важливі виправлено: SIGPIPE, перезапис підписаного файлу, стек) |
| 3.21 | Хвости ARM64, ч.1: відомості ОС на macOS без /proc — `lib/sys/macos.nx` (рантайм XNU пропускає номери syscall від 0x2000000 до XNU без перекладу: sysctl, kern.proc.all, proc_info, statfs64). `osProcessList` (чужі процеси без root відкидаються, як на Windows), `osMemory`, `osCpuCount` (hw.activecpu), `osDiskFree`, `osPlatform` (Darwin + kern.version повністю), `procKill` усього дерева; `osArchitecture` = Arm64 на ARM64 (як nxhost/os.c) | ✅ на справжньому macOS ARM64 у CI: `tests/a64/mac_os_check.nx` — 216 процесів, `yes` 134% ядра (перерахунок тіків mach через hw.tbfrequency), procKill прибирає онука, диск і пам'ять правдоподібні; run_all 103/0; Linux/Windows без змін (run_all 104/0, osfs_test однаково). Аудит ✅ (0 блокерів; виправлено: kern.version обрізався до 64 байтів, кеш збою hw.tbfrequency, префікс `__` для глобалів, межі CPU у тесті). Попутно: tls_cross повторює спробу на іншому порту, якщо вивід порожній (двічі падав у CI) |
| 3.22 | Хвости ARM64, ч.2: `pty*` на macOS — `/dev/ptmx` + TIOCPTYGRANT/UNLK/GNAME (slave `/dev/ttysNNN`), батько тримає slave до exec дитини (як forkpty), `ptyPoll` дочитує master (у XNU закриття slave чекає читача — інакше `ptyIsRunning` не бачив виходу); рантайм XNU перекладає ioctl TIOCSWINSZ і TIOCSCTTY, тож дитина в `proc.nx` і `ptyResize` спільні з Linux | ✅ на справжньому macOS ARM64 у CI: `test_pty` (розмір, cwd, ptyResize, Ctrl+C, код виходу, ptyKill) = еталон, compare 99 однаково; Linux без змін (pty_check як C#). Аудит ✅ (0 блокерів; виправлено: вихід дитини без читача, передчасний кінець до open slave, errno у помилці) |
| 3.23 | Хвости ARM64, ч.3: сигнали й монотонний годинник на macOS — рантайм XNU перекладає номери сигналів Linux → XNU у `kill` (posix = 1, як libc) і XNU → Linux у статусі `wait4` (SIGBUS, SIGUSR1/2, SIGCHLD, SIGSTOP/CONT/TSTP, SIGURG, SIGIO, SIGSYS); CLOCK_MONOTONIC — лічильник `cntvct_el0`/`cntfrq_el0` (як mach_absolute_time), а не настінний час; `mrs cntvct_el0/cntfrq_el0` в asm_a64. Не перекладаються біти масок сигналів і WCONTINUED (у бібліотеці не потрібні) | ✅ на справжньому macOS ARM64 у CI: `tests/a64/mac_sig.nx` (SIGUSR1 доходить до trap, код 138 у wait4, монотонний годинник від завантаження); нові інструкції рантайму = GNU as; Linux без змін. Аудит ✅ (0 блокерів; виправлено: posix у kill, WNOHANG, межа таблиці, час на trap у тесті); моя помилка в кодуванні `mrs` впіймана звіркою з GNU as і додана в enc.s |
| 3.24 | Хвости ARM64, ч.4: швидкість перекладу x86 → AArch64 (`selfhost/x86_a64.nx`). call/ret через `bl`/`blr` і `ldr x30` + `ret`, тож працює передбачення повернень процесора, а адреса повернення лишається на стеку x86. jcc на локальну мітку дає один `b.cond`; у функціях понад 20 000 рядків x86 лишається «b.!c; b», бо `b.cond` сягає лише ±1 МБ. Пара push/pop без бар'єрів між ними тримається в регістрах x22-x26 / d16-d20, а не на емульованому стеку (у bench 921 → 337 звертань). Замір — `tests/a64/bench_cmp.sh`: `tests/bench/static` на ARM64 поруч із C від місцевого компілятора | ✅ на справжньому залізі CI, мс (до → після). Linux ARM64: fib 91 → 70, решето 340 → 297, FNV 920 → 526, сортування 485 → 444, мандельброт 1226 → 1184. macOS ARM64: FNV 1235 → 693, fib 109 → 85, мандельброт 1716 → 1481. pbkdf2 600k на Linux ARM64: 4–6 с → 3 с, тож `test_chacha20` (< 5 с) знову не пропускається; на macOS — замір. Дробові досі ~3,7× від C: це стекова кодогенерація (Q2, розподіл регістрів). Аудит ✅ (0 блокерів; виправлено: `movsd` не в (%rsp) не є бар'єром, free, номер рядка в помилках, далекі jcc у гігантських функціях). Попутно: `csharp-reference` падав з 3.20 через мітку `# acquire`, але біжить лише вручну чи за розкладом; порівняння тепер без цього рядка |
| 3.25 | Релізи ARM64: `nx compile-native` з цілями linux-arm64 і macos-arm64; типова ціль — та, де працює nx. `tools/build_tools.sh --arm64 / --macho`: інструменти тим самим Linux-nxc. NyxilumNode `release-v2.yml`: linux-arm64 (ubuntu-24.04-arm) і osx-arm64, обидва з nx = nxhost-nx та інструментами з job tools (osx-x64 лишається на C nxhost); `install.sh --beta` знає Linux aarch64 | ✅ 05.12: CI зелений на справжніх ARM64 (Linux і macOS) — nx з інструментами, smoke архівів; суха збірка release-v2 (5 платформ) і аудит перед релізом; реліз v2.2.0-beta |
| 3.26 | GUI macOS (Cocoa): `lib/sys/objc.nx` (рантайм Objective-C через міст викликів C), `lib/sys/cocoa.nx` (NSWindow + NSImageView, кадр - CGImage, події опитуванням NSApp), `nxhost-nx/hostcocoa.nx` - `surface*` у nx показує справжнє вікно AppKit (тести mac_cocoa, mac_surface на macOS ARM64). Вхід Mach-O: C - на рідному стеку головного потоку, емульований x28 - власний mmap 64 МБ із захисною сторінкою (раніше x28 ріс крізь кадр start() dyld і затирав RuntimeLocks - nx падав у dlopen AppKit) | ✅ 05.12 |

Знайдено попутно (не з Етапу 3): `nx format` (і C#-еталон, і nxfmt) не екранував рядки назад —
`"\\"` ставав `"\"`, файл ламався. ✅ Виправлено (аудит ✅): рядки екрануються; запобіжник — результат
розбирається знову, і якщо дерево інше (форматер губить дужки, `0xFF`, виклики методів...) або у файлі є
коментарі, файл виводиться без змін із попередженням. Справжній форматер (зі збереженням коментарів і
дужок) — окремий крок; зараз на реальному коді `format` здебільшого нічого не змінює.

Правило бібліотек (30.11.2026): системні бібліотеки ОС — можна, якщо в ОС іншого шляху нема
(kernel32/user32/gdi32/ws2_32/crypt32, libSystem, рантайм Objective-C); сторонні — ні, особливо
старі (виняток — лише окремо за згодою С); свої — основний шлях.

## Наскрізне: швидкість і надійність (додано 29.11.2026)

Порядок (рішення С 29.11.2026): **пришвидшувати — лише фінальну мову**, після H1–H8, щоб не
оптимізувати код, який потім викинемо. Але **сітку безпеки будувати раніше**:
- Q3 (фазинг і диференційні тести) — **на початку H**: поки є кілька реалізацій (C#-VM, `nyxvm`,
  нативний `nxc`), розбіжність між ними одразу показує баг переносу. Інструменти перевіряють
  поведінку мови, а не реалізацію, тож після H ті самі тести ганяються по фінальній мові.
- Q1 мінімальний — **один замір до H** (базова лінія), щоб бачити, чи версія на Nyx не повільніша.
- Q2 і повний Q1 — **після H8**, на фінальній мові.

### Q1 — Набір бенчмарків
- Типові навантаження: цикли й арифметика, виклики функцій і рекурсія, рядки (склеювання,
  пошук), мапи, масиви, замикання, алокації (тиск на збирач), корутини.
- Три реалізації поруч: C#-VM, `nyxvm`, нативний `nxc`; для орієнтиру — ті самі задачі на
  Lua 5.4 і Python. Результати зберігаються, CI ловить регресії (повільніше на >10% — червоне).
- **Мінімальний Q1 зроблено (29.11.2026)**: `tests/bench/q1/` — 8 бенчмарків за категоріями
  вище, `run_bench.sh` (C#-VM і `nyxvm` на тому самому `.nxb`, нативно — де компілюється),
  базова лінія — `tests/bench/q1/baseline.txt`. Lua/Python і регресії в CI — у повному Q1.

### Q2 — Пошук вузьких місць
- Профілювання: `perf` для `nyxvm` і нативного коду, власний профайлер (E9) для скриптів,
  `dotnet-trace` для C#-VM.
- Кандидати, які перевірити першими: цикл диспетчеризації опкодів, доступ до змінних,
  накладні витрати виклику функції, хешування в мапах, склеювання рядків, частота алокацій.
- Кожне прискорення — з цифрами до/після в changelog і без зміни виводу тестів.
- **Кандидат (04.12.2026): розподіл регістрів у `nxc`.**
  - Замір `tests/bench/static/` (статичний Nx проти C/C++, README там): де межа — пам'ять, Nx на рівні gcc -O2 (0–20%); рекурсія — як -O0; дробова арифметика — у 7,8 раза повільніше.
  - Причина: кодогенератор — стекова машина (змінні в пам'яті, ліве значення операції через push/pop).
  - Ідея: тримати змінні й проміжні значення в регістрах, обчислювати вирази без стека.
  - ВИРІШЕНО (С, 04.12 увечері): робити після Етапу 3 (3.24 → Cocoa → LEARN), разом із проходом по вузьких місцях.
  - **Почато 05.12 (гілка q2-regs), `nxc -O`** (`nx compile-native` передає його завжди; без -O .s той самий, що в
    C#-еталона, до Етапу 4): дробовий правий операнд — змінна чи літерал — одразу в %xmm1; ліворуч змінна, праворуч
    вираз без викликів і присвоєнь — спершу правий, потім лівий із пам'яті. Без push/pop лівого.
    Peephole по тексту функції (лише -O): push/pop → mov, `mov $N,%rcx` + op → `op $N,%rax`, дробові пари
    push/pop між прямим кодом → %xmm8+ (не на Windows і ARM64: там d8-d15/xmm6-15 callee-saved; ARM і так
    тримає їх у d16+). Текст `asm()` не чіпається (маркери #nxasm{ }).
    Дробові локальні змінні — у %xmm8..15 у функціях без викликів (не Windows; функція компілюється з ними,
    знайшовся call — відкат і ще раз без них); пари push/pop беруть регістри вище за зайняті змінними.
    Мандельброт 1200: 1559 → ~335 мс (C -O2 на тій самій машині — 311). Тести: run_systems проганяє [0-9]*.nx і
    learn/*.nx ще раз з -O.
    **26.12:** ARM64 теж тримає дробові змінні в регістрах (xmm8-15 -> d21-d28). Цикли `p[I + j] = вираз` по
    `ptr<float64>` рахуються парами (`selfhost/vec.nx`, SSE2 / NEON), із перевіркою перекриття масивів під час роботи.
    Матриці 400x400: 91 -> 13 мс (gcc -O2 - 12). Суми, float32, цілі та масиви в полях структур - ще ні.
- **Гарячі цикли скрипта машинним кодом (26.12.2026, `nyxvm-nx/fast.nx`, `fastgen.nx`, `fastx86.nx`).** Без позначок у
  програмі (рішення С): перехід назад, що спрацював 400 разів, і функцію, викликану 100 разів, VM перекладає з байткоду
  в x86-64 і входить у цей код посеред циклу. Типи беруться з поточних значень і перевіряються на кожному вході; кожен
  запис змінної йде й у кадр VM, тож на будь-якій інструкції, якої код не вміє, він повертається у VM точно на неї.
  - Далі того ж дня: рядки (`s[i]`, порівняння), поля структур, `append`, методи (`o.m()`) і функції-значення; функції з
    побічними діями - вихід із будь-якої глибини складає кадри VM точно на тій інструкції (`fxLeave`). Склеювання, нові
    масиви й структури, мапи та інші вбудовані виконує та сама функція VM просто з циклу (`fxVmOp`). Не перекладаються
    функції з `try` і лямбдами, `sort`/`mapArr`, `print`, файли, корутини.
  - Замір `tests/bench/vm_bench.nx`: разом 293 -> 9 мс (масив 61 -> 4, рядок 23 -> менше 1, структури 60 -> 1). Програми з
    методами, «Життя», сортування - у 15-60 разів; де майже все - нові рядки й масиви, виграш малий.
  - Перший крок (лише числа): `while` і `for` на 1М обертів 58 і 46 мс -> 1 мс, fib(24) 10 мс -> менше 1.
    q1: loops 300 -> 29 мс, calls 60 -> 15; рядки, мапи, замикання, корутини і час старту - без змін.
  - **ARM64** (`nyxvm-nx/fasta64.nx`): та сама спільна частина й ті самі номери регістрів, інші лише кодування. Для цього в
    nxc є `isArm64()` (умова часу компіляції, як `isWindows()`) і `codeSync(адреса, довжина)` - щойно записаний код
    видимий процесору (на ARM кеш інструкцій окремий; на x86 - нічого не робить). `tests/systems/52_code_sync.nx`.
  - Вимкнено: пісочниця (`NX_SANDBOX=1`, `--sandbox`, C-господар без `NYX_ALLOW_ALL`), ліміти
    інструкцій і пам'яті, налагоджувач, профайлер, система без права на виконувану пам'ять.
  - `NX_FAST=0` - вимкнути, `2` - перекладати одразу (тести), `NX_FAST_STATS=1` - лічильники в stderr.
  - Перевірка: `tests/fuzz/fast/run.sh` (випадкові програми з кодом і без; сам вимагає, щоб код справді працював),
    `tests/test_fast_loops.nx`, `test_fast_objects.nx`, набори VM з `NX_FAST=2`. `NX_GC_STRESS=3` (лише nyxvm) - крок
    збирача після кожних кількох об'єктів разом із машинним кодом (з 1 і 2 він не вмикається).
- **Етап 4 (С, 04.12 увечері): C# і C більше не потрібні.** Роль еталона C#-реалізації, C nxhost і C nyxvm
  переходить на заморожені золоті виводи (як tests/golden для nxfmt/nxlint/nxcheck); CI, збірки й релізи без .NET
  і без C-коду (крім системних тестів, що навмисно лінкуються з C). Фізичне видалення тек src/, nxhost/, nyxvm/,
  compiler/ — лише після «так» С (видалення).
  - **4.1 (05.12, гілка etap4): job no-dotnet — без C.** На початку ховає nxhost/*.c, *.h, CMakeLists і nyxvm/src;
    nx = nxhost-nx, nyxvm = nyxvm-nx (обидва від nxc). Тести «C проти Nyx» (tests/nxhost/*_test.sh, regex_diff)
    без C беруть вивід C із золота tests/golden/cref/ (tests/nxhost/cref.sh; NX_NO_C=1), входи — з насінням;
    nyxvm-nx/run_equiv.sh — відбитки виводу C nyxvm (cref/nyxvm_equiv.txt). Оновити золото — з C:
    NX_GOLDEN_WRITE=1. Далі: 4.2 job linux (Postgres/MySQL, санітайзери — на nxhost-nx/nyxvm-nx; C-частини —
    за розкладом, як csharp-reference), 4.3 windows/macos, 4.4 реліз osx-x64 (єдиний nx на C).
  - **4.2 (05.12): job linux — без C** (nx = nxhost-nx, nyxvm = nyxvm-nx; живі Postgres/MySQL, GC-стрес nyxvm-nx,
    run_diff, C API тести на libnyxvm-nx проти золота cref/api, кубик у Xvfb на libnyxvm-nx). Старий job із C
    став c-reference (лише за розкладом і вручну): -Werror-збірки, ASan/TSan, libFuzzer, gc_stress C nyxvm і живе
    «C = Nyx» для всіх тестів із золотом cref (щоб золото не застаріло непомітно).
  - **4.3 (05.12): job windows — без C**: лише nx.exe на самій мові (nxhost-nx, PE від nxc): мовні тести проти
    золота C#, вікно Win32, ConPTY, відлагоджувач, підкоманди (check/ast/compile-native у розкладці релізу
    nx + lib/ + tools/). C nyxvm і nx-next на MSVC, C API, кубик — job c-reference-windows (за розкладом).
    C API на Windows без C поки нема: nxc не пише COFF-об'єкт (--obj лише ELF) — окрема задача.
    Job macos (Intel) збирає nx-next на C — це й є реліз osx-x64; рішення про нього — крок 4.4.
    Свідома втрата (аудит 05.12): на PR під Windows нема жодної VM — nyxvm-nx під PE не збирається, тож
    золото nyxvm на MSVC-математиці, C API, sandbox/reload/threads і кубик на Windows перевіряє лише
    c-reference-windows (понеділок і вручну; якщо no-dotnet того дня впаде, він пропуститься — needs).
  - **Золото cref не залежить від машини й дня (05.12, після перших прогонів CI):** у раннера /tmp — ext4
    (порядок readdir за хешем ФС), у ноута — tmpfs. listDir у osfs_test сортується; zip_test і sandbox_test
    працюють на /dev/shm (zip_test без неї падає явно); розмір тек не порівнюється. timecrypto: parseDate
    без дати/року бере поточний день — tests/nxhost/normdate.py пише «сьогодні HH:MM:SS» (лише для входу з
    самого часу) і «поточний рік-MM-DD». Лишилось: osfs `arch => X64` (на ARM osfs_test не ганяється),
    без C не перевіряється поведінка без TZ (/etc/localtime). Разом із цим — TLS: сервери без X25519
    (MySQL 8.4) через HelloRetryRequest -> secp256r1 і порожній Certificate на CertificateRequest.
  - **4.4 (10.12, гілка krok-4.4): macOS на Intel без C** (рішення С: варіант 2 — не прибирати osx-x64, а навчити nxc).
    `nxc файл.nx -o прог --macho --arch x64` — Mach-O x86-64 (`selfhost/x86_mac.nx` + той самий `macho.nx`). Не новий
    бекенд: x86-текст кодогенератора лишається, переписуються три місця — `syscall` → `call __nx_sys` (рантайм XNU на
    x86, договір той самий, що в ARM-рантаймі; таблиці спільні — `xMacTables`), `mov %fs:0` → TSD потоку через `%gs`
    (ключ із `pthread_key_create`; база `%fs` у macOS програмам недоступна), `_start` → вхід dyld і розкладка Linux на
    стеку. Потоки — `pthread_create`, вікна Cocoa — виклик C за SysV із того самого блоку (`objc.nx`: NSRect у стек —
    `ocSendR`, у відповіді — `objc_msgSend_stret`, `ocSendRect`). nx: `nxhost-nx/build.sh --macho-x64`, інструменти —
    `tools/build_tools.sh --macho-x64`, `nx compile-native --target macos-x64` (типова на Intel-Маку). CI: job
    `macos-x64` (macos-15-intel, `tests/x64mac/`). Перевірено на справжньому Intel-Маку (CI
    зелений 10.12), злито в main. Job `macos` на C став `c-reference-macos` (лише за розкладом); реліз osx-x64 —
    з nxhost-nx (NyxilumNode release-v2.yml).
- **Етап 5 (С, 10.12): у мові — усе для Обрію**, потім сесія Обрію переписує його на nx (сервер → ПК → телефон;
  Electron/Tauri і PHP/Node відпадають). Рішення й поправки С — `.arch/decisions.txt` 10.12: без nginx (свій TLS
  сервера), web push і SMTP — загальні бібліотеки, формат крипти — байт-у-байт як `obriy/public/crypto-utils.js`.
  Прохід «вузькі місця, гонки, вразливості» іде всередині етапу: сервер Обрію — перше справжнє навантаження.
  - **5.1 Крипта** (lib/sys + функції господаря nx): SHA-256/HMAC/HKDF, AES-GCM, ECDH P-256 (ключі, спільний секрет),
    ECDSA P-256 підпис (зараз лише перевірка), Argon2id (m=64 МіБ, t=3), PBKDF2; формати ключів WebCrypto
    (raw/spki/pkcs8/jwk — які вживає crypto-utils.js). Вектори: RFC/NIST + згенеровані самим crypto-utils.js.
    Сталий час, свій код за специфікацією.
    Зроблено 10.12 (гілка krok-5.1): `sys/ecdsa` — множення точки за сталий час (повні формули RCB 2016), `ecdsaSign`
    (RFC 6979), `ecdsaVerifyRaw`; `sys/blake2b`, `sys/argon2` (d/i/id); функції господаря `crypto*` і `lib/webcrypto.nx`
    (pkcs8/spki/jwk/raw). Тести: `ec_sign_cross.sh`, `argon2_cross.sh` (OpenSSL), `tests/nxhost/webcrypto_test.sh`
    (справжній WebCrypto з Node, в обидва боки). Лишилось: AES-GCM 0,6 с/МБ (файли Обрію до 10 МБ → ~6 с) — потрібні
    апаратні AES-NI + PCLMULQDQ (x86) і AESE/PMULL (ARM), вони й сталі в часі; Argon2id 1,0 с проти 0,14 с OpenSSL;
    байти в скриптах — масиви чисел (10 МБ = 10 млн значень) — тип байтів для великих даних.
  - **5.2 Сервер** ✅ (10.12; аудит — 2 аудитори, 16 справжніх знахідок виправлено, див. коміт): новий `httpServe` (`nxhost-nx/hostserve.nx`, `lib/serve.nx`) — HTTP і
    WebSocket в ОДНОМУ циклі подій (рішення в `.arch/decisions.txt`: стан Обрію спільний — глобальні замість копій
    між VM). Обробники request/wsOpen/wsMessage/wsClose/tick; `req.ip`, `req.bytes` (octet-stream), відповідь з
    `bytes` і `headers` (CRLF-ін'єкції відкидаються); межі: тіло 10 МБ (413 одразу за Content-Length), WS 256 КБ
    (1009), з'єднань 1024 / 64 на IP, заголовки 30 с від першого байта (slowloris), простій 120 с; запис не блокує —
    неблокувальні сокети, черга відправки (16 МБ, далі розрив), SO_SNDBUF 256 КБ; `rateHit` для лімітів спроб;
    `sys/ws` `oneFrame` + `wsFrameReady` (половина кадру не блокує інших). Старий `httpServer` теж отримав межу тіла
    (`NX_HTTP_MAX_BODY`, 10 МБ — до того не було жодної), тайм-аути з'єднань і запис із межею 10 с.
    Тести: `tests/serve/serve_test.py` (56 перевірок; Linux, ARM64, Windows і обидва Маки в CI), `load_test.py` — 2000 WS, 100 000 повідомлень за 1,1 с
    (~90 000/с, p99 87 мс), ~39 КБ на з'єднання; 25 раундів підключень — пам'ять на плато.
    Лишилось: TLS у httpServe (5.4); chunked-тіло розбирається заново на кожну порцію (O(n²) для великих chunked);
    тести serve — лише Linux CI (на Windows/macOS — під час 5.4).
  - **5.3 NyxilumDb для живих даних** ✅ (10.12; аудит — 2 аудитори, справжніх знахідок 8 + 2 з повторного аудиту, виправлено всі, крім одного обмеження (див. lib/sys/db.nx); dbBackup у lib/db.nx, fsync теки при компакції, fsync-помилка = помилка dbSet, недописаний кадр зрізається; tests/db/power_test.py — 17 перевірок, Linux і ARM64; бекап у ту саму теку — і Windows/wine): бекап на ходу (знімок без зупинки), тест обриву живлення посеред запису
    журналу (обрізаний/зіпсований хвіст → база відкривається з останнім цілим записом).
  - **5.4 Свій TLS 1.3 сервера + ACME** ✅ (10.12; TLS — lib/sys/tlss.nx + опції httpServe tlsCert/tlsKey/tlsHandshakesPerIp; lib/acme.nx проти Pebble у CI, tests/acme 13 перевірок; аудит ACME — 8 знахідок, суттєві виправлено) (сертифікат Let's Encrypt: JWS ES256 з 5.1). На живі дані — лише після
    незалежного аудиту (2 аудитори, фокус безпека).
    Проєкт (10.12): (1) `lib/sys/tlss.nx` — сервер TLS 1.3 без вводу-виводу всередині (на вхід байти з сокета,
    на вихід — байти в сокет і відкритий текст): так він стає в цикл подій httpServe без потоків. Набори — ті самі,
    що в клієнті (AES-128/256-GCM, ChaCha20); групи — X25519MLKEM768 (типово), X25519, secp256r1, HelloRetryRequest,
    якщо підходящої key_share нема; ключ сервера — ECDSA P-256 або Ed25519 (RSA-підпису в мові нема — помилка
    при завантаженні); SNI — вибір сертифіката; ALPN http/1.1. Без відновлення сесій, 0-RTT і сертифікатів
    клієнта (свідомо). Межі: розмір ClientHello, кількість записів до кінця рукостискання, тайм-аут — як у httpServe.
    (2) `httpServe`: опції `tlsCert`/`tlsKey` (PEM) або мапа сертифікатів за іменем, перечитування файлів без
    зупинки (після оновлення сертифіката). (3) `lib/acme.nx`: ACME RFC 8555 — акаунт (ES256), замовлення,
    HTTP-01 через той самий httpServe на 80-му, CSR P-256, поновлення за 30 днів до кінця. (4) Тести: клієнти
    OpenSSL s_client / Python ssl / curl проти нашого сервера (усі набори й групи), наш клієнт проти нашого
    сервера, зловмисний клієнт (зіпсовані й обрізані повідомлення, повтори, понад межі), ACME — проти Pebble
    (тестовий сервер Let's Encrypt) у CI. (5) Аудит — 2 аудитори, фокус безпека.
  - **5.5 Загальні бібліотеки** ✅ (10.12; lib/smtp.nx, lib/webpush.nx, tests/mailpush 22; 2 аудити — справжні знахідки виправлено, зокрема CRLF у заголовках httpFetch і STARTTLS-ін'єкція): SMTP-клієнт (STARTTLS, AUTH), web push (VAPID = ES256 JWT, шифрування aes128gcm —
    RFC 8291/8188).
  - **5.6 Елементи інтерфейсу для ПК** поверх surface*: список, прокрутка, багаторядкове поле вводу (кирилиця,
    виділення, буфер обміну), картинки, трей і системні сповіщення (X11/Win32/Cocoa). Ті самі елементи — потім для
    браузера Засліну (легка нативна програма, не Electron).
    Зроблено 10–11.12: lib/ui.nx (негайний стиль: мітка, кнопка, поле, багаторядкове поле з виділенням і буфером
    обміну, список лише з видимими рядками; tests/ui 28), картинки lib/sys/image.nx (PNG усіх типів і Adam7, базовий
    JPEG з EXIF-орієнтацією; imageDecode/imageResize/surfaceImage; tests/image 36, фазинг аудиторами — 2 діри JPEG
    виправлено), системні сповіщення lib/notify.nx (Linux, власний клієнт D-Bus; tests/notify 7). Для Обрію ще:
    cryptoPbkdf2/pbkdf2, nowMs, wsId, bytea двійково в postgres.nx.
    12.12 (гілка krok-5.6-tray): трей - lib/tray.nx: Linux - StatusNotifierItem + меню dbusmenu на власному D-Bus
    lib/dbus.nx (клієнт і свої об'єкти; notify тепер на ньому), Windows - Shell_NotifyIconW (nxhost-nx/hosttray.nx:
    значок з картинки, меню з підменю, TaskbarCreated); сповіщення на Windows - повідомлення біля значка (Win10+ -
    сповіщення); tcpReadable(conn, ms) - цикли подій без потоків. Перевірка: tests/tray (Linux - фальшива панель на
    приватній шині, 40; Windows - win_tray_check.sh під wine і в CI). Прогресивний JPEG (ITU T.81 G: DC/AC, уточнення,
    EOB-серії, межа роботи проти DoS) - піксель у піксель як базовий з тими самими коефіцієнтами.
    Лишилось: трей і сповіщення на macOS (потрібен трамплін nxc для методів Objective-C - target/action меню
    NSStatusItem; без нього кліків не отримати); часткове декодування обрізаних JPEG.
  - Коли все готово — сказати сесії «План Обрій по черзі».
  - **5.7 Ціль Android** (для застосунку «Карта друзів», ~/Projects/karta-druziv; С 10.12: «перед Обрієм»): nxc
    видає ARM64 `.so` для Android (bionic: без статичного TLS через fs/tpidr, системні виклики Linux ARM64 ті самі),
    міст JNI (виклик nx з Kotlin і назад), збірка APK без Gradle-магії; перевірка — емулятор AVD без вікна + телефон С.
    Зроблено 11.12 (гілка krok-5.7): `nxc --so` — ELF ET_DYN AArch64 (bionic: заголовки секцій, DT_HASH, лише
    R_AARCH64_RELATIVE, без TEXTREL, сегменти по 16 КБ), вхід `nx_main(argc, argv, envp)` на потоці викликача (TLS
    у x27, свій стек x28, exit головного потоку nx — повернення коду, дитина fork не повертається в код господаря);
    `libnx.so` — уся мова; `--jni пакет/Клас` — `static native int run(String[])`; APK без Gradle (javac, d8, aapt2,
    zipalign -P 16, apksigner). Емулятор Android 35 (переклад ARM64): tests/android/so_test.sh 70 OK, apk_test OK.
    Аудит — 2 аудитори. 12.12 (гілка krok-5.7-java): виклик Java з nx — `javaCall(клас|null, метод, рядок)` ->
    рядок або null (+ `javaLastError()`), метод `static String метод(String)`; null - клас моста. Рантайм .so: syscall
    1000 - виклик функції C за AAPCS64 (той самий блок, що на macOS ARM64), 1002 - JNIEnv і клас поточного run
    (захоплюються атомарно: вкладений чи паралельний run одразу -16, щоб nx не отримав JNIEnv чужого потоку).
    lib/sys/jni.nx кличе таблицю JNIEnv напряму, рядки - UTF-16 (NewString/GetStringRegion: U+0000 і емодзі точно),
    винятки Java - текст toString у javaLastError. Лише головний потік nx. Перевірка - tests/android/apk_test.sh.
    Лишилось: телефон С (справжній ARM64), сервіс у фоні.
- **Після швидкості (С, 04.12): прохід по вузьких місцях, гонках умов і вразливостях** — рантайм і потоки, nxhost-nx, lib/sys, nyxvm; кожна знахідка — виправлення + тест.
  - **Сітка проти гонок (11.12, гілка q-races; С: «спершу перевірити на гонки, потім пришвидшувати»).** TSan бачить лише
    старий C-код, а nxhost-nx/nyxvm-nx збирає nxc - тому свої стрес-тести: `tests/nxhost/race_stress.sh` (spawn,
    канали з тайм-аутами, спільний workerJoin, вкладений spawn, ПЕРШИЙ виклик лінивих таблиць lib/sys з 24 воркерів;
    свіжий процес на кожен прогін, у CI 20 прогонів) і `tests/systems/37_threads_stress.nx` (статичний режим: черга на
    Mutex+Cond, 400 потоків, перший виклик sha3/ML-KEM/CRC/regex з 8 потоків, alloc/realloc). Знайдено й виправлено:
    подвійна перевірка лінивих таблиць (regex, CRC, sha3, ML-KEM, ML-DSA, пояс zip, hosts, HRR у TLS) і таблиці JPEG та
    10^n у JSON без атомарних читання/запису - на ARM64 (Android, macOS) інше ядро могло побачити вказівник раніше за
    вміст; id WebSocket - неатомарний лічильник; переклад x86->ARM64 не вмів атомарних xchgb/xchgw (atomicStore на
    bool/int8/int16 не збирався для ARM64) - тепер ldaxrb/stlxrb, ldaxrh/stlxrh.

### Q3 — Пошук багів
- **Фазинг** лексера, парсера, компілятора й VM (libFuzzer/AFL): випадкові байти й
  програми не мають валити процес — лише чесна помилка.
- **Диференційне тестування**: генератор випадкових коректних програм; кожну запускаємо на
  C#-VM, `nyxvm` і нативному `nxc` — вивід мусить збігатися. Розбіжність = баг.
- **Гонки**: ThreadSanitizer для потоків і атоміків (статичний режим, ConcurrencyModule),
  стрес-тести паралельного коду.
- **Санітайзери** ASan/UBSan на всіх тестах `nyxvm` (вже в CI) — розширити на нативний код.
- Відомі баги C#-VM з Фази A2 (друк масивів/мап, `contains(масив)`, break/continue з try) —
  закрити.
- **Зроблено (29.11.2026)**, тека `tests/fuzz/`:
  - `run_fuzz.sh` — libFuzzer + ASan/UBSan, дві цілі: байти `.nxb` → `nyxvm`, текст `.nx` →
    вшитий компілятор → `nyxvm` (пісочниця з лімітами). Знайдено й виправлено 5 вад
    `nyxvm` на зіпсованому `.nxb` (гігантські алокації за номером слота / кількістю аргументів,
    адреса поза кодом, ім'я методу не рядок, double→int поза межами); знахідки —
    регресійний корпус `regress/`. У CI — 60 с на ціль.
  - `gen_program.py` + `run_diff.sh` — випадкові коректні програми, 4 шляхи (C#-VM з `.nx`
    і `.nxb`, `nyxvm` з `.nxb` і з `.nx` вшитим компілятором), вивід і код виходу побайтово.
    У CI — 150 програм. Нативний `nxc` поки не в порівнянні: його діалект не має мап,
    замикань, структур із методами — додати, коли H2/H3 розширять.
  - Гонки: `stress_concurrency` падав через OSR у .NET (не гонка в нашому коді) — виправлено,
    у CI 20 запусків поспіль. ThreadSanitizer для `nyxvm` не потрібен, поки він однопотоковий.
