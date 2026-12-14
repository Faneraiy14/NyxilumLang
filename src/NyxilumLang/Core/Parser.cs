using NyxilumLang.AST;
using System.Globalization;

namespace NyxilumLang.Core;

public class Parser
{
    private readonly List<Token> _tokens;
    private int _pos;

    // Неоднозначність struct-літералів (Ідентифікатор { ... }) проти блоку
    // умовного оператора: "while i < N { ... }" — після "N" наступний "{"
    // МІГ БИ бути початком структурного літерала (детекція за великою
    // літерою в ParsePrimary), але тут це якраз відкриття тіла циклу.
    // _noStructLiteral=true, поки парситься умова if/while/for (де перед
    // "{" завжди має йти саме тіло, а не літерал), і скидається назад на
    // false усередині будь-яких дужок/квадратних дужок — там межу з "{"
    // тіла однозначно визначає закривна дужка, тож усередині них
    // структурні літерали лишаються дозволеними як завжди.
    private bool _noStructLiteral;

    public Parser(List<Token> tokens) { _tokens = tokens; _pos = 0; }

    private Token Peek() => _pos < _tokens.Count ? _tokens[_pos] : _tokens.Last();
    private Token Advance() => _pos < _tokens.Count ? _tokens[_pos++] : _tokens.Last();
    private bool IsAtEnd() => Peek().Type == TokenType.EOF;
    private Token Consume(TokenType type, string msg) { if (Peek().Type == type) return Advance(); throw new Exception($"{msg} на рядку {Peek().Line}, стовпець {Peek().Column}"); }

    // Назва методу/поля після «.»: ідентифікатор або ім'я вбудованої функції (abs, max, sqrt...) -
    // у просторі структури воно не конфліктує з вбудованою (selfhost/parser.nx: isBuiltinFnWord).
    private static readonly HashSet<string> BuiltinFnWords = new()
    {
        "print", "readLine", "readInt", "readDouble", "readFile", "writeFile", "appendFile", "fileExists",
        "sqrt", "abs", "pow", "sin", "cos", "tan", "round", "floor", "ceil", "max", "min",
    };
    private Token ConsumeMemberName(string msg)
    {
        var t = Peek();
        if (t.Type == TokenType.Keyword && t.Value is string kw && BuiltinFnWords.Contains(kw)) return Advance();
        return Consume(TokenType.Identifier, msg);
    }

    // Назва нової змінної: слово мови (print, abs, max...) - зрозуміла
    // помилка замість "Очікується назва змінної" (новачки часто так пишуть).
    private Token ConsumeVarName(string msg)
    {
        var t = Peek();
        if (t.Type == TokenType.Keyword && t.Value is string kw && kw.Length > 0 && char.IsLetter(kw[0]))
            throw new Exception($"«{kw}» - слово мови (вбудоване), змінну так назвати не можна - візьми іншу назву, напр. «мій_{kw}», на рядку {t.Line}, стовпець {t.Column}");
        return Consume(TokenType.Identifier, msg);
    }

    public ProgramNode ParseProgram()
    {
        var program = new ProgramNode();
        while (!IsAtEnd())
        {
            if (Peek().Type == TokenType.EOF) break;
            var stmt = ParseStatement();
            if (stmt != null) program.Statements.Add(stmt);
        }
        return program;
    }

    // Той самий клас проблеми, що й MaxExpressionDepth вище, але для
    // ІНШОГО, незалежного ланцюжка рекурсії: глибоко вкладені БЛОКИ
    // (напр. "if (true) { if (true) { if (true) { ... } } }") проганяють
    // ParseStatement -> ParseIfStatement -> ParseBlockStatement ->
    // ParseStatement на кожен рівень вкладеності - той самий нативний
    // C#-стек, той самий некерований SIGABRT замість зрозумілої помилки.
    // Перевірено живцем: 20 000 вкладених if - гарантований краш.
    private const int MaxStatementDepth = 500;
    private int _statementDepth;

    private StatementNode? ParseStatement()
    {
        if (++_statementDepth > MaxStatementDepth)
            throw new Exception($"Занадто глибоко вкладені блоки (> {MaxStatementDepth} рівнів) на рядку {Peek().Line}, стовпець {Peek().Column}.");
        try
        {
            return ParseStatementInner();
        }
        finally
        {
            _statementDepth--;
        }
    }

