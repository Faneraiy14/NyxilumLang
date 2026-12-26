// extension.js — Nyxilum у VS Code: підказки (ключові слова, вбудовані функції з описом, символи файлу
// і модулів, які він імпортує), опис при наведенні, перехід до визначення (і з import "..." до файлу),
// підказка параметрів, структура файлу (Outline), `nx check` під час набору, `nx lint` при збереженні,
// команда «Запустити файл».
//
// Розбір тексту — у lang.js (без VS Code, тести в test/). Список вбудованих — builtins.json,
// згенерований з джерел мови (scripts/gen_builtins.py), а не переписаний вручну.
'use strict';

const vscode = require('vscode');
const { execFile } = require('child_process');
const { writeFile, unlink, mkdtemp, rm } = require('fs/promises');
const fs = require('fs');
const { tmpdir } = require('os');
const path = require('path');
const L = require('./lang');
const BUILTINS = require('./builtins.json');

const KEYWORDS = [
    'func', 'extern', 'var', 'state', 'if', 'else', 'while', 'for', 'return',
    'break', 'continue', 'true', 'false', 'null', 'in',
    'struct', 'self', 'import', 'try', 'catch', 'throw', 'extends', 'super',
];
const BUILTIN_BY_NAME = new Map(BUILTINS.builtins.map((b) => [b.name, b]));

function config() {
    return vscode.workspace.getConfiguration('nyxilum');
}

// ---------- де nx і стандартна бібліотека ----------
function findOnPath(cmd) {
    if (!cmd) return null;
    if (path.isAbsolute(cmd) || cmd.includes('/') || cmd.includes('\\')) return fs.existsSync(cmd) ? cmd : null;
    const exts = process.platform === 'win32' ? ['.exe', '.cmd', '.bat', ''] : [''];
    for (const dir of (process.env.PATH || '').split(path.delimiter)) {
        if (!dir) continue;
        for (const e of exts) {
            const p = path.join(dir, cmd + e);
            try { if (fs.statSync(p).isFile()) return p; } catch { /* нема */ }
        }
    }
    return null;
}

// Справжній nx за символьним посиланням; маленький скрипт-обгортка `exec "<шлях>" ...` теж розгортається.
function realNx(p) {
    try {
        const real = fs.realpathSync(p);
        if (fs.statSync(real).size < 4096) {
            const mt = /exec\s+"([^"$]+)"/.exec(fs.readFileSync(real, 'utf8'));
            if (mt && fs.existsSync(mt[1])) return fs.realpathSync(mt[1]);
        }
        return real;
    } catch {
        return p;
    }
}

let libCache = null;
function libDirs() {
    const key = JSON.stringify([config().get('libPath'), config().get('nxPath'), process.env.NX_LIB,
        (vscode.workspace.workspaceFolders || []).map((f) => f.uri.fsPath)]);
    if (libCache && libCache.key === key) return libCache.dirs;
    const dirs = [];
    const push = (d) => { if (d && fs.existsSync(d) && !dirs.includes(d)) dirs.push(d); };
    push(config().get('libPath'));
    push(process.env.NX_LIB);
    const nx = findOnPath(config().get('nxPath') || 'nx');
    if (nx) push(path.join(path.dirname(realNx(nx)), 'lib'));
    for (const f of vscode.workspace.workspaceFolders || []) push(path.join(f.uri.fsPath, 'lib'));
    libCache = { key, dirs };
    return dirs;
}

// Кеш розібраних модулів: відкритий у редакторі файл - з редактора (за версією), інший - з диска (за mtime).
const fileCache = {
    m: new Map(),
    get(p) {
        const open = vscode.workspace.textDocuments.find((d) => d.uri.scheme === 'file' && d.uri.fsPath === p);
        const e = this.m.get(p);
        if (open) {
            const v = 'doc:' + open.version;
            if (e && e.version === v) return e;
            const t = open.getText();
            const ne = { text: t, parsed: L.parseSymbols(t), version: v };
            this.m.set(p, ne);
            return ne;
        }
        let mtime;
        try { mtime = fs.statSync(p).mtimeMs; } catch { return null; }
        return e && e.version === mtime ? e : null;
    },
    set(p, e) {
        try { e.version = fs.statSync(p).mtimeMs; } catch { e.version = 0; }
        this.m.set(p, e);
    },
};

