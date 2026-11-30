#!/usr/bin/env python3
"""Генерує nyxvm-nx/compiler_blob.nx - компілятор мови (compiler/embed.nx) як байткод .nxb
плюс вшита стандартна бібліотека (lib/*.nx), для nyxvm на Nyx (H6, крок 2). Те саме, що
nyxvm/tools/gen_compiler_blob.py робить для C-версії, але дані - рядкові літерали base64
(розкодовує nyxvm-nx/blob.nx).

    python3 nyxvm-nx/gen_compiler_blob.py                 # збирає nxc (H8; NX_EXE=... - C#-nx)
    python3 nyxvm-nx/gen_compiler_blob.py --nyxvm X       # збирає nyxvm X (--build), напр. сама nyxvm-nx
    python3 nyxvm-nx/gen_compiler_blob.py --check         # лише звірити (run_equiv.sh)

Файл зберігається в git: збирати nyxvm-nx можна без .NET."""
import base64, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(HERE, "compiler_blob.nx")
ENTRY = os.path.join(ROOT, "compiler", "embed.nx")
# той самий набір, що в nyxvm/tools/gen_compiler_blob.py (модулі lib/ без мережі й БД)
STDLIB = ["bytes", "collections", "crypto", "datetime", "strings", "testing", "url", "vec"]
LINE = 96          # символів base64 в одному літералі (кратне 4)
PER_FUNC = 200     # літералів в одній функції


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


def emit(parts, funcs, tag, data):
    """функції tag0, tag1, ... з літералами; повертає їхні імена"""
    text = base64.b64encode(data).decode("ascii")
    lines = [text[i:i + LINE] for i in range(0, len(text), LINE)] or [""]
    names = []
    for k in range(0, len(lines), PER_FUNC):
        name = "%s%d" % (tag, k // PER_FUNC)
        names.append(name)
        parts.append("func %s() {" % name)
        parts += ['    b64("%s")' % ln for ln in lines[k:k + PER_FUNC]]
        parts += ["}", ""]
    return names


def generate(nxb):
    parts = ["// Згенеровано nyxvm-nx/gen_compiler_blob.py - не редагувати.",
             "// Компілятор мови (тека compiler/) як байткод .nxb і вшита стандартна бібліотека (lib/),",
             "// base64 (розкодовує blob.nx).",
             'import "blob.nx"', ""]
    body = ["func blobLoad() {", "    if EMB_NXB != null {", "        return", "    }",
            "    b64Begin(%d)" % len(nxb)]
    body += ["    %s()" % n for n in emit(parts, None, "blobNxb", nxb)]
    body += ["    EMB_NXB = b64End()", "    EMB_NXB_LEN = %d" % len(nxb)]
    for m in STDLIB:
        data = open(os.path.join(ROOT, "lib", m + ".nx"), "rb").read()
        body.append("    b64Begin(%d)" % len(data))
        body += ["    %s()" % n for n in emit(parts, None, "blobLib_%s_" % m, data)]
        body.append('    embLib("%s.nx", b64End(), %d)' % (m, len(data)))
    body.append("}")
    return "\n".join(parts + body) + "\n"


def main():
    args = sys.argv[1:]
    nyxvm = args[args.index("--nyxvm") + 1] if "--nyxvm" in args else None
    text = generate(build_nxb(nyxvm))
    if "--check" in args:
        old = open(OUT, encoding="utf-8").read() if os.path.exists(OUT) else ""
        if old != text:
            sys.exit("nyxvm-nx/compiler_blob.nx застарів: python3 nyxvm-nx/gen_compiler_blob.py")
        print("compiler_blob.nx актуальний")
        return
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("записано nyxvm-nx/compiler_blob.nx (%d байт)" % len(text))


main()