    private StatementNode? ParseStatementInner()
    {
        var token = Peek();

        // ';' - опційний роздільник операторів (як у C/JS/PHP), зручний
        // для кількох statements на одному рядку. Лексер завжди визнавав
        // ';' як Punctuation (див. Lexer.cs), але жодне правило парсера
        // його не споживало: токен долітав аж до ParsePrimary() як
        // "початок виразу", де для нього немає жодного правила, і падав з
        // непов'язаною помилкою "Невідомий вираз" замість того, щоб
        // просто нічого не робити. ParseProgram()/ParseBlockStatement()
        // вже толерантні до null (просто не додають), тому no-op тут
        // безпечний і для кількох ';' підряд, і для зайвого ';' в кінці.
        if (token.Type == TokenType.Punctuation && token.Value == ";")
        {
            Advance();
            return null;
        }

        var stmt = token.Type switch
        {
            TokenType.Keyword when token.Value == "func" => ParseFunctionDeclaration(),
            TokenType.Keyword when token.Value == "extern" => ParseExternDeclaration(),
            TokenType.Keyword when token.Value == "var" => ParseVariableDeclaration(),
            TokenType.Keyword when token.Value == "if" => ParseIfStatement(),
            TokenType.Keyword when token.Value == "while" => ParseWhileStatement(),
            TokenType.Keyword when token.Value == "for" => ParseForStatement(),
            TokenType.Keyword when token.Value == "return" => ParseReturnStatement(),
            TokenType.Keyword when token.Value == "print" => ParsePrintStatement(),
            TokenType.Keyword when token.Value == "struct" => ParseStructDeclaration(),
            TokenType.Keyword when token.Value == "try" => ParseTryStatement(),
            TokenType.Keyword when token.Value == "throw" => ParseThrowStatement(),
            TokenType.Keyword when token.Value == "import" => ParseImportStatement(),
            TokenType.Keyword when token.Value == "break" => ParseBreakStatement(),
            TokenType.Keyword when token.Value == "continue" => ParseContinueStatement(),
            TokenType.Punctuation when token.Value == "{" => ParseBlockStatement(),
            _ => ParseExpressionStatement()
        };
        // Один центральний штамп рядка на весь statement (не кожен вираз
        // усередині) — досить для "у якому рядку впала помилка виконання",
        // а не намагання відстежити кожну під-виразну позицію.
        if (stmt != null) stmt.Line = token.Line;
        return stmt;
    }

    // extern func ім'я(a, b: тип) [-> тип] - без тіла.
    private ExternFuncDeclaration ParseExternDeclaration()
    {
        Advance(); // 'extern'
        var kw = Peek();
        if (kw.Type != TokenType.Keyword || kw.Value != "func")
            throw new Exception($"Рядок {kw.Line}: після 'extern' очікується 'func'");
        Advance();
        var name = Consume(TokenType.Identifier, "Очікується назва extern-функції");
        Consume(TokenType.Punctuation, "Очікується '('");
        var parameters = new List<FunctionParameter>();
        while (Peek().Type != TokenType.Punctuation || Peek().Value != ")")
        {
            if (Peek().Type == TokenType.Punctuation && Peek().Value == ",") { Advance(); continue; }
            var pName = ConsumeVarName("Очікується назва параметра");
            string pType = "any";
            if (Peek().Type == TokenType.Punctuation && Peek().Value == ":") { Advance(); pType = ParseType(); }
            parameters.Add(new FunctionParameter(pName.Value, pType));
        }
        Consume(TokenType.Punctuation, "Очікується ')'");
        string? returnType = null;
        if (Peek().Type == TokenType.Operator && Peek().Value == "->") { Advance(); returnType = ParseType(); }
        if (Peek().Type == TokenType.Punctuation && Peek().Value == "{")
            throw new Exception($"Рядок {Peek().Line}: extern-функція '{name.Value}' не має тіла - її дає програма-господар");
        return new ExternFuncDeclaration(name.Value, parameters, returnType);
    }

    private BreakStatement ParseBreakStatement()
    {
        Advance(); // 'break'
        return new BreakStatement();
    }

    private ContinueStatement ParseContinueStatement()
    {
        Advance(); // 'continue'
        return new ContinueStatement();
    }

    private TryStatement ParseTryStatement()
    {
        Advance(); // 'try'
        var tryBlock = ParseBlockStatement();

        if (!(Peek().Type == TokenType.Keyword && Peek().Value == "catch"))
            throw new Exception($"Очікується 'catch' на рядку {Peek().Line}, стовпець {Peek().Column}");
        Advance(); // 'catch'

        Consume(TokenType.Punctuation, "Очікується '(' після catch");
        var catchVar = Consume(TokenType.Identifier, "Очікується назва змінної помилки");
        Consume(TokenType.Punctuation, "Очікується ')'");

        var catchBlock = ParseBlockStatement();
        return new TryStatement(tryBlock, catchVar.Value, catchBlock);
    }

    private ThrowStatement ParseThrowStatement()
    {
        Advance(); // 'throw'
        var value = ParseExpression();
        return new ThrowStatement(value);
    }

    private ImportStatement ParseImportStatement()
    {
        Advance(); // 'import'
        var pathToken = Consume(TokenType.String, "Очікується шлях до файлу (рядок) після import");

        List<string>? names = null;
        if (Peek().Type == TokenType.Punctuation && Peek().Value == "{")
        {
            Advance(); // '{'
            names = new List<string>();
            while (Peek().Type != TokenType.Punctuation || Peek().Value != "}")
            {
                var nameToken = Consume(TokenType.Identifier, "Очікується назва в списку вибіркового import");
                names.Add(nameToken.Value);
                if (Peek().Type == TokenType.Punctuation && Peek().Value == ",")
                    Advance();
            }
            Consume(TokenType.Punctuation, "Очікується '}' після списку вибіркового import");
        }

        return new ImportStatement(pathToken.Value, names);
    }

