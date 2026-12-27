#!/bin/bash
# ============================================================
# run_all.sh — прогін усіх тестів NyxilumLang
#
# Запуск:  bash tests/run_all.sh                 - nx-next (H8: типово; NX_NEXT=..., інакше
#                                                   nxhost/build/nx-next, збирається, якщо нема)
#          NX_EXE=.../Nx bash tests/run_all.sh    - C#-nx, як до H8 (+ tests/csharp_only/checks.sh)
# У режимі nx-next REPL і "nx install" - через сам nx-next (підкоманди -> tools/nxrepl, nxpkg;
# tools/build_tools.sh, NX_TOOLS), а полотно/pty (NEXT_SKIP) - лише в C# (tests/csharp_only/).
#
# Тест вважається успішним, якщо він вивів очікуваний результат і не
# впав з непередбаченою помилкою. Тести, які НАВМИСНЕ перевіряють
# помилку (напр. необроблений throw), перелічені в EXPECT_ERROR —
# для них помилка це і є успіх, а її ВІДСУТНІСТЬ — провал.
# ============================================================

TESTS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$TESTS_DIR/.." && pwd)"
if [ -n "${NX_EXE:-}" ]; then
    MODE=cs; EXE="$NX_EXE"
else
    MODE=next; EXE="${NX_NEXT:-$ROOT/nxhost/build/nx-next}"
    if [ ! -x "$EXE" ] && [ -z "${NX_NEXT:-}" ]; then
        echo "nx-next нема - збираю (cmake -S nxhost -B nxhost/build)..."
        { cmake -S "$ROOT/nxhost" -B "$ROOT/nxhost/build" -DCMAKE_BUILD_TYPE=Release && cmake --build "$ROOT/nxhost/build" -j4; } >/dev/null 2>&1
    fi
fi

# Відкривають вікна, слухають порт назавжди або чекають на ввід —
# у автоматичному прогоні пропускаємо. bench_loop.nx — навмисно повільний
# неформальний бенчмарк (десятки секунд), не тест коректності.
# test_sandbox_symlink.nx / test_db_sandbox_escape.nx — окремі блоки нижче
# (потребують NX_SANDBOX=1 і готують/прибирають теки/symlink навколо
# запуску, тут пройшли б без сенсу чи забруднили б диск поза sandbox).
# nx-next свідомо не має полотна surface* і pty ("Функція ... недоступна") - лише C#
NEXT_SKIP="test_pty.nx test_surface.nx test_surface_scale.nx test_surface_ttf.nx test_surface_pixels.nx test_surface_huge.nx"
# CS_SKIP - помилки мови, виправлені після заморозки C# (бітові операції й toInt поза int32, sin/cos/tan великих аргументів - 13.12),
# і нове в мові, якого C# не знає (контракти requires/ensures - 19.12): у C#-прогоні не запускати
# test_redeclare.nx - 21.12: повторні var, присвоєння як вираз (C# має ті самі вади, що були й тут)
# test_calls.nx - 22.12: a[f()] += 1 раз, кількість аргументів, змінна замість однойменної функції, межі for (C# - по-старому)
# test_toplevel_redeclare.nx - 27.12: «var i» після «for i in ...» на верхньому рівні (C# далі читає лічильник циклу;
#   test_object_layout.nx натрапив на те саме)
# (var у блоці верхнього рівня, 12.12, виправлено й у C# 17.12 - звіряється)
# lib/sqlite.nx, redis, mongo, clickhouse, mssql, sql, db_copy - лише nx (файли з довільним доступом, мережа nx)
# test_index_literal.nx - 27.12: [1, 2, 3][i], "абв"[i] - C# такого не розбирає.
CS_SKIP="test_index_literal.nx test_sqlite.nx test_sql_lite.nx test_sql.nx test_sql_copy.nx test_db_copy.nx test_redis.nx test_mongo.nx test_clickhouse.nx test_mssql.nx test_bitwise_wide.nx test_trig_large.nx test_contracts.nx test_redeclare.nx test_calls.nx test_char_literal.nx test_regex_lead.nx test_surface_huge.nx test_cyclic_print.nx test_toplevel_redeclare.nx test_object_layout.nx"
# NX_EXTRA_SKIP - ще тести для пропуску (напр. перевірки швидкості під емуляцією qemu-aarch64)
SKIP="${NX_EXTRA_SKIP:-} test_graphics2d.nx test_graphics3d.nx test_graphics_image_sound.nx calculator.nx test_http_server.nx test_websocket_server.nx bench_loop.nx test_sandbox_symlink.nx test_db_sandbox_escape.nx ws_client_check.nx ws_timeout_recovery_check.nx test_ast_dump.nx test_try_loop_exit.nx"

