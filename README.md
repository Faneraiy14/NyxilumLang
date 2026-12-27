# NyxilumLang

*[Українською](README.uk.md)*

A programming language built from scratch: a bytecode compiler, a stack-based
virtual machine, and a standard library of more than 200 built-in functions — everything
from math and strings to HTTP, graphics, and keyboard input.

Part of [Nyxilum](https://github.com/Faneraiy14/portfolio/blob/main/NYXILUM.md), my personal software brand.

**The language is self-hosted**: `selfhosted/` contains an interpreter for
NyxilumLang, written **in NyxilumLang itself**, capable of running programs
with recursion, structs, methods, arrays, and closures.

```nx
func factorial(n) {
    if (n <= 1) { return 1 }
    return n * factorial(n - 1)
}

func makeCounter() {
    var count = 0
    return func() {
        count = count + 1
        return count
    }
}

func main() {
    print(factorial(6))        // 720

    var counter = makeCounter()
    print(counter())           // 1
    print(counter())           // 2
}
```

## Quick Start

Learn the language in the terminal: `nx learn` (42 tasks in Ukrainian with automatic checks, hints and progress).

Prebuilt binary (no .NET required) — see [INSTALL.md](INSTALL.md), available
for Windows, Linux, and Mac.

Try it without installing — the browser playground: [playground/](playground/README.md)
(nyxvm in WebAssembly, a static page).

From source — **no .NET needed** (since H8, see [H8_AUDIT.md](H8_AUDIT.md)): a C compiler
and CMake build `nx` (the VM `nyxvm` + host `nxhost`); the tools (`format`, `lint`,
`check`, `install`, REPL, `compile-native`) are written in NyxilumLang itself and built by
the self-hosted compiler `nxc`, which bootstraps from a released seed (Linux x86-64):

```bash
cmake -S nxhost -B nxhost/build -DCMAKE_BUILD_TYPE=Release && cmake --build nxhost/build
sh tools/build_tools.sh              # -> nxhost/build/tools/ (next to nx-next)
nxhost/build/nx-next examples.nx     # in the tree the binary is still called nx-next
```

The original C# implementation (`src/`) is **frozen** (tag `cs-final`): it is kept as the
reference for tests (`tests/golden/`) and for what the new `nx` does not have yet —
Nx IDE, `gui*` (all of `surface*` - X11 windows on Linux, Win32 windows on Windows, the IDE stage, the clipboard - is already in `nx`, and so are `pty*` and the `NX_DEBUG` debugger), old native targets (i386, ARM64, NyxOS).
Building it still needs the [.NET SDK 10](https://dotnet.microsoft.com/download):
`dotnet build src/NyxilumLang -f net10.0 -p:EnableWindowsTargeting=true`.

Windows:

```powershell
powershell -ExecutionPolicy Bypass -File install-nx.ps1
```

Linux/Mac (GUI works via a built-in X11 implementation; only 2D/3D canvas
graphics is Windows Forms only — the rest of the language works the same
everywhere):

```bash
bash install-nx.sh
```

Both scripts first look for the `Nx` binary next to them (as in a release
archive), then for a C# build in `src/NyxilumLang/bin/...`, and register the
global `nx` command. They don't pick up the from-source `nxhost/build/nx-next`;
run that one by its path, as above.
After that — open a new terminal window and run:

```bash
nx myprogram.nx
```

## Language Features

| Feature | Example |
|---|---|
| Variables, `null` | `var x = 10`, `var n = null` |
| String interpolation | `"Hello, ${name}! You are ${age} years old"` — any expression works inside `${...}` |
| Functions, recursion | `func add(a, b) { return a + b }` |
| Closures | `var f = func() { return count }` |
| Functions as values | `var op = sqrt`, `sort(arr, cmp)` |
| Structs and methods | `struct Point { x, y }`, `func Point.len() {...}` |
| Inheritance | `struct Dog extends Animal { ... }`, `super.method(...)`, polymorphism by default |
| Maps | `newMap()`, `mapSet`, `mapGet`, `mapKeys` |
| Arrays | `[1, 2, 3]`, `arr[0]`, `append(arr, 4)` |
| Loops | `for i in 0..10`, `for x in arr`, `while` |
| `break` / `continue` | work in all loops, including nested ones |
| Cyrillic in identifiers | `func привітати(імя) { ... }` |
| Errors | `try { ... } catch (e) { ... }`, `throw`, messages include the line number |
| Modules | `import "helpers.nx"`, selective `import "helpers.nx" { func1, func2 }` |
| Higher-order | `mapArr`, `filter`, `reduce`, `sort` |
| GC tooling | `gc_stats()`, `gc_collect()`, `gc_limit(n)` |
| Speed | hot loops and functions turn into machine code by themselves; `NX_FAST=0` disables it |
| Files and directories | `deleteFile`, `makeDir`, `dirExists`, `deleteDir`, `listDir` |
| Archives | `zipCreate`, `zipExtract`, `zipEntries`, `zipExtractEntry` |
| Tar / tar.gz | `tarExtract`, `tarEntries` |
| Built-in database | `dbOpen`, `dbGet/dbSet/dbHas/dbDelete`, `dbKeys`, `dbCount` — persistent KV store with WAL |
| Concurrency | `spawn(fn, ...args)`/`workerJoin(w)` — isolated workers; `newChannel`/`channelSend`/`channelReceive` |
| External OS processes | `procStart`/`procRun` (launch), `procWait`/`procIsRunning`/`procKill`, `procOutput`/`procErrorOutput` — a real child process (not a worker) |

The standard library covers math, strings (including `trim`, `repeat`,
`indexOf`, `reverse`), arrays (`slice`, `unique`, `indexOf`, `reverse`),
maps, JSON, files, time, HTTP requests, 2D canvas graphics (Windows Forms
only), keyboard input, and GUI windows (Windows Forms on Windows, a
built-in X11 implementation on Linux/Mac) with working buttons (`guiWindow`,
`guiButton`, `guiOnAction` — the click actually invokes a NyxilumLang function).
Canvas graphics and `gui*` are in the frozen C# implementation only; the new
`nx` draws windows through `surface*` (X11 on Linux, Win32 on Windows, AppKit on macOS).

### External Processes

A real OS process (in the new `nx` — `nxhost/proc.c` / `nxhost-nx/hostproc.nx`, in the
frozen C# implementation — `System.Diagnostics.Process`), cross-platform (unlike GUI, it
works the same on Windows/Linux/Mac) — without it, writing something like a
launcher (start `java -jar ...` and monitor it) would have been impossible:

```nx
// Blocking - waits for completion and returns the result right away
var r = procRun("java", ["-version"])
print("code: " + toString(r.exitCode) + ", stderr: " + r.stderr)

// Non-blocking - for long-running processes (the game itself), the script keeps going in parallel
var game = procStart("java", ["-jar", "server.jar"])
while (procIsRunning(game)) {
    print(procOutput(game))   // everything the process has output SO FAR
    sleep(1000)
}
print("game exited with code " + toString(procExitCode(game)))

// procKill(game) - force-terminate (along with child processes)
```

Options as the third argument (`procStart`/`procRun`, like headers in
`httpRequest`) — a map with `cwd` (working directory) and `env` (a map of
environment variables for the process). In the sandbox (`NX_SANDBOX=1`),
launching processes is always forbidden, no exceptions — it's the broadest
access of all, since it bypasses both the filesystem and network restrictions.

### Files, Directories, and Archives

Previously, the only file operations available were
`readFile`/`writeFile`/`appendFile` — there was no way to delete a file,
create/list a directory, or extract an archive, even though Minecraft
versions, libraries, and mods are distributed exactly as `.zip`/`.jar` files:

```nx
makeDir("mods")
zipExtract("fabric-api.jar", "mods/fabric-api")   // extract the mod
var files = listDir("mods")                        // what's actually installed
deleteFile("mods/old-mod.jar")                      // delete one mod
deleteDir("instances/old-modpack")                  // delete an entire modpack
```

`zipEntries(zipPath)` returns the list of files inside an archive WITHOUT
extracting it — handy for pulling just the `.dll`/`.so` files you need out
of a natives jar via `zipExtractEntry`, without touching the rest.
`zipCreate(zipPath, sourceDir)` — packs a directory back up (e.g. exporting
a modpack).

### Memory and GC

The new `nx` (the C VM `nyxvm`) has its own garbage collector
(`nyxvm/src/gc.c`, see [nyxvm/README.md](nyxvm/README.md)). In the frozen C#
implementation values are boxed CLR objects, and the .NET CLR collects them
(including reference cycles in structs). Both give NyxilumLang scripts
their own allocation accounting (arrays/structs/maps) and an optional limit,
so a runaway allocation loop can't take down the host process:

- `gc_stats()` → returns the struct `{ allocated, limit, bytesEstimate }`
- `gc_collect()` → asks for a full collection (in `nyxvm` it runs at the next safe point; in C# it is `GC.Collect()`)
- `gc_limit(n)` → sets the allocation-count limit for the current run; exceeding it throws an error that can be caught with `try/catch`

The limit can also be set externally without changing the code:
`NX_GC_MAX_OBJECTS=10000 nx script.nx`.

### Speed: hot code becomes machine code

You write an ordinary script; there is nothing to mark. When a loop has gone round many times or a function has been called
often, `nx` translates it into machine code while the program runs (x86-64: Linux, Windows, macOS; ARM64: Linux, macOS).
The result is always the same as without it: the types are checked at every entry, and whatever machine code cannot do
goes back to the ordinary virtual machine at that very instruction.

The same programs in three languages, milliseconds including start-up, best of 5
(`tests/bench/speed/run.sh` repeats it on your machine):

| Program | `NX_FAST=0` | `nx` | Python 3.14 | Node 22 |
|---|--:|--:|--:|--:|
| n-body (floats, arrays) | 1874 | **55** | 553 | 98 |
| recursive `fib` | 1857 | **68** | 754 | 154 |
| Mandelbrot set | 5808 | **79** | 2665 | 147 |
| prime sieve | 1388 | **126** | 365 | 282 |
| millions of small objects | 427 | **144** | 174 | 101 |
| word count (strings, a map) | 249 | **143** | 106 | 194 |

AMD Ryzen 7 170, Linux. On numbers and calls `nx` is several times faster than Python, on small objects a little faster; splitting text is still slower.

What gets faster: numbers, arrays, struct fields and methods, maps, reading strings, calls to your own functions and lambdas, small
objects. Joining and splitting strings gain the least. `NX_FAST=0` turns it off; under `NX_SANDBOX=1` there is no machine code. For
even more there is the system mode: `nx native` builds the whole program ahead of time (it needs types).

The frozen C# implementation has its own, much simpler optimization of loop counters (`NX_JIT=0` turns that one off).

### Sandbox for Untrusted Code

By default, a `.nx` script has full access to the filesystem, network, and
environment variables — just like a regular Python/Node.js script. If
NyxilumLang code is run by another service on the user's behalf (for
example, [NyxilumMcp](https://github.com/Faneraiy14/NyxilumMcp) executes
potentially AI-generated code), turn on the restricted mode with a flag:

```bash
NX_SANDBOX=1 nx script.nx
```

In this mode:

- `readFile`/`writeFile`/`appendFile`/`fileExists`/`readLines`/`deleteFile`/`makeDir`/`dirExists`/`deleteDir`/`listDir`/`zipExtract`/`zipCreate`/`zipExtractEntry`/`zipEntries` are only allowed within the current working directory — escaping it via an absolute path (`/etc/passwd`), `../..`, or a symlink (a file or directory inside the working directory that points outside it) throws an error
- `httpGet`/`httpPost`/`httpRequest`/`httpServer`/`urlStatus`/`wsConnect` throw an error — the network is fully disabled
- `osEnv` throws an error — environment variables (where tokens/keys might live) are inaccessible
- `procStart`/`procRun` throw an error — launching external processes is completely forbidden (the broadest access of all: an arbitrary executable bypasses both the filesystem and network restrictions above)
- `guiWindow` throws an error — opening an ACTUAL window on the user's screen is forbidden (this applies both to Windows Forms and the X11 version on Linux/Mac)

The flag is off by default — no regular script that reads files outside its
own folder or talks to the network will break, unless someone explicitly
asks for the restricted mode.

### Built-in Database

[NyxilumDb](https://github.com/Faneraiy14/NyxilumDb) — a sister project, an
embedded KV store with WAL durability — is wired in as part of the stdlib:

```nx
var db = dbOpen("mydata")
dbSet(db, "greeting", "Hello!")
print(dbGet(db, "greeting"))
dbClose(db)
```

Values in v1 are strings only (UTF-8). Full list: `dbOpen(path)`,
`dbClose(db)`, `dbSet(db,k,v)`, `dbGet(db,k)`, `dbHas(db,k)`,
`dbDelete(db,k)`, `dbKeys(db,prefix?)`, `dbCount(db)`,
`dbCheckpoint(db)`. Data survives a process restart — the WAL and
compaction are described in the NyxilumDb README.

### VS Code

Syntax highlighting extension for `.nx` — in [vscode-nyxilum/](vscode-nyxilum/README.md).

The full syntax reference is in [GUIDE.md](GUIDE.md).

## How It Works

The diagram below is the frozen C# implementation (`src/`). In the new `nx` the same
stages are written in NyxilumLang itself — `compiler/lexer.nx`, `parser.nx`,
`codegen.nx` (embedded into nyxvm as bytecode, `nyxvm/src/compiler_blob.c`) — and the
same bytecode is executed by the C VM `nyxvm`.

```
Source code (.nx)
      │
   Lexer.cs        tokenization
      │
   Parser.cs       recursive descent -> AST
      │
   Compiler.cs     AST -> bytecode (68 opcodes)
      │
VirtualMachine.cs  stack-based VM executes the bytecode
```

This is **not** a tree-walking interpreter: the program is first compiled
into bytecode, and the VM then executes that bytecode using an operand
stack, a stack of local-variable frames, and its own stack of `try/catch`
handlers.

```
nyxvm/        the VM in C11 (+ C API) with the embedded compiler
compiler/     the language compiler in NyxilumLang (lexer, parser, codegen)
nxhost/       C host `nx-next`: files, OS, network, processes, DB, regex
nxhost-nx/    the same host in NyxilumLang, compiled by nxc into the native `nx`
selfhost/     the self-hosted native compiler `nxc`
tools/        format, lint, check, install, REPL — in NyxilumLang

src/NyxilumLang/   frozen C# implementation
  Core/       Lexer.cs, Parser.cs, Token.cs
  AST/        tree nodes
  Compiler/   Compiler.cs, Bytecode.cs
  VM/         VirtualMachine.cs — execution + the built-in functions
  Runtime/    NxMap, NxJson, NxFunctionRef, Http/Os/Graphics/Regex/WebSocket modules
  Tools/      Formatter.cs, Linter.cs

selfhosted/   NyxilumLang interpreter, written in NyxilumLang
bootstrap/    early minimal self-host
tests/        tests + run_all.sh
programs/     examples (nx_dashboard — a system dashboard, guess_the_number — a "guess the number" game)
lib/          standard library of .nx modules (strings, path, args, csv, ini, random, noise, mat4, set, pqueue, uuid, gzip, png, wav, timers, log, collections, datetime, testing, http_client, telegram, discord and others) — pulled in via import
```

## Native x86 Compilation

Bytecode + VM is the default, but there's a second path (this target is in the frozen
C# implementation only):
`nx compile-native file.nx -o out --target nyxos-kernel` compiles to a
real, relocatable x86 ELF `.o` object — no VM involved at all. This
isn't a toy target: individual kernel modules (`kstring.c`,
`gconsole.c`, `kheap.c`, `timer.c`, `rtc.c`, ...) have been rewritten in
NyxilumLang, compiled this way, and swapped in for the original `.o` in
a **real kernel's build** (`build.sh`) — the resulting kernel boots in
QEMU identically to the C original, verified over serial console each
time. See [`native-examples/nyxos-kernel/`](native-examples/nyxos-kernel/)
and `NATIVE_ROADMAP.md` for the file-by-file record, including the
language gaps this surfaced (no bitwise operators, no pointers/raw
memory access yet) and how each was worked around without silently
changing behavior.

## Native ARM64 Compilation (Android / Linux phones)

In the frozen C# implementation,
`nx compile-native file.nx -o out --target linux-arm64` (alias
`android-arm64`) produces a **static AArch64 ELF with no libc and no VM**:
raw Linux syscalls, its own heap. Android is Linux underneath, so the same
binary runs on a phone (Termux, `adb shell`, or inside an APK); segments
are 16 KB-aligned for Android 15+ devices.

Unlike the x86 backend, values are **dynamic, like in the VM** (NaN-boxing):
strings, arrays and maps of anything, functions as values, closures,
structs with methods, `for` loops, globals, top-level code, `import`,
`readLine()`, `try`/`catch` of runtime errors. Most of the native standard
library (`len`, `split`, `join`, maps, `sort`, number printing with the
shortest round-trip format) is written **in NyxilumLang itself**
(`src/NyxilumLang/Native/Arm64Prelude.nx`); assembly is used only for the
"doors" - memory, bytes, syscalls. Not yet native: sin/cos, JSON, files,
HTTP.

Needs `binutils-aarch64-linux-gnu`; test on a PC with `qemu-aarch64`.
`tests/native/run_native.sh` runs every `tests/native/*.nx` in the VM, as
an x86 binary and as an ARM64 binary and requires byte-identical output and
exit codes; CI runs it in the weekly `csharp-reference` job.

The new `nx` hands `compile-native` to the self-hosted compiler `nxc`
(`selfhost/nxc.nx`), with targets `linux-x64`, `windows-x64`, `linux-arm64`,
`macos-arm64`, `macos-x64`.

## Commands

| Command | What it does |
|---|---|
| `nx file.nx` | run the file |
| `nx` | REPL — line-by-line execution, `exit()` to quit |
| `nx install owner/repo` | install a package, add it to `nx.json` |
| `nx install` | install everything from `nx.json` |
| `nx uninstall name` | remove a package from `nx.json` and delete it from `nx_modules/` |
| `nx update` | update all packages to each one's current default branch |
| `nx update name` | update only one package |
| `nx format [-w] file.nx` | fix indentation and spacing, keeping comments and line breaks (prints to the console; `-w` writes the file) |
| `nx lint file.nx` | check a file for common mistakes |
| `nx check file.nx` | check syntax only (without running the code) |
| `nx compile-native file.nx -o out --target nyxos-kernel` | compile to a native x86 ELF `.o` (C# `nx` only) — see ["Native x86 Compilation"](#native-x86-compilation) |
| `nx compile-native file.nx -o out --target linux-arm64` | compile to a native ARM64 ELF for Android/Linux phones — see ["Native ARM64 Compilation"](#native-arm64-compilation-android--linux-phones) |
| `nx --version` | print the version |

Every detail about packages is in the ["Package Manager"](#package-manager)
section below; for installing `nx` itself, see [INSTALL.md](INSTALL.md).

## Package Manager

There's no "official registry" of packages — a package is just any public
GitHub repository with a `main.nx` at its root. To install:

```bash
nx install owner/repo
```

Pulls the repository down, drops it into `nx_modules/<repo>/`, and appends
an entry to `nx.json` next to your file. What gets recorded isn't the
branch name, but the exact commit SHA it pointed to at install time
(SHA pinning):

```json
{ "dependencies": { "repo": "owner/repo@4b99d80c38cbbbff2abfe957eb869efc47452ffa" } }
```

This makes installs reproducible: a later `nx install` always fetches the
exact same byte-for-byte content, even if the package's branch has since
been updated or force-pushed. You can specify a particular branch/tag/commit
at install time (`nx install owner/repo@dev`) — it will still get pinned as
a SHA in `nx.json` right after installing.

Without an argument, `nx install` installs everything from `nx.json` — the
same way `npm install` with no package name installs everything from
`package.json`.

To use it — import without the `.nx` extension:

```nx
import "repo"

func main() {
    print(someFunctionFromThePackage())
}
```

Package resolution walks up from the current file's directory to the disk
root — the same way Node.js looks for `node_modules`.

SHA pinning makes `nx install` reproducible, but as a consequence it will
never pick up a package's new commits on its own — there's a separate
command for that:

```bash
nx update          # all packages from nx.json
nx update owner-repo # just one, by name (as it appears in nx.json)
```

Re-resolves `owner/repo` against its current default branch and overwrites
the SHA pin. If the package was installed from a specific branch/tag
(`owner/repo@dev`), `update` will still go to the default branch — to
update within that same branch instead, it's simplest to just re-run
`nx install owner/repo@dev`.

To remove a package — `nx uninstall name` deletes the entry from `nx.json`
and the directory itself from `nx_modules/`.

### Short names, private packages, package dependencies

Known packages install by a short name: `nx install rama` instead of
`nx install Faneraiy14/rama`; the list is `nx install --list`. The bus
(`nyxbus`) is already in the standard library, so `nx install nyxbus` only
points to `import "nyxbus"`. The shared Nyx theme is part of Rama, so
`nx install nyxtheme` installs `rama`. Your own names:
`NX_PKG_INDEX=file.json` (`{"name": {"source": "owner/repo", "main": "src/x.nx"}}`).

A private repository (like Rama) needs a GitHub token with access to it in
`NX_GITHUB_TOKEN` (or `GH_TOKEN`, `GITHUB_TOKEN`). The token goes only to
`api.github.com`; the archive is fetched through the API.

If a package has no root `main.nx` but its `nx.json` (or the name list) says
`"main": "src/rama.nx"`, `nx install` writes a `main.nx` that imports that file,
so `import "rama"` works. Dependencies from the package's own `nx.json` install
into the same project `nx_modules/`; a name already in the project's `nx.json`
stays the project's.

## Real-World Applications

Proof that the language can handle more than toy examples — real working
applications:

- **[nyxilum-paste](https://github.com/Faneraiy14/nyxilum-paste)** — a
  text-snippet sharing service (like Pastebin), with zero external
  libraries or other languages under the hood — just `httpServer` and
  `dbOpen` from the language's own standard library.
- **[nyxilum-control-center](https://github.com/Faneraiy14/nyxilum-control-center)**
  — a live system monitor: a web dashboard with metrics (memory, CPU, the
  VM's own GC state), pushed over WebSocket every 2 seconds with no page
  reload.
- **[nyxilum-chat](https://github.com/Faneraiy14/nyxilum-chat)** — a live
  group chat: real one-to-many WebSocket broadcasting (not just a
  single-viewer push like control-center) — message history stored in
  NyxilumDb, with each connection polling and sending only what's new.
  Verified with a live test using two simultaneous clients.

## Self-Hosting

`selfhosted/` is proof the language is complete enough to describe itself:

| File | What it does |
|---|---|
| `lexer.nx` | tokenization |
| `parser.nx` | recursive descent, AST represented as maps |
| `interpreter.nx` | AST walking, chained environments, closures |
| `main.nx` | entry point, runs the guest program |

```bash
cd selfhosted
nx main.nx
```

Expected output: `720 / 5 / 100 / 30 / 1 2 3 / 256 / ПРИВІТ` — recursion, a
struct with a method, arrays, indexing, a closure-based counter mutating
captured state, a native call, and string handling.

Two interesting design choices inside:

- **Environments are a chain of maps** `{__vars, __parent}`. Since a map is
  a reference type, closures share one mutable state — which is exactly why
  the counter actually counts instead of returning one every time.
- **`return` is implemented via `throw`/`try`**: the value is wrapped in an
  `__isReturn` marker and propagated up to the nearest function call. The
  marker is critical — without it, `catch` would also swallow real errors,
  silently turning them into a function's return value.

## Tests

```bash
bash tests/run_all.sh
```

120 test files (`tests/*.nx`, plus `tests/modules/`): recursion, closures, frames, maps, methods, the language's
standard library, `try/catch`, modules (both plain and selective import),
`lib/testing.nx`, `lib/strings.nx`, `lib/collections.nx`, `lib/datetime.nx`,
self-hosting, `break`/`continue`, global variables, numeric equality,
parenthesized conditions, calling the result of a call directly,
fractional-part truncation (`toInt`, array indices), nested named functions
with lexical visibility, GC tooling, regex, JIT (byte-for-byte identical
output with NX_JIT=0/1), the built-in database (NyxilumDb), concurrency
(`spawn`/`workerJoin`/channels, including a data-race stress test), external
OS processes (`procRun`/`procStart`/`procKill`), files/directories/archives
(`deleteFile`/`makeDir`/`listDir`/`zipCreate`/`zipExtract`). Graphics tests
and the HTTP server are skipped automatically — they open windows/listen on
a port forever.

By default the script runs the tests on `nx-next` (it builds it with CMake if missing);
`NX_EXE=<path to C# Nx> bash tests/run_all.sh` runs them on the frozen C# implementation.

Tests where an error is the **expected** outcome (e.g. an unhandled
`throw`) are listed in `EXPECT_ERROR` inside the script: for those, the
absence of an error is what counts as a failure.

## The nx Command

Installed together with the language — `install-nx.ps1` from a prebuilt
release or from a repo clone, details in [INSTALL.md](INSTALL.md). After
installation, from any folder:

```bash
nx myprogram.nx
```

## Known Limitations

- A named `func` can be declared inside another function — it's visible
  only within that "parent" (and deeper, in further-nested funcs),
  lexically, as in most languages. The same name in different "parents"
  doesn't conflict — each calls its own. This is **not a closure**: the
  nested function can't see the parent's local variables (for that, use
  anonymous lambdas — `var f = func() {...}` — which do capture their
  environment).
- 2D/3D graphics (`createCanvas`, ...) only work on Windows (Windows
  Forms). On Linux/Mac these functions aren't available — calling them
  gives a clear runtime error rather than crashing. GUI (`guiWindow`, ...)
  works cross-platform: Windows Forms on Windows, a built-in X11
  implementation on Linux/Mac. Both exist only in the frozen C#
  implementation; the new `nx` draws windows through `surface*`.
- GUI functions that touch an already-created control (`guiSetText`,
  `guiGetText`, `guiAdd`, `guiShow`, `guiOnAction`, `presentCanvas`,
  `closeCanvas`) can't be called from a worker (`spawn`) — Windows Forms
  requires that a control only be touched by the thread that created it.
  Calling one from a worker throws a clear error instead of an
  unpredictable crash or corrupted window state. If a worker needs to
  update the GUI based on its computation, pass the result back via
  `workerJoin`/a channel and update the GUI itself from the main thread.

## License

MIT + [Commons Clause](https://commonsclause.com/) — see [LICENSE](LICENSE). Free to use, modify and build anything with it (including commercial games and apps); you may not sell NyxilumLang itself, or a product/service whose value comes mainly from it. Author: Faneraiy14.