    private StructDeclaration ParseStructDeclaration()
    {
        Advance();
        var name = Consume(TokenType.Identifier, "Очікується назва структури");

        string? parentName = null;
        if (Peek().Type == TokenType.Keyword && Peek().Value == "extends")
        {
            Advance();
            var parent = Consume(TokenType.Identifier, "Очікується назва батьківської структури після 'extends'");
            parentName = parent.Value;
        }

        Consume(TokenType.Punctuation, "Очікується '{'");
        var fields = new List<StructField>();
        var methods = new List<FunctionDeclaration>();
        
        while (Peek().Type != TokenType.Punctuation || Peek().Value != "}")
        {
            if (Peek().Type == TokenType.Keyword && Peek().Value == "func")
            {
                // Методи структури парсяться напряму через
                // ParseFunctionDeclaration(), в обхід ParseStatement()
                // (де є єдиний центральний штамп .Line = token.Line, рядок
                // 105 вище) - без цього Line лишався б 0 за замовчуванням
                // на КОЖНОМУ методі структури й ламав anylint (NX ast
                // -> GenuineEmptinessCheck трактує line<1 як "офсет
                // невідомий", раніше - як "точно порожньо", тепер - як
                // "не можемо перевірити коментар, пропускаємо").
                var methodToken = Peek();
                var method = ParseFunctionDeclaration(name.Value);
                method.Line = methodToken.Line;
                methods.Add(method);
            }
            else
            {
                var fieldName = Consume(TokenType.Identifier, "Очікується назва поля");
                if (Peek().Type == TokenType.Punctuation && Peek().Value == ":")
                {
                    Advance();
                }
                else
                {
                    throw new Exception($"Очікується ':' після назви поля на рядку {Peek().Line}, стовпець {Peek().Column}");
                }
                var fieldType = ParseType();
                fields.Add(new StructField(fieldName.Value, fieldType));
            }
        }
        Consume(TokenType.Punctuation, "Очікується '}'");
        return new StructDeclaration(name.Value, fields, methods, parentName);
    }

    private FunctionDeclaration ParseFunctionDeclaration(string? parentStructName = null)
    {
        Advance();
        
        var name = parentStructName != null ? ConsumeMemberName("Очікується назва функції") : Consume(TokenType.Identifier, "Очікується назва функції");
        
        string? structName = parentStructName;
        if (Peek().Type == TokenType.Punctuation && Peek().Value == ".")
        {
            Advance();
            structName = name.Value;
            name = ConsumeMemberName("Очікується назва методу");
        }

        // Перевантаження операторів (Фаза E5): func Vec2.operator+(o) -
        // метод з ім'ям "operator+". "operator" не ключове слово: особливе
        // лише в позиції назви методу, коли за ним іде оператор.
        string? overloadedOp = null;
        if (structName != null && name.Value == "operator" && Peek().Type == TokenType.Operator)
        {
            var opTok = Advance();
            overloadedOp = opTok.Value;
            if (!OverloadableOperators.Contains(overloadedOp))
                throw new Exception($"Оператор '{overloadedOp}' не можна перевантажити (можна: + - * / % == !=) на рядку {opTok.Line}, стовпець {opTok.Column}");
        }

        Consume(TokenType.Punctuation, "Очікується '('");
        
        var parameters = new List<FunctionParameter>();
        
        if (structName != null)
        {
            parameters.Add(new FunctionParameter("self", structName));
        }
        
        if (Peek().Type != TokenType.Punctuation || Peek().Value != ")")
        {
            do
            {
                if (Peek().Type == TokenType.Punctuation && Peek().Value == ",")
                {
                    Advance();
                    continue;
                }
                
                var pName = ConsumeVarName("Очікується назва параметра");
                string pType = "any";

                if (Peek().Type == TokenType.Punctuation && Peek().Value == ":")
                {
                    Advance();
                    pType = ParseType();
                }

                parameters.Add(new FunctionParameter(pName.Value, pType));
                
                if (Peek().Type == TokenType.Punctuation && Peek().Value == ",")
                {
                    Advance();
                }
                
            } while (Peek().Type != TokenType.Punctuation || Peek().Value != ")");
        }
        Consume(TokenType.Punctuation, "Очікується ')'");

        string? returnType = null;
        if (Peek().Type == TokenType.Operator && Peek().Value == "->")
        {
            Advance();
            returnType = ParseType();
        }

        // "naked" (Фаза N15, нативний компілятор) - звичайний
        // Identifier-токен (НЕ додано до списку ключових слів Lexer'а,
        // той самий мінімально-інвазивний підхід, що вже дав
        // "ptr<T>" - розпізнається лише за позицією, тут "звичайна
        // назва" усюди в решті мови й далі парситься як завжди).
        bool isNaked = false;
        if (Peek().Type == TokenType.Identifier && Peek().Value == "naked")
        {
            Advance();
            isNaked = true;
        }

        var body = ParseBlockStatement();
        string methodName = name.Value;
        if (overloadedOp != null)
        {
            // параметрів без self: бінарний оператор - рівно 1; унарний мінус -
            // operator-() без параметрів, має окреме внутрішнє ім'я
            int n = parameters.Count - 1;
            if (overloadedOp == "-" && n == 0) methodName = "operator neg";
            else if (n != 1)
                throw new Exception($"operator{overloadedOp} у '{structName}' має приймати рівно 1 параметр" +
                    (overloadedOp == "-" ? " (або 0 - унарний мінус)" : "") + $", а не {n}, на рядку {name.Line}, стовпець {name.Column}");
            else methodName = "operator" + overloadedOp;
        }
        string fullName = structName != null ? $"{structName}.{methodName}" : methodName;
        return new FunctionDeclaration(fullName, parameters, body, returnType, isNaked);
    }