function resolveOpts() {
    const env = (process.env.NX_PATH || '').split(process.platform === 'win32' ? ';' : ':').filter(Boolean);
    return { libDirs: libDirs(), nxPath: [...(config().get('importPaths') || []), ...env], cache: fileCache };
}

function readText(p) {
    try { return fs.readFileSync(p, 'utf8'); } catch { return null; }
}

function analyze(document) {
    const text = document.getText();
    const parsed = L.parseSymbols(text);
    const file = document.uri.scheme === 'file' ? document.uri.fsPath
        : path.join((vscode.workspace.workspaceFolders || [])[0]?.uri.fsPath || process.cwd(), 'untitled.nx');
    const imported = L.importedSymbols(text, file, resolveOpts(), readText);
    return { text, parsed, file, imported };
}

// ---------- представлення ----------
const KIND = {
    function: vscode.CompletionItemKind.Function,
    extern: vscode.CompletionItemKind.Function,
    method: vscode.CompletionItemKind.Method,
    struct: vscode.CompletionItemKind.Struct,
    field: vscode.CompletionItemKind.Field,
    variable: vscode.CompletionItemKind.Variable,
    param: vscode.CompletionItemKind.Variable,
};
const SYMKIND = {
    function: vscode.SymbolKind.Function,
    extern: vscode.SymbolKind.Function,
    method: vscode.SymbolKind.Method,
    struct: vscode.SymbolKind.Struct,
    field: vscode.SymbolKind.Field,
    variable: vscode.SymbolKind.Variable,
};

function toRange(r) {
    return new vscode.Range(r.start.line, r.start.character, r.end.line, r.end.character);
}

function isCallable(s) {
    return s.kind === 'function' || s.kind === 'extern' || s.kind === 'method';
}

function isMember(s) {
    return s.kind === 'field' || s.kind === 'method';
}

