# nxhost — `nx-next`, nx на nyxvm

`nx-next` запускає скрипти NyxilumLang на **nyxvm** (VM на чистому C11, тека
`../nyxvm/`) замість C#-VM — без .NET. Це крок H3.1 з
[SELFHOST_ROADMAP.md](../SELFHOST_ROADMAP.md). Окремий бінарник поруч із
C#-`nx`: типовою `nx` лишається C#-версія, доки не вирішено інакше.

`nxhost/` — програма-господар: вона дає скриптам через C API nyxvm
(`nyx_register`) вбудовані функції, яких немає в ядрі (файли й теки, ОС,
час, процеси, криптовипадковість, regex). Ядро nyxvm лишається чистим C11
без ОС; системні виклики (POSIX на Linux, Win32 на Windows) — лише тут.

## Запуск

```
nx-next файл.nx [аргументи]      # як nx файл.nx [аргументи]
nx-next файл.nxb [аргументи]     # байткод (впізнається за сигнатурою NXB\0)
nx-next run файл [аргументи]     # те саме
nx-next build --bytecode файл.nx [-o файл.nxb]
```

Як у C#-`nx` (`Nx.cs`, `RunFile`): вивід програми — у stdout; необроблена
помилка, помилка розбору чи компіляції — `Runtime Error: ...` і код 1;
`exit(n)` — код n; нема файлу — `Error: Cannot find file '...'` і код 1.
`import` — як у C#: відносно файлу (і `../`), абсолютні шляхи, `nx_modules/`
з підйомом до кореня диска, `NX_PATH`, стандартна бібліотека з теки `lib/`
поруч із `nx-next` (збірка копіює туди `../lib/*.nx`; якщо теки нема —
вшита в nyxvm частина: bytes, collections, crypto, datetime, strings,
testing, url, vec). Байти `.nxb` від `nx-next build` — ті самі, що від
C#-`nx build --bytecode`. Дозволено все: це інструмент, а не пісочниця
для модів. `NX_GC_MAX_OBJECTS` — як у `nx`.

## Збірка

Потрібні CMake і компілятор C11 (GCC, Clang або MSVC).

```
cmake -S nxhost -B nxhost/build -DCMAKE_BUILD_TYPE=Release
cmake --build nxhost/build --config Release
# бінарник: nxhost/build/nx-next (MSVC: nxhost/build/Release/nx-next.exe)
```

Господар бачить лише C API `../nyxvm/include/nyxvm.h` (рядки - `nyx_string_n`,
`nyx_string_utf16`, `nyx_string_chars`; буфер print - `nyx_flush`), тож VM можна підмінити
на nyxvm на Nyx (H6, `../nyxvm-nx/`):

```
bash nyxvm-nx/build_lib.sh /tmp/nxlib            # /tmp/nxlib/libnyxvm-nx.a
cmake -S nxhost -B nxhost/build-nx -DCMAKE_BUILD_TYPE=Release -DNYXVM_NX_LIB=/tmp/nxlib/libnyxvm-nx.a
cmake --build nxhost/build-nx
```

