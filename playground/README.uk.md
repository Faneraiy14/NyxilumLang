# Пісочниця NyxilumLang у браузері

*[English](README.md)*

Статична сторінка, де можна написати й запустити програму на Nyxilum без встановлення: nyxvm (VM на
чистому C разом із вшитим компілятором мови і стандартною бібліотекою) зібрана у WebAssembly і
працює просто у вкладці. Сервер нічого не виконує — достатньо будь-якого хостингу статичних файлів.

Що є: редактор з підсвічуванням і відступами, 10 прикладів, поле вводу для `readLine`, кнопка
«Зупинити» (програма йде в окремому потоці), посилання «Поділитися» з кодом в адресі (`#code=...`,
стиснено), чернетка зберігається в браузері. Помилки показують «рядок N» посиланням на цей рядок.

Обмеження пісочниці: немає файлів, мережі, процесів, вікон і графіки (цього немає і в самій nyxvm —
це дає програма-господар); `import "..."` бачить лише стандартну бібліотеку (`lib/`), а не свої файли.
Програму зупиняє nyxvm після 2 млрд інструкцій або 512 МБ пам'яті.

## Зібрати й відкрити у себе

```bash
# потрібні clang, wasm-ld і wasi-libc (Ubuntu/Debian):
sudo apt install clang lld wasi-libc libclang-rt-18-dev-wasm32
sh playground/build.sh                 # -> playground/nyxvm.wasm (~400 КБ)
cd playground && python3 -m http.server 8000
# відкрий http://localhost:8000
```

Через `file://` сторінка не працює: браузер не запускає Worker і не завантажує `.wasm` з диска.
Замість пакетів можна взяти [wasi-sdk](https://github.com/WebAssembly/wasi-sdk):
`WASI_SYSROOT=<wasi-sdk>/share/wasi-sysroot CC=<wasi-sdk>/bin/clang sh playground/build.sh`.

## Викласти в інтернет

Потрібні файли: `index.html`, `style.css`, `app.js`, `worker.js`, `wasi.js`, `examples.js`,
`nyxvm.wasm`. Наприклад, GitHub Pages:

1. Зібрати `nyxvm.wasm` (вище).
2. Створити гілку `gh-pages`, у якій у корені лежать лише ці 7 файлів, і запушити її.
3. На GitHub: Settings → Pages → Build and deployment → Deploy from a branch → `gh-pages` / `(root)`.
4. Сторінка з'явиться за адресою `https://<власник>.github.io/NyxilumLang/`.

Будь-який інший статичний хостинг (Netlify, Cloudflare Pages тощо) теж підходить. Бажано, щоб
`.wasm` віддавався з типом `application/wasm` (GitHub Pages так і робить), але сторінка працює і без цього.
Після змін у `nyxvm/` чи `lib/` треба перезібрати `nyxvm.wasm` і викласти заново.

## Тести

```bash
# wasm проти тієї самої точки входу, зібраної звичайним cc: побайтово однаковий вивід і код
cc -std=c11 -O2 -Inyxvm/include -o /tmp/nxp_native nyxvm/src/*.c playground/nyxvm_wasm.c playground/test/native_main.c -lm
NATIVE=/tmp/nxp_native node playground/test/compare.js

# сама сторінка в jsdom, Worker - у справжньому потоці node
npm i --prefix /tmp/jsd jsdom
NODE_PATH=/tmp/jsd/node_modules node playground/test/page_smoke.js
```

`compare.js` проганяє всі програми зі списку `tests/nyxvm/tests.txt`, приклади сторінки і кілька
своїх випадків (ввід і `exit`, нескінченний цикл, заборонені файли, синтаксична помилка).
