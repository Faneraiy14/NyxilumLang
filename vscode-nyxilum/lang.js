// lang.js — розбір .nx для редактора без VS Code (тестується звичайним node): символи файлу
// (func, методи, struct і поля, var, extern), коментарі над ними як опис, import і пошук
// модуля так само, як у компіляторі (selfhost/bcmodules.nx): "файл.nx" — відносно файлу,
// "пакет" — nx_modules/<пакет>/main.nx з підйомом до кореня, далі NX_PATH (<тека>/пакет.nx
// чи <тека>/пакет/main.nx), далі стандартна бібліотека lib/<пакет>.nx.
//
// Це не повний парсер: рядки й коментарі маскуються, а оголошення шукаються за формою рядка.
// Синтаксичні помилки — справа `nx check` (extension.js), тут вистачає «де оголошено ім'я».
'use strict';

const fs = require('fs');
const path = require('path');

const IDENT_RE = /[\p{L}_][\p{L}\p{N}_]*/u;

// Текст з рядками й коментарями, заміненими пробілами (позиції й переноси ті самі).
// "...${вираз}..." — сам вираз лишається кодом (у ньому можуть бути виклики й лапки).
function mask(text) {
    const out = text.split('');
    const n = text.length;
    const stack = []; // глибина { } кожної відкритої інтерполяції ${ }
    let inStr = false;
    const blank = (k) => { if (out[k] !== '\n' && out[k] !== '\r') out[k] = ' '; };
    let i = 0;
    while (i < n) {
        const ch = text[i];
        if (inStr) {
            if (ch === '\\' && i + 1 < n && text[i + 1] !== '\n') { blank(i); blank(i + 1); i += 2; continue; }
            if (ch === '$' && text[i + 1] === '{') { blank(i); blank(i + 1); i += 2; stack.push(0); inStr = false; continue; }
            if (ch === '"') { blank(i); i++; inStr = false; continue; }
            if (ch === '\n') { inStr = false; stack.length = 0; i++; continue; } // незакритий рядок
            blank(i); i++; continue;
        }
        if (ch === '/' && text[i + 1] === '/') {
            while (i < n && text[i] !== '\n') { blank(i); i++; }
            continue;
        }
        if (ch === '/' && text[i + 1] === '*') {
            blank(i); blank(i + 1); i += 2;
            while (i < n && !(text[i] === '*' && text[i + 1] === '/')) { blank(i); i++; }
            if (i < n) { blank(i); blank(i + 1); i += 2; }
            continue;
        }
        if (ch === '"') { blank(i); i++; inStr = true; continue; }
        if (stack.length) {
            if (ch === '{') stack[stack.length - 1]++;
            else if (ch === '}') {
                if (stack[stack.length - 1] === 0) { stack.pop(); blank(i); i++; inStr = true; continue; }
                stack[stack.length - 1]--;
            }
        }
        i++;
    }
    return out.join('');
}

function lineStarts(text) {
    const s = [0];
    for (let i = 0; i < text.length; i++) if (text[i] === '\n') s.push(i + 1);
    return s;
}

function posAt(starts, off) {
    let lo = 0, hi = starts.length - 1;
    while (lo < hi) {
        const mid = (lo + hi + 1) >> 1;
        if (starts[mid] <= off) lo = mid; else hi = mid - 1;
    }
    return { line: lo, character: off - starts[lo] };
}

function offsetAt(starts, line, character) {
    if (line >= starts.length) return starts[starts.length - 1];
    return starts[line] + character;
}

// індекс парної дужки (у замаскованому тексті) або -1
function matchClose(m, open) {
    const o = m[open];
    const c = o === '(' ? ')' : o === '{' ? '}' : ']';
    let d = 0;
    for (let i = open; i < m.length; i++) {
        if (m[i] === o) d++;
        else if (m[i] === c) { d--; if (d === 0) return i; }
    }
    return -1;
}

// коментарі // безпосередньо над рядком (без порожніх рядків між) -> текст опису
function docAbove(lines, line) {
    const acc = [];
    for (let l = line - 1; l >= 0; l--) {
        const t = lines[l].trim();
        if (!t.startsWith('//')) break;
        acc.unshift(t.replace(/^\/\/\s?/, ''));
    }
    return acc.join('\n').trim();
}

// коментар у кінці рядка оголошення (var X = 1   // опис)
function docTrailing(lineText, maskedLine) {
    const k = maskedLine.length;
    const idx = lineText.indexOf('//', 0);
    if (idx < 0) return '';
    // // має бути поза рядком: у замаскованому тексті на тому місці пробіли, а до нього - код
    if (maskedLine.slice(idx, idx + 2) !== '  ' || idx > k) return '';
    return lineText.slice(idx + 2).trim();
}

