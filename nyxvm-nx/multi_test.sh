#!/bin/bash
# ============================================================
# multi_test.sh — H6 крок 3a: кілька VM nyxvm-nx в одному процесі (стан - struct VM).
# multi_test (nyxvm-nx/multi_test.nx) виконує в одному процесі кілька програм, кожну у своїй VM;
# вивід кожної (і код, "[код N]") має збігтися з окремим запуском nyxvm-nx.
# Для кожної пари сусідніх тестів tests/nyxvm/tests.txt (A, B), режими:
#   по черзі шматками по 1000 інструкцій; по черзі по 1 інструкції (найдрібніше переплетення);
#   у двох потоках одночасно (--threads); у трьох потоках з тексту .nx (компілятор у кожній VM).
# Підсумок: «збіглось N з M».
#   NX       — шлях до nx (типово Release-збірка net10.0)
#   BUILD=nxc — зібрати nyxvm-nx і multi_test самохостним nxc (інакше $NX compile-native)
#   T        — тайм-аут одного запуску, с (типово 60)
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
NX="${NX:-$ROOT/src/NyxilumLang/bin/Release/net10.0/Nx}"
[ -x "$NX" ] || { echo "Не знайдено nx: $NX"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1 NX_LIB="$ROOT/lib"
W=$(mktemp -d); trap 'rm -rf "$W"; rm -f "$ROOT"/tests/*.mt.nxb' EXIT
T=${T:-60}

if [ "${BUILD:-}" = nxc ]; then
    (cd "$ROOT" && "$NX" compile-native selfhost/nxc.nx -o "$W/nxc" --target linux-x64 >/dev/null &&
     "$W/nxc" nyxvm-nx/nyxvm.nx -o "$W/nyxvm-nx" --elf >/dev/null &&
     "$W/nxc" nyxvm-nx/multi_test.nx -o "$W/multi_test" --elf >/dev/null) || { echo "не зібралось (nxc)"; exit 1; }
else
    (cd "$ROOT" && "$NX" compile-native nyxvm-nx/nyxvm.nx -o "$W/nyxvm-nx" --target linux-x64 >/dev/null &&
     "$NX" compile-native nyxvm-nx/multi_test.nx -o "$W/multi_test" --target linux-x64 >/dev/null) || { echo "не зібралось"; exit 1; }
fi
VM="$W/nyxvm-nx"; MT="$W/multi_test"

cd "$ROOT/tests" || exit 1
key() { local k=${1%.nx}; echo "${k//\//_}"; }   # еталон у $W: nyxvm/a/b.nx -> nyxvm_a_b
LIST=()
for f in $(grep -v '^#' "$ROOT/tests/nyxvm/tests.txt" | tr -d '\r'); do
    [ -n "$f" ] || continue
    "$NX" build --bytecode "$f" -o "${f%.nx}.mt.nxb" >/dev/null 2>&1 || { echo "❌ $f не скомпілювався"; continue; }
    k=$(key "$f")
    timeout $T "$VM" "${f%.nx}.mt.nxb" >"$W/$k.ref" 2>/dev/null </dev/null; echo "[код $?]" >>"$W/$k.ref"
    timeout $T "$VM" "$f" >"$W/$k.sref" 2>/dev/null </dev/null; echo "[код $?]" >>"$W/$k.sref"
    LIST+=("$f")
done

pass=0; fail=0; failed=()
# check НАЗВА суфікс-еталона тест... -- (multi_test уже виконано; виходи - $W/o.N)
check() {
    local name=$1 ext=$2; shift 2
    local k=0 ok=1
    for f in "$@"; do
        if ! cmp -s "$W/$(key "$f").$ext" "$W/o.$k"; then
            ok=0; echo "❌ $name: $f"; diff "$W/$(key "$f").$ext" "$W/o.$k" | head -${DIFF_LINES:-6}
        fi
        k=$((k+1))
    done
    if [ $ok = 1 ]; then pass=$((pass+1)); else fail=$((fail+1)); failed+=("$name $*"); fi
}

n=${#LIST[@]}
for ((i = 0; i < n; i++)); do
    A=${LIST[$i]}; B=${LIST[$(((i + 1) % n))]}; C=${LIST[$(((i + 2) % n))]}
    a="${A%.nx}.mt.nxb"; b="${B%.nx}.mt.nxb"
    rm -f "$W"/o.*
    timeout $T "$MT" "$a" "$W/o.0" "$b" "$W/o.1" 2>/dev/null </dev/null
    check "по черзі (1000)" ref "$A" "$B"
    rm -f "$W"/o.*
    timeout $T "$MT" --slice 1 "$a" "$W/o.0" "$b" "$W/o.1" 2>/dev/null </dev/null
    check "по черзі (1)" ref "$A" "$B"
    rm -f "$W"/o.*
    timeout $T "$MT" --threads "$a" "$W/o.0" "$b" "$W/o.1" 2>/dev/null </dev/null
    check "потоки" ref "$A" "$B"
    rm -f "$W"/o.*
    timeout $T "$MT" --threads "$A" "$W/o.0" "$B" "$W/o.1" "$C" "$W/o.2" 2>/dev/null </dev/null
    check "потоки, .nx" sref "$A" "$B" "$C"
done
# довше й справді одночасно: 4 потоки з виділеннями й збирачем (gc_stress.nx, 100000 кроків) і
# ще 2 - компілятор мови на compiler/main.nx у своїх VM
sed "s/^var ITERATIONS = .*/var ITERATIONS = 100000/" "$ROOT/tests/nyxvm/gc_stress.nx" > "$W/gs.nx"
"$NX" build --bytecode "$W/gs.nx" -o "$W/gs.nxb" >/dev/null 2>&1
timeout $T "$VM" "$W/gs.nxb" >"$W/gs.ref" 2>/dev/null </dev/null; echo "[код $?]" >>"$W/gs.ref"
timeout $T "$VM" "$ROOT/compiler/main.nx" >"$W/cm.ref" 2>/dev/null </dev/null; echo "[код $?]" >>"$W/cm.ref"
rm -f "$W"/o.*
timeout $T "$MT" --threads "$W/gs.nxb" "$W/o.0" "$ROOT/compiler/main.nx" "$W/o.1" "$W/gs.nxb" "$W/o.2" \
    "$W/gs.nxb" "$W/o.3" "$ROOT/compiler/main.nx" "$W/o.4" "$W/gs.nxb" "$W/o.5" 2>/dev/null </dev/null
ok=1
for k in 0 2 3 5; do cmp -s "$W/gs.ref" "$W/o.$k" || { ok=0; echo "❌ потоки gc_stress: VM $k"; diff "$W/gs.ref" "$W/o.$k" | head -4; }; done
for k in 1 4; do cmp -s "$W/cm.ref" "$W/o.$k" || { ok=0; echo "❌ потоки compiler/main.nx: VM $k"; diff "$W/cm.ref" "$W/o.$k" | head -4; }; done
if [ $ok = 1 ]; then pass=$((pass+1)); else fail=$((fail+1)); failed+=("потоки gc_stress + compiler/main.nx"); fi

echo
echo "збіглось $pass з $((pass + fail))"
[ $fail = 0 ] || { printf '  %s\n' "${failed[@]}"; exit 1; }
