# tests/csharp_only/checks.sh — перевірки, які має лише C#-nx (H8 крок 8): JIT superops,
# пісочниця NX_SANDBOX (symlink, dbOpen), "nx ast" (JSON для anylint). У nx-next цього немає
# (H8_AUDIT.md §6 - рішення власника). Підключається з tests/run_all.sh у режимі C# (NX_EXE=...)
# або запускається окремо: bash tests/csharp_only/run.sh. Очікує: cwd = tests/, $EXE, $TIMEOUT_SEC,
# $TESTS_DIR, лічильники pass/fail і масив failed.

# JIT (superinstruction-оптимізація гарячих циклів, VirtualMachine.cs):
# найважливіша перевірка — вивід З NX_JIT увімкненим (типово) і з
# NX_JIT=0 має бути ПОБАЙТОВО однаковим. Розбіжність означає, що
# superinstruction десь порушує семантику, а не просто прискорює.
if [ -f "test_jit_superops.nx" ]; then
    jit_on=$(timeout "$TIMEOUT_SEC" "$EXE" test_jit_superops.nx 2>&1)
    jit_off=$(timeout "$TIMEOUT_SEC" env NX_JIT=0 "$EXE" test_jit_superops.nx 2>&1)
    if [ "$jit_on" = "$jit_off" ]; then
        echo "✅ test_jit_superops.nx — NX_JIT=1 і NX_JIT=0 дають однаковий вивід"
        pass=$((pass+1))
    else
        echo "❌ test_jit_superops.nx — вивід NX_JIT=1 і NX_JIT=0 РІЗНИТЬСЯ"
        fail=$((fail+1)); failed+=("test_jit_superops.nx — розбіжність JIT on/off")
    fi
fi

# Пісочниця (Sandbox.CheckPath): symlink усередині робочої директорії,
# що веде за її межі, раніше читався безперешкодно (Path.GetFullPath
# лише нормалізує ТЕКСТ шляху, symlink на диску не резолвить). Готуємо
# секретний файл ЗА межами tests/, symlink на нього ВСЕРЕДИНІ tests/,
# і перевіряємо, що NX_SANDBOX=1 коректно блокує читання крізь нього.
secret_file=$(mktemp)
echo "секрет-поза-sandbox" > "$secret_file"
ln -sf "$secret_file" escape_link.txt
sandbox_out=$(timeout "$TIMEOUT_SEC" env NX_SANDBOX=1 "$EXE" test_sandbox_symlink.nx 2>&1)
rm -f escape_link.txt "$secret_file"
if echo "$sandbox_out" | grep -q "Спіймано: OK" && ! echo "$sandbox_out" | grep -q "секрет-поза-sandbox"; then
    echo "✅ test_sandbox_symlink.nx — symlink-обхід пісочниці заблоковано"
    pass=$((pass+1))
else
    echo "❌ test_sandbox_symlink.nx — symlink дозволив вийти за межі пісочниці"
    echo "$sandbox_out" | sed 's/^/       /'
    fail=$((fail+1)); failed+=("test_sandbox_symlink.nx — обхід пісочниці через symlink")
fi

# dbOpen() раніше не проходив через Sandbox.CheckPath (на відміну від
# readFile/writeFile тощо) - NX_SANDBOX=1 не заважав відкрити/створити базу
# ЗА межами робочої директорії. Готуємо теку-ціль поза tests/, перевіряємо,
# що NX_SANDBOX=1 блокує dbOpen("../db_sandbox_escape_target/...") і що
# теку так і не створено.
db_escape_target="$TESTS_DIR/../db_sandbox_escape_target"
rm -rf "$db_escape_target"
db_sandbox_out=$(timeout "$TIMEOUT_SEC" env NX_SANDBOX=1 "$EXE" test_db_sandbox_escape.nx 2>&1)
db_escape_created=0
[ -e "$db_escape_target" ] && db_escape_created=1
rm -rf "$db_escape_target"
if echo "$db_sandbox_out" | grep -q "Спіймано: OK" && [ "$db_escape_created" -eq 0 ]; then
    echo "✅ test_db_sandbox_escape.nx — dbOpen() за межі робочої директорії заблоковано"
    pass=$((pass+1))
else
    echo "❌ test_db_sandbox_escape.nx — dbOpen() дозволив вийти за межі пісочниці"
    echo "$db_sandbox_out" | sed 's/^/       /'
    fail=$((fail+1)); failed+=("test_db_sandbox_escape.nx — dbOpen() обходить пісочницю")
fi

# "nx ast файл.nx" (AstJsonDumper.cs): AST у канонічній JSON-схемі, яку
# читає anylint (github.com/Faneraiy14/anylint) через NyxilumProvider.
# Перевіряємо форму, а не повний дамп - схема стабільна, конкретне дерево
# може вирости новими вузлами й це не має ламати цей тест.
ast_out=$(timeout "$TIMEOUT_SEC" "$EXE" ast test_ast_dump.nx 2>&1)
if echo "$ast_out" | grep -q '"type":"FunctionDecl","line":7,"attributes":{"name":"f"}' \
    && echo "$ast_out" | grep -q '"type":"Return"' \
    && echo "$ast_out" | grep -q '"type":"CatchClause".*"children":\[{"type":"Block","line":13,"attributes":{},"children":\[\]}\]'; then
    echo "✅ test_ast_dump.nx — 'nx ast' видає канонічний JSON (FunctionDecl/Return/порожній CatchClause)"
    pass=$((pass+1))
else
    echo "❌ test_ast_dump.nx — 'nx ast' видав щось несподіване"
    echo "$ast_out" | sed 's/^/       /'
    fail=$((fail+1)); failed+=("test_ast_dump.nx — форма AST-дампу зламана")
fi