function depthMap(m) {
    // глибина { } на початку кожного символу
    const d = new Int32Array(m.length + 1);
    let cur = 0;
    for (let i = 0; i < m.length; i++) {
        d[i] = cur;
        if (m[i] === '{') cur++;
        else if (m[i] === '}') cur = Math.max(0, cur - 1);
    }
    d[m.length] = cur;
    return d;
}

// Символи файлу. kind: function | method | extern | struct | field | variable | param
function parseSymbols(text) {
    const m = mask(text);
    const starts = lineStarts(text);
    const lines = text.split('\n');
    const mlines = m.split('\n');
    const depth = depthMap(m);
    const symbols = [];
    const add = (s) => { symbols.push(s); return s; };
    const rangeOf = (a, b) => ({ start: posAt(starts, a), end: posAt(starts, b) });
    // кінець блоку { }, усередині якого стоїть зсув at (кінець файлу на верхньому рівні)
    const blockEnd = (at) => {
        const d0 = depth[at];
        if (d0 === 0) return m.length;
        for (let i = at; i < m.length; i++) if (m[i] === '}' && depth[i] === d0) return i;
        return m.length;
    };
    // кінець тіла { } першого блоку після зсуву at (для for / catch)
    const bodyEndAfter = (at) => {
        const o = m.indexOf('{', at);
        const c = o < 0 ? -1 : matchClose(m, o);
        return c < 0 ? m.length : c;
    };

    // struct Ім'я [extends Батько] { ... }
    const structRe = /\bstruct\s+([\p{L}_][\p{L}\p{N}_]*)(\s+extends\s+([\p{L}_][\p{L}\p{N}_]*))?\s*\{/gu;
    const structs = [];
    for (const mt of m.matchAll(structRe)) {
        const nameOff = mt.index + mt[0].indexOf(mt[1], 6);
        const open = mt.index + mt[0].length - 1;
        const close = matchClose(m, open);
        const ln = posAt(starts, mt.index).line;
        const s = add({
            name: mt[1], kind: 'struct', parent: mt[3] || null, container: null,
            detail: 'struct ' + mt[1] + (mt[3] ? ' extends ' + mt[3] : ''),
            doc: docAbove(lines, ln) || docTrailing(lines[ln], mlines[ln]),
            selection: rangeOf(nameOff, nameOff + mt[1].length),
            range: rangeOf(mt.index, close < 0 ? m.length : close + 1),
            bodyStart: open, bodyEnd: close < 0 ? m.length : close,
        });
        structs.push(s);
        // поля: "ім'я: тип" на глибині тіла структури
        const fieldRe = /^([ \t]*)([\p{L}_][\p{L}\p{N}_]*)[ \t]*:[ \t]*([^\n=]*?)[ \t]*$/gmu;
        const body = m.slice(open + 1, s.bodyEnd);
        for (const f of body.matchAll(fieldRe)) {
            const off = open + 1 + f.index + f[1].length;
            if (depth[off] !== depth[open] + 1) continue;
            const fl = posAt(starts, off).line;
            add({
                name: f[2], kind: 'field', container: mt[1],
                detail: f[2] + (f[3] ? ': ' + f[3].trim() : ''),
                doc: docAbove(lines, fl) || docTrailing(lines[fl], mlines[fl]),
                selection: rangeOf(off, off + f[2].length), range: rangeOf(off, off + f[0].length - f[1].length),
            });
        }
    }
    const structAt = (off) => {
        let best = null;
        for (const s of structs) if (off > s.bodyStart && off < s.bodyEnd && (!best || s.bodyStart > best.bodyStart)) best = s;
        return best;
    };

    // [extern] func [Тип.]ім'я(параметри) [-> тип]
    const funcRe = /\b(extern\s+)?func\s+(?:([\p{L}_][\p{L}\p{N}_]*)\.)?([\p{L}_][\p{L}\p{N}_]*)\s*\(/gu;
    for (const mt of m.matchAll(funcRe)) {
        const open = mt.index + mt[0].length - 1;
        const close = matchClose(m, open);
        const params = close < 0 ? '' : text.slice(open + 1, close).replace(/\s+/g, ' ').trim();
        let after = close < 0 ? '' : m.slice(close + 1, close + 200);
        const ret = /^\s*->\s*([^{\n]+?)\s*(\{|$)/m.exec(after);
        const nameOff = mt.index + mt[0].lastIndexOf(mt[3], mt[0].length - 1);
        const ln = posAt(starts, mt.index).line;
        const inStruct = structAt(mt.index);
        const container = mt[2] || (inStruct ? inStruct.name : null);
        let end = close < 0 ? m.length : close + 1;
        const bodyOpen = close < 0 ? -1 : m.indexOf('{', close);
        const isExtern = !!mt[1];
        if (!isExtern && bodyOpen >= 0 && /^[^\n;]*$/.test(m.slice(close + 1, bodyOpen).replace(/->[^{]*/, ''))) {
            const bc = matchClose(m, bodyOpen);
            if (bc > 0) end = bc + 1;
        }
        const kind = isExtern ? 'extern' : container ? 'method' : 'function';
        const sig = (isExtern ? 'extern ' : '') + 'func ' + (container && mt[2] ? container + '.' : container ? container + '.' : '') +
            mt[3] + '(' + params + ')' + (ret ? ' -> ' + ret[1].trim() : '');
        add({
            name: mt[3], kind, container, params: splitParams(params), returns: ret ? ret[1].trim() : null,
            detail: sig, doc: docAbove(lines, ln) || docTrailing(lines[ln], mlines[ln]),
            selection: rangeOf(nameOff, nameOff + mt[3].length), range: rangeOf(mt.index, end),
            topLevel: depth[mt.index] === 0 || (inStruct && depth[mt.index] === depth[inStruct.bodyStart] + 1),
        });
        // параметри - як локальні імена для «перейти до визначення»
        if (close > open) {
            let p0 = open + 1;
            for (const p of splitParams(text.slice(open + 1, close))) {
                const at = text.indexOf(p.name, p0);
                if (at < 0 || at > close) continue;
                p0 = at + p.name.length;
                add({ name: p.name, kind: 'param', container: mt[3], detail: p.text, doc: '',
                    selection: rangeOf(at, at + p.name.length), range: rangeOf(at, at + p.name.length), scopeEnd: end });
            }
        }
    }

    // var ім'я [: тип] [= ...]  (також var state)
    const varRe = /\bvar\s+(?:state\s+)?([\p{L}_][\p{L}\p{N}_]*)/gu;
    for (const mt of m.matchAll(varRe)) {
        const nameOff = mt.index + mt[0].length - mt[1].length;
        const ln = posAt(starts, mt.index).line;
        const lineText = lines[ln];
        const col = posAt(starts, mt.index).character;
        add({
            name: mt[1], kind: 'variable', container: null,
            detail: lineText.slice(col).replace(/\s*\/\/.*$/, '').trim(),
            doc: docAbove(lines, ln) || docTrailing(lineText, mlines[ln]),
            selection: rangeOf(nameOff, nameOff + mt[1].length), range: rangeOf(mt.index, nameOff + mt[1].length),
            topLevel: depth[mt.index] === 0, scopeEnd: blockEnd(mt.index),
        });
    }
    // for x in ... / catch (e) - теж оголошення
    for (const mt of m.matchAll(/\bfor\s*\(?\s*([\p{L}_][\p{L}\p{N}_]*)(?:\s*,\s*([\p{L}_][\p{L}\p{N}_]*))?\s+in\b/gu)) {
        for (const nm of [mt[1], mt[2]]) {
            if (!nm) continue;
            const at = mt.index + mt[0].indexOf(nm, 3);
            add({ name: nm, kind: 'variable', container: null, detail: 'for ' + nm + ' in ...', doc: '',
                selection: rangeOf(at, at + nm.length), range: rangeOf(at, at + nm.length), topLevel: false,
                scopeEnd: bodyEndAfter(at) });
        }
    }
    for (const mt of m.matchAll(/\bcatch\s*\(?\s*([\p{L}_][\p{L}\p{N}_]*)/gu)) {
        const at = mt.index + mt[0].length - mt[1].length;
        add({ name: mt[1], kind: 'variable', container: null, detail: 'catch ' + mt[1], doc: '',
            selection: rangeOf(at, at + mt[1].length), range: rangeOf(at, at + mt[1].length), topLevel: false,
            scopeEnd: bodyEndAfter(at) });
    }

    symbols.sort((a, b) => (a.selection.start.line - b.selection.start.line) || (a.selection.start.character - b.selection.start.character));
    return { symbols, imports: parseImports(text, m, starts), masked: m, starts };
}

function splitParams(p) {
    const res = [];
    let d = 0, cur = '';
    for (const ch of p) {
        if ('(<[{'.includes(ch)) d++;
        else if (')>]}'.includes(ch)) d--;
        if (ch === ',' && d === 0) { if (cur.trim()) res.push(cur.trim()); cur = ''; continue; }
        cur += ch;
    }
    if (cur.trim()) res.push(cur.trim());
    return res.map((t) => {
        const mt = IDENT_RE.exec(t);
        return { name: mt ? mt[0] : t, text: t };
    });
}

// import "x" [{ a, b }] -> {path, names, range (рядка в лапках)}
function parseImports(text, m, starts) {
    const res = [];
    let mt;
    const ore = /(^|[\s;}])import\s+"([^"\n]*)"(\s*\{([^}]*)\})?/g;
    while ((mt = ore.exec(text)) !== null) {
        const kw = mt.index + mt[1].length;
        if (m.slice(kw, kw + 6) !== 'import') continue; // у коментарі чи рядку
        const q = text.indexOf('"', kw) + 1;
        res.push({
            path: mt[2],
            names: mt[4] ? mt[4].split(',').map((s) => s.trim()).filter(Boolean) : null,
            range: { start: posAt(starts, q), end: posAt(starts, q + mt[2].length) },
        });
    }
    return res;
}

function isFile(p) {
    try { return fs.statSync(p).isFile(); } catch { return false; }
}

// повний шлях модуля або null. opts: {libDirs: [], nxPath: [], fileExists}
function resolveImport(imp, fromFile, opts) {
    const exists = (opts && opts.fileExists) || isFile;
    const dir = path.dirname(fromFile);
    if (/\.nx$/i.test(imp)) {
        const p = path.resolve(dir, imp);
        return exists(p) ? p : null;
    }
    let d = path.resolve(dir);
    for (;;) {
        const c = path.join(d, 'nx_modules', imp, 'main.nx');
        if (exists(c)) return c;
        const parent = path.dirname(d);
        if (parent === d) break;
        d = parent;
    }
    for (const np of (opts && opts.nxPath) || []) {
        if (!np) continue;
        const a = path.join(np, imp + '.nx');
        if (exists(a)) return a;
        const b = path.join(np, imp, 'main.nx');
        if (exists(b)) return b;
    }
    for (const lib of (opts && opts.libDirs) || []) {
        if (!lib) continue;
        const a = path.join(lib, imp + '.nx');
        if (exists(a)) return a;
    }
    return null;
}

// Усі символи верхнього рівня з модулів, які файл імпортує (і далі за ланцюжком, до limit файлів).
// readFile(p) -> текст чи null; повертає [{file, symbol}]
function importedSymbols(text, file, opts, readFile, limit = 300) {
    const seen = new Set([path.resolve(file)]);
    const queue = [{ text, file }];
    const out = [];
    const cache = (opts && opts.cache) || null;
    while (queue.length && seen.size <= limit) {
        const cur = queue.shift();
        const parsed = cur.parsed || parseSymbols(cur.text);
        for (const imp of parsed.imports) {
            const p = resolveImport(imp.path, cur.file, opts);
            if (!p || seen.has(p)) continue;
            seen.add(p);
            let entry = cache && cache.get(p);
            if (!entry) {
                const t = readFile(p);
                if (t == null) continue;
                entry = { text: t, parsed: parseSymbols(t) };
                if (cache) cache.set(p, entry);
            }
            for (const s of entry.parsed.symbols) {
                if (s.kind === 'param') continue;
                if (s.kind === 'variable' && !s.topLevel) continue;
                if ((s.kind === 'function' || s.kind === 'extern') && !s.topLevel) continue;
                out.push({ file: p, symbol: s });
            }
            queue.push({ text: entry.text, file: p, parsed: entry.parsed });
        }
    }
    return out;
}

// слово (ідентифікатор) під позицією: {word, start, end} (зсуви) чи null
function wordAt(text, off) {
    const isId = (ch) => ch !== undefined && /[\p{L}\p{N}_]/u.test(ch);
    let a = off, b = off;
    while (a > 0 && isId(text[a - 1])) a--;
    while (b < text.length && isId(text[b])) b++;
    if (a === b) return null;
    const w = text.slice(a, b);
    if (!/^[\p{L}_]/u.test(w)) return null;
    return { word: w, start: a, end: b };
}

// виклик, у дужках якого стоїть курсор: {name, active} чи null
function callAt(masked, off) {
    let d = 0, commas = 0;
    for (let i = off - 1; i >= 0; i--) {
        const ch = masked[i];
        if (ch === ')' || ch === ']' || ch === '}') d++;
        else if (ch === '[' || ch === '{') { if (d === 0) return null; d--; }
        else if (ch === '(') {
            if (d === 0) {
                let j = i - 1;
                while (j >= 0 && /[ \t]/.test(masked[j])) j--;
                const w = wordAt(masked, j + 1);
                if (!w || w.end !== j + 1) return null;
                if (/^(if|while|for|catch|return)$/.test(w.word)) return null;
                const dot = w.start > 0 && masked[w.start - 1] === '.';
                return { name: w.word, active: commas, method: dot };
            }
            d--;
        } else if (ch === ',' && d === 0) commas++;
        else if (ch === ';') return null;
    }
    return null;
}

// Оголошення імені для позиції: найближче локальне (параметр, var до позиції в тій самій функції),
// потім функції/структури файлу, потім імпортовані. local: [{symbol}] з parseSymbols, offStarts для зсувів.
function findDefinition(name, off, parsed, imported) {
    const posOff = (p) => offsetAt(parsed.starts, p.line, p.character);
    let best = null;
    for (const s of parsed.symbols) {
        if (s.name !== name) continue;
        const so = posOff(s.selection.start);
        if (s.kind === 'param') {
            const fnStart = so, fnEnd = s.scopeEnd;
            if (off >= fnStart && off <= fnEnd) best = s; // найглибша функція - остання за порядком
            continue;
        }
        if (s.kind === 'variable' && !s.topLevel) {
            // видна від оголошення до кінця свого блоку; з кількох - найближча перед курсором
            if (so <= off && off <= (s.scopeEnd ?? Infinity) && (!best || posOff(best.selection.start) < so)) best = s;
        }
    }
    if (best) return { symbol: best, file: null };
    const order = ['function', 'struct', 'extern', 'method', 'variable', 'field'];
    for (const k of order) {
        const s = parsed.symbols.find((x) => x.name === name && x.kind === k && (k !== 'variable' || x.topLevel));
        if (s) return { symbol: s, file: null };
    }
    for (const k of order) {
        const e = imported.find((x) => x.symbol.name === name && x.symbol.kind === k);
        if (e) return e;
    }
    return null;
}

// Повідомлення `nx lint` -> [{line, message, severity}] (у звіті лінтера рядок не завжди є - шукаємо самі)
function mapLint(stdout, text) {
    const m = mask(text);
    const mlines = m.split('\n');
    const res = [];
    let severity = 'warning';
    const usedVar = new Map();
    for (const raw of stdout.split('\n')) {
        const line = raw.trim();
        if (!line) continue;
        if (line.startsWith('❌')) { severity = 'error'; continue; }
        if (line.startsWith('⚠')) { severity = 'warning'; continue; }
        if (line.startsWith('===') || line.startsWith('✅') || line.startsWith('[код')) continue;
        let mt;
        if ((mt = /^Рядок (\d+) /.exec(line))) {
            res.push({ line: parseInt(mt[1], 10) - 1, message: line, severity });
        } else if ((mt = /^Змінна '(.+)' оголошена/.exec(line))) {
            const nm = mt[1];
            const re = new RegExp('\\bvar\\s+(?:state\\s+)?' + nm.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '(?![\\p{L}\\p{N}_])', 'gu');
            const all = [...m.matchAll(re)];
            const k = usedVar.get(nm) || 0;
            usedVar.set(nm, k + 1);
            const hit = all[k] || all[0];
            const pos = hit ? posAt(lineStarts(m), hit.index) : { line: 0 };
            res.push({ line: pos.line, message: line, severity });
        } else if (/крапка з комою/.test(line)) {
            let any = false;
            mlines.forEach((l, i) => { if (l.includes(';')) { res.push({ line: i, message: line, severity }); any = true; } });
            if (!any) res.push({ line: 0, message: line, severity });
        } else if (/порожній блок/.test(line)) {
            let any = false;
            for (const h of m.matchAll(/\{\s*\}/g)) {
                res.push({ line: posAt(lineStarts(m), h.index).line, message: line, severity });
                any = true;
            }
            if (!any) res.push({ line: 0, message: line, severity });
        } else {
            res.push({ line: 0, message: line, severity });
        }
    }
    return res;
}

// "Parse Error: ... на рядку N, стовпець M" -> {line, character, message} чи null
function parseCheckError(stdout) {
    const mt = /на рядку (\d+)(?:, стовпець (\d+))?/u.exec(stdout);
    if (!mt) return null;
    return {
        line: Math.max(0, parseInt(mt[1], 10) - 1),
        character: mt[2] ? Math.max(0, parseInt(mt[2], 10) - 1) : 0,
        message: stdout.trim().split('\n')[0].replace(/^Parse Error:\s*/u, ''),
    };
}

module.exports = {
    mask, parseSymbols, parseImports, resolveImport, importedSymbols, wordAt, callAt,
    findDefinition, mapLint, parseCheckError, lineStarts, posAt, offsetAt, splitParams,
};