    private bool _pendingTypeGt;

    private string ParseType()
    {
        if (Peek().Type == TokenType.Punctuation && Peek().Value == "[")
        {
            Advance();
            var elementType = "any";
            if (Peek().Type != TokenType.Punctuation || Peek().Value != "]")
            {
                elementType = ParseType();
            }
            // [T; N] - масив фіксованої довжини (поле структури в системному режимі x86-64)
            if (Peek().Type == TokenType.Punctuation && Peek().Value == ";")
            {
                Advance();
                var count = Consume(TokenType.Number, "Очікується довжина масиву після ';'");
                Consume(TokenType.Punctuation, "Очікується ']'");
                return $"[{elementType};{count.Value}]";
            }
            Consume(TokenType.Punctuation, "Очікується ']'");
            return $"[{elementType}]";
        }
        else if (Peek().Type == TokenType.Keyword || Peek().Type == TokenType.Identifier)
        {
            var type = Peek().Value;
            Advance();
            // "ptr<T>" (Фаза N14, нативний компілятор - справжні
            // типізовані вказівники) - ЄДИНИЙ спеціально розпізнаний
            // випадок "ім'я<...>", НЕ повноцінні дженерики для всієї
            // мови (тому саме тут, не окремий загальний механізм) -
            // "<"/">" тут ті самі Operator-токени, що звичайні
            // порівняння, лексер їх УЖЕ дає без змін, розпізнаємо лише
            // за позицією (одразу після "ptr").
            if (type == "ptr" && Peek().Type == TokenType.Operator && Peek().Value == "<")
            {
                Advance();
                var elementType = ParseType();
                // ptr<ptr<T>>: лексер дає ">>" одним токеном (зсув) - внутрішній ptr забирає половину,
                // друга половина чекає в _pendingTypeGt для зовнішнього
                if (_pendingTypeGt) _pendingTypeGt = false;
                else if (Peek().Type == TokenType.Operator && Peek().Value == ">") Advance();
                else if (Peek().Type == TokenType.Operator && Peek().Value == ">>") { Advance(); _pendingTypeGt = true; }
                else throw new Exception($"Очікується '>' після типу елемента вказівника на рядку {Peek().Line}, стовпець {Peek().Column}");
                return $"ptr<{elementType}>";
            }
            return type;
        }
        else
        {
            throw new Exception($"Очікується тип на рядку {Peek().Line}, стовпець {Peek().Column}");
        }
    }

    private VariableDeclaration ParseVariableDeclaration()
    {
        Advance();

        // "var volatile x: uint32;" (Фаза N16, нативний компілятор) -
        // звичайний Identifier-токен (НЕ ключове слово), той самий
        // мінімально-інвазивний підхід, що вже дав "ptr<T>"/"naked" -
        // розпізнається лише за позицією (одразу після "var").
        bool isVolatile = false;
        if (Peek().Type == TokenType.Identifier && Peek().Value == "volatile")
        {
            Advance();
            isVolatile = true;
        }
        // "var state x" (Фаза E7) - так само за позицією; "var state = 1" -
        // звичайна змінна з ім'ям state (після слова state немає імені)
        bool isState = false;
        if (!isVolatile && Peek().Type == TokenType.Identifier && Peek().Value == "state" &&
            _pos + 1 < _tokens.Count && _tokens[_pos + 1].Type == TokenType.Identifier)
        {
            Advance();
            isState = true;
        }

        var name = ConsumeVarName("Очікується назва змінної");

        string? type = null;
        if (Peek().Type == TokenType.Punctuation && Peek().Value == ":")
        {
            Advance();
            type = ParseType();
        }

        ExpressionNode? init = null;
        if (Peek().Type == TokenType.Operator && Peek().Value == "=")
        {
            Advance();
            init = ParseExpression();
        }

        return new VariableDeclaration(name.Value, init, type, isVolatile, isState);
    }

