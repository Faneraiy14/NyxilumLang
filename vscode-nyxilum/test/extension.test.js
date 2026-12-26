'use strict';
// extension.js з підробленим модулем vscode (test/vscode-mock.js): постачальники підказок, опису,
// визначення, параметрів і структури файлу на справжніх файлах у тимчасовій теці.
const test = require('node:test');
const assert = require('node:assert');
const Module = require('module');
const fs = require('fs');
const os = require('os');
const path = require('path');

const mock = require('./vscode-mock');
const origLoad = Module._load;
Module._load = function (req, ...rest) {
    return req === 'vscode' ? mock : origLoad.call(this, req, ...rest);
};
const ext = require('../extension')._test;

const root = fs.mkdtempSync(path.join(os.tmpdir(), 'nxext-'));
const w = (p, s) => {
    const f = path.join(root, p);
    fs.mkdirSync(path.dirname(f), { recursive: true });
    fs.writeFileSync(f, s);
    return f;
};
w('lib/nyxbus.nx', '// шина повідомлень\n// надсилає повідомлення в тему\nfunc busSend(topic, msg) {}\n');
w('proj/nx_modules/rama/main.nx', 'import "src/theme.nx"\n');
w('proj/nx_modules/rama/src/theme.nx', 'struct Theme {\n    bg: int64   // колір тла\n    func apply() {}\n}\n// тема за назвою\nfunc themeGet(name) -> Theme {}\n');
w('proj/util.nx', 'func helper(a, b) {}\n');
mock._settings.libPath = path.join(root, 'lib');
mock._settings.nxPath = path.join(root, 'нема-nx');

const appText = [
    'import "nyxbus"',
    'import "rama"',
    'import "./util.nx"',
    'func main() {',
    '    var t = themeGet("dark")',
    '    t.',
    '    busSend("x", helper(1, ))',
    '    print("themeGet")',
    '}',
].join('\n');
const app = mock._doc(w('proj/app.nx', appText), appText);
const P = (line, ch) => new mock.Position(line, ch);
const labels = (items) => items.map((i) => i.label);

test('підказки: вбудовані, символи файлу, імпортовані з пакета й стандартної бібліотеки', () => {
    const l = labels(ext.provideCompletion(app, P(4, 4)));
    for (const n of ['print', 'len', 'main', 'themeGet', 'busSend', 'helper', 'Theme', 'func']) assert.ok(l.includes(n), n);
    const tg = ext.provideCompletion(app, P(4, 4)).find((i) => i.label === 'themeGet');
    assert.match(tg.detail, /func themeGet\(name\) -> Theme/);
    assert.match(tg.detail, /theme\.nx/);
    assert.strictEqual(tg.documentation, 'тема за назвою');
    const old = ext.provideCompletion(app, P(4, 4)).find((i) => i.label === 'guiWindow');
    assert.strictEqual(old.detail, 'лише старий C#-рантайм');
    assert.deepStrictEqual(old.tags, [1]);
});

test('підказки після крапки: поля й методи структур', () => {
    const l = labels(ext.provideCompletion(app, P(5, 6)));
    assert.deepStrictEqual(l.sort(), ['apply', 'bg']);
});

test('підказки в import "...": модулі бібліотеки, пакети, файли', () => {
    const text = 'import "';
    const d = mock._doc(path.join(root, 'proj/new.nx'), text);
    const l = labels(ext.provideCompletion(d, P(0, 8)));
    for (const n of ['nyxbus', 'rama', 'util.nx', 'app.nx']) assert.ok(l.includes(n), n);
    assert.ok(!l.includes('nx_modules/'));
});

test('у рядку підказок немає', () => {
    assert.deepStrictEqual(ext.provideCompletion(app, P(7, 12)), []);
});

test('опис при наведенні: імпортована функція, вбудована, модуль', () => {
    const h = ext.provideHover(app, P(6, 6));
    assert.match(h.contents.value, /func busSend\(topic, msg\)/);
    assert.match(h.contents.value, /надсилає повідомлення в тему/);
    assert.match(h.contents.value, /nyxbus\.nx/);
    const b = ext.provideHover(app, P(7, 5));
    assert.match(b.contents.value, /вбудована функція/);
    const m = ext.provideHover(app, P(1, 10));
    assert.match(m.contents.value, /nx_modules/);
    assert.strictEqual(ext.provideHover(app, P(7, 12)), null, 'слово в рядку');
});

