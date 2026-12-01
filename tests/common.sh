# tests/common.sh — H8 крок 2 (H8_AUDIT.md §5): спільне для тестових скриптів, щоб вони
# стартували без .NET. Підключення (sh або bash):
#     ROOT="$(cd "$(dirname "$0")/.." && pwd)"; . "$ROOT/tests/common.sh"
# Дає:
#   ROOT, LIB ($ROOT/lib), PRELUDE (selfhost/prelude/X64Prelude.nx)
#   nx_need_nxc  — заповнює NXC: env NXC → кеш → насіння (selfhost/SEED) → nxc.nx двічі;
#                  запасний шлях — C# `compile-native`, якщо насіння не дістати
#   nxb SRC OUT  — байткод: nxc --bytecode --lib $LIB (той самий E8, що й nx-next)
#   NX           — C#-nx, НЕОБОВ'ЯЗКОВИЙ: env NX / NX_EXE → Release-збірка, якщо є; інакше порожньо.
#                  NX_NO_CS=1 — вдавати, що C# нема (так працює job no-dotnet)
#   nx_have_cs   — код 0, якщо C#-nx є
#   nxc_elf SRC OUT — нативний Linux x86-64 через nxc
#   golden КЛЮЧ cmd... — еталонний вивід: C# наживо / tests/golden/КЛЮЧ.out (див. нижче)
# Кеш: ${NX_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/nyxilumlang}; ключ nxc — sha256 від
# selfhost/*.nx + прелюдії, тож після зміни компілятора він перебирається сам.

: "${ROOT:?tests/common.sh: спершу задай ROOT}"
LIB="$ROOT/lib"
PRELUDE="$ROOT/selfhost/prelude/X64Prelude.nx"
NX_CACHE="${NX_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/nyxilumlang}"

# --- C#-nx (необов'язковий) ---
NX="${NX:-${NX_EXE:-}}"
if [ -n "${NX_NO_CS:-}" ]; then
    NX=""
elif [ -z "$NX" ]; then
    for c in "$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx" "$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx.exe"; do
        [ -f "$c" ] && { NX="$c"; break; }
    done
elif [ ! -f "$NX" ] && [ -f "$NX.exe" ]; then
    NX="$NX.exe"
fi
nx_have_cs() { [ -n "$NX" ] && [ -f "$NX" ]; }

# --- nxc ---
_nx_sha() { if command -v sha256sum >/dev/null 2>&1; then sha256sum; else shasum -a 256; fi | cut -c1-16; }

_nx_seed() {   # шлях до перевіреного насіння в $1 (кешується за sha256 із selfhost/SEED)
    _url=$(sed -n 's/^url: //p' "$ROOT/selfhost/SEED"); _sum=$(sed -n 's/^sha256: //p' "$ROOT/selfhost/SEED")
    _s="$NX_CACHE/nxc-seed-$(printf %s "$_sum" | cut -c1-16)"
    if [ ! -x "$_s" ]; then
        mkdir -p "$NX_CACHE" || return 1
        if command -v curl >/dev/null 2>&1; then curl -fsSL -o "$_s.part" "$_url"; else wget -q -O "$_s.part" "$_url"; fi || { rm -f "$_s.part"; return 1; }
        if command -v sha256sum >/dev/null 2>&1; then _got=$(sha256sum "$_s.part"); else _got=$(shasum -a 256 "$_s.part"); fi
        [ "${_got%% *}" = "$_sum" ] || { echo "tests/common.sh: sha256 насіння не збігається з selfhost/SEED" >&2; rm -f "$_s.part"; return 1; }
        chmod +x "$_s.part" && mv "$_s.part" "$_s" || return 1
    fi
    eval "$1=\$_s"
}