# Тести, де помилка — очікуваний результат.
EXPECT_ERROR="test_duplicate_function.nx test_selective_import_excludes.nx test_throw_uncaught.nx test_nested_scope_error.nx test_selective_import_missing.nx test_lib_testing_fail.nx test_parser_stack_limits.nx"

# Полотно surface* без вікна - тести малювання не потребують дисплея.
export NX_HEADLESS=1
# кеш .nxb C#-nx переживав зміну компілятора (застарілий байткод test_operators після E5) - без кешу
export NX_NO_CACHE=1

TIMEOUT_SEC=25
# Повільні тести зі своїм тайм-аутом: test_postgres.nx - перше підключення
# SCRAM-SHA-256 рахує PBKDF2 (4096 ітерацій) на чистій NyxilumLang: ~9 с у
# Release (CI), ~38 с у Debug-збірці.
SLOW="test_postgres.nx test_lib_gzip.nx test_sqlite.nx test_sql_lite.nx test_sql_copy.nx test_db_copy.nx test_redis.nx test_mongo.nx"   # gzip: ~22 с під qemu-aarch64; *_copy - живі бази
SLOW_TIMEOUT_SEC=180

cd "$TESTS_DIR" || exit 1

if [ ! -f "$EXE" ]; then
    echo "Не знайдено виконавця: $EXE"
    [ $MODE = cs ] && echo "Спочатку зберіть: dotnet build src/NyxilumLang" || echo "Зберіть nx-next: cmake -S nxhost -B nxhost/build && cmake --build nxhost/build"
    exit 1
fi
echo "Виконавець: $EXE ($([ $MODE = cs ] && echo "C#-nx" || echo nx-next))"
if [ $MODE = next ]; then
    . "$ROOT/tests/common.sh"
    nx_need_nxc || exit 1
    TW=$(mktemp -d); trap 'rm -rf "$TW"' EXIT
    # REPL і install - через сам nx (диспетчер підкоманд, H8 крок 11): інструменти в $NX_TOOLS
    sh "$ROOT/tools/build_tools.sh" "$TW/tools" >/dev/null || { echo "tools/build_tools.sh не зібрав інструменти"; exit 1; }
    export NX_TOOLS="$TW/tools"
    REPL="$EXE"; PKG="$EXE"
else
    REPL="$EXE"; PKG="$EXE"
fi

pass=0
fail=0
skip=0
failed=()

in_list() {
    case " $2 " in *" $1 "*) return 0;; *) return 1;; esac
}

for f in *.nx; do
    [ -e "$f" ] || continue

    if in_list "$f" "$SKIP"; then
        echo "⏭️  $f — пропущено (графіка/інтерактив)"
        skip=$((skip+1))
        continue
    fi
    if [ $MODE = cs ] && in_list "$f" "$CS_SKIP"; then
        echo "⏭️  $f — C# заморожено, тут відома помилка мови, виправлена в компіляторі на Nyx"
        skip=$((skip+1))
        continue
    fi
    if [ $MODE = next ] && in_list "$f" "$NEXT_SKIP"; then
        echo "⏭️  $f — пропущено (полотно/pty - лише C#, tests/csharp_only/)"
        skip=$((skip+1))
        continue
    fi

    limit=$TIMEOUT_SEC
    if in_list "$f" "$SLOW"; then
        limit=$SLOW_TIMEOUT_SEC
    fi
    out=$(timeout "$limit" "$EXE" "$f" 2>&1)
    code=$?

    if echo "$out" | grep -qiE "Runtime Error|Parse Error|Unhandled exception"; then
        has_error=1
    else
        has_error=0
    fi

    if [ $code -eq 124 ]; then
        echo "⏱️  $f — таймаут (${limit}с)"
        fail=$((fail+1)); failed+=("$f — таймаут")
        continue
    fi

    if in_list "$f" "$EXPECT_ERROR"; then
        if [ $has_error -eq 1 ]; then
            echo "✅ $f — помилка очікувана й отримана"
            pass=$((pass+1))
        else
            echo "❌ $f — мала бути помилка, але її немає"
            fail=$((fail+1)); failed+=("$f — очікувалась помилка")
        fi
        continue
    fi

    if [ $has_error -eq 1 ]; then
        echo "❌ $f"
        echo "$out" | grep -iE "Runtime Error|Parse Error|Unhandled exception" | head -2 | sed 's/^/       /'
        fail=$((fail+1)); failed+=("$f")
    else
        echo "✅ $f"
        pass=$((pass+1))
    fi