    private IfStatement ParseIfStatement()
    {
        Advance();
        // Дужки навколо умови не обробляються окремо: ParseExpression сам
        // розуміє їх як групування. Спецобробка ламала умови, що ПОЧИНАЮТЬСЯ
        // з дужки, але нею не вичерпуються: if (a) || (b) { } — вона з'їдала
        // "(a)" і одразу вимагала "{", натикаючись на "||".
        var cond = ParseConditionExpression();

        var thenBlock = ParseBlockStatement();
        BlockStatement? elseBlock = null;
        if (Peek().Type == TokenType.Keyword && Peek().Value == "else")
        {
            Advance();
            if (Peek().Type == TokenType.Keyword && Peek().Value == "if")
            {
                var nestedIf = ParseIfStatement();
                elseBlock = new BlockStatement();
                elseBlock.Statements.Add(nestedIf);
            }
            else
            {
                elseBlock = ParseBlockStatement();
            }
        }
        return new IfStatement(cond, thenBlock, elseBlock);
    }

    private WhileStatement ParseWhileStatement()
    {
        Advance();
        // Те саме, що й у if: дужки — звичайне групування у виразі.
        var cond = ParseConditionExpression();

        var body = ParseBlockStatement();
        return new WhileStatement(cond, body);
    }

    // Парсить вираз умови if/while/for з тимчасово вимкненою детекцією
    // struct-літералів на верхньому рівні (див. коментар біля
    // _noStructLiteral) — так "while i < N { ... }" не намагається
    // прочитати "N { ... }" як побудову структури N.
    private ExpressionNode ParseConditionExpression()
    {
        var outer = _noStructLiteral;
        _noStructLiteral = true;
        try
        {
            return ParseExpression();
        }
        finally
        {
            _noStructLiteral = outer;
        }
    }

    private ForStatement ParseForStatement()
    {
        Advance();
        var varName = ConsumeVarName("Очікується назва змінної");
        if (Peek().Type == TokenType.Keyword && Peek().Value == "in") Advance();
        else throw new Exception($"Очікується 'in' на рядку {Peek().Line}, стовпець {Peek().Column}");

        var outer = _noStructLiteral;
        _noStructLiteral = true;
        ExpressionNode start, end;
        bool isRange;
        try
        {
            start = ParseAddition();
            isRange = Peek().Type == TokenType.Operator && Peek().Value == "..";
            if (isRange)
            {
                Advance();
                end = ParseAddition();
            }
            else
            {
                end = null!;
            }
        }
        finally
        {
            _noStructLiteral = outer;
        }

        if (isRange)
        {
            var rangeBody = ParseBlockStatement();
            return new ForStatement(varName.Value, start, end, rangeBody);
        }
        // Немає '..' - це ітерація по елементах масиву: for x in arrExpr { ... }
        var arrBody = ParseBlockStatement();
        return new ForStatement(varName.Value, start, null, arrBody);
    }

    private PrintStatement ParsePrintStatement()
    {
        Advance();
        Consume(TokenType.Punctuation, "Очікується '('");
        var expr = ParseExpression();
        Consume(TokenType.Punctuation, "Очікується ')'");
        return new PrintStatement(expr);
    }

    private ReturnStatement ParseReturnStatement()
    {
        var ret = Advance();
        ExpressionNode? value = null;
        // значення - лише в тому ж рядку: "return" і з нового рядка "print(2)" -
        // це голий return і мертвий код після нього, а не "return print(2)"
        var next = Peek();
        bool bare = next.Type == TokenType.EOF || (next.Type == TokenType.Punctuation && next.Value == "}") || next.Line != ret.Line;
        if (!bare) value = ParseExpression();
        return new ReturnStatement(value);
    }

    private BlockStatement ParseBlockStatement()
    {
        Consume(TokenType.Punctuation, "Очікується '{'");
        var block = new BlockStatement();
        while (!IsAtEnd() && !(Peek().Type == TokenType.Punctuation && Peek().Value == "}"))
        {
            var stmt = ParseStatement();
            if (stmt != null) block.Statements.Add(stmt);
        }
        Consume(TokenType.Punctuation, "Очікується '}'");
        return block;
    }

    private StatementNode ParseExpressionStatement()
    {
        var expr = ParseExpression();
        return new ExpressionStatement(expr);
    }

    // Глибоко вкладені дужки/масиви/аргументи (напр. "((((...1...))))")
    // проганяють ввесь ланцюжок ParseAssignment -> ParseOr -> ... ->
    // ParsePrimary (~10 нативних C#-фреймів) на КОЖЕН рівень вкладеності
    // вкладеного виразу - ParsePrimary для "(" рекурсивно викликає назад
    // ParseExpression. Це справжня рекурсія в C#-коді самого парсера (не
    // в байткод-VM, де глибину викликів обмежено окремо), тож вона рано
    // чи пізно вичерпує нативний стек ОС - StackOverflowException, яку
    // НЕ можна зловити жодним try/catch ні в .NET, ні тим паче в
    // NyxilumLang: процес завершується миттєво (SIGABRT), без жодного
    // повідомлення. Перевірено живцем: 50 000 рівнів вкладеності -
    // гарантований краш. 500 - з великим запасом для реального коду
    // (жоден легітимний вираз так глибоко не вкладається), але ловить
    // втечу задовго до реального ризику для нативного стека.
    private const int MaxExpressionDepth = 500;