nx_need_nxc() {
    [ -n "${NXC:-}" ] && [ -x "$NXC" ] && return 0
    [ -n "${NXC:-}" ] && { echo "tests/common.sh: NXC=$NXC не виконуваний" >&2; return 1; }
    _key=$(cat "$ROOT"/selfhost/*.nx "$PRELUDE" | _nx_sha)
    _c="$NX_CACHE/nxc-$_key"
    if [ ! -x "$_c" ]; then
        mkdir -p "$NX_CACHE" || return 1
        _t=$(mktemp -d "$NX_CACHE/build.XXXXXX") || return 1
        if _nx_seed _seed; then
            # стадія 2: поточний nxc.nx, зібраний самим собою (байти не залежать від насіння)
            (cd "$ROOT/selfhost" &&
                "$_seed" nxc.nx -o "$_t/nxc1" --elf --prelude "$PRELUDE" >/dev/null &&
                "$_t/nxc1" nxc.nx -o "$_t/nxc2" --elf --prelude "$PRELUDE" >/dev/null) ||
                { echo "tests/common.sh: nxc.nx не зібрався з насіння" >&2; rm -rf "$_t"; return 1; }
        elif nx_have_cs; then
            echo "tests/common.sh: насіння недоступне - збираю nxc через C#" >&2
            (cd "$ROOT/selfhost" &&
                "$NX" compile-native nxc.nx -o "$_t/nxc1" --target linux-x64 >/dev/null &&
                "$_t/nxc1" nxc.nx -o "$_t/nxc2" --elf --prelude "$PRELUDE" >/dev/null) ||
                { echo "tests/common.sh: nxc.nx не зібрався через C#" >&2; rm -rf "$_t"; return 1; }
        else
            echo "tests/common.sh: нема ні насіння (мережа?), ні C#-nx - задай NXC=..." >&2
            rm -rf "$_t"; return 1
        fi
        mv "$_t/nxc2" "$_c" && rm -rf "$_t" || return 1
    fi
    NXC="$_c"; export NXC
}

nxb() {   # nxb SRC OUT [ще аргументи nxc]
    _src="$1"; _out="$2"; shift 2
    # не Linux (Windows/macOS у CI): насіння - Linux ELF, тож без NXC байткод робить C#
    if [ -z "${NXC:-}" ] && [ "$(uname -s)" != Linux ] && nx_have_cs; then
        NX_NO_CACHE=1 "$NX" build --bytecode "$_src" -o "$_out"; return
    fi
    nx_need_nxc || return 1
    "$NXC" --bytecode "$_src" -o "$_out" --lib "$LIB" "$@"
}

# --- еталон виводу (H8 крок 7): C# наживо або заморожене золото tests/golden/ ---
NX_GOLDEN="$ROOT/tests/golden"
# golden КЛЮЧ команда... — друкує stdout+stderr команди і рядок "[код N]":
#   NX_GOLDEN_WRITE=1 — виконати (C#) і записати tests/golden/КЛЮЧ.out;
#   C#-nx є і не NX_USE_GOLDEN=1 — виконати наживо;
#   інакше — вміст tests/golden/КЛЮЧ.out (нема файла — "[нема золота: ...]", код 3).
# Команду з "$NX" передавай як є: без C# вона не виконується.
# GOLDEN_FILTER=функція — пропускати вивід через неї перед записом/порівнянням (напр. шляхи машини -> мітки).
golden() {
    _g="$NX_GOLDEN/$1.out"; shift
    if [ -n "${NX_GOLDEN_WRITE:-}" ]; then
        mkdir -p "$(dirname "$_g")"
        { "$@" 2>&1 </dev/null; echo "[код $?]"; } | "${GOLDEN_FILTER:-cat}" > "$_g"; cat "$_g"
    elif nx_have_cs && [ -z "${NX_USE_GOLDEN:-}" ]; then
        { "$@" 2>&1 </dev/null; echo "[код $?]"; } | "${GOLDEN_FILTER:-cat}"
    elif [ -f "$_g" ]; then
        # Windows: КЛЮЧ.win.out, якщо є - там, де математика CRT MSVC дає інший останній знак
        # double, ніж glibc (живий C# на Windows друкує так само, як nyxvm на MSVC)
        case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) [ -f "${_g%.out}.win.out" ] && _g="${_g%.out}.win.out" ;; esac
        cat "$_g"
    else
        echo "[нема золота: tests/golden/${_g#"$NX_GOLDEN/"}]"; return 3
    fi
}

nxc_elf() {   # nxc_elf SRC OUT [ще аргументи nxc] — нативний Linux x86-64 (замість C# compile-native --target linux-x64)
    nx_need_nxc || return 1
    _src="$1"; _out="$2"; shift 2
    "$NXC" "$_src" -o "$_out" --elf --prelude "$PRELUDE" --lib "$LIB" "$@"
}

# golden_gz КЛЮЧ ВИХІД команда... — як golden, але для великих виводів: stdout команди -> файл ВИХІД
# (stderr - як є), повертає код команди; золото - tests/golden/КЛЮЧ.gz (gzip -9n).
#   NX_GOLDEN_WRITE=1 — виконати (C#) і записати .gz; C#-nx є і не NX_USE_GOLDEN=1 — наживо;
#   інакше — розпакувати золото (нема — повідомлення в stderr, код 3).
golden_gz() {
    _g="$NX_GOLDEN/$1.gz"; _o="$2"; shift 2
    if [ -n "${NX_GOLDEN_WRITE:-}" ] || { nx_have_cs && [ -z "${NX_USE_GOLDEN:-}" ]; }; then
        "$@" > "$_o"; _rc=$?
        if [ -n "${NX_GOLDEN_WRITE:-}" ]; then
            mkdir -p "$(dirname "$_g")"; gzip -9n < "$_o" > "$_g"
            [ $_rc = 0 ] || echo "tests/common.sh: увага - еталон $1 записано з кодом $_rc" >&2
        fi
        return $_rc
    elif [ -f "$_g" ]; then
        gzip -dc "$_g" > "$_o"
    else
        echo "нема золота: tests/golden/${_g#"$NX_GOLDEN/"}" >&2; return 3
    fi
}