done

# Модульні тести лежать в окремій підпапці й запускаються через main.nx
if [ -f "modules/main.nx" ]; then
    out=$(cd modules && timeout "$TIMEOUT_SEC" "$EXE" main.nx 2>&1)
    if echo "$out" | grep -qiE "Runtime Error|Parse Error|Unhandled exception"; then
        echo "❌ modules/main.nx"
        fail=$((fail+1)); failed+=("modules/main.nx")
    else
        echo "✅ modules/main.nx"
        pass=$((pass+1))
    fi
fi

# змінні верхнього рівня в кількох файлах (27.12.2026; C# заморожено раніше)
if [ $MODE != cs ]; then
    out=$(cd modules && timeout "$TIMEOUT_SEC" "$EXE" names_main.nx 2>&1)
    if [ "$out" = ok ]; then
        echo "✅ modules/names_main.nx"
        pass=$((pass+1))
    else
        echo "❌ modules/names_main.nx: $out"
        fail=$((fail+1)); failed+=("modules/names_main.nx")
    fi
fi

# різні файли з однією назвою (два part.nx і другий a.nx) з різних тек: змінні кожного - свої, у трасі - різні імена; import усередині блоку - помилка
if [ $MODE != cs ]; then
    im_dir=$(mktemp -d); mkdir -p "$im_dir/app" "$im_dir/one" "$im_dir/two"
    printf 'var i = "перший"\nvar e = "свій"\nfunc one() { return i + " " + e }\n' > "$im_dir/one/part.nx"
    printf 'for i in 0..3 { }\nfunc two() { throw "біда " + 2 }\ntry { throw 1 } catch (e) { }\n' > "$im_dir/two/part.nx"
    printf 'for i in 0..5 { }\ntry { throw 2 } catch (e) { }\n' > "$im_dir/two/a.nx"
    printf 'import "../one/part.nx"\nimport "../two/part.nx"\nimport "../two/a.nx"\nprint(i + " " + one())\ntwo()\n' > "$im_dir/app/a.nx"
    printf 'func f() {\n    import "../one/part.nx"\n}\nprint(1)\n' > "$im_dir/app/b.nx"
    im_a=$(cd "$im_dir/app" && timeout "$TIMEOUT_SEC" "$EXE" a.nx 2>&1); im_b=$(cd "$im_dir/app" && timeout "$TIMEOUT_SEC" "$EXE" b.nx 2>&1)
    rm -rf "$im_dir"
    if [ "$(echo "$im_a" | head -1)" = "перший перший свій" ] && echo "$im_a" | grep -q "two/part.nx: рядок 2: біда 2" && echo "$im_b" | grep -q "рядок 2: import можна писати лише на верхньому рівні файлу"; then
        echo "✅ однойменні файли з різних тек; import у блоці — помилка"
        pass=$((pass+1))
    else
        echo "❌ однойменні файли / import у блоці: $im_a / $im_b"
        fail=$((fail+1)); failed+=("однойменні файли")
    fi
fi

# REPL: глобальна var і func, оголошені на одному рядку, мають лишатись
# видимими й зі своїм значенням на наступних рядках (VirtualMachine.Globals
# + Compiler.Compile(knownGlobals) в Nx.cs). print() при цьому не
# повинен повторюватись на кожному наступному рядку.
repl_out=$(printf 'var x = 5\nfunc double(n) { return n * 2 }\nprint(x)\nprint(double(x))\nexit()\n' | timeout "$TIMEOUT_SEC" "$REPL" 2>&1)
repl_clean=$(echo "$repl_out" | sed 's/> //g' | grep -v -e '^Nx REPL' -e '^Type ' -e '^[[:space:]]*$')   # без \| - BSD sed (macOS) його не знає
if [ "$repl_clean" = "$(printf '5\n10')" ]; then
    echo "✅ REPL — var і func зберігаються між рядками, print не дублюється"
    pass=$((pass+1))
else
    echo "❌ REPL — стан між рядками не зберігається або вивід продублювався"
    echo "$repl_out" | sed 's/^/       /'
    fail=$((fail+1)); failed+=("REPL — персистентність між рядками")
fi

