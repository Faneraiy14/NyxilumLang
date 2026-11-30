#!/bin/bash
# zip_fuzz.sh [секунд] - libFuzzer-прогін zip_fuzz.c (clang з -fsanitize=fuzzer):
# inflate, круг deflate->inflate і читання ZIP; корпус - архіви з Python.
# Знайдені падіння - у ${TMPDIR:-/tmp}/zip_fuzz_crash-*.
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
T="${1:-60}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
clang -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined -I"$ROOT/nxhost" \
    "$HERE/zip_fuzz.c" "$ROOT/nxhost/deflate.c" "$ROOT/nxhost/db_zip_io.c" "$ROOT/nxhost/util.c" "$ROOT/nxhost/sandbox.c" "$ROOT"/nyxvm/src/*.c -lm -lpthread -o "$W/zip_fuzz" || exit 1
mkdir -p "$W/corpus"
python3 -I - "$W/corpus" <<'PY'
import sys, zipfile, zlib, io, os
d = sys.argv[1]
def put(name, mode, data): open(os.path.join(d, name), 'wb').write(bytes([mode]) + data)
txt = b'hello world, deflate fuzz ' * 50
put('inf', 0, zlib.compress(txt, 9)[2:-4])
put('inf_fixed', 0, zlib.compressobj(6, zlib.DEFLATED, -15, 8, zlib.Z_FIXED).compress(txt) + b'\x03\x00')
put('d64', 1, zlib.compress(txt)[2:-4])
put('rt', 2, txt + os.urandom(100))
for comp, z64 in ((zipfile.ZIP_DEFLATED, False), (zipfile.ZIP_STORED, False), (zipfile.ZIP_DEFLATED, True)):
    b = io.BytesIO()
    with zipfile.ZipFile(b, 'w', comp) as z:
        for n, data in (('a.txt', txt), ('d/', b''), ('d/b.bin', os.urandom(200))):
            zi = zipfile.ZipInfo(n); zi.compress_type = comp
            with z.open(zi, 'w', force_zip64=z64) as f: f.write(data)
    put('zip_%d_%d' % (comp, z64), 3, b.getvalue())
PY
ZIP_FUZZ_TMP="$W" "$W/zip_fuzz" -max_total_time="$T" -max_len=8192 -timeout=10 -rss_limit_mb=2048 -artifact_prefix="${TMPDIR:-/tmp}/zip_fuzz_" "$W/corpus" 2>&1 > "$W/log" 2>&1; rc=$?; grep -E "^(==|SUMMARY|#[0-9]+.*(DONE|pulse))|ERROR|Done" "$W/log" | tail -15; exit $rc
