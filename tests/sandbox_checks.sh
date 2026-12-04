# tests/sandbox_checks.sh — NX_SANDBOX=1: symlink і dbOpen не виходять за робочу теку.
# Однаково для C#-nx і нового nx (nxhost/sandbox.c, H8 крок 11). Підключається з tests/run_all.sh;
# очікує cwd = tests/, $EXE, $TIMEOUT_SEC, $TESTS_DIR, pass/fail/failed.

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