# PackageManager: ключ залежності з nx.json ("nx install") чи аргумент
# "nx uninstall"/"nx update" ішов прямо в Path.Combine(projectDir,
# nx_modules, name) без перевірки - ключ на кшталт ".." дозволяв
# Directory.Delete(targetDir, true) (InstallOne, ПЕРЕД розпаковкою) знести
# щось ЗА межами nx_modules/, аж до цілого projectDir. Живцем перевірено.
# Перевірка (ValidatePackageName) спрацьовує ще ДО мережевих запитів, тож
# тест не потребує інтернету.
pkg_work="$TESTS_DIR/../pkg_traversal_work"
pkg_canary="$TESTS_DIR/../pkg_traversal_canary.txt"
rm -rf "$pkg_work" "$pkg_canary"
mkdir -p "$pkg_work"
echo "canary" > "$pkg_canary"
cat > "$pkg_work/nx.json" <<'EOF'
{"dependencies": {"..": "octocat/Hello-World"}}
EOF
pkg_out=$(cd "$pkg_work" && timeout "$TIMEOUT_SEC" "$PKG" install 2>&1)
pkg_canary_survived=0
[ -f "$pkg_canary" ] && pkg_canary_survived=1
rm -rf "$pkg_work" "$pkg_canary"
if echo "$pkg_out" | grep -q "Неприпустиме ім'я пакета" && [ "$pkg_canary_survived" -eq 1 ]; then
    echo "✅ pkg_traversal — 'nx install' з '..' у nx.json відхилено, файли поза nx_modules/ не зачеплено"
    pass=$((pass+1))
else
    echo "❌ pkg_traversal — 'nx install' з '..' у nx.json НЕ відхилено належним чином"
    echo "$pkg_out" | sed 's/^/       /'
    fail=$((fail+1)); failed+=("pkg_traversal — обхід через ключ залежності '..'")
fi

# WebSocket-сервер (httpServer(port, handler, wsHandler)): піднімаємо
# test_websocket_server.nx у фоні, підключаємось справжнім WS-клієнтом
# (той самий wsConnect, що й на клієнтському боці) і перевіряємо, що
# echo реально доходить туди й назад - не лише що handshake не падає.
"$EXE" test_websocket_server.nx > /tmp/nx_ws_server.log 2>&1 &
ws_server_pid=$!
sleep 1
ws_client_out=$(timeout 8 "$EXE" ws_client_check.nx 2>&1)
if echo "$ws_client_out" | grep -q "REPLY:echo: перевірка"; then
    echo "✅ test_websocket_server.nx — WS-сервер: клієнт підключився й отримав echo"
    pass=$((pass+1))
else
    echo "❌ test_websocket_server.nx — WS-клієнт не отримав очікуваний echo"
    echo "$ws_client_out" | sed 's/^/       /'
    echo "--- лог сервера ---"
    cat /tmp/nx_ws_server.log | sed 's/^/       /'
    fail=$((fail+1)); failed+=("test_websocket_server.nx — WS round-trip не спрацював")
fi

# Регресія: wsReceive-тайм-аут раніше абортував сокет (CancellationToken
# на ReceiveAsync -> стан Aborted), тож усе ПІСЛЯ першого тайм-ауту падало.
# Той самий сервер вище ще живий - підключаємось повторно, навмисно ловимо
# тайм-аут першим, і перевіряємо, що з'єднання лишається робочим.
ws_recovery_out=$(timeout 8 "$EXE" ws_timeout_recovery_check.nx 2>&1)
kill "$ws_server_pid" 2>/dev/null
wait "$ws_server_pid" 2>/dev/null
if echo "$ws_recovery_out" | grep -q "REPLY:echo: після тайм-ауту" && ! echo "$ws_recovery_out" | grep -qi "НЕСПОДІВАНО\|invalid state\|Aborted"; then
    echo "✅ ws_timeout_recovery_check.nx — wsReceive-тайм-аут не ламає з'єднання"
    pass=$((pass+1))
else
    echo "❌ ws_timeout_recovery_check.nx — з'єднання не пережило тайм-аут"
    echo "$ws_recovery_out" | sed 's/^/       /'
    fail=$((fail+1)); failed+=("ws_timeout_recovery_check.nx — тайм-аут ламає сокет")
fi
rm -f /tmp/nx_ws_server.log

# break/continue/return з try всередині циклу (Compiler.EmitTryEndsForLoopExit,
# RETURN у VirtualMachine.cs): обробник try мусить зніматись. Раніше
# фінальний throw "ловили" застарілі обробники і main() крутився по колу.
tle_out=$(timeout "$TIMEOUT_SEC" "$EXE" test_try_loop_exit.nx 2>&1)
tle_code=$?
tle_expected=$(printf 'continue: 2\nbreak: 3\nreturn: 4\nзовнішній catch: свій\nкінець')
tle_stdout=$(echo "$tle_out" | grep -v '^Runtime Error\|^Traceback\|^  рядок \|^рядок ')
if [ "$tle_code" -eq 1 ] && [ "$tle_stdout" = "$tle_expected" ] && echo "$tle_out" | grep -q "Runtime Error"; then
    echo "✅ test_try_loop_exit.nx — break/continue/return знімають обробник try"
    pass=$((pass+1))