function symbolMarkdown(s, file, here) {
    const md = new vscode.MarkdownString();
    md.appendCodeblock(s.detail, 'nyxilum');
    if (s.doc) md.appendText(s.doc);
    if (file && file !== here) md.appendMarkdown('\n\n*з ' + path.basename(file).replace(/[*_`\\]/g, '\\$&') + '*');
    return md;
}

function builtinMarkdown(b) {
    const md = new vscode.MarkdownString();
    md.appendCodeblock(b.signature || b.name + '(...)', 'nyxilum');
    if (b.doc) md.appendText(b.doc);
    md.appendMarkdown(b.legacy ? '\n\n*вбудована функція старого C#-рантайму; у nx 2.0 її немає*' : '\n\n*вбудована функція*');
    return md;
}

function symbolItem(s, file, here) {
    const item = new vscode.CompletionItem(s.name, KIND[s.kind] || vscode.CompletionItemKind.Text);
    item.detail = s.detail + (file && file !== here ? '  — ' + path.basename(file) : '');
    if (s.doc) item.documentation = s.doc;
    if (isCallable(s)) item.insertText = new vscode.SnippetString(s.name.replace(/\$/g, '\\$') + '($0)');
    return item;
}

// ---------- підказки ----------
function importCompletions(document, prefix) {
    const items = [];
    const seen = new Set();
    const add = (label, kind, detail, doc) => {
        if (seen.has(label)) return null;
        seen.add(label);
        const it = new vscode.CompletionItem(label, kind);
        it.detail = detail;
        if (doc) it.documentation = doc;
        items.push(it);
        return it;
    };
    if (!prefix.includes('/')) {
        for (const lib of libDirs()) {
            let names = [];
            try { names = fs.readdirSync(lib).filter((f) => f.endsWith('.nx')); } catch { /* */ }
            for (const f of names) {
                const m = BUILTINS.modules.find((x) => x.name === f.slice(0, -3));
                add(f.slice(0, -3), vscode.CompletionItemKind.Module, 'стандартна бібліотека', m && m.doc);
            }
        }
        for (const m of BUILTINS.modules) add(m.name, vscode.CompletionItemKind.Module, 'стандартна бібліотека', m.doc);
    }
    if (document.uri.scheme !== 'file') return items;
    const dir = path.dirname(document.uri.fsPath);
    if (!prefix.includes('/')) {
        for (let d = dir; ; d = path.dirname(d)) {
            try {
                for (const p of fs.readdirSync(path.join(d, 'nx_modules'))) {
                    add(p, vscode.CompletionItemKind.Module, 'пакет (nx_modules/)');
                }
            } catch { /* */ }
            if (path.dirname(d) === d) break;
        }
    }
    // відносні файли .nx і теки
    const sub = prefix.includes('/') ? prefix.slice(0, prefix.lastIndexOf('/') + 1) : '';
    let entries = [];
    try { entries = fs.readdirSync(path.join(dir, sub), { withFileTypes: true }); } catch { /* */ }
    for (const e of entries) {
        if (e.isFile() && e.name.endsWith('.nx') && path.join(dir, sub, e.name) !== document.uri.fsPath) {
            add(sub + e.name, vscode.CompletionItemKind.File, 'файл');
        } else if (e.isDirectory() && !e.name.startsWith('.') && e.name !== 'nx_modules') {
            const it = add(sub + e.name + '/', vscode.CompletionItemKind.Folder, 'тека');
            if (it) it.command = { command: 'editor.action.triggerSuggest', title: '' };
        }
    }
    return items;
}

function provideCompletion(document, position) {
    const before = document.lineAt(position.line).text.slice(0, position.character);
    const imp = /\bimport\s+"([^"]*)$/.exec(before);
    if (imp) {
        const items = importCompletions(document, imp[1]);
        // замінюємо весь уже набраний шлях (з "/" у ньому)
        const range = new vscode.Range(position.line, position.character - imp[1].length, position.line, position.character);
        items.forEach((it) => { it.range = range; });
        return items;
    }
    const a = analyze(document);
    const off = document.offsetAt(position);
    // у рядку чи коментарі (mask їх затирає пробілами) нічого не підказуємо
    if (off > 0 && a.parsed.masked[off - 1] !== a.text[off - 1]) return [];
    const here = a.file;
    const all = [...a.parsed.symbols.map((s) => ({ symbol: s, file: here })), ...a.imported];
    const items = [];
    const seen = new Set();
    if (/\.\s*[\p{L}\p{N}_]*$/u.test(before) && !/\d\.\d*$/.test(before)) {
        // після крапки: поля й методи відомих структур
        for (const e of all) {
            const s = e.symbol;
            if (!isMember(s) || seen.has(s.kind + ':' + s.name)) continue;
            seen.add(s.kind + ':' + s.name);
            const it = symbolItem(s, e.file, here);
            it.detail = s.container + ' · ' + it.detail;
            items.push(it);
        }
        return items;
    }
    for (const kw of KEYWORDS) {
        const it = new vscode.CompletionItem(kw, vscode.CompletionItemKind.Keyword);
        it.sortText = '3' + kw;
        items.push(it);
    }
    for (const e of all) {
        const s = e.symbol;
        if (isMember(s) || seen.has(s.name)) continue;
        if (e.file !== here && s.name.startsWith('_')) continue;
        seen.add(s.name);
        const it = symbolItem(s, e.file, here);
        it.sortText = (e.file === here ? '0' : '1') + s.name;
        items.push(it);
    }
    for (const b of BUILTINS.builtins) {
        if (seen.has(b.name)) continue;
        const it = new vscode.CompletionItem(b.name, vscode.CompletionItemKind.Function);
        it.detail = b.legacy ? 'лише старий C#-рантайм' : b.signature || 'вбудована функція';
        if (b.doc) it.documentation = b.doc;
        it.insertText = new vscode.SnippetString(b.name + '($0)');
        it.sortText = (b.legacy ? '4' : '2') + b.name;
        if (b.legacy) it.tags = [1]; // CompletionItemTag.Deprecated - закреслено
        items.push(it);
    }
    return items;
}

// ---------- опис, визначення, підпис ----------
function importAt(a, position) {
    return a.parsed.imports.find((i) => i.range.start.line === position.line &&
        position.character >= i.range.start.character && position.character <= i.range.end.character);
}

function identAt(document, a, position) {
    const off = document.offsetAt(position);
    const w = L.wordAt(a.text, off);
    if (!w || a.parsed.masked.slice(w.start, w.end) !== w.word) return null; // у рядку чи коментарі
    const lead = a.parsed.masked.slice(Math.max(0, w.start - 16), w.start);
    w.dotted = /\.[ \t]*$/.test(lead) && !/\d\.[ \t]*$/.test(lead);
    w.off = off;
    w.range = new vscode.Range(document.positionAt(w.start), document.positionAt(w.end));
    return w;
}

function members(a, name) {
    return [...a.parsed.symbols.map((s) => ({ symbol: s, file: a.file })), ...a.imported]
        .filter((e) => e.symbol.name === name && isMember(e.symbol));
}

function provideHover(document, position) {
    const a = analyze(document);
    const imp = importAt(a, position);
    if (imp) {
        const p = L.resolveImport(imp.path, a.file, resolveOpts());
        const md = new vscode.MarkdownString();
        if (p) md.appendText('модуль: ' + p);
        else md.appendText('Модуль «' + imp.path + '» не знайдено (шукаю відносно файлу, у nx_modules/, NX_PATH ' +
            'і стандартній бібліотеці). Пакет ставиться командою: nx install ' + imp.path);
        return new vscode.Hover(md, toRange(imp.range));
    }
    const w = identAt(document, a, position);
    if (!w) return null;
    if (w.dotted) {
        const m = members(a, w.word);
        if (!m.length) return null;
        const md = symbolMarkdown(m[0].symbol, m[0].file, a.file);
        if (m.length > 1) md.appendMarkdown('\n\n*і ще ' + (m.length - 1) + ' з такою назвою*');
        return new vscode.Hover(md, w.range);
    }
    const def = L.findDefinition(w.word, w.off, a.parsed, a.imported);
    if (def) return new vscode.Hover(symbolMarkdown(def.symbol, def.file || a.file, a.file), w.range);
    const b = BUILTIN_BY_NAME.get(w.word);
    return b ? new vscode.Hover(builtinMarkdown(b), w.range) : null;
}

function provideDefinition(document, position) {
    const a = analyze(document);
    const imp = importAt(a, position);
    if (imp) {
        const p = L.resolveImport(imp.path, a.file, resolveOpts());
        return p ? new vscode.Location(vscode.Uri.file(p), new vscode.Position(0, 0)) : null;
    }
    const w = identAt(document, a, position);
    if (!w) return null;
    const loc = (e) => new vscode.Location(e.file === a.file ? document.uri : vscode.Uri.file(e.file), toRange(e.symbol.selection));
    if (w.dotted) return members(a, w.word).map(loc);
    const def = L.findDefinition(w.word, w.off, a.parsed, a.imported);
    return def ? loc({ symbol: def.symbol, file: def.file || a.file }) : null;
}

function provideSignatureHelp(document, position) {
    const a = analyze(document);
    const call = L.callAt(a.parsed.masked, document.offsetAt(position));
    if (!call) return null;
    let label = null, doc = '', params = [];
    const all = [...a.parsed.symbols.map((s) => ({ symbol: s, file: a.file })), ...a.imported];
    const hit = all.find((e) => e.symbol.name === call.name && isCallable(e.symbol) &&
        (call.method ? e.symbol.kind === 'method' : e.symbol.kind !== 'method'));
    if (hit) {
        label = hit.symbol.detail.replace(/^extern\s+/, '').replace(/^func\s+/, '');
        doc = hit.symbol.doc || '';
        params = hit.symbol.params.map((p) => p.text);
    } else if (!call.method && BUILTIN_BY_NAME.has(call.name)) {
        const b = BUILTIN_BY_NAME.get(call.name);
        if (!b.signature) return null;
        label = b.signature;
        doc = b.doc || '';
        params = L.splitParams(label.slice(label.indexOf('(') + 1, label.lastIndexOf(')'))).map((p) => p.text);
    }
    if (!label) return null;
    const sig = new vscode.SignatureInformation(label, doc || undefined);
    let from = label.indexOf('(') + 1;
    for (const p of params) {
        const at = label.indexOf(p, from);
        if (at < 0) break;
        sig.parameters.push(new vscode.ParameterInformation([at, at + p.length]));
        from = at + p.length;
    }
    const help = new vscode.SignatureHelp();
    help.signatures = [sig];
    help.activeSignature = 0;
    help.activeParameter = Math.min(call.active, Math.max(0, sig.parameters.length - 1));
    return help;
}

function provideDocumentSymbols(document) {
    const parsed = L.parseSymbols(document.getText());
    const out = [];
    const structs = new Map();
    for (const s of parsed.symbols) {
        if (s.kind === 'param' || (!s.topLevel && !isMember(s) && s.kind !== 'struct')) continue;
        const ds = new vscode.DocumentSymbol(s.name, s.detail, SYMKIND[s.kind], toRange(s.range), toRange(s.selection));
        if (s.kind === 'struct') structs.set(s.name, ds);
        if (isMember(s) && structs.has(s.container)) structs.get(s.container).children.push(ds);
        else out.push(ds);
    }
    return out;
}

// ---------- діагностика ----------
// `nx check` — лише лексер і парсер, код не виконується, тож безпечно на кожну паузу в наборі.
// `nx lint` — теж без виконання; при відкритті й збереженні.
const diagnostics = vscode.languages.createDiagnosticCollection('nyxilum');
const lintDiagnostics = vscode.languages.createDiagnosticCollection('nyxilum-lint');
const debounceTimers = new Map();
const DEBOUNCE_MS = 400;
let tempDirPromise = null;
let warnedNoNx = false;

function runNx(args) {
    const nx = config().get('nxPath') || 'nx';
    return new Promise((resolve) => {
        execFile(nx, args, { timeout: 10000, windowsHide: true, maxBuffer: 4 << 20 }, (error, stdout, stderr) => {
            if (error && error.code === 'ENOENT' && !warnedNoNx) {
                warnedNoNx = true;
                vscode.window.showWarningMessage('Nyxilum: команду nx не знайдено, тож перевірка синтаксису й лінтер вимкнені. ' +
                    'Шлях до nx задається в налаштуванні nyxilum.nxPath.');
            }
            resolve({ error, stdout: stdout ?? '', stderr: stderr ?? '' });
        });
    });
}

async function withTempCopy(document, fn) {
    let tempFile;
    try {
        tempDirPromise ??= mkdtemp(path.join(tmpdir(), 'nyxilum-check-'));
        const dir = await tempDirPromise;
        const safeName = Buffer.from(document.uri.toString()).toString('base64url').slice(-40);
        tempFile = path.join(dir, `${safeName}-${process.hrtime.bigint()}.nx`);
        await writeFile(tempFile, document.getText(), 'utf8');
        return await fn(tempFile);
    } catch {
        return null;
    } finally {
        if (tempFile) unlink(tempFile).catch(() => {});
    }
}

async function checkDocument(document) {
    if (document.languageId !== 'nyxilum' || document.isClosed) return;
    if (!config().get('checkOnType', true)) { diagnostics.delete(document.uri); return; }
    const version = document.version;
    await withTempCopy(document, async (tmp) => {
        const { error, stdout } = await runNx(['check', tmp]);
        if (document.isClosed || document.version !== version) return;
        if (!error) { diagnostics.set(document.uri, []); return; }
        const e = L.parseCheckError(stdout);
        if (!e) return;
        const line = Math.min(e.line, document.lineCount - 1);
        const len = document.lineAt(line).text.length;
        const range = new vscode.Range(line, Math.min(e.character, len), line, Math.max(Math.min(e.character, len) + 1, len));
        const d = new vscode.Diagnostic(range, e.message, vscode.DiagnosticSeverity.Error);
        d.source = 'nx check';
        diagnostics.set(document.uri, [d]);
    });
}

async function lintDocument(document) {
    if (document.languageId !== 'nyxilum' || document.isClosed) return;
    if (!config().get('lintOnSave', true)) { lintDiagnostics.delete(document.uri); return; }
    const version = document.version;
    await withTempCopy(document, async (tmp) => {
        const { stdout } = await runNx(['lint', tmp]);
        if (document.isClosed || document.version !== version || !stdout.includes('LINTER REPORT')) return;
        const list = L.mapLint(stdout, document.getText()).map((x) => {
            const line = Math.min(Math.max(0, x.line), document.lineCount - 1);
            const t = document.lineAt(line).text;
            const first = t.length - t.trimStart().length;
            const d = new vscode.Diagnostic(new vscode.Range(line, first, line, Math.max(first + 1, t.length)), x.message,
                x.severity === 'error' ? vscode.DiagnosticSeverity.Error : vscode.DiagnosticSeverity.Warning);
            d.source = 'nx lint';
            return d;
        });
        lintDiagnostics.set(document.uri, list);
    });
}

function scheduleCheck(document) {
    if (document.languageId !== 'nyxilum') return;
    const key = document.uri.toString();
    clearTimeout(debounceTimers.get(key));
    debounceTimers.set(key, setTimeout(() => checkDocument(document), DEBOUNCE_MS));
}

// ---------- форматування ----------
// `nx format` друкує весь файл; не розбирається - код виходу 1, і документ лишається як є. Старий nx (до 12.2026) файли з
// коментарями повертав без змін і з попередженням у stderr - теж нічого не міняємо.
async function provideFormatting(document) {
    const version = document.version;
    const text = document.getText();
    const out = await withTempCopy(document, (tmp) => runNx(['format', tmp]));
    if (!out || out.error || out.stderr || !out.stdout || document.version !== version || out.stdout === text) return [];
    return [vscode.TextEdit.replace(new vscode.Range(document.positionAt(0), document.positionAt(text.length)), out.stdout)];
}

// ---------- запуск ----------
function shellQuote(s) {
    if (process.platform === 'win32') return "'" + s.replace(/'/g, "''") + "'"; // PowerShell
    return "'" + s.replace(/'/g, "'\\''") + "'";
}

async function runFile() {
    const ed = vscode.window.activeTextEditor;
    if (!ed || ed.document.languageId !== 'nyxilum') return;
    if (ed.document.isUntitled || !(await ed.document.save())) {
        vscode.window.showWarningMessage('Nyxilum: щоб запустити, збережи файл на диск.');
        return;
    }
    const nx = config().get('nxPath') || 'nx';
    const term = vscode.window.terminals.find((t) => t.name === 'Nyxilum') || vscode.window.createTerminal('Nyxilum');
    term.show(true);
    const cmd = /[\\/\s]/.test(nx) ? shellQuote(nx) : nx;
    term.sendText((process.platform === 'win32' && cmd !== nx ? '& ' : '') + cmd + ' ' + shellQuote(ed.document.fileName));
}

function activate(context) {
    const sel = { language: 'nyxilum' };
    context.subscriptions.push(
        vscode.languages.registerCompletionItemProvider(sel, { provideCompletionItems: provideCompletion }, '.', '"', '/'),
        vscode.languages.registerHoverProvider(sel, { provideHover }),
        vscode.languages.registerDefinitionProvider(sel, { provideDefinition }),
        vscode.languages.registerSignatureHelpProvider(sel, { provideSignatureHelp }, '(', ','),
        vscode.languages.registerDocumentSymbolProvider(sel, { provideDocumentSymbols }),
        vscode.languages.registerDocumentFormattingEditProvider(sel, { provideDocumentFormattingEdits: provideFormatting }),
        vscode.commands.registerCommand('nyxilum.runFile', runFile),
        diagnostics, lintDiagnostics,
        vscode.workspace.onDidOpenTextDocument((d) => { scheduleCheck(d); lintDocument(d); }),
        vscode.workspace.onDidChangeTextDocument((e) => scheduleCheck(e.document)),
        vscode.workspace.onDidSaveTextDocument(lintDocument),
        vscode.workspace.onDidChangeConfiguration((e) => {
            if (!e.affectsConfiguration('nyxilum')) return;
            libCache = null;
            warnedNoNx = false;
            vscode.workspace.textDocuments.forEach((d) => { scheduleCheck(d); lintDocument(d); });
        }),
        vscode.workspace.onDidCloseTextDocument((document) => {
            const key = document.uri.toString();
            clearTimeout(debounceTimers.get(key));
            debounceTimers.delete(key);
            diagnostics.delete(document.uri);
            lintDiagnostics.delete(document.uri);
        }),
    );
    vscode.workspace.textDocuments.forEach((d) => { scheduleCheck(d); lintDocument(d); });
}

function deactivate() {
    for (const timer of debounceTimers.values()) clearTimeout(timer);
    debounceTimers.clear();
    if (tempDirPromise) tempDirPromise.then((dir) => rm(dir, { recursive: true, force: true })).catch(() => {});
}

module.exports = {
    activate, deactivate,
    _test: { provideCompletion, provideHover, provideDefinition, provideSignatureHelp, provideDocumentSymbols, checkDocument, lintDocument, provideFormatting, libDirs, realNx },
};
