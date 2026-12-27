
# NyxilumLang: User Guide

*[Українською](GUIDE.uk.md)*

NyxilumLang is a powerful yet simple programming language, built for learning and rapid development.

## Basic Syntax

### Variables
Use `var` to declare variables.
```nx
var x = 10
var name = "Nyxilum"
var isCool = true
var nothing = null       // isNull(nothing) -> true
```

### Strings and Interpolation
Concatenation with `+` works with any type — numbers/bools/null are
automatically converted to a string:
```nx
var age = 20
print("I am " + age + " years old")   // I am 20 years old
```

For more complex strings, interpolation `${expr}` is more convenient —
inside can be any NyxilumLang expression (variable, arithmetic, function call):
```nx
var name = "Anna"
var age = 20
print("Hello, ${name}! You are ${age} ${age + 1 - 1} years old.")
print("Doubled: ${age * 2}")
```
This isn't a separate runtime feature — the compiler expands `"a${b}c"`
into plain `"a" + b + "c"` at the lexer stage, so it works anywhere `+`
does, with no restrictions.

To keep `${` from being treated as the start of an interpolation and leave
it as plain text — escape the dollar sign: `\${`.
```nx
print("Price: \${not interpolation}")   // Price: ${not interpolation}
```

Strings compare with `<`, `>`, `<=`, `>=` by Unicode code point
(byte-wise in UTF-8, like `strcmp`): uppercase Latin before lowercase,
Latin before Cyrillic, `"10" < "9"`. A string against a number compares
as numbers (`"5" < 10`).
```nx
print("apple" < "banana")   // True
```

### Functions
Functions are declared using `func`. The entry point is the `main` function.
```nx
func add(a, b) {
    return a + b
}

func main() {
    var result = add(5, 10)
    print("Result: " + result)
}
```

A `func` can also be declared inside another function — visible only
within that "parent" (lexically, as in most languages): the same name in
different "parents" doesn't conflict, each calls its own. This is not a
closure — the nested function can't see the parent's local variables;
capturing the environment requires an anonymous lambda (`var f = func()
{...}`, section below).

```nx
func outer() {
    func inner(x) {
        return x * 2
    }
    return inner(21)
}
print(outer()) // 42
```

A call must pass exactly as many arguments as there are parameters. For a call by name the compiler checks it
("Функція 'add' чекає 2 арг., а передано 1"); for a lambda, a method or a function value the call itself does, at run
time. One exception: a function value with no parameters at all may be given arguments, it simply doesn't see them, so
a handler that doesn't need the event is just `func() { ... }`.

A variable or parameter is closer than a function of the same name: `f(x)` inside `func apply(f, x)` calls the
parameter `f` even if the program has its own `func f`.

The value of `return` must be on the same line: `return` followed by an expression on the next line is a
bare `return`, and the code below it no longer runs (Anylint flags it as dead code).

### Control Flow
```nx
if (x > 0) {
    print("Positive")
} else {
    print("Negative or zero")
}

for i in 0..5 {
    print(i)
}

for item in [10, 20, 30] {
    print(item)     // iterates over array elements (no manual index needed)
}

while (x > 0) {
    print(x)
    x = x - 1
}
```

The bounds of `for i in from..to` are computed once, before the first step: if `to` is `len(a)` and the body adds or
removes elements, the number of steps doesn't change. When the bound has to move, use `while i < len(a)`.

`a[i] += x` (and `-=`, `*=`, `/=`, `++`, `--`) computes its target once: `a[next()] += 1` calls `next` once.

An index can follow a literal directly: `"0123456789abcdef"[n % 16]`, `["no", "yes"][i]` - no space before the bracket. After a space or a line break it's the next value instead: commas in lists are optional, so `[[1, 2] [3, 4]]` is two arrays, while `[[1, 2][1]]` is one number. The same holds further along such a chain: `["ab"[0] [1]]` is two values. When it starts with a name, a call or `(...)`, the space doesn't matter: `[x [1]]` is `[x[1]]`.

A `0x...` number holds up to 64 bits (16 significant digits); a longer one is an error.

### Structs and Methods
```nx
struct Point {
    x: i32
    y: i32
}

func Point.move(dx, dy) {
    self.x = self.x + dx
    self.y = self.y + dy
}

func main() {
    var p = Point { x: 10, y: 20 }
    p.move(5, 5)
    print(p.x) // 15
}
```

Struct fields must have a type (`x: i32`, not just `x`), a method is
`func Struct.method(...)` declared separately from the `struct` block,
and access to the current instance is `self`, not `this`.

### Operator Overloading
A struct can define its own `+ - * / %`, unary `-` and `== !=` as methods named `operator<sign>`:

```nx
struct Money {
    cents: f64
}
func Money.operator+(o) { return Money { cents: self.cents + o.cents } }
func Money.operator*(k) { return Money { cents: self.cents * k } }
func Money.operator-() { return Money { cents: -self.cents } }   // unary minus - no parameters
func Money.operator==(o) { return structName(o) == "Money" && self.cents == o.cents }
func Money.operator!=(o) { return !(self == o) }

func main() {
    var price = Money { cents: 250 }
    print((price * 3 + price).cents)   // 1000
}
```

- The method is called when the **left** operand is a struct: `v * 2` works, `2 * v` is an error with a hint (swapping operands would change the result of `-` and `/`).
- A binary operator takes exactly 1 parameter; the right operand can be anything - check it yourself (`isNumber(o)`, `structName(o)`).
- Without `operator==` structs still compare by reference; `== null` / `!= null` never calls the method.
- Operators are inherited (`extends`) like any other method. `structName(v)` returns the value's struct name or `null`.
- A method call on a parenthesized expression works too: `(a + b).length()`.
- Native backends (`compile-native`) don't support overloading yet - VM only (`nx`, `nyxvm`).

### Inheritance (extends, super)
```nx
struct Animal {
    name: string

    func speak() {
        print(self.name + " makes some kind of sound.")
    }

    // self.speak() here will find the most DERIVED override —
    // polymorphism: dispatch always follows self's ACTUAL type,
    // not wherever the calling method happens to be declared.
    func introduce() {
        print("This is " + self.name + ".")
        self.speak()
    }
}

struct Dog extends Animal {
    func speak() {
        super.speak()          // call the parent implementation
        print(self.name + " barks: Woof!")
    }
}

func main() {
    var dog = Dog { name: "Rex" }
    dog.introduce()
    // This is Rex.
    // Rex makes some kind of sound.
    // Rex barks: Woof!
}
```

