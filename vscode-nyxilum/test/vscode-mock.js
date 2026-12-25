// Мінімальна підробка модуля 'vscode' для тестів extension.js без самого редактора.
'use strict';
const path = require('path');

class Position {
    constructor(line, character) { this.line = line; this.character = character; }
}
class Range {
    constructor(a, b, c, d) {
        if (a instanceof Position) { this.start = a; this.end = b; } else { this.start = new Position(a, b); this.end = new Position(c, d); }
    }
}
class Location { constructor(uri, r) { this.uri = uri; this.range = r instanceof Position ? new Range(r, r) : r; } }
class MarkdownString {
    constructor(v = '') { this.value = v; }
    appendText(t) { this.value += t; return this; }
    appendMarkdown(t) { this.value += t; return this; }
    appendCodeblock(c, lang) { this.value += '\n```' + lang + '\n' + c + '\n```\n'; return this; }
}
class SnippetString { constructor(v) { this.value = v; } }
class CompletionItem { constructor(label, kind) { this.label = label; this.kind = kind; } }
class Hover { constructor(contents, range) { this.contents = contents; this.range = range; } }
class SignatureInformation { constructor(label, doc) { this.label = label; this.documentation = doc; this.parameters = []; } }
class ParameterInformation { constructor(label) { this.label = label; } }
class SignatureHelp { constructor() { this.signatures = []; } }
class DocumentSymbol {
    constructor(name, detail, kind, range, sel) { Object.assign(this, { name, detail, kind, range, selectionRange: sel, children: [] }); }
}
class Diagnostic { constructor(range, message, severity) { Object.assign(this, { range, message, severity }); } }

class TextEdit { static replace(range, newText) { return { range, newText }; } }

const Uri = {
    file(p) { return { scheme: 'file', fsPath: p, toString: () => 'file://' + p }; },
};

const settings = {};
const collections = {};
const textDocuments = [];

function doc(file, text, languageId = 'nyxilum') {
    const starts = [0];
    for (let i = 0; i < text.length; i++) if (text[i] === '\n') starts.push(i + 1);
    const lines = text.split('\n');
    return {
        uri: Uri.file(file), fileName: file, languageId, version: 1, isClosed: false, isUntitled: false,
        getText: () => text,
        get lineCount() { return lines.length; },
        lineAt: (n) => ({ text: lines[n] }),
        offsetAt: (p) => starts[p.line] + p.character,
        positionAt(off) {
            let l = 0;
            while (l + 1 < starts.length && starts[l + 1] <= off) l++;
            return new Position(l, off - starts[l]);
        },
    };
}

const enumOf = (names) => Object.fromEntries(names.map((n, i) => [n, i]));
module.exports = {
    Position, Range, Location, MarkdownString, SnippetString, CompletionItem, Hover,
    SignatureInformation, ParameterInformation, SignatureHelp, DocumentSymbol, Diagnostic, TextEdit, Uri,
    CompletionItemKind: enumOf(['Text', 'Method', 'Function', 'Constructor', 'Field', 'Variable', 'Class', 'Interface', 'Module', 'Property', 'Unit', 'Value', 'Enum', 'Keyword', 'Snippet', 'Color', 'File', 'Reference', 'Folder', 'EnumMember', 'Constant', 'Struct']),
    SymbolKind: enumOf(['File', 'Module', 'Namespace', 'Package', 'Class', 'Method', 'Property', 'Field', 'Constructor', 'Enum', 'Interface', 'Function', 'Variable', 'Constant', 'String', 'Number', 'Boolean', 'Array', 'Object', 'Key', 'Null', 'EnumMember', 'Struct']),
    DiagnosticSeverity: { Error: 0, Warning: 1, Information: 2, Hint: 3 },
    workspace: {
        workspaceFolders: [],
        textDocuments,
        getConfiguration: () => ({ get: (k, d) => (k in settings ? settings[k] : d) }),
    },
    languages: {
        createDiagnosticCollection(name) {
            const m = new Map();
            const c = { set: (u, l) => m.set(u.fsPath, l), delete: (u) => m.delete(u.fsPath), get: (u) => m.get(u.fsPath), dispose() {} };
            collections[name] = c;
            return c;
        },
    },
    window: { showWarningMessage() {} },
    // для тестів
    _settings: settings, _collections: collections, _doc: doc, _path: path,
};
