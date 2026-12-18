'use strict';
const test = require('node:test');
const assert = require('node:assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const L = require('../lang');

test('mask: рядки й коментарі затерті, код у ${...} лишається', () => {
    const t = 'var s = "a ${f("x}")} b" // коментар';
    const m = L.mask(t);
    assert.strictEqual(m.length, t.length);
    assert.ok(!m.includes('коментар'));
    assert.ok(m.includes(' f('));
    assert.ok(!m.includes('x}'));
});

test('mask: блочний коментар зберігає переноси рядків', () => {
    const m = L.mask('a /* x\ny */ b');
    assert.strictEqual(m.split('\n').length, 2);
    assert.ok(m.endsWith(' b'));
});

test('parseSymbols: функції, параметри, структури, поля, методи, опис з коментаря', () => {
    const t = [
        '// додає два числа',
        'func add(a: int64, b) -> int64 {',
        '    var s = a + b',
        '    return s',
        '}',
        'struct Animal {',
        '    name: string',
        '    func speak() {',
        '        print(self.name)',
        '    }',
        '}',
        'func Animal.age() { return 1 }   // вік',
        'extern func puts(s: ptr<uint8>) -> int32',
        'var top = 3',
    ].join('\n');
    const p = L.parseSymbols(t);
    const by = (k, n) => p.symbols.find((s) => s.kind === k && s.name === n);
    const add = by('function', 'add');
    assert.ok(add);
    assert.strictEqual(add.doc, 'додає два числа');
    assert.deepStrictEqual(add.params.map((x) => x.text), ['a: int64', 'b']);
    assert.ok(by('param', 'a') && by('param', 'b'));
    assert.strictEqual(by('variable', 's').topLevel, false);
    assert.strictEqual(by('variable', 'top').topLevel, true);
    assert.strictEqual(by('field', 'name').container, 'Animal');
    assert.strictEqual(by('method', 'speak').container, 'Animal');
    assert.strictEqual(by('method', 'age').doc, 'вік');
    assert.ok(by('extern', 'puts'));
    assert.ok(by('struct', 'Animal'));
});

test('parseSymbols: символ у рядку чи коментарі не рахується', () => {
    const p = L.parseSymbols('var x = "func ghost() {}"\n// func ghost2()\n');
    assert.ok(!p.symbols.some((s) => s.name.startsWith('ghost')));
});

test('parseImports і resolveImport: відносний файл, nx_modules вище, NX_PATH, стандартна бібліотека', () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'nxl-'));
    const w = (p, s) => { fs.mkdirSync(path.dirname(path.join(root, p)), { recursive: true }); fs.writeFileSync(path.join(root, p), s); };
    w('proj/src/app.nx', 'import "./util.nx"\nimport "pkg"\nimport "extra"\nimport "nyxbus"\nimport "нема"\n');
    w('proj/src/util.nx', 'func helper() {}\n');
    w('proj/nx_modules/pkg/main.nx', 'import "deep.nx"\nfunc fromPkg(x) {}\n');
    w('proj/nx_modules/pkg/deep.nx', 'struct Deep {\n    v: int64\n}\n');
    w('np/extra/main.nx', 'func fromExtra() {}\n');
    w('lib/nyxbus.nx', 'func busSend(t, m) {}\n');
    const file = path.join(root, 'proj/src/app.nx');
    const text = fs.readFileSync(file, 'utf8');
    const opts = { libDirs: [path.join(root, 'lib')], nxPath: [path.join(root, 'np')] };
    const p = L.parseSymbols(text);
    assert.deepStrictEqual(p.imports.map((i) => i.path), ['./util.nx', 'pkg', 'extra', 'nyxbus', 'нема']);
    assert.strictEqual(L.resolveImport('pkg', file, opts), path.join(root, 'proj/nx_modules/pkg/main.nx'));
    assert.strictEqual(L.resolveImport('нема', file, opts), null);
    const names = L.importedSymbols(text, file, opts, (q) => fs.readFileSync(q, 'utf8')).map((e) => e.symbol.name);
    for (const n of ['helper', 'fromPkg', 'Deep', 'v', 'fromExtra', 'busSend']) assert.ok(names.includes(n), n);
    fs.rmSync(root, { recursive: true, force: true });
});

test('importedSymbols: цикл імпортів не зациклює', () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'nxl-'));
    fs.writeFileSync(path.join(root, 'a.nx'), 'import "b.nx"\nfunc fa() {}\n');
    fs.writeFileSync(path.join(root, 'b.nx'), 'import "a.nx"\nfunc fb() {}\n');
    const r = L.importedSymbols('import "a.nx"\n', path.join(root, 'main.nx'), {}, (q) => fs.readFileSync(q, 'utf8'));
    assert.deepStrictEqual(r.map((e) => e.symbol.name).sort(), ['fa', 'fb']);
    fs.rmSync(root, { recursive: true, force: true });
});

test('wordAt і callAt', () => {
    const t = 'foo(1, bar(2), "a,b", x';
    assert.deepStrictEqual(L.wordAt(t, 1), { word: 'foo', start: 0, end: 3 });
    const m = L.mask(t);
    assert.deepStrictEqual(L.callAt(m, t.length), { name: 'foo', active: 3, method: false });
    assert.deepStrictEqual(L.callAt(m, t.indexOf('2')), { name: 'bar', active: 0, method: false });
    assert.strictEqual(L.callAt(L.mask('if (x'), 5), null);
    assert.strictEqual(L.callAt(L.mask('o.m(a, '), 7).method, true);
});

test('findDefinition: параметр і локальна змінна раніше за глобальне', () => {
    const t = 'var x = 1\nfunc f(x) {\n    return x\n}\nfunc g() {\n    var x = 2\n    return x\n}\nprint(x)\n';
    const p = L.parseSymbols(t);
    const at = (needle, from) => t.indexOf(needle, from);
    const d1 = L.findDefinition('x', at('return x') + 7, p, []);
    assert.strictEqual(d1.symbol.kind, 'param');
    const d2 = L.findDefinition('x', at('return x', at('func g')) + 7, p, []);
    assert.strictEqual(d2.symbol.kind, 'variable');
    assert.strictEqual(d2.symbol.selection.start.line, 5);
    const d3 = L.findDefinition('x', at('print(x)') + 6, p, []);
    assert.strictEqual(d3.symbol.selection.start.line, 0);
});

test('parseCheckError', () => {
    assert.deepStrictEqual(L.parseCheckError('Parse Error: Очікується назва параметра на рядку 1, стовпець 9\n'),
        { line: 0, character: 8, message: 'Очікується назва параметра на рядку 1, стовпець 9' });
    assert.strictEqual(L.parseCheckError('OK\n'), null);
});

test('mapLint: рядок, змінна, крапка з комою, порожній блок', () => {
    const text = 'var unused = 1;\nfunc f() {}\nprint(2)\n';
    const out = [
        '=== LINTER REPORT ===',
        '⚠️ ПОПЕРЕДЖЕННЯ (3):',
        "  Змінна 'unused' оголошена, але не використовується",
        '  У мові Nyxilum крапка з комою не потрібна',
        '  Знайдено порожній блок коду',
        '❌ ПОМИЛКИ (1):',
        '  Рядок 3 занадто довгий (130 > 120)',
    ].join('\n');
    const r = L.mapLint(out, text);
    assert.deepStrictEqual(r.map((x) => [x.line, x.severity]), [[0, 'warning'], [0, 'warning'], [1, 'warning'], [2, 'error']]);
});