    // Оператори, які структура може перевантажити (Фаза E5)
    internal static readonly string[] OverloadableOperators = { "+", "-", "*", "/", "%", "==", "!=" };
    private int _expressionDepth;

    private ExpressionNode ParseExpression()
    {
        if (++_expressionDepth > MaxExpressionDepth)
            throw new Exception($"Вираз занадто глибоко вкладений (> {MaxExpressionDepth} рівнів) на рядку {Peek().Line}, стовпець {Peek().Column}.");
        try
        {
            return ParseAssignment();
        }
        finally
        {
            _expressionDepth--;
        }
    }

    // Права асоціативність "=" рекурсить у СЕБЕ (двічі: звичайне "=" і
    // складене "+="/тощо) для ланцюжка "a = a = a = ...", тим самим
    // класом справжньої нативної рекурсії, що й ParseUnary вище.
    private ExpressionNode ParseAssignment()
    {
        if (++_expressionDepth > MaxExpressionDepth)
            throw new Exception($"Вираз занадто глибоко вкладений (> {MaxExpressionDepth} рівнів) на рядку {Peek().Line}, стовпець {Peek().Column}.");
        try
        {
            var left = ParseOr();
            var tok = Peek();
            if (tok.Type == TokenType.Operator && tok.Value == "=")
            {
                Advance();
                var right = ParseAssignment();
                return new BinaryExpression(left, "=", right);
            }
            // Compound assignment: x += y  -->  x = x + y
            if (tok.Type == TokenType.Operator && (tok.Value == "+=" || tok.Value == "-=" || tok.Value == "*=" || tok.Value == "/="))
            {
                string baseOp = tok.Value[0].ToString(); // '+', '-', '*', '/'
                Advance();
                var right = ParseAssignment();
                var expanded = new BinaryExpression(left, baseOp, right);
                return new BinaryExpression(left, "=", expanded);
            }
            // Postfix ++ / --  -->  x = x + 1  (returns new value, expression statement)
            if (tok.Type == TokenType.Operator && (tok.Value == "++" || tok.Value == "--"))
            {
                string baseOp = tok.Value == "++" ? "+" : "-";
                Advance();
                var one = new LiteralExpression(1.0);
                var expanded = new BinaryExpression(left, baseOp, one);
                return new BinaryExpression(left, "=", expanded);
            }
            return left;
        }
        finally
        {
            _expressionDepth--;
        }
    }

    // Ліві-асоціативні бінарні ланцюжки (a+b+c+d+...) НЕ рекурсять сам
    // парсер (звичайний while-цикл, O(1) нативного стека) - але будують
    // ЛІВО-ГЛИБОКЕ дерево BinaryExpression, яке пізніше рекурсивно обходить
    // КОМПІЛЯТОР (CompileExpression). Досить довгий ланцюжок того самого
    // оператора (перевірено живцем: 20 000 "+" підряд) валить нативний
    // стек уже ТАМ, повз захист ParseExpression вище (parsing проходить
    // успішно). ChainCheck рахує довжину саме такого ланцюжка.
    private void ChainCheck(int chainLen)
    {
        if (chainLen > MaxExpressionDepth)
            throw new Exception($"Занадто довгий ланцюжок операторів (> {MaxExpressionDepth}) на рядку {Peek().Line}, стовпець {Peek().Column}.");
    }

