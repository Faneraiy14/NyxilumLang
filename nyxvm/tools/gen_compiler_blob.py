#!/usr/bin/env python3
"""Генерує nyxvm/src/compiler_blob.c - компілятор мови (compiler/embed.nx)
як байткод .nxb плюс вшита стандартна бібліотека (lib/*.nx, без мережі й ОС).

    python3 nyxvm/tools/gen_compiler_blob.py            # збирає nxc (H8; NX_EXE=... - C#-nx)
    python3 nyxvm/tools/gen_compiler_blob.py --nyxvm build/nyxvm   # збирає сам себе
    python3 nyxvm/tools/gen_compiler_blob.py --check     # лише звірити (CI)

Файл зберігається в git: збирати nyxvm можна без .NET."""
import os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "nyxvm", "src", "compiler_blob.c")
ENTRY = os.path.join(ROOT, "compiler", "embed.nx")
# Модулі lib/ без мережі й БД (у bytes/crypto base64, md5 і випадковість
# дає лише nx - у nyxvm ці функції кажуть, що їх нема; решта працює)
STDLIB = ["bytes", "collections", "crypto", "datetime", "strings", "testing", "url", "vec"]


def build_nxb(nyxvm):
    with tempfile.TemporaryDirectory() as t:
        out = os.path.join(t, "c.nxb")
        if nyxvm:
            cmd = [nyxvm, "--build", ENTRY, "-o", out]
        elif os.environ.get("NX_EXE") or os.environ.get("NX"):
            nx = os.environ.get("NX_EXE") or os.environ.get("NX")
            cmd = [nx, "build", "--bytecode", ENTRY, "-o", out]
        else:
            # H8: типово nxc (tests/common.sh: $NXC, кеш або насіння), без .NET
            sh = '. "$1/tests/common.sh" && nx_need_nxc >&2 && printf %s "$NXC"'
            r = subprocess.run(["bash", "-c", sh, "-", ROOT], capture_output=True, text=True, env=dict(os.environ, ROOT=ROOT))
            if r.returncode != 0 or not r.stdout:
                sys.exit("не вдалося отримати nxc (tests/common.sh):\n" + r.stderr)
            cmd = [r.stdout, "--bytecode", ENTRY, "-o", out, "--lib", os.path.join(ROOT, "lib")]
        env = dict(os.environ, NX_NO_CACHE="1")
        r = subprocess.run(cmd, capture_output=True, text=True, env=env)
        if r.returncode != 0 or not os.path.exists(out):
            sys.exit("не вдалося зібрати compiler/embed.nx:\n" + r.stdout + r.stderr)
        return open(out, "rb").read()


def c_bytes(data):
    lines = []
    for i in range(0, len(data), 24):
        lines.append("    " + ",".join(str(b) for b in data[i:i + 24]) + ",")
    return "\n".join(lines) if lines else "    0,"


def generate(nxb):
    parts = ["/* Згенеровано nyxvm/tools/gen_compiler_blob.py - не редагувати.",
             " * Компілятор мови (тека compiler/) як байткод і вшита стандартна бібліотека. */",
             "#include <stddef.h>",
             "typedef struct { const char *name; const unsigned char *data; size_t len; } NxEmbedFile;",
             "",
             "const unsigned char nx_compiler_nxb[] = {", c_bytes(nxb), "};",
             "const size_t nx_compiler_nxb_len = %d;" % len(nxb), ""]
    for m in STDLIB:
        data = open(os.path.join(ROOT, "lib", m + ".nx"), "rb").read()
        parts += ["static const unsigned char lib_%s[] = {" % m, c_bytes(data), "};"]
    parts += ["", "const NxEmbedFile nx_stdlib_files[] = {"]
    for m in STDLIB:
        n = len(open(os.path.join(ROOT, "lib", m + ".nx"), "rb").read())
        parts.append('    { "%s.nx", lib_%s, %d },' % (m, m, n))
    parts += ["};", "const int nx_stdlib_count = %d;" % len(STDLIB), ""]
    return "\n".join(parts)


def main():
    args = sys.argv[1:]
    nyxvm = args[args.index("--nyxvm") + 1] if "--nyxvm" in args else None
    nxb = build_nxb(nyxvm)
    text = generate(nxb)
    if "--check" in args:
        old = open(OUT, encoding="utf-8").read() if os.path.exists(OUT) else ""
        if old != text:
            sys.exit("nyxvm/src/compiler_blob.c застарів: python3 nyxvm/tools/gen_compiler_blob.py")
        print("compiler_blob.c актуальний")
        return
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("записано nyxvm/src/compiler_blob.c (.nxb %d байт)" % len(nxb))


main()