`bash nyxvm-nx/nxhost_test.sh` збирає обидва й звіряє їх на тестах нижче (і крос-тестах
БД/zip/мережі з C#).

Порівняння з C#-`nx` на тестах мови (набір `tests/run_all.sh`):

```
NX_EXE=src/NyxilumLang/bin/Release/net10.0/Nx NX_NEXT=nxhost/build/nx-next bash nxhost/run_compare.sh
```

Підсумок — «однаково N, різне M, не підтримано K». Обидва в CI: Linux
(GCC, попередження = помилка, повний `run_compare.sh`) і Windows (MSVC,
вибрані тести).

## Що підтримано

Усе ядро nyxvm (мова, рядки, масиви, мапи, математика, JSON, `readFile`/
`writeFile`/`appendFile`/`readLines`/`fileExists`/`deleteFile`, `readLine`,
корутини, `exit`) і вбудовані функції господаря — з тими самими іменами,
аргументами, результатами й текстами помилок, що в C#:

| Група | Функції | Файл |
|---|---|---|
| Файли й теки | `makeDir`, `dirExists`, `deleteDir`, `listDir`, `movePath`, `copyFile`, `fileModified` | `fs.c` |
| ОС і середовище | `osPlatform`, `osArchitecture`, `osMemory`, `osCpuCount`, `osEnv`, `osCwd`, `osDiskFree`, `osProcessList`, `nxPath`, `scriptArgs`, `scriptDir`, `stdinEnded` | `os.c` |
| Час і дати | `now`, `today`, `timestamp`, `timeMs`, `sleep`, `formatDate`, `parseDate` (рядки формату .NET, InvariantCulture, місцевий часовий пояс) | `time.c` |
| Процеси | `procRun`, `procStart` (опції `cwd`, `env`, `interactive`, `rawArgs`), `procWait`, `procIsRunning`, `procKill` (з усім деревом), `procPid`, `procExitCode`, `procOutput`, `procErrorOutput`, `procWrite`, `procCloseInput` | `proc.c` |
| Криптографія | `secureRandomBytes` (генератор ОС), `pbkdf2Native` (PBKDF2-HMAC-SHA256) | `crypto.c` |
| Regex | `regexTest`, `regexMatch`, `regexFindAll`, `regexReplace` (сумісно з .NET) | `regex.c` |
| БД NyxilumDb | `dbOpen`, `dbClose`, `dbSet`, `dbGet`, `dbHas`, `dbDelete`, `dbKeys`, `dbCount`, `dbCheckpoint` — формат файлів той самий, що в C# (журнал і знімок, відновлення після збою); хендл можна передати в `spawn` | `db.c` |
| Архіви zip | `zipCreate`, `zipEntries`, `zipExtract`, `zipExtractEntry` — власні deflate/inflate (+ Deflate64), ZIP64, захист від zip-slip; архіви сумісні з C# в обидва боки, стиснені байти інші (свій компресор) | `zip.c`, `deflate.c` |
| Архіви tar, tar.gz | `tarExtract`, `tarEntries` — потоково (gzip за `1f 8b`, власний inflate), ustar/GNU/pax, захист від виходу за теку (`..`, абсолютні шляхи, посилання назовні, запис крізь посилання), ліміти розпакованого й записів; поведінка й тексти помилок ті самі, що в C# (`TarExtractor.cs`) і `lib/sys/tar.nx` | `tar.c`, `deflate.c` |
| Мережа | `tcpConnect`, `tcpSend`, `tcpReceive`, `tcpStartTls`, `tcpClose`, `httpGet`, `httpPost`, `httpRequest`, `urlStatus`, `httpServer`, `wsConnect`, `wsSend`, `wsReceive`, `wsClose` — тексти помилок як у .NET; TLS — **тимчасово** через системний OpenSSL (Linux, завантажується під час роботи, `libssl.so.3`/`1.1`) і SChannel (Windows); буде замінено своїм TLS на Nyx після H4.3 (SELFHOST_ROADMAP), див. нижче; отже працюють `lib/postgres.nx`, `lib/mysql.nx`, `lib/telegram.nx`, `lib/discord.nx`, `lib/http_client.nx` | `net.c`, `net_tls.c`, `net_http.c`, `net_ws.c` |
| Паралельність | `spawn`, `workerJoin`, `newChannel`, `channelSend`, `channelReceive` (воркер — нова VM у своєму потоці; функція, аргументи й глобальні копіюються, як у C#) | `concurrency.c` |

TLS через OpenSSL/SChannel — перехідний крок, а не остаточне рішення: мова
не має залежати від чужих бібліотек. Після H4.3 `nx-next` перейде на свій TLS 1.3
на Nyx, код OpenSSL/SChannel буде видалено, а CI перевірятиме, що завантаження
libssl ніде не лишилось.

Відмінності мережі від C#: неповний ланцюжок сертифіката — помилка
  `PartialChain` (.NET докачує проміжний); проксі `HTTP(S)_PROXY`, IDN-хости,
  HTTP/2 і конвеєрні запити до сервера не підтримано; на Windows SChannel —
  до TLS 1.2; `POST` без `Content-Length` — відповідь 411 (C#-nx тут падає).

Відмінності паралельності від C#: корутину чи
  об'єкт господаря (напр. хендл процесу) передати в інший потік не можна —
  помилка; `print`/`typeOf` хендлів воркера й каналу — інше ім'я типу; `exit(n)`
  у воркері завершує весь процес.

## Ще не підтримано

Виклик такої функції — помилка `Функція 'X' недоступна в nyxvm (її має
надати програма-господар)`, а не тиха розбіжність.

- **Псевдотермінал**: `ptyStart`, `ptyRead`, `ptyWrite`, `ptyResize`,
  `ptyIsRunning`, `ptyExitCode`, `ptyKill`.
- **GUI і графіка**: `gui*`, полотно `surface*`, `rgb`, `rgba`, `textWidth`,
  `textHeight`, `clipboardGet`/`clipboardSet`, 2D/3D-канвас (`createCanvas`
  тощо).
- **Сповіщення**: `notify`.
- **Пісочниця C#-`nx`** (`NX_SANDBOX=1`) — у `nx-next` дозволено все.
- **Підкоманди `nx`**, крім запуску й `build --bytecode`: REPL, `format`,
  `lint`, `check`, `ast`, `install`/`uninstall`/`update`, `ide`,
  `compile-native`, `update-self`; кеш байткоду (`nx-next` щоразу
  компілює заново — швидко, бо компілятор вшитий).

Відомі дрібні відмінності від C#: друк і `typeOf` хендла процесу
(`print(procStart(...))`) показують не .NET-ім'я типу; `osMemory` — робочий
набір самого `nx-next` (у кілька разів менший, ніж у .NET-процесу).