    private ExpressionNode ParseOr() { var left = ParseAnd(); int n = 0; while (Peek().Type == TokenType.Operator && Peek().Value == "||") { ChainCheck(++n); Advance(); var right = ParseAnd(); left = new BinaryExpression(left, "||", right); } return left; }
    private ExpressionNode ParseAnd() { var left = ParseBitOr(); int n = 0; while (Peek().Type == TokenType.Operator && Peek().Value == "&&") { ChainCheck(++n); Advance(); var right = ParseBitOr(); left = new BinaryExpression(left, "&&", right); } return left; }
    // Побітові оператори (| ^ &) - Фаза N8 (16.09.2026), додані для
    // native kernel-target (pkg.c-подібний код: розбір little-endian
    // байтів, XOR-хеші тощо) - той самий C-подібний порядок
    // пріоритетів, що в будь-якій мові цієї родини: | слабший за ^,
    // ^ слабший за &, & слабший за == - "a == b & c" читається як
    // "a == (b & c)", НЕ "(a == b) & c".
    private ExpressionNode ParseBitOr() { var left = ParseBitXor(); int n = 0; while (Peek().Type == TokenType.Operator && Peek().Value == "|") { ChainCheck(++n); Advance(); var right = ParseBitXor(); left = new BinaryExpression(left, "|", right); } return left; }
    private ExpressionNode ParseBitXor() { var left = ParseBitAnd(); int n = 0; while (Peek().Type == TokenType.Operator && Peek().Value == "^") { ChainCheck(++n); Advance(); var right = ParseBitAnd(); left = new BinaryExpression(left, "^", right); } return left; }
    private ExpressionNode ParseBitAnd() { var left = ParseEquality(); int n = 0; while (Peek().Type == TokenType.Operator && Peek().Value == "&") { ChainCheck(++n); Advance(); var right = ParseEquality(); left = new BinaryExpression(left, "&", right); } return left; }
    private ExpressionNode ParseEquality() { var left = ParseComparison(); int n = 0; while (Peek().Type == TokenType.Operator && (Peek().Value == "==" || Peek().Value == "!=")) { ChainCheck(++n); string op = Advance().Value; var right = ParseComparison(); left = new BinaryExpression(left, op, right); } return left; }
    private ExpressionNode ParseComparison() { var left = ParseShift(); int n = 0; while (Peek().Type == TokenType.Operator && (Peek().Value == "<" || Peek().Value == "<=" || Peek().Value == ">" || Peek().Value == ">=")) { ChainCheck(++n); string op = Advance().Value; var right = ParseShift(); left = new BinaryExpression(left, op, right); } return left; }
    // Зсуви (<< >>) - Фаза N8 - між порівняннями й додаванням, як у C:
    // "1 << 2 + 3" читається як "1 << (2 + 3)" (додавання щільніше), а
    // "a << b < c" - як "(a << b) < c" (зсув щільніший за порівняння).
    private ExpressionNode ParseShift() { var left = ParseAddition(); int n = 0; while (Peek().Type == TokenType.Operator && (Peek().Value == "<<" || Peek().Value == ">>")) { ChainCheck(++n); string op = Advance().Value; var right = ParseAddition(); left = new BinaryExpression(left, op, right); } return left; }
    private ExpressionNode ParseAddition() { var left = ParseMultiplication(); int n = 0; while (Peek().Type == TokenType.Operator && (Peek().Value == "+" || Peek().Value == "-")) { ChainCheck(++n); string op = Advance().Value; var right = ParseMultiplication(); left = new BinaryExpression(left, op, right); } return left; }
    private ExpressionNode ParseMultiplication() { var left = ParseUnary(); int n = 0; while (Peek().Type == TokenType.Operator && (Peek().Value == "*" || Peek().Value == "/" || Peek().Value == "%")) { ChainCheck(++n); string op = Advance().Value; var right = ParseUnary(); left = new BinaryExpression(left, op, right); } return left; }

    // ParseUnary рекурсить у СЕБЕ напряму для ланцюжка "!!!!!x"/"----x" -
    // це вже СПРАВЖНЯ рекурсія нативного C#-стека (не while-цикл, як вище),
    // тому потребує того самого _expressionDepth-захисту, що й ParseExpression
    // (перевірено живцем: 20 000 "!" підряд - гарантований краш повз нього,
    // бо ParseUnary ніколи не повертається в ParseExpression між ітераціями).
    private ExpressionNode ParseUnary()
    {
        if (Peek().Type == TokenType.Operator && (Peek().Value == "!" || Peek().Value == "-" || Peek().Value == "~"))
        {
            string op = Advance().Value;
            if (++_expressionDepth > MaxExpressionDepth)
                throw new Exception($"Вираз занадто глибоко вкладений (> {MaxExpressionDepth} рівнів) на рядку {Peek().Line}, стовпець {Peek().Column}.");
            try
            {
                var right = ParseUnary();
                return new UnaryExpression(op, right);
            }
            finally
            {
                _expressionDepth--;
            }
        }
        return ParsePrimary();
    }

