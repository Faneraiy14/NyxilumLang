# Nyxilum for VS Code

*[Українською](README.uk.md)*

Features:

- **Highlighting** for `.nx`: keywords (including `extern`, `state`), system-dialect types
  (`int64`, `uint8`, `ptr<...>`, `float64` etc.), hex numbers, `${...}` inside strings,
  function and struct names in declarations.
- **Completion**: keywords, every built-in function with signature and description, functions,
  structs and variables of the current file **and of every module it imports** (relative `.nx`,
  packages in `nx_modules/`, `NX_PATH`, the standard library, following the import chain).
  After a dot — struct fields and methods. Inside `import "` — library modules, installed
  packages and files.
- **Hover**: signature and the comment above the declaration (or at the end of its line), and
  which file it comes from.
- **Go to definition** (F12 / Ctrl+click): locals and parameters, functions, structs, fields
  and methods, including in other files; from `import "..."` to the module itself.
- **Signature help** while typing a call.
- **Outline** (Ctrl+Shift+O): structs with fields and methods, functions, variables.
- **Syntax check while typing** (`nx check`, lexer and parser only, no code is run) and
  **linter on save** (`nx lint`: long lines, unused variables, `;`, empty blocks).
- **Formatting** (Shift+Alt+F or "Format On Save") — `nx format`: indentation and spacing, comments are kept.
- **"Nyxilum: run file" command** (▷ button above the editor) — `nx <file>` in a terminal.
- Snippets: `func`, `funct`, `struct`, `if`, `ife`, `while`, `for`, `fori`, `try`, `import`.

The built-in list (`builtins.json`) is generated from the language sources:
`python3 scripts/gen_builtins.py` (with `--check` it only verifies the file is current).
The old `createCanvas`, `gui*`, `isKeyDown` etc., which exist only in the C# runtime, are shown struck through.

## Settings

| Setting | What it does |
|---|---|
| `nyxilum.nxPath` | command or path of `nx` (default `nx` from PATH) |
| `nyxilum.libPath` | standard library folder; empty — `NX_LIB`, `lib/` next to the real `nx`, `lib/` in the workspace |
| `nyxilum.importPaths` | extra folders for `import` (like `NX_PATH`) |
| `nyxilum.checkOnType` | `nx check` while typing (on by default) |
| `nyxilum.lintOnSave` | `nx lint` on open and save (on by default) |

Without `nx`, highlighting, completion, hover and go to definition still work; only the check
and the linter are off (a warning is shown once).

## Tests

```bash
cd vscode-nyxilum
node --test test/*.test.js                     # parsing and providers (no VS Code needed)
NX=$(command -v nx) node --test test/*.test.js # plus nx check / nx lint with a real nx
python3 scripts/gen_builtins.py --check
```

## Local testing in the editor (without publishing)

1. Open the `vscode-nyxilum` folder in VS Code.
2. Press `F5` — a new window ("Extension Development Host") opens with the
   extension active. Open any `.nx` file from `tests/` in it.

## Packaging into a `.vsix` (to install it yourself without the Marketplace)

```bash
npx @vscode/vsce package
code --install-extension nyxilum-0.5.0.vsix
```

Publishing to the official VS Code Marketplace is a separate step (requires
a Publisher account at https://marketplace.visualstudio.com) — not done
automatically here.
