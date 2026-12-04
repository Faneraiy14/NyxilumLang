# tests/csharp_only/checks.sh — перевірки, які має лише C#-nx (H8 крок 8): JIT superops,
# "nx ast" (JSON для anylint; новий nx - tools/nxcheck --ast). Пісочниця - у tests/sandbox_checks.sh (обидва). У nx-next цього немає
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