`extends Parent` gives a struct access to all of the ancestor's methods
(and its ancestors' ancestors — the chain is unlimited) that it doesn't
override itself. An overridden method fully replaces the parent's for
instances of the child struct; `super.method(...)` inside an override
calls SPECIFICALLY the parent implementation, bypassing the override
(otherwise you'd get infinite recursion).

What's deliberately NOT there (to avoid bloating the language): access
modifiers (`private`/`public` — all fields and methods are public),
multiple inheritance, abstract structs/interfaces. Ancestor and descendant
fields are just keys in the same dictionary — there's no separate
declaration of "inherited fields": `Dog { name: "Rex" }` already gets
everything both Dog's own methods and the ones inherited from Animal expect.

### Error Handling (try/catch/throw)
```nx
func riskyDivide(a, b) {
    if b == 0 {
        throw "Division by zero!"
    }
    return a / b
}

func main() {
    try {
        var r = riskyDivide(10, 0)
    } catch (e) {
        print("Caught: " + e)
    }
}
```
`try`/`catch` catches both an explicit `throw` and internal VM errors
(out-of-bounds array access, native function errors, etc.) — the program
doesn't crash, execution just continues from the catch block.

### Maps/Dictionaries
```nx
var ages = newMap()
mapSet(ages, "Sviatoslav", 14)
print(mapGet(ages, "Sviatoslav"))       // 14
print(mapHas(ages, "Bohdan"))          // false
mapRemove(ages, "Sviatoslav")
var keys = mapKeys(ages)
```
A map is a distinct type from `struct` (`typeOf()` returns `"map"`), and
a key can be a number, string, or bool.

### Functions as Values and Closures
```nx
func square(x) { return x * x }

func apply(fn, x) { return fn(x) }

func main() {
    print(apply(square, 5))              // 25 - named function as a value

    var double_ = func(x) { return x * 2 }
    print(double_(21))                   // 42 - anonymous function (lambda)

    var makeAdder = func(n) {
        return func(x) { return x + n }  // closure - captures n
    }
    var add5 = makeAdder(5)
    print(add5(10))                      // 15
}
```
Closures capture outer variables' values **as a copy at the moment the
lambda is created** (not a live reference) — changing the outer variable
after the lambda is created has no effect on it.

### Modules (import)
```nx
// math_helpers.nx
func square(x) { return x * x }
```
```nx
// main.nx
import "math_helpers.nx"

func main() {
    print(square(5))   // 25
}
```
The path in `import` is relative to the importing file. Circular and
repeated imports are safe (each file is processed once). Write `import` at
the top level of a file: inside an `if`, a loop or a function it's a compile
error.

Functions and variables a module declares with `var` are visible in the whole
program. A top-level `for` or `catch` variable belongs to its own file: a loop
in a module never clobbers a variable of the same name where it's imported.

Selective import — pulls in the listed functions/structs/global
variables (plus whatever they use themselves), not the whole file:
```nx
import "math_helpers.nx" { square }

func main() {
    print(square(5))   // 25 - cube() from the same file stays unimported
}
```
A named struct's methods are pulled in automatically along with it. If a
listed name doesn't exist in the file — that's an error right at startup
(before the code even runs). Functions whose name starts with `_` (e.g.
`_helper`) are treated as the module's private helpers and are always
pulled in, even if not listed — so a public function from the same file
can call its internal helper regardless of what the caller actually imports.

### Host functions (`extern func`)
When the language is embedded in a C/C++ program via `nyxvm` ([nyxvm/README.md](nyxvm/README.md)), some functions are provided by that program. A script declares them without a body:
```nx
extern func drawCube(window, angle)
```
Usually the program ships these declarations as a separate module and the script (a mod) just writes `import "window"`; the compiler looks for modules in `nx_modules/` and in the directories listed in `NX_PATH`. The compiler checks the argument count, and `nyxvm` checks every `extern` function against the ones the program registered while loading — on a mismatch the script does not start. `nx` (the C# VM) has no such functions: calling one is an error.

### Standard Library (`lib/`)
The `lib/` directory at the repo root contains ready-made `.nx` modules —
pulled in with a regular `import` using a relative path (`../lib/...` from
a file in `tests/`, or `lib/...` if the script sits next to `lib/` itself).

A selective `import "lib/x.nx" { a, b }` merges the listed names together with everything they depend on (functions they call, globals, structs, and whatever they need from modules the module itself imports) - and nothing extra:

- **`lib/datetime.nx`** — date arithmetic with correct leap years (Howard Hinnant's algorithm, pure NyxilumLang): `daysFromCivil(y,m,d)`/`civilFromDays(z)` (date <-> days since epoch), `isLeapYear(y)`, `dayOfWeek(y,m,d)` (0=Sunday), `dayName(weekday)`, `addDays(y,m,d,n)`, `diffDays(y1,m1,d1,y2,m2,d2)`, `formatDate(y,m,d)`, `parseDate(s)`, `todayCivil()`.
- **`lib/args.nx`** — command-line arguments: `argsParse(scriptArgs())` without a spec (`--x=v`, `--x`, `--no-x`, `-abc`, `--`; positional args under `"_"`), or `argsParseSpec(argv, spec)` with `argsOpt(name, short, kind, default, help)` where kind is `"bool"`, `"string"`, `"int"` or `"list"` (`--out file`, `-o file`, `-ofile`, `-vq`; clear errors are thrown), and `argsHelp(spec, usage)` for the help text.
- **`lib/csv.nx`** — CSV per RFC 4180 (quoted fields with separators, newlines and `""`; `\n` or `\r\n`): `csvParse(text, sep)` (array of rows), `csvParseObjects(text, sep)` (maps keyed by the header row), `csvStringify(rows, sep)`.
- **`lib/ini.nx`** — INI files: `iniParse(text)` (section -> key -> value; keys before the first section go to `""`), `iniGet(ini, section, key, default)`, `iniStringify(ini)`. Unquoted values run to the end of the line (no trailing comments, since `;`/`#` appear in URLs and passwords); quoted values support `\"`, `\\`, `\n`, `\t`.
- **`lib/random.nx`** — seeded random numbers, identical on every machine and nx implementation (L'Ecuyer combined LCG; not for cryptography): `rngNew(seed)`, `rngNext(r)` in [0,1), `rngInt(r, lo, hi)` inclusive, `rngFloat(r, a, b)`, `rngBool(r, p)`, `rngChoice(r, arr)`, `rngShuffle(r, arr)`, `rngGauss(r, mean, sd)`.
- **`lib/noise.nx`** — Perlin noise (Ken Perlin's improved noise, deterministic by seed): `noiseNew(seed)`, `noise2(n, x, y)`, `noise3(n, x, y, z)`, `noiseFbm2(n, x, y, octaves, lacunarity, gain)`.
- **`lib/mat4.nx`** — 4x4 matrices for 3D, column-major (ready for shaders): `mat4Identity()`, `mat4Translate/Scale(v)`, `mat4RotateX/Y/Z(a)`, `mat4FromQuat(q)`, `mat4Perspective(fovY, aspect, near, far)`, `mat4Ortho(...)`, `mat4LookAt(eye, target, up)`; `a * b`, `m * vec3`, `m.transformDir(v)`, `m.inverse()`, `m.transpose()`, `m.determinant()`, `m.toArray()`. Imports `vec`.
- **`lib/set.nx`** — sets of numbers/strings/bools: `setNew()`, `setOf(arr)`, `setAdd`, `setRemove`, `setHas`, `setSize`, `setValues`, `setUnion`, `setIntersect`, `setDiff`, `setIsSubset`, `setEquals`, `setClear`.
- **`lib/pqueue.nx`** — priority queue (binary heap, smallest priority first, FIFO on ties): `pqNew()`, `pqPush(q, item, priority)`, `pqPop(q)`, `pqPeek(q)`, `pqPeekPriority(q)`, `pqSize(q)`, `pqEmpty(q)`.
- **`lib/uuid.nx`** — `uuid4()` (random, from a cryptographic source), `uuidIsValid(s)`, `uuidNil()`.
- **`lib/open.nx`** — open a link in the system browser or a file/folder in the default app: `openUrl(url)` (only `http://`, `https://`, `mailto:` without `attach`; printable ASCII only, no spaces or `" < > | ^ \` { }` — percent-encode non-ASCII; otherwise an error), `openPath(absDir)` (an existing absolute FOLDER only, not an app bundle such as `.app` — a file or bundle opened "in its default app" could run). Returns `true` if the program was started (does not wait for it), `false` if it could not be (no `xdg-open`, sandbox). Linux/BSD — `xdg-open`, macOS — `open`, Windows — `rundll32 url.dll,FileProtocolHandler` (no `cmd.exe`, the address is a single argument). On Android use `openUrl` from `lib/android.nx`.
- **`lib/gzip.nx`** — compression written in NyxilumLang itself, bytes as arrays 0..255: `gzipCompress(bytes)`/`gzipDecompress(bytes)` (multi-member, CRC and size checked), `zlibCompress`/`zlibDecompress` (the stream inside PNG; Adler-32 checked), `deflateRaw`/`inflateRaw`, `crc32(bytes)`, `crc32Update(crc, bytes, from, to)`, `adler32(bytes)`. Corrupt or truncated data, trailing bytes after the stream and bytes outside 0..255 throw; decompressed output is capped at 64 MB by default (`gzipSetMaxOutput(n)`) so a tiny "zip bomb" cannot eat gigabytes. Ratio is about zlib level 6; in the interpreter ~90–180 KB/s compressing, ~0.3–0.7 MB/s decompressing (measured on text).
- **`lib/png.nx`** — PNG read/write in NyxilumLang itself (on top of `gzip`): `pngDecode(bytes)`/`pngLoad(path)` -> `Image { width, height, pixels }` (pixels: flat RGBA, 4 numbers 0..255 per pixel, top to bottom) for any standard PNG — gray/RGB/palette, with or without alpha, 1–16 bits (16 -> high byte), interlaced, `tRNS`; `pngEncode(img)`/`pngSave(path, img)` (RGBA, or RGB when fully opaque; best filter per row); `imageNew(w, h)`, `imageGet(img, x, y)` -> `[r, g, b, a]`, `imageSet(img, x, y, r, g, b, a)`. Up to 16M pixels. Encoding is slow in the interpreter: ~10–25 s for 512x512 (decoding ~2–4 s). Corrupt files (CRC, truncated, unknown critical chunk) throw.
- **`lib/image.nx`** — pictures (`nx` only; decoding and JPEG encoding live in the host, own code written from the specifications): `imageDecode(bytes)` -> picture or `null` (`imageLastError()`); PNG (all types), JPEG (baseline and progressive, EXIF rotation applied; an incompletely downloaded one shows what has arrived, the rest is grey - `imagePartial(img)` is then `true`) and **WebP** (RFC 9649 / RFC 6386: lossless VP8L, lossy VP8, alpha via `ALPH`/`VP8X`, animated files - first frame on the VP8X canvas; pixel-exact against libwebp, a 2000x1500 picture decodes in ~0.15-0.3 s). **JPEG encoding** for downscaled previews and screenshots: `imageEncodeJpeg(img, quality, subsampling)` -> array of bytes (quality 1..100 as in libjpeg; subsampling `null`/`420` = 4:2:0, `444` = no chroma subsampling; baseline JFIF; transparency is flattened onto white; 2000x1500 takes ~0.5 s), `imageSaveJpeg(path, img, quality)` - the same straight into a file. `imageWidth`, `imageHeight`, `imageGetPixel(img, x, y)` -> `0xAARRGGBB`, `imageResize(img, w, h)`, `surfaceImage(s, img, x, y, w, h)`. Limits: 16384 px per side and 40 million pixels; a corrupt stream gives `null`, never a crash.
- **`lib/wav.nx`** — WAV read/write: `wavDecode(bytes)`/`wavLoad(path)` -> `Sound { rate, channels, bits, isFloat, samples }` (samples: numbers -1..1, channels interleaved) for PCM 8/16/24/32, float 32/64 and `WAVE_FORMAT_EXTENSIBLE`; `wavEncode(snd)`/`wavSave(path, snd)` by `bits`/`isFloat` (integers round half-to-even, clipped to -1..1); `soundNew(rate, channels, frames)` (silence, 16 bit). Integer <-> number is `v / 2^(bits-1)`, so round trips are lossless.
- **`lib/timers.nx`** — single-threaded event loop: `loopNew()` (real time) or `loopNewVirtual()` (virtual time jumps straight to the next event — for tests/simulations), `after(lp, ms, fn)`, `every(lp, ms, fn)`, `cancel(lp, id)`, `task(lp, fn)` — a coroutine task that sleeps with `taskSleep(ms)` / `taskYield()` while other timers run; `loopRun(lp)`, `loopRunFor(lp, ms)` (exactly `ms`; handy as a frame step), `loopStop`, `loopNow`, `loopPending`. Callbacks get their id (`every` can cancel itself). Same-time events run in the order added; an error in a callback leaves `loopRun`. Note: lambdas capture variables by value — share state through an array/map.
- **`lib/nyxbus.nx`** — Nyx bus: local events and commands between programs of one user, through files in a private folder (no port, so a web page or another user can't write in; works in any `nx`). `nyxbusListen(name, title, events, commands)` → handle (events: topics like `"game.started"`, prefixes `"game.*"` or `"*"`; commands: names this program accepts), `nyxbusPoll(h)` → new messages, oldest first, at most 50 (each read file is deleted; foreign versions, expired, oversized or unwanted ones are dropped), `nyxbusEvent(from, topic, data)` → how many listeners got it (0 — nobody listens, not an error), `nyxbusEventTtl(from, topic, data, ttlSec)`, `nyxbusCommand(from, to, command, data)` → `true` if the listener declared that command, `nyxbusListeners()`, `nyxbusStop(h)`, `nyxbusLastError()`, `nyxbusSetDir(path)` (tests). Folder: `NYX_BUS`, else `~/.local/share/nyx/bus`, `%LOCALAPPDATA%/nyx/bus` on Windows. A message is `{"nyxb": 1, "kind": "event"|"command", "from", "topic"|"command", "id", "at", "ttl", "data"}` up to 16 KB; `from` is what the sender says about itself, so listeners check `data` themselves. Contract for other languages: `NYXBUS.md`.
- **`lib/log.nx`** — logging: `logNew(name)`, `logDebug/logInfo/logWarn/logError(lg, msg)` and `...With(lg, msg, fieldsMap)`, `logLevel(lg, "debug"|"info"|"warn"|"error"|"off")`, `logToFile(lg, path)`, `logToConsole`, `logJson(lg, true)` (one valid JSON object per line), `logClock(lg, fn|null)`, `logCapture` + `logLines` for tests. Line breaks and control characters are escaped, so one record is always one line and cannot be forged.
- **`lib/path.nx`** — paths as strings (no file system access; `/` in results, `\` accepted on input; Windows `C:/a` and `/C:/a` understood): `pathJoin(a, b)`, `pathJoinAll(parts)`, `pathIsAbs(p)`, `pathBase(p)`, `pathDir(p)`, `pathExt(p)`, `pathStem(p)`, `pathWithExt(p, ext)`, `pathSplit(p)`, `pathNormalize(p)` (resolves `.` and `..` lexically), `pathRelative(from, to)`.
- **`lib/files.nx`** — file info and a tree walk that never follows links (`nx` only; Linux, Windows, macOS): `pathInfo(path)` → `{size, isDir, isLink, modified}` or `null` (a link is not followed, `modified` is ms since 1970), `walkTree(root, func(path, info) {...})` — returning `false` for a directory skips it, `dirSize(path)` — bytes of all files inside, `fileDigest("SHA-256", path)` and `fileDigestHead(alg, path, n)` — hash of a file of any size, read in chunks (for duplicate search). For disk-usage tools and cleaners; in the sandbox only inside the working directory.
- **`lib/strings.nx`** — `capitalize(s)`, `titleCase(s)`, `isBlank(s)`, `isEmpty(s)`, `padLeft(s, len, ch)`, `padRight(s, len, ch)`, `countOccurrences(s, sub)`.
- **`lib/collections.nx`** — `range(n)`, `rangeFrom(start, end)`, `sum(arr)`, `first(arr)`, `last(arr)`, `flatten(arr)` (one level), `zip(arr1, arr2)`, `chunk(arr, size)`, `count(arr, fn)`, `find(arr, fn)` (first match or `null`), `findIndex(arr, fn)` (index of first match or `-1`), `every(arr, fn)`, `some(arr, fn)`.
- **`lib/testing.nx`** — `assertTrue(cond, msg)`, `assertFalse(cond, msg)`, `assertEqual(actual, expected, msg)`, `assertThrows(fn, msg)`. A failure is just a regular `throw`, so either catch it yourself with `try/catch`, or leave it uncaught so the process exits with a non-zero code (handy for CI).
  ```nx
  import "lib/testing.nx" { assertEqual }

  func main() {
      assertEqual(2 + 2, 4, "2+2 should equal 4")
      print("test passed")
  }
  ```
- **`lib/http_client.nx`** — a wrapper over `httpGet`/`httpPost`/`httpRequest` with automatic JSON serialization (in the spirit of Python's `requests` library): `getJson(url)`, `postJson(url, data)`, `requestJson(url, method, data)` (`data` — a map/array or `null`), `requestStatus(url, method, data)` — status code only.
  ```nx
  import "lib/http_client.nx" { postJson }

  func main() {
      var data = newMap()
      mapSet(data, "name", "Sviatoslav")
      var response = postJson("https://httpbin.org/post", data)
      print(toJson(response))
  }
  ```
- **`lib/telegram.nx`** — a wrapper over the [Telegram Bot API](https://core.telegram.org/bots/api) (plain HTTPS+JSON, no WebSocket — so it's fully implemented in NyxilumLang itself): `tgGetMe(token)`, `tgSendMessage(token, chatId, text)`, `tgGetUpdates(token, offset)`, `tgMessageText(update)`, `tgChatId(update)`, and a blocking `tgPollLoop(token, handler)` for a ready-made bot in a single call. Read the token via `osEnv("TELEGRAM_BOT_TOKEN")`, never hardcode it in the script. Full working echo-bot example: `programs/telegram_echo_bot.nx`. Inline buttons: `tgButton(text, data)`, `tgSendMessageWithButtons(token, chatId, text, rows)` (rows - an array of button rows); a press arrives as `callback_query` - `tgCallbackData(update)`, `tgCallbackMessageId(update)`, and always `tgAnswerCallback(token, tgCallbackId(update), null)`; `tgEditMessage(token, chatId, messageId, text, rows)` edits a message in place (menus without spam). `tgPollLoopWithTick(token, handler, onTick)` - like `tgPollLoop` plus `onTick()` at least every ~30 s (reminders, broadcasts).
  ```nx
  import "lib/telegram.nx" { tgPollLoop, tgMessageText, tgChatId, tgSendMessage }

  func main() {
      var token = osEnv("TELEGRAM_BOT_TOKEN")
      tgPollLoop(token, func(update) {
          var text = tgMessageText(update)
          if !isNull(text) {
              tgSendMessage(token, tgChatId(update), "Echo: " + text)
          }
      })
  }
  ```
- **`lib/discord.nx`** — a minimal [Discord Gateway](https://discord.com/developers/docs/topics/gateway) client: `dSendMessage(token, channelId, text)` (REST), and a blocking `dPollLoop(token, intents, handler)` — handles the handshake itself (Hello -> Identify -> heartbeat on the server's schedule) via native `wsConnect`/`wsSend`/`wsReceive`, with `handler(eventName, data)` invoked on every event (`"MESSAGE_CREATE"`, `"READY"`, etc.). On a server-initiated disconnect (e.g. an invalid token — code 4004), it exits the loop with a clear message instead of hanging or crashing. Token via `osEnv("DISCORD_BOT_TOKEN")`. Full example: `programs/discord_echo_bot.nx`.
  ```nx
  import "lib/discord.nx" { dPollLoop, dSendMessage }

  func main() {
      var token = osEnv("DISCORD_BOT_TOKEN")
      dPollLoop(token, 37377, func(eventName, data) {
          if eventName == "MESSAGE_CREATE" {
              dSendMessage(token, mapGet(data, "channel_id"), "Echo: " + mapGet(data, "content"))
          }
      })
  }
  ```
  Don't forget to enable "Message Content Intent" in the Discord Developer Portal — without it, `content` is always empty.

- **`lib/bytes.nx`** — bytes as an array of numbers 0..255 (the same format `tcpSend`/`tcpReceive` use): `utf8Encode(s)`/`utf8Decode(bytes)` (emoji-safe; invalid UTF-8 -> U+FFFD), `asciiBytes(s)`, `base64Encode`/`base64Decode`, `bytesToHex`/`hexToBytes`, `bytesConcat`, `bytesAppend` (in place), `bytesEqual`, `bytesXor`, BE/LE integers (`u16be`, `u32be`, `readU32be`, `readI32be`, `u16le`, `u24le`, `u32le`, `readU16le`/`readU24le`/`readU32le`/`readU64le`), IEEE-754 `readF32le`/`readF64le`/`f64be`.
- **`lib/webcrypto.nx`** — crypto byte-for-byte compatible with browser WebCrypto (`nx` only: the `crypto*` functions come from the host, constant time, own code from the standards): `sha256/sha384/sha512(data)`, `digest(alg, data)`, `hmac(alg, key, data)`, `hkdf(alg, ikm, salt, info, len)`, `aesGcmEncrypt/aesGcmDecrypt(key, iv, data, aad)` (ciphertext || 16-byte tag; forgery -> `null`), `ecGenerate(curve)`, `ecPublic(curve, priv)` (04||X||Y), `ecdh(curve, priv, pub)`, `ecdsaSign(curve, hash, priv, data)` (r||s, k per RFC 6979), `ecdsaVerify(curve, hash, pub, data, sig)`, `ecPkcs8Encode/ecPkcs8Decode`, `ecSpkiEncode/ecSpkiDecode`, `ecJwk`, `base64UrlEncode/Decode`, `argon2id(pass, salt, t, mKiB, p, len)`, `randomBytes(n)` (OS RNG). Curves `"P-256"`, `"P-384"`; hashes `"SHA-256"`, `"SHA-384"`, `"SHA-512"`. `sha256` and `randomBytes` come from `lib/crypto.nx` (shared by both libraries, so webcrypto/webpush/acme can be imported together with postgres/mysql).
- **`lib/serve.nx`** — server with ONE event loop for HTTP and WebSocket (`nx` only): `httpServe(port, handlers)` where handlers is a map: `request(req)` → string or map `{status, body | bytes, contentType, headers}`; `wsOpen(ws, req)`, `wsMessage(ws, msg)` (text → string, binary → byte array), `wsClose(ws, code, reason)`, `tick()` every `tickMs`. All handlers run one at a time in one thread, so shared state (users → their sockets, counters) is plain globals. `req` has `method`, `path`, `query`, `body`, `headers` (lowercase names), `ip`, and `bytes` for `application/octet-stream`. Limits in the same map: `maxBody` (10 MB → 413), `maxWsMessage` (256 KB → close 1009), `maxConns` (1024), `maxConnsPerIp` (64), `requestTimeoutMs` (30 s; slowloris), `idleTimeoutMs` (120 s), `maxOutQueue` (16 MB), `host` (`"0.0.0.0"` for all interfaces, IPv4 and IPv6; default `localhost` = 127.0.0.1 and ::1; an IPv6 address like `"::"` or `"[::1]"` listens on IPv6 only; `req.ip` of an IPv6 client is RFC 5952 text, e.g. `2001:db8::1` — so a local client may be `127.0.0.1` or `::1`; if the IPv6 port is taken by another process, start fails instead of silently serving IPv4 only; the older `httpServer` listens the same way). HTTPS without nginx: `tlsCert`/`tlsKey` (PEM paths; own TLS 1.3, files re-read every 10 s so a renewed certificate is picked up without restart), `tlsCerts: [{cert, key}, ...]` — more certificates for other names, chosen by SNI: the first certificate in order (`tlsCert`, then `tlsCerts`) whose name matches and whose key type the client accepts, so put exact names before wildcards; no match — `tlsCert`; all are re-read), `tlsHandshakesPerIp` (200 per 10 s per address, IPv6 per /64) and `tlsHandshakesTotal` (600 per 10 s for the whole server; only real handshakes count). With hardware AES (nearly every x86-64) the server takes the first cipher on the client's list (usually AES-GCM), otherwise ChaCha20-Poly1305 when the client offers it. Writes never block the loop: unsent data waits in a per-connection queue. `wsSend`, `wsClose`, `wsIsOpen(ws)` work from any handler; `serveStop()` returns from `httpServe`; `rateNew(limit, windowMs)` / `rateHit(r, key)` / `rateSweep(r)` — attempt limits (key by `req.ipNet`: the address for IPv4, the /64 network for IPv6 — one owner has 2^64 IPv6 addresses; `maxConnsPerIp` also counts per /64). Slow work (mail, push) — `spawn` + channel, collect results in `tick`.
- **`lib/crypto.nx`** — hashes in PURE NyxilumLang, no native code: `sha1`, `sha256`, `md5`, `hmacSha256(key, msg)`, `pbkdf2Sha256(password, salt, iterations, dkLen)`, `randomBytes(n)` (OS RNG, `secureRandomBytes` - fine for keys and nonces). For passwords and protocols, not bulk data: SHA-256 in the VM is ~4 ms per 64-byte block.
- **`lib/postgres.nx`** — PostgreSQL client (protocol v3) in pure NyxilumLang on top of `tcp*`: trust / cleartext / MD5 / SCRAM-SHA-256 auth, TLS (`?sslmode=require` - no certificate check, like libpq; `?sslmode=verify-full` - verified), `$1..$n` parameters sent separately from SQL (SQL-injection safe). Types: bool, integers/float/numeric -> number, NULL -> `null`, the rest -> string. ⚠️ The first SCRAM connection computes PBKDF2 in ~9 s with the release `nx` (cached for the whole process afterwards).
  ```nx
  import "lib/postgres.nx" { pgConnect, pgExec, pgQuery, pgClose }

  func main() {
      var db = pgConnect(osEnv("DATABASE_URL"))   // postgres://user:pass@host:5432/db?sslmode=require
      pgExec(db, "INSERT INTO notes(title) VALUES ($1)", ["Hello"])
      var rows = pgQuery(db, "SELECT id, title FROM notes WHERE id > $1", [0])
      print(toJson(rows))   // [{"id":1,"title":"Hello"}]
      pgClose(db)
  }
  ```
- **`lib/mysql.nx`** — MySQL / MariaDB client in pure NyxilumLang (`nx` only): `mysql_native_password` and `caching_sha2_password` (MySQL 8), AuthSwitch, TLS (`?ssl=true` / `?ssl=verify`) or a unix socket (`?socket=path`), `?` parameters via prepared statements. `mysqlConnect(url)`, `mysqlQuery(db, sql, params)` -> array of maps, `mysqlQueryAll` -> every result set of a procedure, `mysqlEach(db, sql, params, fn)` -> rows one by one, `mysqlExec` -> affected rows, `mysqlInsert` -> new row id, `mysqlErrorCode(e)` (1062 - UNIQUE violated), `mysqlClose`. DATE/DATETIME -> `"YYYY-MM-DD HH:MM:SS"` string, BLOB/BINARY -> array of bytes (and back). Integers above 2^53 and DECIMAL without losing digits - `?exact=true` (as strings). A query may run for as long as it needs; `?timeout=seconds` sets a limit. ⚠️ MySQL 8: a user's first login after a server restart requires `?ssl=true` or a socket.
- **`lib/sqlite.nx`** — SQLite 3 in pure NyxilumLang with no third-party code (`nx` only): reads and writes the same files as `sqlite3`, with its own SQL parser, indexes, transactions, crash recovery and locks, so other programs can use the database at the same time. `sqliteOpen(path)` (`":memory:"` - in memory only; `"sqlite:path?mode=ro&timeout=5&exact=true"`), `sqliteQuery`, `sqliteEach`, `sqliteExec`, `sqliteInsert` -> rowid, `sqliteScript`, `sqliteTx(db, fn)`, `sqliteErrorCode(e)` (`"UNIQUE"`, `"BUSY"`...), `sqliteClose`. What is missing (window functions, recursive WITH, JSON, FTS, writing to tables with triggers or WITHOUT ROWID...) raises `UNSUPPORTED` instead of silently behaving differently. Put many writes into one `sqliteTx`: each separate statement waits for the disk.
- **`lib/sql.nx`** — the same functions for different databases (MySQL, MariaDB, Postgres, CockroachDB, SQLite, MS SQL Server; `nx` only): `sqlConnect(url)` (`"sqlite:file.db"` for SQLite), `sqlQuery/sqlOne/sqlExec/sqlEach(db, sql, params)` (the placeholder is always `?`), `sqlInsert(db, table, map)` -> primary key, `sqlTx(db, fn)` (an exception rolls back; nested - a savepoint), `sqlTables`, `sqlColumns`, `sqlIndexes`, `sqlForeignKeys`, `sqlIsDuplicate(db, e)`, `sqlIdent`, `sqlClose`. `sqlCopy(from, to, opts)` moves tables with their data from any of these databases to any other: the source is only read, on an error the target stays as it was, and the returned `notes` list everything that was changed or not copied (views, triggers, other types...).
- **`lib/mssql.nx`** — Microsoft SQL Server / Azure SQL client in pure NyxilumLang (TDS protocol, `nx` only): `mssqlConnect("mssql://user:pass@host:1433/db")`, `mssqlQuery(db, sql, params)` (`?` placeholders, `??` - a literal question mark), `mssqlEach`, `mssqlExec` -> affected rows, `mssqlInsert` -> new IDENTITY, `mssqlTx(db, fn)`, `mssqlErrorCode(e)` (2627, 2601 - duplicate), `mssqlIdent`, `mssqlTables`, `mssqlClose`. Encryption is on by default (TLS 1.3, "strict" mode: SQL Server 2025, 2022 on Windows, Azure). ⚠️ Older servers only offer TLS 1.2, which is not supported: `?tls=false` sends the password and data in clear text, so use it on a trusted network only.
- **`lib/redis.nx`** — Redis / Valkey / KeyDB client (`nx` only): `redisConnect("redis://:password@host:6379/0")` (TLS - `rediss://`), `redisCommand(db, ["SET", key, value])` - any command, `redisGet/Set/Del/Hash`, `redisPipeline` (many commands in one round trip), `redisTx` (MULTI/EXEC), `redisScan`, `redisSubscribe`, `redisBytes` (binary values), `redisErrorCode(e)`, `redisClose`.
- **`lib/mongo.nx`** — MongoDB 3.6+ client (`nx` only): `mongoConnect("mongodb://user:pass@host/db?authSource=admin")` (several comma-separated hosts - a replica set; `tls=true` - with certificate check; no `mongodb+srv://`), `mongoInsert`, `mongoFind(db, coll, filter, opts)`, `mongoEach`, `mongoOne`, `mongoUpdate`, `mongoDelete`, `mongoCount`, `mongoAggregate`, `mongoIndex`, `mongoTx`, `mongoCommand`, `mongoErrorCode(e)` (11000 - duplicate key), `mongoClose`. A document is a map; the short form is `mongoDoc(["n", mongoDoc(["$gt", 5])])`. Special types (`MongoId`, `MongoDate`, bytes, decimal128) are in `lib/bson.nx`; `mongoPlain(doc)` turns everything into plain values.
- **`lib/clickhouse.nx`** — ClickHouse client over HTTP (`nx` only): `clickConnect("clickhouse://user:pass@host:8123/db")`, `clickQuery(db, sql, params)` (`?` placeholders), `clickExec`, `clickInsert(db, table, rows)`, `clickTable` (with column names and types), `clickTables`, `clickErrorCode(e)`, `clickClose`.
- **`lib/db_copy.nx`** — moves data between any two databases in either direction: MySQL, MariaDB, Postgres, CockroachDB, SQLite, MS SQL Server, MongoDB, ClickHouse. The source is only read; an existing table in the target is an error before anything is touched; everything changed or not copied is listed in `notes`:
  ```nx
  import "db_copy"

  func main() {
      var from = dbConnect("mongodb://user:pass@host/app")
      var to = dbConnect("sqlite:app.db")
      var report = dbCopy(from, to, null)       // or the other way round: dbCopy(to, from, null)
      print(mapGet(report, "tables"))
      print(mapGet(report, "notes"))
      dbClose(from)
      dbClose(to)
  }
  ```
- **App mode (packaging)** — `nx build --bytecode app.nx -o MyApp.nxb`, next to it a copy of `nx` named `MyApp` (`MyApp.exe` on Windows): running `MyApp` executes `MyApp.nxb` with all arguments, `scriptDir()` is the app folder (put assets there). The bytecode already contains every `import` (and `lib/` packages), so no `lib/` folder is needed; the same `.nxb` runs on Linux and Windows. Without a `.nxb` (or with a file lacking the bytecode signature) a renamed `nx` behaves as plain `nx`; `nx` itself ignores a `nx.nxb` next to it.
- **Single-file app** — a package appended to `nx` (`nx.exe`): bytecode and assets, followed by the package SHA-256, its length and the `NXAPPK01` marker (format in `nxhost-nx/apppkg.nx`; written by Rama's `tools/rama_pack.nx --single`). On start such a file unpacks the package into the user cache (`$XDG_CACHE_HOME` or `~/.cache`, `%LOCALAPPDATA%` on Windows, folder `nyxilum-apps/<name>-<hash>/`) and runs the package's first file with all arguments; `scriptDir()` is that cache folder (assets are there too). Later runs reuse the unpacked copy but compare its main file with the package each time (tampered or deleted means unpack again); a new version means a new hash and a new folder. A damaged file (hash mismatch) does not run. Package names must be portable: no `..`, leading `/`, `\`, `:`, `<>"|?*`, trailing dot or space in a part, or Windows device names (`CON`, `NUL`, `COM1`…). The file may be renamed.
- **`lib/window.nx`** — frameless window for a custom title bar (`nx` only; Linux X11 via the window manager per EWMH, Windows; headless and macOS keep state only): `surfaceFrameless(s, true/false)`, `surfaceStartMove(s)` and `surfaceStartResize(s, "n"|"s"|"e"|"w"|"ne"|"nw"|"se"|"sw")` — right after a left `mousedown`: the system then drags the window and the program gets no `mouseup`; `surfaceMinimize(s)`, `surfaceMaximize(s, true/false)`, `surfaceIsMaximized(s)`. A maximized frameless window on Windows covers the taskbar; Windows 11 draws no border of its own around it and doesn't round its corners (round ones - `surfaceRoundCorners`). Island window (a bar at the top of the screen): `surfaceScreenSize(s)` → `[width, height]` of the main screen (headless — `[1920, 1080]`; X11 with several monitors — the whole X screen), `surfaceSetBounds(s, x, y, w, h)` — position and size of the client area (for a framed window on X11 the frame gets the position) (the new size arrives as a `resize` event, headless too), `surfaceOnTop(s, true/false)` — above all windows, `surfaceSkipTaskbar(s, true/false)` — no taskbar button (and not in Alt+Tab on Windows), `surfaceAllDesktops(s, true/false)` — on all workspaces (X11; on Windows state only), `surfaceRoundCorners(s, radius)` — rounded window shape (X11 SHAPE, Windows `SetWindowRgn`; 0 — square; without `surfaceSmooth` the edge is not anti-aliased, so paint the background with `surfaceRoundRect` of the same radius), `surfaceShape(s, x, y, w, h)` — the window keeps its size, but only the rectangle `(x, y, w, h)` (logical window pixels, clipped to the window) with the `surfaceRoundCorners` radius is visible, and clicks outside it go to the window below; `surfaceShape(s, 0, 0, 0, 0)` (width or height `<= 0`) shows the whole window again; nothing is resized or laid out, so it can be called every frame to animate a shape growing inside a window sized once (X11 with alpha — pixel alpha with anti-aliased corners, otherwise SHAPE; Windows `SetWindowRgn`; reapplied on `resize`), `surfacePanel(s, true/false)` — a panel window: not hidden with all windows (Super+D, Win+D), not minimized, not taken by Alt+F4 or Alt+Tab (X11 — `_NET_WM_WINDOW_TYPE_DOCK`; Windows — restores itself if minimized); it gets no focus from a click, `surfaceFocus` gives it the keyboard, `surfaceReserve(s, "top"|"bottom"|"left"|"right"|"none", size)` — reserve a strip along a screen edge like a taskbar, so maximized windows fill the screen without it (size — pixels from the screen edge; `"none"` or `null` — give it back; X11 — `_NET_WM_STRUT` and `_NET_WM_STRUT_PARTIAL` along the whole edge, Windows — an AppBar via `SHAppBarMessage`, placed next to the taskbar; the window itself doesn't move), `surfacePosition(s)` → `[x, y]` — where the window actually is on screen (the window manager may have moved it, e.g. below its own top bar; headless — the last `surfaceSetBounds`; `null` — the window is closed or the system didn't answer), `surfaceWindowState(s)` → `{x, y, onTop, skipTaskbar, allDesktops, round, panel, reserve, reserveSize, shape}` — what the program asked for (`shape` — `[x, y, w, h]` or `null`). `surfaceNextEvent` gives `{type: "focus"}` and `{type: "blur"}` when the window gains or loses focus. Sharpness and name: `surfaceSmooth(true)` → the previous value (`null` — read only) — anti-aliased edges for `surfaceRoundRect`, `surfaceCircle` and `surfaceCircleLine` on all canvases, and windows opened after it get alpha and soft rounded corners without SHAPE on X11 with a compositor (GNOME, KDE); `surfaceAppId(s, "my-app", "My App")` — the program name for the panel (X11 `WM_CLASS`: the panel finds the `.desktop` with `StartupWMClass=My App` by it; default — from the window title, ASCII only); `surfaceIcon(s, image)` — window icon from `imageDecode` (X11 `_NET_WM_ICON` at 64 and 32 pixels, Windows `WM_SETICON`). On X11, until the window manager has taken the window, the state is written into window properties (`_NET_WM_STATE`, `_NET_WM_DESKTOP`, `WM_NORMAL_HINTS`), afterwards — as EWMH requests. Global hotkeys (fire whichever window has focus): `surfaceHotkey(s, "ctrl+alt+space")` → id, or `0` if another program or the system already holds the combination; then `surfaceNextEvent` gives `{type: "hotkey", id, combo}`; `surfaceHotkeyOff(s, id)` → `true` if it was held, `surfaceHotkeys(s)` → `[{id, combo}]`. A combination is modifiers `ctrl`, `alt`, `shift`, `super` (`win`) and one key: `a`–`z`, `0`–`9`, `f1`–`f24`, `space`, `enter`, `escape`, `tab`, `backspace`, `delete`, `insert`, `home`, `end`, `pageup`, `pagedown`, arrows (`left`, `right`, `up`, `down`), punctuation `-` `=` `,` `.` `/` `;` `'` `[` `]` `\` and the backtick; `ctrl`, `alt` or `super` is required (except for `f1`–`f24`); case and spaces don't matter, `combo` comes normalized (`ctrl+alt+shift+super+key`). Linux X11 — `GrabKey` on the root window (also with CapsLock and NumLock), Windows — `RegisterHotKey`; a held key doesn't repeat the event. `surfaceFocus(s)` gives the window keyboard focus and returns the window that had it (`0` — none), `surfaceFocusReturn(s, prev)` gives focus back (`false` if that window is gone); X11 — `_NET_ACTIVE_WINDOW` request and `SetInputFocus`, Windows — `SetForegroundWindow`. Headless — the list only (ids, no events), `surfaceFocus` gives `0`. `surfacePolyline(s, [x1, y1, x2, y2, …], color, width)` — an always anti-aliased polyline with fractional coordinates (icons, charts, smooth motion); pixel centers are at `.5`, caps and joins are round.
- **`lib/url.nx`** — `dbParseUrl(url, defaultPort, defaultUser)` and `urlPercentDecode(s)` (passwords with `@`/`:`/non-ASCII via `%40`, `%3A`, ...).
- **`lib/vec.nx`** — vectors and quaternions for games, imported by short name: `import "vec"` (the standard library is looked up in the `lib/` folder next to `nx`). `vec2(x, y)`, `vec3(x, y, z)`, `quat(x, y, z, w)`, `quatIdentity()`, `quatAxisAngle(axis, angle)`; operators `+ -` (vector with vector), `* /` (by a number or component-wise), unary `-`, `== !=`; methods `dot`, `cross` (vec3), `length`, `lengthSq`, `normalize`, `distance`, `lerp`, `angle`/`rotate` (vec2), `str`; quaternion: `q * r` composes rotations, `q * v` rotates a vec3, `conjugate`, `normalize`, `slerp(r, t)`. Angles are in radians. Create values only with the functions (`vec2(...)`, not `Vec2 { ... }`) and don't mutate fields (`v = v + d`, not `v.x = ...`): then scripts won't need changes if these types ever move into the VM itself.
  ```nx
  import "vec"

  func main() {
      var pos = vec3(0, 0, 0)
      var vel = vec3(1, 0, 0)
      var q = quatAxisAngle(vec3(0, 1, 0), pi() / 2)
      pos = pos + (q * vel) * 0.5
      print(pos.str() + " " + pos.length())
  }
  ```

### Higher-Order Functions and JSON
```nx
var nums = [5, 2, 8, 1]
var sorted = sort(nums, func(a, b) { return a - b })
var squares = mapArr(nums, func(x) { return x * x })
var evens = filter(nums, func(x) { return x % 2 == 0 })
var sum = reduce(nums, func(acc, x) { return acc + x }, 0)

var data = newMap()
mapSet(data, "name", "Sviatoslav")
print(toJson(data))              // {"name":"Sviatoslav"}
var back = fromJson("[1,2,3]")   // array
```

### Coroutines (`coroutine`, `resume`, `yield`, `wait`)
A coroutine is a function that can pause in the middle and continue later. A story scene is written as plain sequential code, and the host program "ticks" it every frame:

```nx
func scene(name) {
    print(name + ": hello")
    wait(1.0)                    // give control away for 1 second
    print(name + ": a second passed")
    var answer = yield("question")   // hand out a value, receive the next one
    return "done"
}

func main() {
    var co = coroutine(scene, "Aya")
    while !coDone(co) {
        var r = resume(co, 0.25)       // every frame: dt = 0.25 s
    }
}
```

- `coroutine(f, ...args)` creates one (doesn't start it); `f` is a script function or a lambda.
- `resume(co, x)` runs it until the next `yield`/`wait` or the end; returns the `yield(v)` value, or the function's result at the end. Inside, `yield()` returns the `x` of the next `resume`.
- `wait(sec)` pauses: subsequent `resume(co, dt)` calls only subtract `dt` and don't run any code until the time is up.
- `coDone(co)` tells whether it finished; resuming a finished coroutine is an error.
- `yield`/`wait` work in nested functions too, but not inside a callback of a built-in (`sort`, `mapArr`...). `try/catch` inside a coroutine survives pauses; an error the coroutine doesn't catch finishes it and is raised at the `resume` call as "у корутині, рядок N: ...".
- From a C host the same is done with `nyx_coroutine` + `nyx_resume` (see [nyxvm/README.md](nyxvm/README.md)).

### State that survives reloads (`var state`)

When a script is embedded in a program (nyxvm), the program can hot-reload
the changed script without restarting. The new code is used, the top level
runs again, and globals declared with `var state` keep their values from the
previous version:

```nx
var state score = 0        // after a reload - the old value
var state player = newMap()
var speed = 2.5            // ordinary: a fresh value from the code every time
```

In a normal run `var state` is an ordinary global. It is allowed only at the
top level of a file; `state` without a name after it (`var state = 1`) is an
ordinary variable named `state`. Lambdas and suspended coroutines from the
old version give a clear error after a reload (create them again); named
functions are found in the new version by name.

### Concurrency

`spawn(fn, ...args)` launches a function value on a brand-new, fully
isolated VM in a separate thread — its own stack, its own globals, the
same bytecode. There's zero shared mutable state with the caller or other
workers: everything that goes into `spawn()` (arguments, values, anything
captured by a lambda's closure) is deep-copied at the boundary — mutating
an array/map/struct on the main thread AFTER spawning has no effect on the
already-running worker, and vice versa.

The worker's globals start as a copy of the caller's globals at the
moment of `spawn`. A global that cannot cross threads — a window
(`surfaceOpen`), a coroutine, or any array/map that holds one — is not
copied: in the worker it is simply not set (reads as `0`, like an
uninitialized variable), and `spawn` still works. So a program that keeps
its windows in a global can spawn workers after opening them; just don't
touch those globals in the worker. Passing such a value to `spawn` as an
argument, or capturing it in a lambda, is still an error ("cannot be
passed to another thread"). The same copy goes to `httpServer` handler
threads.

```nx
func important(n) {
    return n * n
}

func main() {
    var w = spawn(important, 7)
    print(workerJoin(w))   // 49 — waits for completion and returns the result
}
```

`workerJoin(worker)` blocks the caller until the worker finishes, and
returns its result. If the worker terminated with an unhandled error,
`workerJoin` re-throws it, and it can be caught with a regular `try/catch`.

`workerJoin(worker, timeoutMs)` — with a wait-time limit: if the worker
doesn't finish in time, it throws an error (rather than returning `null` —
the worker could legitimately have returned `null` itself as a result, so
`null` doesn't work as a timeout marker). The worker itself does NOT
stop — we simply stop waiting for it; `workerJoin` can be called again
later to pick up the result once it does finish:

```nx
var w = spawn(slowTask)
try {
    print(workerJoin(w, 100))
} catch (e) {
    print("not ready yet, will try again later")
}
// ... other work ...
print(workerJoin(w))   // no timeout — wait for it to finish for good
```

Multiple workers at once:
```nx
var workers = []
var i = 0
while i < 10 {
    append(workers, spawn(important, i))
    i = i + 1
}
var results = []
i = 0
while i < len(workers) {
    append(results, workerJoin(workers[i]))
    i = i + 1
}
```

Channels — for communication BETWEEN workers (not just "start it and grab
the result at the end"):
```nx
var ch = newChannel()

func producer(c) {
    var i = 0
    while i < 5 {
        channelSend(c, i)
        i = i + 1
    }
}

func main() {
    var w = spawn(producer, ch)
    var i = 0
    while i < 5 {
        print(channelReceive(ch))   // blocks until the next message
        i = i + 1
    }
    workerJoin(w)
}
```
`channelReceive(ch, timeoutMs)` — with a timeout: returns `null` if
nothing arrived within the allotted time, instead of blocking forever.

Values passed through `channelSend` are also deep-copied — the same
"shared nothing" principle as `spawn()`.

**GUI/graphics from a worker (nx 1.x).** `guiSetText`/`guiAdd`/`guiShow`/
`presentCanvas`/`closeCanvas` and similar (anything that touches an
already-created window) can only be called from the main thread — Windows
Forms requires this. Calling one from a worker throws a clear error
instead of crashing or corrupting the window's state. For a worker to
affect the GUI — have it return the result via `workerJoin` or send it
over a channel, and update the GUI itself from the main thread:

```nx
func heavyCalculation() {
    // ... long computation without any GUI ...
    return 42
}

func main() {
    var label = guiLabel("Calculating...", 10, 10, 200, 30)
    var w = spawn(heavyCalculation)
    var result = workerJoin(w)     // main thread waits and picks up the result
    guiSetText(label, toString(result))  // GUI is updated here, on the main thread
}
```

### Graphics (2D and 3D)
> `createCanvas` with everything that draws into it and the `gui*` widgets existed only in nx 1.x (the C# one). In the new
> `nx` (2.x) windows and drawing are the `surface*` functions, see below; for 3D there is `lib/raster3d.nx`. The old nx can
> live side by side: `install.sh --v1`, command `nx1`.

```nx
var canvas = createCanvas("Game", 400, 300)
var frame = 0
while frame < 60 {
    clearCanvas(canvas, 20, 20, 30)
    drawRect(canvas, 50, 100, 40, 40, 200, 60, 60)
    drawCircle(canvas, 300, 150, 25, 60, 200, 60)
    drawText(canvas, "Frame " + toString(frame), 10, 10, 14, 255, 255, 255)
    presentCanvas(canvas)
    sleep(16)
    frame = frame + 1
}
closeCanvas(canvas)
```
3D is done on top of the same canvas: rotating points via `sin`/`cos`
(already built in), and `project3D(canvas, x, y, z, camDistance)` turns a
3D coordinate into a 2D screen point — then you draw the edges with
`drawLine`. Input: `isKeyDown("W")`, `isMouseDown(canvas)`,
`getMouseX/Y(canvas)`, `canvasShouldClose(canvas)`.

### Surface canvas (identical on Linux and Windows)
A window-canvas for programs with their own UI (IDEs, games, editors). Pixels are
drawn in memory identically on every platform; `surfacePresent` shows the frame
(only changed rows are sent to the screen). A color is one number `0xRRGGBB` or
`rgb(r, g, b)`; `0xAARRGGBB` / `rgba(r, g, b, a)` is translucent.

```nx
func main() {
    var s = surfaceOpen("My program", 800, 600)
    while (surfaceIsOpen(s)) {
        surfaceClear(s, 0x1e1e2e)
        surfaceRoundRect(s, 20, 20, 200, 50, 10, 0x89b4fa)
        surfaceText(s, "Hello, world!", 36, 36, 20, 0x11111b, true)
        surfacePresent(s)

        var e = surfaceNextEvent(s)          // waits for the next event
        if (e != null && e.type == "key" && e.key == "Escape") { surfaceClose(s) }
    }
}
```

- Drawing: `surfaceClear`, `surfaceRect`, `surfaceRectLine`, `surfaceRoundRect`, `surfaceCircle`,
  `surfaceCircleLine`, `surfaceLine`, `surfacePolygon(s, [x1, y1, x2, y2, ...], color)`.
- Text (embedded Terminus font: Latin, Cyrillic, arrows): `surfaceText(s, text, x, y, size, color, bold?)`
  returns the width; sizes 12/14/16/20/24/28/32 (larger ones are scaled). `textWidth(text, size)`, `textHeight(size)`. Monospace.
- Fonts: `surfaceFont("pixel" | "sans" | "mono")` returns the previous one. `"pixel"` (default) - Terminus;
  `"sans"`/`"mono"` - antialiased Noto Sans / Noto Sans Mono (embedded, OFL; the language has its own
  TrueType parser and rasterizer, so text looks the same on every platform). Glyphs a font lacks
  (arrows, √) come from the other font or Terminus. The text cell is still `size` pixels tall, so a
  layout made for the pixel font doesn't shift.
  Color emoji (`"sans"`/`"mono"`): if the system has a color emoji font - Noto Color Emoji (CBDT/CBLC; Linux,
  Android) or Segoe UI Emoji (COLR v0 + CPAL, `C:\Windows\Fonts\seguiemj.ttf`) - `surfaceText` draws them in
  color and `textWidth` measures them. Sequences (ZWJ families, skin tones, flags, keycaps, FE0F) are composed by
  the font itself through GSUB and come out as one glyph; a cluster is never split. The font loads on the first
  emoji; `NX_EMOJI_FONT=file` picks another font, `NX_EMOJI_FONT=none` turns it off. A font without CBDT/CBLC or COLR v0 (e.g. COLR v1 only, as in newer Noto builds) is not accepted as an emoji font: the search continues, otherwise emoji stay a fallback glyph. `"pixel"` doesn't draw
  emoji. macOS (sbix) - not yet.
- UI scale: `surfaceScale(k)` (e.g. `1.5`) returns the previous one. The program keeps drawing and
  receiving mouse coordinates in logical pixels, the canvas is `k` times larger, TTF text stays crisp.
  On Windows the first window takes the screen scale from the system settings (125% - `1.25`) unless the
  program called `surfaceScale(k)` before it; the process is then DPI-aware and Windows doesn't stretch the window as a picture.
- Clipping: `surfaceClip(s, x, y, w, h)` ... `surfaceUnclip(s)` (nestable).
- Events: `surfaceNextEvent(s, waitMs?)` - a struct or `null`. Fields: `type`
  (`mousedown`/`mouseup`/`mousemove`/`wheel`/`key`/`keyup`/`text`/`resize`/`close`),
  `x`, `y`, `button` (1 left, 2 middle, 3 right), `dy` (wheel), `key` (`"a"`, `"Enter"`, `"Left"`, `"F5"`...
  - Latin letter of the physical key even in other layouts), `text` (typed character, layout-aware),
  `ctrl`/`shift`/`alt`, `width`/`height` (resize), `time`.
  `mouseleave` - the pointer left the window, no coordinates (new `nx`, Linux X11 and Windows): drop the hover highlight.
- Files dragged from the OS file manager (new `nx`; X11 XDND v5, Windows WM_DROPFILES): event `drop` with `paths` (decoded local `file://` paths: `%XX` is decoded, `%2F` becomes `/`, `%00` and `file://other-host/...` are rejected), `urls` (other URIs), `x`, `y`; on X11 also `dragenter`/`dragover`/`dragleave` for highlighting. In Rama: `ramaOn(node, "drop", ...)`.
- Polling (games): `surfaceMouseX/Y(s)`, `surfaceMouseDown(s)`, `surfaceKeyDown(s, "Left")`.
- Misc: `surfaceWidth/Height(s)`, `surfaceTitle(s, title)`, `surfaceGetPixel(s, x, y)`,
  `surfaceSave(s, "frame.png")`, `surfacePostEvent(s, event)` (synthetic input for tests/demos),
  `clipboardGet()` / `clipboardSet(text)`, `clipboardGetImage()` (an image like `imageDecode`, or `null`) / `clipboardSetImage(img)` (new `nx` only), `timeMs()` (milliseconds).
- `NX_HEADLESS=1` - a canvas without a window (tests, CI).
- The new `nx` (nxhost-nx) draws pixel-identically to the C# nx. Window: on Linux - X11 (its own protocol
  client, no Xlib; `DISPLAY`, cookie from `~/.Xauthority`); on Windows - Win32 (user32/gdi32 directly, no WinForms).
  `NX_STAGE_DIR` (the Nx IDE stage), `surfaceDrawFrame` and the clipboard work as in the C# nx. The new `nx` reads
  window events while the program waits for events or polls (`surfaceNextEvent`, `surfacePresent`,
  `surfaceKeyDown`...): a program computing for a long time without these calls won't repaint an uncovered window. The largest
  canvas is 65536 pixels per side and 268435456 pixels in total (1 GB); larger is a catchable `surfaceOpen` error.
- Demo: `nx programs/surface_demo.nx`.

### Built-in Functions
- `print(val)` - console output
- `readLine()`, `readInt()`, `readDouble()` - read from the console; `stdinEnded()` (in `nx`) - `true` once a read hit the end of input: `readLine()` returns `""` both for an empty line and at end of input (`while true { var l = readLine(); if l == "" && stdinEnded() { break } ... }`; the flag is per VM, a `spawn` worker has its own)
- `sqrt(x)`, `sin(x)`, `cos(x)`, `tan(x)`, `asin/acos/atan(x)`, `atan2(y, x)`, `exp(x)`, `log(x)` (natural), `pow(x,y)`, `abs(x)`, `sign(x)` (-1/0/1), `round/floor/ceil(x)`, `clamp(x,min,max)`, `lerp(a, b, t)`, `pi()` - math (angles in radians)
- `structName(v)` - the value's struct name or `null`
- `max/min(a,b)` or `max/min(arr)` - maximum/minimum of two numbers or of an entire array
- `toFixed(x,n)` - number as a string with n digits after the decimal point, e.g. `toFixed(3.14159, 2)` -> `"3.14"`
- `readFile(path)`, `writeFile(path, content)`, `appendFile(path, content)`, `fileExists(path)`, `readLines(path)` - file operations
- `fileIoOpen(path, mode)` -> a file that can be read and written at any offset (`nx` only): modes `"r"`, `"rw"` (must exist), `"rwc"` (create). `fileIoRead(f, offset, n)` -> array of bytes (fewer than `n` - end of file), `fileIoWrite(f, offset, bytes)`, `fileIoSize(f)`, `fileIoTruncate(f, size)`, `fileIoSync(f)` (flush to disk), `fileIoSyncDir(dir)`, `fileIoLock(f, offset, len, mode)` -> `false` if another program holds it (0 - unlock, 1 - shared, 2 - exclusive), `fileIoClose(f)`. `lib/sqlite.nx` is built on these
- `readFileBytes(path)` -> array of bytes 0..255 (any file: images, sound, archives), `writeFileBytes(path, bytes)` / `appendFileBytes(path, bytes)` -> `true`. Every element must be an integer 0..255, otherwise an error is thrown before the file is touched; files up to 256 MB. Respect `NX_SANDBOX=1` like the other file functions. Available in `nx` (all three runtimes), not in native `compile-native` builds. Pairs with `lib/gzip.nx` and `lib/bytes.nx`
- `deleteFile(path)`, `makeDir(path)`, `dirExists(path)`, `deleteDir(path)` (recursive), `listDir(path)` (array of file/directory names inside), `movePath(from, to)` (rename/move a file or directory, never overwrites), `copyFile(from, to)` - files and directories
- `zipCreate(zipPath, sourceDir)` - packs a directory into an archive; `zipExtract(zipPath, destDir)` - extracts the whole archive, returns the file count; `zipEntries(zipPath)` - list of filenames inside WITHOUT extracting; `zipExtractEntry(zipPath, entryName, destPath)` - extracts just one file, returns `true`/`false` (does that entry exist in the archive?)
- `tarExtract(archivePath, destDir[, maxBytes])` - extracts a `.tar` or `.tar.gz` (gzip is detected by the magic bytes `1f 8b`, not by the extension), returns the file count (regular files and hard links; directories and symlinks are not counted); `tarEntries(archivePath)` - array of file names WITHOUT extracting. Streaming, the archive is never read into memory (a ~200 MB Java runtime unpacks in a few seconds); ustar, GNU (long names and links) and pax are supported. A file with any execute bit in the archive gets mode `0755`, the rest `0644` (permissions are not set on Windows, and symlinks are skipped there), directories get `0755`, modification times are not restored; a hard link is extracted as a copy. The archive is treated as untrusted: an entry with an absolute path, `..`, `C:` or `\` in its name, a symlink leading outside `destDir` (the target must be relative, `..` only at the start), an entry written through an already existing symlink, exceeding the unpacked-size limit (`maxBytes`, default 4 GB) or 200000 entries, a path deeper than 128 components or longer than 2048 bytes, `tarEntries` names over 64 MB, sparse files (type `S`, pax `GNU.sparse.*`: "sparse files are not supported"), a bad header checksum, a corrupt or truncated archive (cut in the middle of a record; a clean end on a record boundary without the trailing zero blocks is accepted, like GNU tar; for gzip also the CRC32 of every member, several consecutive gzip members are accepted) is an error (exception) with a `tarExtract: ...` message; whatever was already extracted inside `destDir` stays, nothing is created outside it. `NX_SANDBOX=1` checks both paths. Available in `nx` (all three runtimes: C#, nx-next, nxhost-nx), not in `compile-native`; in system mode use `import "sys/tar"`. An existing file in place of an archive file is removed and created anew (`O_EXCL`), so a hard link in `destDir` to a foreign file never modifies the foreign file, and `hardlink t -> t` does not truncate the file. Limits: path checks are `lstat` + `O_NOFOLLOW`, not `openat`, so there is no protection against another local process swapping a directory for a symlink during extraction (TOCTOU); on Windows the symlink protection in C/nx is weaker (the check follows reparse points). Known differences of the C# reference: it does not notice a missing gzip trailer (8 bytes), and on arm64 (`nxc --arch arm64`) symlinks are not created (the syscall is not mapped)
- `toString(v)`, `toInt(v)`, `toDouble(v)`, `typeOf(v)`, `isNumber/isString/isArray/isBool(v)` - type conversion and checking. `toInt` truncates toward zero (`toInt(-3.7)` -> -3) and does not clip large numbers: the limit is int64, exact up to 2^53 since the number is stored as a double (since 13.12.2026; before that int32, `toInt(2516582400)` gave 2147483647). Numeric strings are always parsed with "." as the decimal separator regardless of the OS locale `Nx` runs under (the process forcibly starts with `CultureInfo.InvariantCulture`) - `toDouble("0.083")` gives the same result on an en-US machine as on a uk-UA one
- Bitwise `& | ^ ~ << >>` work on signed 32-bit integers: the number is taken modulo 2^32 (like `x | 0` in JavaScript), the result is int32, `>>` is arithmetic (sign-preserving), the shift count is taken modulo 32. So the top byte of a 0xAARRGGBB color is `(c >> 24) & 255` (0x96000000 -> 150). There is no unsigned 32-bit result: `2158407112 | 0` -> -2136560183; if you need unsigned, add 4294967296 to a negative value. Before 13.12.2026 numbers outside int32 saturated to 2147483647 (the frozen C# reference still does)
- `charCode(s)` - the code of a string's first character (e.g. `charCode("A")` -> 65); `fromCharCode(code)` - the character for a given code
- `len(v)`, `substring(s,start,len)`, `replace/toUpper/toLower/contains/startsWith/endsWith(s,...)`, `split(s,sep)`, `join(arr,sep)` - strings
- `trim(s)` - strips whitespace from both ends; `repeat(s,n)` - repeats the string n times
- `utf8ByteCount(s)` - the string's real size in UTF-8 bytes. `len(s)` counts characters (.NET `string.Length`, UTF-16 code units), NOT bytes - for Cyrillic/emoji that's almost half the size the string actually takes up on disk or over the network (everything is encoded as UTF-8). A size limit like `if (len(text) > MAX_BYTES)` will systematically let through twice as much Cyrillic text as intended - use this function specifically for a real byte-based limit
- `indexOf(v,item)` - the position of an element/substring (-1 if not found); works for both strings and arrays
- `reverse(v)` - reverses a string or array (doesn't mutate the original array)
- `append(arr,v)`, `pop(arr)`, `insert(arr,i,v)`, `removeAt(arr,i)`, `clear(arr)` - arrays
- `slice(arr,start,end?)` - a sub-array from start to end (or to the end); `unique(arr)` - removes duplicates, keeps order
- `newMap()`, `mapSet(m,k,v)`, `mapGet(m,k)`, `mapHas(m,k)`, `mapRemove(m,k)`, `mapKeys(m)`, `mapValues(m)` - maps/dictionaries
- `sort(arr,cmp)`, `mapArr(arr,fn)`, `filter(arr,fn)`, `reduce(arr,fn,init)` - higher-order functions over arrays
- `toJson(v)`, `fromJson(str)` - serialization to JSON and back
- `sleep(ms)` - pauses execution
- `exit(code)` - immediately terminates the process with the given exit code (lines of code after exit() are never executed) - for CI/scripts that need a specific code (0 for success, anything else for failure), without an artificial throw (which always yields code 1)
- `gc_stats()` - the struct `{allocated, limit, bytesEstimate}` tracking NyxilumLang allocations (arrays/structs/maps) for the current run; `gc_collect()` - forces .NET garbage collection and refreshes the memory estimate; `gc_limit(n)` - sets the allocation-count limit, exceeding it throws an error (can be caught with `try/catch`, or set externally via `NX_GC_MAX_OBJECTS`). Does NOT protect against infinite recursion that allocates nothing (no arrays/structs/maps) - there's a separate call-depth limit for that below.
- Call depth is capped at 10,000 (func, struct method, function value) - a function with no exit condition (e.g. `func f(n) { return f(n+1) }`) throws a `try/catch`-catchable error instead of unbounded memory growth all the way to OOM
- Nesting depth of expressions/blocks and operator-chain length are capped (500) - overly deep parentheses/calls/`if` blocks, or long chains of `+`, `!`, `=`, etc. throw a Runtime Error already at the file-parsing stage, rather than a native stack overflow (which can't be caught by any try/catch, neither in NyxilumLang nor in .NET)
- `dbOpen(path)` - opens (or creates) a persistent [NyxilumDb](https://github.com/Faneraiy14/NyxilumDb) KV store in the directory at `path`; `dbSet(db,k,v)`, `dbGet(db,k)` (string or `null`), `dbHas(db,k)`, `dbDelete(db,k)` - values in v1 are strings only; `dbKeys(db,prefix?)` - array of keys (optionally filtered by prefix); `dbCount(db)`; `dbCheckpoint(db)` - forces compaction; `dbClose(db)` - closes the database (compacts the WAL if it's non-empty)
- (nx 1.x only) `createCanvas(title,w,h)`, `clearCanvas`, `drawRect`, `drawCircle`, `drawLine`, `drawText`, `presentCanvas`, `canvasShouldClose`, `closeCanvas` - 2D graphics
- (nx 1.x only) `project3D(canvas,x,y,z,camDistance)` - projects a 3D point into 2D for rendering 3D scenes
- (nx 1.x only) `guiWindow(title,w,h)`, `guiLabel(text,x,y,w,h)`, `guiButton(text,x,y,w,h)`, `guiTextBox(x,y,w,h)` - Windows Forms windows
- (nx 1.x only) `guiAdd(parent,child)` - adds an element to a window; `guiSetText(control,text)`/`guiGetText(control)` - set/read text
- (nx 1.x only) `guiOnAction(button,fn)` - invokes the NyxilumLang function `fn` on click (a plain function value, like in `sort(arr,cmp)` — no parentheses, not a name string)
- (nx 1.x only) `guiShow(win)` - shows the window (blocks until it's closed)
- (nx 1.x only) `isKeyDown(key)`, `isMouseDown(canvas)`, `getMouseX/Y(canvas)` - input for a window
- `randomInt(min,max)`, `randomDouble(min,max)`, `secureRandomBytes(n)` (cryptographically secure bytes 0-255 for keys/salts/nonces), `pbkdf2Native(password, salt, iterations, len)` (OS PBKDF2-HMAC-SHA256, byte arrays), `now()`, `today()`, `timestamp()` - utilities
- `formatDate(timestamp, format?)` - converts a Unix timestamp (seconds) into a string in any format (.NET custom date format, e.g. `"dd.MM.yyyy HH:mm"`); without `format` - the same look as `now()`; `parseDate(str, format)` - the reverse operation, a formatted string back into a Unix timestamp; throws an error if the string doesn't match the format
- `osPlatform()`, `osArchitecture()`, `osMemory()`, `osCpuCount()`, `osEnv(name)`, `osCwd()` - system information
- `osProcessList()` - array of every OS process (not just child ones like `procRun`/`procStart`), each `{pid, name, memMB, cpuPercent}`; `cpuPercent` is computed the way `top`/`htop` do it - two `TotalProcessorTime` samples with a ~200ms pause between them, so the call isn't instant. Processes that exited between the two samples are simply skipped, they don't fail the call
- `osDiskFree(path?)` - `{freeGB, totalGB}` for the volume containing `path` (defaults to the current directory)
- (nx 1.x only) `notify(title, message)` - a native OS push notification (not the app's own window - a real bubble on top of everything else, like in messenger apps): `notify-send` on Linux, `osascript` on macOS, a `NotifyIcon` balloon via PowerShell on Windows
- `procStart(cmd, args?, options?)` - launches an external OS process and returns a handle right away, NOT waiting for completion (`args` - array of strings, `options` - a map with `cwd`/`env`/`interactive` (stdin open for `procWrite`)/`rawArgs` (the argument string passed as is, e.g. `cmd.exe /s /c "..."` on Windows)); a child `nx` started with `env` `NX_EXIT_WITH_PARENT=1` exits by itself when the parent process is gone; `procRun(cmd, args?, options?)` - the same, but BLOCKS until completion and returns the map `{exitCode, stdout, stderr}`; on Windows a console child of a windowed (console-less) program starts without its own black window, while a child of a console program shares our console; `procWait(h)` - waits for an already-started `procStart` to finish, returns the exit code; `procIsRunning(h)`, `procKill(h)`, `procPid(h)`, `procExitCode(h)` (`null` while the process is still running); `procOutput(h)`/`procErrorOutput(h)` - everything the process has written to stdout/stderr SO FAR (can be re-read repeatedly while the process is still running). Always forbidden in the sandbox (`NX_SANDBOX=1`)
- `httpGet(url)`, `urlStatus(url)` - HTTP requests
- `httpPost(url, body)` - a POST request with body `body` (Content-Type `application/json`), returns the response body as a string
- `httpRequest(url, method, body?, headers?)` - a request with an arbitrary method (`"PUT"`, `"DELETE"`, `"PATCH"`, etc.), returns the map `{status, body}`; `headers` - a map (`newMap`/`mapSet`) for headers like `Authorization`
- `wsConnect(url)` - opens a WebSocket connection (`wss://`/`ws://`); `wsSend(ws, text)` - sends a text message; `wsReceive(ws, timeoutMs?)` - blocks until the next message or the timeout (in which case it returns `null`, and the connection itself remains fully usable - you can keep calling wsSend/wsReceive/wsClose as normal); throws an error (catch with `try/catch`) if the connection was closed by the server; `wsClose(ws)` - closes the connection (5s timeout waiting for a close frame in response - if the other side doesn't respond, the socket is closed locally regardless, instead of blocking the script forever)
- `httpServer(port, handler, wsHandler?)` - an HTTP server; `handler(request)` is invoked for every regular request with a SINGLE map `{path, method, body, query, headers}` (`body` - the POST/PUT request body, `headers` - a map of request headers). The response is either a plain string (status 200, `text/html`) or a map `{status?, body?, contentType?}` for full control. The optional third argument `wsHandler(ws, request)` - requests with `Upgrade: websocket` are accepted as WebSocket connections (the same `ws` as in `wsConnect()` - the same `wsSend`/`wsReceive`/`wsClose` work on it); each connection runs on its own thread with its own VM, so a long-lived WS doesn't block other clients from connecting. Blocks forever (Ctrl+C to stop)
- `regexTest(s, pattern)` - whether the string matches the regex pattern (bool); `regexMatch(s, pattern)` - the first match or `null`; `regexFindAll(s, pattern)` - array of all matches; `regexReplace(s, pattern, replacement)` - replaces all matches
- (nx 1.x only) `guiWindow(title, w, h)`, `guiButton(text, x, y, w, h)`, `guiShow(win)` - GUI (experimental)
- `tcpConnect(host, port)` -> connection; `tcpSend(conn, bytes)`; `tcpReceive(conn, n)` - exactly `n` bytes (blocks; throws if the connection closed); `tcpStartTls(conn, host, verify?)` - upgrade to TLS mid-connection (`verify=false` - skip certificate check); `tcpClose(conn)`. Bytes are arrays of numbers 0..255. Deliberately just the network "door": protocols (`lib/postgres.nx`, `lib/mysql.nx`) and crypto (`lib/crypto.nx`) are written in NyxilumLang itself
- Proxy (`nx` only): environment variable `NX_SOCKS5=host:port` routes `httpFetch` and `tcpConnect` through a SOCKS5 proxy (no password; the target name goes to the proxy, which does DNS; an unreachable proxy is an error, never a direct connection). At run time - `extern func netSetProxy(v)`: `netSetProxy("127.0.0.1:1080")` - via the proxy, `netSetProxy("")` - direct (whatever `NX_SOCKS5` says), `netSetProxy(null)` - back to `NX_SOCKS5`; a bad format throws and leaves the state unchanged; applies to new connections (open ones stay as they were); forbidden under `NX_SANDBOX=1`; `wsConnect` does NOT use the proxy yet (neither `NX_SOCKS5` nor `netSetProxy`) - it connects directly. This is how the Zaslin browser toggles "via Zaslin" without a restart
- `httpServer` listens on `localhost` only; `NX_HTTP_HOST=0.0.0.0` in the environment - all interfaces (needed in Docker / on hosts like Render)
- ⚠️ `substring(s, start, length)` - the third argument is a LENGTH (like C#), while `slice(arr, start, end)` takes an END index

### Fast loops - automatic, nothing to mark
`nx` translates long-running loops and frequently called functions into machine code while the program runs (x86-64: Linux,
Windows, macOS; ARM64: Linux, macOS). You do not have to do anything, and the result is always the same as without it. What gets faster:
numbers, `true`/`false`, arrays (`a[i]`, `len(a)`, `m[i][j]`, `append`), struct fields and methods, maps, going through a
string and comparing strings, conditions, calls to your own functions and lambdas, including the ones `sort` or `mapArr`
call. New arrays, structs and joining strings gain too, 2-4 times. Most built-ins take as long as before, but a loop with
them inside is still faster. `print`, files and functions with `try` run as usual. For the best speed keep one type per variable: a loop where `x` is now a
number, now a string goes back to the ordinary way each time. There is no machine code in the sandbox
(`NX_SANDBOX=1`). `NX_FAST=0` in the environment turns it off everywhere.

### System mode: calling the OS's foreign libraries (`sys/dyn`, S10; Linux x86-64)
A program built by `nxc` (the static "like C" mode) can load a system `.so` at run time and call its functions
through the C ABI - needed only for the graphics driver (OpenGL: `libGL.so.1`, window - `libX11.so.6`):

```
import "sys/dyn"
var libm = dynOpen("libm.so.6")                  // 0 - failed, the reason is dynError()
dynBegin(dynSym(libm, "pow"))                    // dynSym(h, name) -> address, 0 - no such symbol
dynD(2.0)                                        // double in xmm; dynF(x) - float (32 bit!), dynInt(v) - integer/pointer
dynD(10.0)
dynRun()                                         // rax; a floating-point result - dynRetD() / dynRetF()
print(dynRetD())                                 // 1024
dynCall(dynSymG("abs"), -5, 0, 0, 0, 0, 0)       // up to 6 integers/pointers; dynSymG - a symbol from libc/already loaded libs
```
`dynCallSig(fn, "idf", args)` - the same with a signature string (`i` integer, `d` double, `f` float; `args` is a
`ptr<int64>`, floating-point values as raw bits `float64Bits(x)` / `dynBitsF(x)`). Integer arguments beyond six and
floating-point ones beyond eight go to the stack by themselves (up to 32 words); `al` is set for variadic functions.
Extension addresses for GL come from `glXGetProcAddressARB`. How it works: a program that imports `sys/dyn` is built as
a DYNAMIC ELF (`PT_INTERP /lib64/ld-linux-x86-64.so.2`, `DT_NEEDED libc.so.6`; glibc 2.34+ required) - ld.so starts
libc before `_start` and fills in the addresses of `dlopen`/`dlsym`; every other `nxc` program stays static.
Evaluate arguments BEFORE `dynBegin` (`dynCall`/`dynSym` inside `dynBegin..dynRun` are safe - they have their own block - but a second `dynBegin` wipes the first). A null function address, `dynInt` without `dynBegin`, or a signature letter other than `i/d/f` prints a diagnostic and `exit(1)`; `args` of `dynCallSig` must have at least as many elements as letters. Only `nxc --elf` builds it (`--obj` is an error). Signals with libc handlers may land on a `spawn` thread (no libc TLS) - do not enable them in such a program. `tls()` together with `sys/dyn` is a compile error. A C call from a `spawn` thread prints a diagnostic and `exit(1)` instead of crashing. `nx` exits via a plain `exit_group`: before it (end of `main` and `exit()`, not from threads) `fflush(NULL)` flushes libc stdio (`dynFlush()` by hand), so C `printf` shows up after nx `print` when stdout is not a terminal (libc buffer). `fork()` and C: the child has another pid - do not call C there. `exit()` from a `spawn` thread does not flush libc stdio (the exit hook runs only on the main thread). Do NOT mix nx `alloc`/`free` with libc `malloc`/`free`. `dynError()` returns a copy. Limits: C functions only from the main thread (`spawn` threads have no libc TLS), no callbacks from C into
NyxilumLang, no structs by value, don't use `tls()` in such a program. Example - `tests/systems/gl_triangle.nx`
(run it only in a virtual screen: `bash tests/systems/gl_triangle.sh`).

### Text on pictures and writing PNG (`sys/ttf`, `sys/pngenc`)

`import "sys/ttf"` draws text with any TrueType (`.ttf`) font into an ARGB pixel buffer; `import "sys/pngenc"` writes such a
buffer as PNG (`sys/image` reads PNG, JPEG and WebP into the same kind of buffer). Both are our own code, no libraries:

```nx
import "sys/std"
import "sys/ttf"
import "sys/pngenc"

func main() {
    var n: int64 = 0
    var file = fileReadAll("font.ttf", addr(n))
    var font = ttfOpen(file, n)             // null - not TrueType or damaged
    var px: ptr<uint32> = asptr(alloc(400 * 100 * 4))
    for i in 0..400 * 100 { px[i] = 0xFF14141C }
    ttfText(font, px, 400, 100, 20.0, 60.0, 40.0, 0xFF2ECC71, "Hello!")
    pngSave("hello.png", px, 400, 100)
    free(px)
    ttfFree(font)
    free(file)
}
```

`ttfText(font, px, w, h, x, y, size, color, text)`: `(x, y)` is the start of the baseline, `\n` starts a new line, everything
outside the picture is clipped; it returns the width. `ttfWidth(font, size, text)` only measures (to centre a title),
`ttfAscent` and `ttfLineHeight` help with vertical layout. Not supported: `.otf` with CFF outlines, `.ttc`, GPOS kerning.

### Sound in system mode (`sys/sound`, S10; Linux x86-64)
`import "sys/sound"` - PCM output through `libasound.so.2` (ALSA; PipeWire and PulseAudio work through it via the
`pipewire-alsa`/`pulse` plugins; raw `/dev/snd` would take the device away from PipeWire). Format: signed 16-bit,
interleaved, 1-2 channels. `soundOpen(rate, channels, latencyMs) -> h` (0 - failed, `soundError()` gives the reason;
device `"default"`), `soundOpenDev("device", ...)` (`"null"` - silent, for tests), `soundWrite(h, ptr<int16>, frames) -> written`
(blocks while the buffer is full; an `-EPIPE` underrun is repaired with `snd_pcm_recover`; a frame = one sample per channel),
`soundAvail(h)`, `soundDrain(h)` (plays out and re-arms the device for new writes), `soundClose(h)` (plays out the buffer first; a second call and `soundClose(0)` are safe), `soundAvailable()` (is libasound there?). On failure `soundWrite` returns a negative code (text - `soundError()`) and the frames already written by that call are not counted; `h == 0` and a closed handle give -22. Latency 1..10000 ms. The `sys/dyn` rules apply
(main thread only). Test - `tests/systems/46_sys_sound.nx`, on the `null` device only.

### Windows registry, services and rights (`sys/win`, S10; Windows x64)

Windows API wrappers over `sys/dyn`: the same build (`nxc --pe --target windows-x64`) and the same rules (main thread only). On other OSes the functions return failure (0, `false`, `null`) and `winLastError()` is 50.

```
import "sys/win"

var key = "Software\\MyApp"
var old = winRegType(WIN_HKCU, key, "Mode")         // -1 - no such value (for undo)
winRegSetDword(WIN_HKCU, key, "Mode", 1)            // the key is created as needed
print(winRegGetDword(WIN_HKCU, key, "Mode", 0))
if old == -1 { winRegDeleteValue(WIN_HKCU, key, "Mode") }
print(winSvcState("SysMain") == WIN_SVC_RUNNING)
if !winIsAdmin() { winRunAsAdmin("C:\\path\\app.exe", "--elevated") }
```

Strings: `winWide(s)` (UTF-8 -> NUL-terminated UTF-16, `alloc`; invalid UTF-8 gives `null`, code 1113), `winUtf8(w)`, `winWideLen(w)`. Registry (roots `WIN_HKCU`, `WIN_HKLM`, `WIN_HKCR`, `WIN_HKU`; always the 64-bit view, as in regedit; `name = ""` is the default value): `winRegType`, `winRegGetDword(root, path, name, def)`, `winRegGetStr` (REG_SZ / REG_EXPAND_SZ, not expanded), `winRegSetDword`, `winRegSetStr`, `winRegDeleteValue` (a missing value is `true` too), `winRegKeyExists`, `winRegDeleteKey` (empty keys only), raw `winRegRead`/`winRegWrite`. Services (short name, as in `sc.exe`): `winSvcState` (`WIN_SVC_STOPPED`, `WIN_SVC_RUNNING`...; 0 - failed, 1060 - no such service), `winSvcStartType` (`WIN_SVC_AUTO`, `WIN_SVC_DEMAND`, `WIN_SVC_DISABLED`...; -1), `winSvcSetStartType`, `winSvcStart`, `winSvcStop` (they only send the command). Rights: `winIsAdmin()`, `winRunAsAdmin(exe, args)` (UAC prompt). Errors: `winLastError()` is the Win32 code, `winErrorText(code)` the OS text (`alloc`). An own Windows service (ServiceMain) is not possible yet: `sys/dyn` has no callbacks from C.

### Safe slices and strings (`import "sys/slice"`; system mode)
`ptr<T>` does not know its length, so `p[i]` out of bounds silently corrupts memory. `Slice<T>` keeps the data and the
length together, and `s[i]` and `s[i] = v` check the bounds: an index outside `0..len-1` (negative too) is not silent
corruption but an error with the place in the program and exit code 1.

```
import "sys/slice"

func main() -> int32 {
    var s = sliceMake(3, 0)          // 3 int64 elements, all 0
    s[0] = 10
    var mid = s.sub(1, 3)            // a part without copying
    print(mid.len)
    var name = strOf("Привіт")       // a string is Slice<uint8>, length in UTF-8 bytes
    print(strHas(name, strOf("віт")))
    print(s[3])
    return 0
}
```

```
Помилка виконання (main.nx, рядок 10): індекс 3 поза межами зрізу (довжина 3)
```

Slices: `sliceMake(n, v)` (the element type comes from `v`: `sliceMake(8, uint8(0))`), `sliceOf(p, n)` (over existing
memory: only the caller knows the bounds), `s.len`, `s.sub(from, to)`, `s.copy()`, `s.fill(v)`, `s.release()`,
`sliceSame(a, b)`, `sliceFind(s, v)`. Strings (`Slice<uint8>`): `strOf("...")`, `strJoin(a, b)`, `strHas`,
`strFindStr`, `strHead`, `strToC(s)` (a NUL-terminated copy for functions that take `ptr<uint8>`), `strPrint(s)`. nxc
inserts the check only for `Slice` from this library: programs without it are built as before. Works with `-O`,
`--check`, on Linux, Windows, macOS and ARM64. `s.data[i]` is a raw pointer, unchecked.

### Function contracts (`requires`, `ensures`, `old`)
Between a function's signature and its `{` you can write conditions the function promises to keep. `requires` is a
precondition: it is checked right after entry and sees the parameters (if it fails, the caller is at fault). `ensures`
is a postcondition: it is checked at every exit, once the return value is computed but before `defer`; it sees the
parameters (as they are at exit), globals and `result`, the value being returned (if it fails, the function itself is
at fault). Any number of conditions, each a `bool`:

```
func div(a: int64, b: int64) -> int64
    requires b != 0
    ensures result * b <= a
{
    return a / b
}

func clamp(x: int64, lo: int64, hi: int64) -> int64 requires lo <= hi ensures result >= lo && result <= hi {
    ...
}
```

A violation stops the program with exit code 1 and writes to stderr which condition failed and the parameter values
(integers, `bool`, floats approximately, pointers; for `ensures` also `result`):

```
Помилка виконання (div.nx, рядок 2): порушено передумову функції div: requires b != 0
  значення: a = 7, b = 0
  передумову має виконати той, хто викликає функцію
```

Works with methods (conditions see `self`), generics `func f<T>` and enums, with `-O`, `--check`, on Linux, Windows,
macOS and ARM64. `requires` and `ensures` are not keywords: you can still use them as variable names.
`nx compile-native file.nx -o program --no-contracts` (or `nxc --no-contracts`) builds without the checks: conditions are
parsed, but no code is generated for them. The idea comes from Anthropic's Rattle language. Example:
[native-examples/contracts/](native-examples/contracts/).

`old(x)` in `ensures` is the value of the expression `x` on entry to the function (computed once, right after
`requires`). It lets you say how the function changes state, and the violation report shows these values too:

```
func Account.deposit(amount: int64)
    requires amount > 0
    ensures self.balance == old(self.balance) + amount
{
    self.balance = self.balance + amount
}
```

```
Помилка виконання (bank.nx, рядок 12): порушено післяумову функції Account.deposit: ensures self.balance == old(self.balance) + amount
  значення: amount = 30, old(self.balance) = 150
  післяумову має виконати сама функція - помилка в її тілі
```

`old` works only in `ensures`, with one expression and no nested `old`; in system mode for numbers, `bool` and pointers
(for a struct use `old(p.field)`). A function named `old` outside contracts is still allowed.

Contracts also work in dynamic mode (`nx file.nx`, bytecode): the conditions are the same, and a violation is an
ordinary runtime error (`throw` with the same text), so it shows in the traceback and the caller's `catch` can catch it.
A `return` inside `try` checks `ensures` the same way: the function's own `catch` does not catch the violation. For a
list or a map `old(x)` keeps the same reference, not a copy: to compare, use `old(len(xs))`.

#### Proving before the program runs (`--prove`, system mode)
The compiler proves or refutes simple contracts at build time, with no flags needed:

- **proven** (true for any values): the `ensures` is not checked at run time, the check disappears from the program;
- **violated** (if execution gets here, the condition is false): a warning with file and line, the program still builds;
- **unknown**: as before, a run-time check.

`nx compile-native file.nx -o program --prove` (or `nxc --prove`) turns violations into build errors and prints a report:

```
prove.nx:52: помилка: виклик div порушує передумову: requires b != 0
    print(div(10, 5 - 5))
    видно ще до запуску (a = 10, b = 0): дійде виконання сюди - програма зупиниться з помилкою
nxc --prove: доведено: 7, порушено: 1, перевірятиметься під час роботи: 1
  prove.nx:39: функція absv: ensures result >= 0
```

The first step is deliberately small. It proves comparisons of integers, `bool` and pointers against `null`, joined with
`&&`, `||`, `!`, where the values are sums and differences of variables and constants, or multiplication, division,
remainder and shift by a constant. It follows `if`, `for`, `while` (a counter that only grows or only shrinks), early
`return` and `break`, `const`, and what the `ensures` of called functions promise. Overflow counts: `x + 1 > x` is not
proven, because it is false for the largest `int64`; narrow `x` with a `requires`.

Not proven: fields and `p[i]`, globals, floats, a product of two variables, a variable whose address is taken (`addr`),
calls to generics, functions with `asm`, lambdas or a very large body. `requires` is always checked on entry, even when
every call is proven: the function may also be called through `funcaddr`, from a thread or from C. There is one
assumption: the program does not corrupt its own stack through raw pointers. Dynamic mode has no proving yet.

### Build cache (`--cache`, `NXC_CACHE`; system mode)
`nxc ... --cache DIR` or the `NXC_CACHE=DIR` variable (also seen by `nx compile-native`) turns on the build cache. If
neither the arguments, nor nxc itself, nor any file it read (the program, its `import`s, the prelude) changed, nxc does
not compile again and takes the ready output from the cache: for nx (about 100 files) 11 ms instead of 1.7 s. A new
package in `nx_modules/` that shadows a library also triggers a new build. After an edit the program is built again,
but with `-O` (which `nx compile-native` turns on) the optimized text of every unchanged function comes from the cache.
`--no-cache` turns it off, `--time` prints phase timings (parsing, code generation, assembler) to stderr. Without
`--cache` and `NXC_CACHE` nxc works as before. The cache folder is never cleaned automatically: just delete it.

### The `nx learn` course (system mode)
Learn by solving tasks in the terminal (the course is in Ukrainian):
```
nx learn          # the current task: explanation, your file, how to run it
nx learn check    # check your code
nx learn hint     # a hint (the next one each time)
nx learn list     # all tasks and progress;  nx learn go 14 - jump;  nx learn reset - start the task over
```
Your code and progress live in `~/nx-learn` (or `NX_LEARN_DIR`). The checks also catch out-of-bounds access, leaks and
endless loops.

`nx native file.nx [args]` builds a file in system mode and runs it at once with memory checks (`--check`);
`nx native --fast file.nx` builds without them, optimized. With `--check`, division by zero and endless recursion (Linux)
report the line as well.

`import "sys/input"` reads the keyboard: `inputLine()` (a newly allocated line, or `null` at the end of input),
`askInt("How many? ")` (asks until it gets an integer), `textToInt(s, addr(n))`, `inputEnded()`.

### Character literals (`'a'`)
`'a'`, `'\n'`, `'ї'` are the character's code as an ordinary number (both modes): `'c' - 'a'`, and in system mode `if s[i] == ' ' { ... }`.
In dynamic mode `s[i]` is a one-character string, so write `s[i] == " "` or `charCode(s[i]) == ' '` there.
Escapes: `\n \t \r \0 \\ \' \"`. In system mode the literal takes the type it is used with; a code above 255 in a `uint8`
is a compile error.

### When memory runs out (system mode)

A small `alloc`/`new`, `spawn` and everything that grows by itself (`Vec`, `StrBuf`, `Map`, `Json`, strings, reading a whole file) always
get their memory: if the system has no more, the program writes "Забракло пам'яті: система більше не дає її програмі"
(out of memory) to stderr and exits with code 1. A large block (over ~64 KB) you ask for yourself is different: `alloc`
and `realloc` return `null` and the program may do without it, so check that result.

### Numbers and enums: no silent substitutions (system mode)
A constant that doesn't fit its type is a compile error for every size, `int64` included: `9223372036854775808` and
above can only be written where a `uint64` is expected (`var u: uint64 = 18446744073709551615`,
`uint64(9223372036854775808)`). `0x...` spells bits: `0xFFFFFFFFFFFFFFFF` is allowed in an `int64` too (it is -1).

An enum is a type of its own: neither a number nor a variant of another enum can be assigned to its variable or field,
stored through a pointer, or compared with it. Conversions are explicit: `Day(1)`, `int64(day)`.

### `for x in list` (system mode)

Besides `for i in 0..n`, a loop can walk any structure that has an integer field `len` and a method `get(i)`: `Vec` from
`sys/std`, or your own `List<T>` (`len` and the index of `get` must have the same type):

```nx
for name in names {
    print(name)
}
```

The list expression is evaluated once and `len` is read once, before the first step: elements added inside the body are not
visited, and the body must not remove elements (the index would run past the end). `x` is a copy of the element (for a list of pointers - a copy of the pointer). A bare pointer has no length, so for
an array write `for i in 0..n { ... a[i] ... }`.

### Private names: `private` (system mode)

`import` merges all files into one program, so two files with a `helper` each used to collide. A top-level declaration
marked `private` is visible only in its own file, like `static` in C:

```nx
private var count = 0
private const STEP = 2
private struct Buf { n: int64 }
private func helper(x: int64) -> int64 { return x + STEP }
```

Works for `func`, `unsafe func`, `struct`, `var`, `const` and `enum`. Another file may have its own `count`, `helper` or
`Buf`, private or not. A single method cannot be private (make the struct private), neither can `main`. `private` is not
a reserved word: a variable, field or function named `private` still works.

### Unsafe operations: `unsafe { }` and `nxc --safe` (system mode)
System mode has raw pointers, and a mistake with them (out of bounds, use after free) breaks a program silently.
This is the first step towards memory safety by default: such places can be marked, and the compiler finds the ones
that are not.

```
unsafe func copyRaw(dst: ptr<uint8>, src: ptr<uint8>, n: int64) {
    memcpy(dst, src, n)
}

func main() -> int32 {
    var p: ptr<int64> = asptr(alloc(80))
    unsafe {
        p[3] = 7
    }
    free(p)          // nxc --safe: "free - raw memory"
    return 0
}
```

`nxc file.nx ... --safe` (or `nx compile-native file.nx -o program --safe`) prints to stderr every unsafe place outside
`unsafe { }` and `unsafe func`, with the line of code: indexing without a bounds check (`p[i]`), pointer arithmetic
(`p + 3`), `asptr` from a number, `free`/`realloc`/`memcpy`/`memmove`/`memset`, `syscall`/`asm`. The program is built the
same (byte for byte) and the exit code is 0: it is a hint, not a ban. Without `--safe` nothing changes, and `unsafe { }`
is a plain block. Preludes and the standard library are trusted and not reported. `unsafe` is not a keyword, so it can
still be a variable name. System mode only for now: dynamic mode has no pointers, and `unsafe { }` there is a clear
error. The next step is safe bounds-checked slices and safe strings, so that ordinary code no longer needs `p[i]`.

## How to Run
After installation (see INSTALL.md), the `nx` command is available on any
platform (Windows/Linux/Mac) — pass it a file path:
`nx program.nx`

Other commands:
- `nx --env K=V [--env K=V ...] file.nx ...` (since 13.12.2026) - set environment variables via arguments (before everything else; visible to `osEnv` and to `nx` itself, e.g. `NX_STAGE_DIR`); the last value wins and overrides the real environment. Needed on Android: the JNI bridge does not pass the process environment to `libnx.so`, so the host (Rama) passes the screen size and folders this way. On Linux child processes do not inherit these values; on Windows they become the real process environment
- `nx update-self [--check] [--force]` - update nx itself (and Nx IDE, `lib/`, docs next to it) to the latest NyxilumNode release
- `nx ide [folder]` - Nx IDE: a blocks (Scratch-like) + code environment with lessons and examples (shipped in the NyxilumNode release; from a clone - `NX_IDE_HOME=/path/to/NyxilumIDE nx ide`)
- `nx format program.nx` - print the code with consistent indentation and spacing; `nx format -w a.nx b.nx` rewrites the files. Comments, strings and line breaks stay exactly as written, extra blank lines collapse into one. The result is compared token by token with the original, so formatting never changes what the program does; a file that does not parse is left alone (exit code 1).
- `nx lint program.nx` - check the code for common mistakes (unused variables, overly long lines, empty blocks)
- `nx check program.nx` - Lexer+Parser only (no Compiler/VM) - "is the syntax even valid", with no side effects; prints `OK` or `Parse Error: ...`
- `nx ast program.nx` - the AST in the canonical JSON schema `{"type","line","attributes","children"}` (`AstJsonDumper.cs`) - the same format that `PhpProvider` in [anylint](https://github.com/Faneraiy14/anylint) emits from the `nikic/php-parser` tree, so the analyzer's structural rules (dead-code-after-return, empty-catch) work on `.nx` files with zero changes to their own code, via `NyxilumProvider`