else
    echo "❌ test_try_loop_exit.nx — застарілий обробник try (код $tle_code)"
    echo "$tle_out" | head -20 | sed 's/^/       /'
    fail=$((fail+1)); failed+=("test_try_loop_exit.nx — обробник try не знято")
fi

# пісочниця NX_SANDBOX - обидва виконавці
. "$TESTS_DIR/sandbox_checks.sh"

# C#-специфічне (JIT, nx ast) - лише з C#-nx
if [ $MODE = cs ]; then
    . "$TESTS_DIR/csharp_only/checks.sh"
fi

# var state (Фаза E7) - лише на верхньому рівні: у функції це помилка компіляції
vs_dir=$(mktemp -d)
printf 'func f() {\n    var state x = 1\n}\n' > "$vs_dir/s.nx"
vs_out=$(timeout "$TIMEOUT_SEC" "$EXE" "$vs_dir/s.nx" 2>&1)
rm -rf "$vs_dir"
if echo "$vs_out" | grep -q "рядок 2: var state - лише на верхньому рівні файлу (змінна 'x')"; then
    echo "✅ var state у функції — зрозуміла помилка компіляції"
    pass=$((pass+1))
else
    echo "❌ var state у функції — несподіваний вивід: $vs_out"
    fail=$((fail+1)); failed+=("var state у функції")
fi

# break у лямбді не стосується циклу зовнішньої функції (C# мовчки стрибав у неї - лише нова реалізація)
if [ $MODE != cs ]; then
    bl_dir=$(mktemp -d)
    printf 'func main() {\n    for i in 0..3 {\n        var f = func(x) {\n            break\n        }\n        f(i)\n    }\n}\n' > "$bl_dir/b.nx"
    bl_out=$(timeout "$TIMEOUT_SEC" "$EXE" "$bl_dir/b.nx" 2>&1)
    rm -rf "$bl_dir"
    if echo "$bl_out" | grep -q "рядок 4: 'break' можна використовувати лише всередині циклу"; then
        echo "✅ break у лямбді поза її циклом — зрозуміла помилка компіляції"
        pass=$((pass+1))
    else
        echo "❌ break у лямбді — несподіваний вивід: $bl_out"
        fail=$((fail+1)); failed+=("break у лямбді")
    fi
fi

# кількість аргументів у виклику за назвою - помилка компіляції; те саме з числом понад 64 біти (C# мовчав)
if [ $MODE != cs ]; then
    ac_dir=$(mktemp -d); ac_bad=""
    ac_case() {   # назва, очікуваний уривок, програма
        printf "$3" > "$ac_dir/a.nx"
        ac_out=$(timeout "$TIMEOUT_SEC" "$EXE" "$ac_dir/a.nx" 2>&1)
        echo "$ac_out" | grep -qF "$2" || ac_bad="$ac_bad $1: $ac_out;"
    }
    ac_case "замало" "рядок 5: Функція 'f' чекає 2 арг., а передано 1" 'func f(a, b) {\n    return a\n}\nfunc main() {\n    print(f(1))\n}\n'
    ac_case "забагато" "рядок 3: Функція 'g' чекає 0 арг., а передано 1" 'func g() { }\nfunc main() {\n    g(1)\n}\n'
    ac_case "hex" "Число 0x10000000000000000 не вміщається в 64 біти на рядку 2, стовпець 11" 'func main() {\n    print(0x10000000000000000)\n}\n'
    rm -rf "$ac_dir"
    if [ -z "$ac_bad" ]; then
        echo "✅ не та кількість аргументів і завелике 0x... — зрозуміла помилка компіляції"
        pass=$((pass+1))
    else
        echo "❌ кількість аргументів / завелике 0x...:$ac_bad"
        fail=$((fail+1)); failed+=("кількість аргументів")
    fi
fi

echo
echo "======================================"
echo "Успішно: $pass | Провалено: $fail | Пропущено: $skip"

if [ ${#failed[@]} -gt 0 ]; then
    echo
    echo "Проблемні:"
    printf '  %s\n' "${failed[@]}"
    exit 1
fi

echo "Усі тести пройдено."
