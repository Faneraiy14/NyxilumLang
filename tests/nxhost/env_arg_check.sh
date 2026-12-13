#!/bin/bash
# nx --env K=V (13.12.2026): змінні оточення аргументами - для Android, де міст JNI не передає libnx.so оточення
# (Рама: RamaActivity). Перевіряє: значення видно osEnv, останнє --env перемагає й перекриває справжнє оточення,
# ключі прибрано з argv (scriptArgs), «не K=V» і --env без значення - код 2, --env перед командою (--version),
# NX_SANDBOX* через --env не змінюється, у режимі програми (перейменований nx) --env - аргумент програми.
#   NX_NEXT_NX=/tmp/hn/nx bash tests/nxhost/env_arg_check.sh
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
N="${NX_NEXT_NX:-/tmp/hn/nx}"
[ -x "$N" ] || { echo "нема $N"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1 NX_PATH="$ROOT/lib"
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
cat > "$WORK/e.nx" <<'NX'
print(osEnv("NXT_A") + "|" + osEnv("NXT_B") + "|" + toString(scriptArgs()))
NX
fail=0
check() {   # опис очікуване фактичне
    if [ "$2" == "$3" ]; then echo "✅ $1"; else echo "❌ $1: чекали «$2», а маємо «$3»"; fail=1; fi
}
check "значення й argv" "1|два слова|[x, y]" "$("$N" --env NXT_A=1 --env "NXT_B=два слова" "$WORK/e.nx" x y 2>&1)"
check "останнє --env перемагає" "3||[]" "$("$N" --env NXT_A=1 --env NXT_A=3 "$WORK/e.nx" 2>&1)"
check "перекриває справжнє оточення" "5||[]" "$(NXT_A=0 "$N" --env NXT_A=5 "$WORK/e.nx" 2>&1)"
check "без --env - справжнє оточення" "0||[]" "$(NXT_A=0 "$N" "$WORK/e.nx" 2>&1)"
check "значення з =" "a=b||[]" "$("$N" --env NXT_A=a=b "$WORK/e.nx" 2>&1)"
check "--env після скрипта - звичайний аргумент" "||[--env, NXT_A=1]" "$("$N" "$WORK/e.nx" --env NXT_A=1 2>&1)"
"$N" --env NOEQ "$WORK/e.nx" > /dev/null 2>&1; check "не K=V - код 2" 2 $?
"$N" --env =v "$WORK/e.nx" > /dev/null 2>&1; check "порожній ключ - код 2" 2 $?
"$N" --env > /dev/null 2>&1; check "--env без значення - код 2" 2 $?
check "--env перед командою" "$("$N" --version)" "$("$N" --env NXT_A=1 --version 2>&1)"
# пісочницю аргументом не змінити (аудит 13.12): обгортка NX_SANDBOX=1 nx "$@" з чужими аргументами
echo 'print(osEnv("HOME"))' > "$WORK/sb.nx"
NX_SANDBOX=1 "$N" --env NX_SANDBOX=0 "$WORK/sb.nx" > /dev/null 2>&1; check "--env NX_SANDBOX=0 - код 2" 2 $?
"$N" --env NX_SANDBOX=1 "$WORK/sb.nx" > /dev/null 2>&1; check "--env NX_SANDBOX=1 - теж код 2" 2 $?
# режим програми (nx під іменем програми + Назва.nxb поруч): --env - аргумент самої програми
mkdir -p "$WORK/app"; cp "$N" "$WORK/app/prog"
echo 'print(toString(scriptArgs()))' > "$WORK/app/p.nx"
"$N" build --bytecode "$WORK/app/p.nx" -o "$WORK/app/prog.nxb" > /dev/null 2>&1
check "режим програми: --env не з'їдається" "[--env, x=1, y]" "$("$WORK/app/prog" --env x=1 y 2>&1)"
check "режим програми: --env без K=V - не помилка" "[--env, foo]" "$("$WORK/app/prog" --env foo 2>&1)"
[ $fail = 0 ] && echo "env_arg_check: усе гаразд" || { echo "env_arg_check: є провали"; exit 1; }