    private ExpressionNode ParsePrimary()
    {
        var token = Peek();
        
        if (token.Type == TokenType.Number) { Advance(); return new LiteralExpression(double.Parse(token.Value, CultureInfo.InvariantCulture)) { Raw = token.Value }; }
        if (token.Type == TokenType.String) { Advance(); return new LiteralExpression(token.Value); }
        if (token.Type == TokenType.Boolean) { Advance(); return new LiteralExpression(bool.Parse(token.Value)); }
        if (token.Type == TokenType.Keyword && token.Value == "null") { Advance(); return new LiteralExpression(null!); }
        if (token.Type == TokenType.Punctuation && token.Value == "[")
        {
            Advance();
            var array = new ArrayLiteralExpression();
            // Усередині "[...]" межу з "{" тіла умови вже однозначно визначає
            // "]" — struct-літерали як елементи масиву знову дозволені,
            // навіть якщо весь масив стоїть у виразі умови if/while/for.
            var outerNoStruct = _noStructLiteral;
            _noStructLiteral = false;
            try
            {
                while (Peek().Type != TokenType.Punctuation || Peek().Value != "]")
                {
                    array.Elements.Add(ParseExpression());
                    if (Peek().Type == TokenType.Punctuation && Peek().Value == ",") Advance();
                }
            }
            finally
            {
                _noStructLiteral = outerNoStruct;
            }
            Consume(TokenType.Punctuation, "Очікується ']'");
            return array;
        }
        if (token.Type == TokenType.Keyword && token.Value == "func")
        {
            // Анонімна функція як значення: func(a, b) { ... }
            Advance();
            Consume(TokenType.Punctuation, "Очікується '('");
            var lambdaParams = new List<FunctionParameter>();
            if (Peek().Type != TokenType.Punctuation || Peek().Value != ")")
            {
                do
                {
                    if (Peek().Type == TokenType.Punctuation && Peek().Value == ",") { Advance(); continue; }
                    var pName = ConsumeVarName("Очікується назва параметра");
                    lambdaParams.Add(new FunctionParameter(pName.Value, "any"));
                    if (Peek().Type == TokenType.Punctuation && Peek().Value == ",") Advance();
                } while (Peek().Type != TokenType.Punctuation || Peek().Value != ")");
            }
            Consume(TokenType.Punctuation, "Очікується ')'");
            var lambdaBody = ParseBlockStatement();
            return new FunctionExpression(lambdaParams, lambdaBody);
        }
        if (token.Type == TokenType.Identifier || token.Type == TokenType.Keyword)
        {
            string name = token.Value;
            Advance();

            if (!_noStructLiteral && !string.IsNullOrEmpty(name) && char.IsUpper(name[0]) && Peek().Type == TokenType.Punctuation && Peek().Value == "{")
            {
                Advance();
                var structInit = new StructInitExpression(name);
                
                while (Peek().Type != TokenType.Punctuation || Peek().Value != "}")
                {
                    var fieldName = Consume(TokenType.Identifier, "Очікується назва поля");
                    Consume(TokenType.Punctuation, "Очікується ':'");
                    var fieldValue = ParseExpression();
                    structInit.Fields.Add(new StructFieldInit(fieldName.Value, fieldValue));
                    
                    if (Peek().Type == TokenType.Punctuation && Peek().Value == ",")
                    {
                        Advance();
                    }
                }
                Consume(TokenType.Punctuation, "Очікується '}'");
                return structInit;
            }
            return ParsePostfix(new VariableExpression(name));
        }
        if (token.Type == TokenType.Punctuation && token.Value == "(")
        {
            Advance();
            var outerNoStruct = _noStructLiteral;
            _noStructLiteral = false;
            ExpressionNode expr;
            try
            {
                expr = ParseExpression();
            }
            finally
            {
                _noStructLiteral = outerNoStruct;
            }
            Consume(TokenType.Punctuation, "Очікується ')'");
            return ParsePostfix(expr);
        }
        throw new Exception($"Невідомий вираз на рядку {token.Line}, стовпець {token.Column}");
    }

    // Суфікси після первинного виразу: .поле, .метод(...), (...), [...].
    // Після виразу в дужках теж (Фаза E5): (a + b).length().
    private ExpressionNode ParsePostfix(ExpressionNode expr)
    {
        while (true)
        {
            if (Peek().Type == TokenType.Punctuation && Peek().Value == ".")
            {
                Advance();
                var fieldName = ConsumeMemberName("Очікується назва поля");
                expr = new MemberAccessExpression(expr, fieldName.Value);
            }
            else if (Peek().Type == TokenType.Punctuation && Peek().Value == "(")
            {
                Advance();
                var args = new List<ExpressionNode>();
                // Межу з "{" тіла умови тут однозначно визначає ")" —
                // struct-літерали як аргументи виклику знову дозволені.
                var outerNoStruct = _noStructLiteral;
                _noStructLiteral = false;
                try
                {
                    while (Peek().Type != TokenType.Punctuation || Peek().Value != ")")
                    {
                        args.Add(ParseExpression());
                        if (Peek().Type == TokenType.Punctuation && Peek().Value == ",") Advance();
                    }
                }
                finally
                {
                    _noStructLiteral = outerNoStruct;
                }
                Consume(TokenType.Punctuation, "Очікується ')'");
                
                if (expr is MemberAccessExpression mae)
                {
                    expr = new MethodCallExpression(mae.Object, mae.Member, args);
                }
                else if (expr is VariableExpression ve)
                {
                    var call = new CallExpression(ve.Name);
                    call.Arguments.AddRange(args);
                    expr = call;
                }
                else
                {
                    // expr - уже РЕЗУЛЬТАТ попереднього виклику/індексації
                    // (f()(), arr[0](), map()["f"]()) - це не ім'я, а
                    // значення-функція, яке компілятор викличе через
                    // CALL_VALUE, обчисливши expr як звичайний вираз.
                    expr = new CallValueExpression(expr, args);
                }
            }
            else if (Peek().Type == TokenType.Punctuation && Peek().Value == "[")
            {
                Advance();
                var outerNoStruct = _noStructLiteral;
                _noStructLiteral = false;
                ExpressionNode index;
                try
                {
                    index = ParseExpression();
                }
                finally
                {
                    _noStructLiteral = outerNoStruct;
                }
                Consume(TokenType.Punctuation, "Очікується ']'");
                expr = new IndexExpression(expr, index);
            }
            else break;
        }
        return expr;
    }
}