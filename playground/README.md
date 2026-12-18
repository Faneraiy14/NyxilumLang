# NyxilumLang playground in the browser

*[Українською](README.uk.md)*

A static page where you can write and run a Nyxilum program with nothing installed: nyxvm (the pure-C
VM together with the embedded language compiler and standard library) is compiled to WebAssembly and
runs right in the tab. The server runs nothing — any static file host works.

Features: editor with highlighting and auto-indent, 10 examples, an input box for `readLine`, a Stop
button (the program runs in its own thread), a Share link with the code in the URL (`#code=...`,
compressed), the draft is kept in the browser. Errors show "рядок N" as a link to that line.

Sandbox limits: no files, network, processes, windows or graphics (nyxvm itself doesn't have them —
the host program provides those); `import "..."` sees only the standard library (`lib/`), not your
own files. nyxvm stops the program after 2 billion instructions or 512 MB of memory.

## Build and open locally

```bash
# needs clang, wasm-ld and wasi-libc (Ubuntu/Debian):
sudo apt install clang lld wasi-libc libclang-rt-18-dev-wasm32
sh playground/build.sh                 # -> playground/nyxvm.wasm (~400 KB)
cd playground && python3 -m http.server 8000
# open http://localhost:8000
```

The page doesn't work from `file://`: browsers don't start a Worker or load `.wasm` from disk.
Instead of the packages you can use [wasi-sdk](https://github.com/WebAssembly/wasi-sdk):
`WASI_SYSROOT=<wasi-sdk>/share/wasi-sysroot CC=<wasi-sdk>/bin/clang sh playground/build.sh`.

## Putting it online

Files needed: `index.html`, `style.css`, `app.js`, `worker.js`, `wasi.js`, `examples.js`,
`nyxvm.wasm`. For example, GitHub Pages:

1. Build `nyxvm.wasm` (above).
2. Create a `gh-pages` branch whose root holds just these 7 files, and push it.
3. On GitHub: Settings → Pages → Build and deployment → Deploy from a branch → `gh-pages` / `(root)`.
4. The page appears at `https://<owner>.github.io/NyxilumLang/`.

Any other static host (Netlify, Cloudflare Pages etc.) works too. Serving `.wasm` as
`application/wasm` is preferred (GitHub Pages does), but the page works without it.
After changes in `nyxvm/` or `lib/`, rebuild `nyxvm.wasm` and upload it again.

## Tests

```bash
# wasm against the same entry point built with plain cc: byte-identical output and exit code
cc -std=c11 -O2 -Inyxvm/include -o /tmp/nxp_native nyxvm/src/*.c playground/nyxvm_wasm.c playground/test/native_main.c -lm
NATIVE=/tmp/nxp_native node playground/test/compare.js

# the page itself in jsdom, the Worker in a real node thread
npm i --prefix /tmp/jsd jsdom
NODE_PATH=/tmp/jsd/node_modules node playground/test/page_smoke.js
```

`compare.js` runs every program in `tests/nyxvm/tests.txt`, the page examples and a few cases of
its own (input and `exit`, an infinite loop, forbidden files, a syntax error).
