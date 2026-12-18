'use strict';
// Перевірка сторінки без справжнього браузера: index.html + app.js у jsdom, worker.js - у справжньому
// потоці node (worker_threads) з тими самими importScripts/fetch/postMessage. Потрібен jsdom:
//   npm i jsdom   (будь-де) і NODE_PATH=<та тека>/node_modules node playground/test/page_smoke.js
const path = require('path');
const fs = require('fs');
const { Worker: NodeWorker } = require('worker_threads');
const { JSDOM } = require('jsdom');
const assert = require('assert');

const DIR = path.resolve(__dirname, '..');

// Worker сторінки поверх worker_threads
const BOOT = `
const { parentPort, workerData } = require('worker_threads');
const fs = require('fs'), path = require('path'), vm = require('vm');
globalThis.self = globalThis;
globalThis.importScripts = (...files) => { for (const f of files) vm.runInThisContext(fs.readFileSync(path.join(workerData.dir, f), 'utf8'), { filename: f }); };
globalThis.fetch = async (u) => new Response(fs.readFileSync(path.join(workerData.dir, u)), { headers: { 'content-type': 'application/wasm' } });
globalThis.postMessage = (m) => parentPort.postMessage(m);
parentPort.on('message', (m) => self.onmessage && self.onmessage({ data: m }));
importScripts(workerData.script);
`;
function makeWorkerClass(window) {
    return class FakeWorker {
        constructor(url) {
            this.w = new NodeWorker(BOOT, { eval: true, workerData: { dir: DIR, script: url } });
            this.w.on('message', (m) => this.onmessage && this.onmessage({ data: m }));
            this.w.on('error', (e) => this.onerror && this.onerror(e));
        }
        postMessage(m) { this.w.postMessage(m); }
        terminate() { this.w.terminate(); }
    };
}

function open(hash = '') {
    const html = fs.readFileSync(path.join(DIR, 'index.html'), 'utf8');
    const dom = new JSDOM(html, {
        url: 'file://' + path.join(DIR, 'index.html') + hash,
        runScripts: 'dangerously', resources: 'usable', pretendToBeVisual: true,
        beforeParse(window) {
            window.Worker = makeWorkerClass(window);
            // чого jsdom не має, а браузери мають - з node
            Object.assign(window, { TextEncoder, TextDecoder, CompressionStream, DecompressionStream, Response, Blob: require('buffer').Blob });
            window.HTMLTextAreaElement.prototype.setRangeText ??= function () {};
        },
    });
    return new Promise((res) => dom.window.addEventListener('load', () => res(dom)));
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(fn, what, ms = 20000) {
    const t = Date.now();
    while (Date.now() - t < ms) { if (fn()) return; await sleep(20); }
    throw new Error('не дочекався: ' + what);
}

(async () => {
    let dom = await open();
    const d = dom.window.document;
    const $ = (id) => d.getElementById(id);
    let passed = 0;
    const ok = (name) => { passed++; console.log('✅ ' + name); };

    await until(() => $('status').textContent === 'готово', 'nyxvm завантажилась');
    assert.match($('code').value, /Привіт, Nyxilum/);
    assert.ok($('highlight').innerHTML.includes('<span class="f">print</span>'));
    assert.strictEqual($('gutter').textContent.split('\n')[0], '1');
    assert.strictEqual($('examples').options.length, 1 + require('../examples.js').length);
    ok('сторінка відкрилась з першим прикладом, підсвічуванням і номерами рядків');

    $('run').click();
    await until(() => /^виконано/.test($('status').textContent), 'перший запуск');
    assert.strictEqual($('output').textContent, 'Привіт, Nyxilum!\nПривіт, світ! 2 + 2 = 4\n');
    ok('запуск прикладу');

    const setCode = (s) => { $('code').value = s; $('code').dispatchEvent(new dom.window.Event('input')); };
    setCode('print(1)\nprint(\n');
    $('run').click();
    await until(() => $('status').textContent.startsWith('помилка'), 'помилка');
    const link = d.querySelector('#output a.line');
    assert.ok(link, 'посилання на рядок у помилці');
    link.click();
    ok('помилка червоним, з посиланням на рядок: ' + $('output').textContent.trim());

    setCode('var i = 0\nwhile true { i = i + 1 }\n');
    $('run').click();
    await sleep(400);
    assert.ok($('stop').disabled === false && $('run').disabled === true);
    $('stop').click();
    assert.strictEqual($('status').textContent, 'зупинено');
    await until(() => $('status').textContent === 'готово', 'новий Worker після зупинки');
    ok('нескінченний цикл зупиняється кнопкою, сторінка працює далі');

    const ex = require('../examples.js');
    const k = ex.findIndex((e) => e.stdin);
    $('examples').value = String(k);
    $('examples').dispatchEvent(new dom.window.Event('change'));
    assert.strictEqual($('stdin').value, ex[k].stdin);
    $('run').click();
    await until(() => /^виконано/.test($('status').textContent), 'приклад з вводом');
    assert.match($('output').textContent, /Привіт, Святослав! Через рік тобі буде 15\./);
    ok('приклад з вводом (readLine)');

    setCode('print("поділитися ✓ ${1 + 1}")\n');
    $('share').click();
    await until(() => dom.window.location.hash.startsWith('#code='), 'посилання');
    const hash = dom.window.location.hash;
    dom.window.close();
    dom = await open(hash);
    await until(() => dom.window.document.getElementById('status').textContent === 'готово', 'друга сторінка');
    assert.strictEqual(dom.window.document.getElementById('code').value, 'print("поділитися ✓ ${1 + 1}")\n');
    ok('посилання відкриває той самий код (' + hash.length + ' символів)');
    dom.window.close();
    console.log(`сторінка: ${passed} перевірок пройдено`);
    process.exit(0);
})().catch((e) => { console.error('❌', e); process.exit(1); });
