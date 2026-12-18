'use strict';
// nyxvm.wasm проти тієї самої точки входу, зібраної для цієї машини (test/native_main.c):
// кожен тест зі списку tests/nyxvm/tests.txt і приклади сторінки мають дати побайтово той самий
// вивід і код. Так перевіряється, що збірка під wasm32 (32-бітні вказівники, свій libc) не змінила
// поведінку nyxvm; саму nyxvm з C#-VM звіряє tests/nyxvm/run_nyxvm.sh.
//   NATIVE=/шлях/native_main node playground/test/compare.js
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');
const { runNyx } = require('../wasi.js');
const EXAMPLES = require('../examples.js');

const ROOT = path.resolve(__dirname, '../..');
const native = process.env.NATIVE;
if (!native) { console.error('задай NATIVE=шлях до native_main (див. README)'); process.exit(2); }
const MAX_INSN = 2e8, MAX_MEM = 256 * 1024 * 1024;
const STDIN = 'перший рядок\n42\n3.5\n';

const cases = [];
for (const line of fs.readFileSync(path.join(ROOT, 'tests/nyxvm/tests.txt'), 'utf8').split(/\r?\n/)) {
    const f = line.trim();
    if (f && !f.startsWith('#')) cases.push({ name: f, src: fs.readFileSync(path.join(ROOT, 'tests', f), 'utf8') });
}
for (const e of EXAMPLES) cases.push({ name: 'приклад: ' + e.title, src: e.code, stdin: e.stdin });
cases.push({ name: 'ввід і exit', src: 'var a = readLine()\nvar b = readInt()\nprint(a + " " + (b + 1))\nprint(readDouble() * 2)\nprint(readLine())\nprint(stdinEnded())\nexit(5)\nprint("ні")\n' });
cases.push({ name: 'нескінченний цикл', src: 'var i = 0\nwhile true { i = i + 1 }\n' });
cases.push({ name: 'файли заборонені', src: 'writeFile("x.txt", "a")\n' });
cases.push({ name: 'синтаксична помилка', src: 'func (\n' });

(async () => {
    const mod = new WebAssembly.Module(fs.readFileSync(path.join(__dirname, '..', 'nyxvm.wasm')));
    const tmp = fs.mkdtempSync(path.join(require('os').tmpdir(), 'nxp-'));
    let same = 0, diff = 0;
    for (const c of cases) {
        const stdin = c.stdin ?? STDIN;
        const file = path.join(tmp, 'main.nx');
        fs.writeFileSync(file, c.src);
        let want, wantCode;
        try {
            want = execFileSync(native, [file, String(MAX_INSN), String(MAX_MEM)], { input: stdin, encoding: 'utf8', timeout: 60000, stdio: ['pipe', 'pipe', 'pipe'] });
            wantCode = 0;
        } catch (e) {
            want = (e.stdout || '') + (e.stderr || '');
            wantCode = e.status;
        }
        let got = '';
        const r = await runNyx(mod, c.src, { stdin, onOutput: (t) => { got += t; }, maxInstructions: MAX_INSN, maxMemory: MAX_MEM });
        if (got === want && r.code === wantCode) {
            same++;
        } else {
            diff++;
            console.log('❌ ' + c.name + `: код ${wantCode} / ${r.code}`);
            const a = want.split('\n'), b = got.split('\n');
            for (let i = 0; i < Math.max(a.length, b.length); i++) {
                if (a[i] !== b[i]) { console.log('   < ' + a[i] + '\n   > ' + b[i]); break; }
            }
        }
    }
    fs.rmSync(tmp, { recursive: true, force: true });
    console.log(`wasm = native: ${same}, різне: ${diff}`);
    process.exit(diff ? 1 : 0);
})();