test('перехід до визначення: у пакеті, з import до файлу, локальна змінна, поле', () => {
    const d = ext.provideDefinition(app, P(4, 14));
    assert.ok(d.uri.fsPath.endsWith(path.join('rama', 'src', 'theme.nx')));
    assert.strictEqual(d.range.start.line, 5);
    const i = ext.provideDefinition(app, P(2, 10));
    assert.strictEqual(i.uri.fsPath, path.join(root, 'proj/util.nx'));
    const v = ext.provideDefinition(app, P(5, 4));
    assert.strictEqual(v.range.start.line, 4);
    const no = mock._doc(path.join(root, 'proj/x.nx'), 'import "нема"\n');
    assert.strictEqual(ext.provideDefinition(no, P(0, 9)), null);
});

test('підказка параметрів', () => {
    const s = ext.provideSignatureHelp(app, P(6, 27));
    assert.strictEqual(s.signatures[0].label, 'helper(a, b)');
    assert.strictEqual(s.activeParameter, 1);
    const o = ext.provideSignatureHelp(app, P(6, 17));
    assert.strictEqual(o.signatures[0].label, 'busSend(topic, msg)');
    assert.strictEqual(o.activeParameter, 1);
});

test('структура файлу: структура з полями й методами, функції верхнього рівня', () => {
    const t = 'struct A {\n    x: int64\n    func m() {}\n}\nfunc A.n() {}\nfunc f() {\n    var loc = 1\n}\nvar g = 2\n';
    const syms = ext.provideDocumentSymbols(mock._doc(path.join(root, 's.nx'), t));
    assert.deepStrictEqual(syms.map((s) => s.name), ['A', 'f', 'g']);
    assert.deepStrictEqual(syms[0].children.map((s) => s.name), ['x', 'm', 'n']);
});

test('nx відсутній: перевірка мовчки нічого не ставить', async () => {
    await ext.checkDocument(app);
    assert.strictEqual(mock._collections.nyxilum.get(app.uri), undefined);
});

test('nx відсутній: форматування нічого не міняє', async () => {
    assert.deepStrictEqual(await ext.provideFormatting(app), []);
});

test.after(() => fs.rmSync(root, { recursive: true, force: true }));

// Зі справжнім nx: NX=/шлях/до/nx node --test test/
test('nx check і nx lint ставлять помилку й попередження на свої рядки', { skip: !process.env.NX && 'NX не задано' }, async () => {
    mock._settings.nxPath = process.env.NX;
    const bad = 'print(1)\nfunc f(1) {\n}\n';
    const d1 = mock._doc(w('proj/bad.nx', bad), bad);
    await ext.checkDocument(d1);
    const e = mock._collections.nyxilum.get(d1.uri);
    assert.strictEqual(e.length, 1);
    assert.strictEqual(e[0].range.start.line, 1);
    assert.match(e[0].message, /параметр/);
    const good = 'func f() {\n    var unused = 1\n}\nf();\n';
    const d2 = mock._doc(w('proj/good.nx', good), good);
    await ext.checkDocument(d2);
    assert.deepStrictEqual(mock._collections.nyxilum.get(d2.uri), []);
    await ext.lintDocument(d2);
    const l = mock._collections['nyxilum-lint'].get(d2.uri);
    assert.deepStrictEqual(l.map((x) => x.range.start.line).sort(), [1, 3]);
    mock._settings.nxPath = path.join(root, 'нема-nx');
});

test('nx format: увесь документ, без змін і з помилкою', { skip: !process.env.NX && 'NX не задано' }, async () => {
    mock._settings.nxPath = process.env.NX;
    const run = (t) => ext.provideFormatting(mock._doc(w('proj/fmt.nx', t), t));
    const e = await run('func f(){\n  var x=1 // лишається\n}\n');
    assert.strictEqual(e.length, 1);
    assert.strictEqual(e[0].newText, 'func f() {\n    var x = 1 // лишається\n}\n');
    assert.strictEqual(e[0].range.end.line, 3);
    assert.deepStrictEqual(await run('var x = 1\n'), []);
    assert.deepStrictEqual(await run('var = = 1\n'), []);
    mock._settings.nxPath = path.join(root, 'нема-nx');
});
