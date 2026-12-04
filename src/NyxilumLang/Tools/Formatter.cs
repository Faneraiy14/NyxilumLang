using NyxilumLang.Core;
using NyxilumLang.AST;

namespace NyxilumLang.Tools;

public class Formatter
{
    public string Format(string sourceCode)
    {
        try
        {
            var lexer = new Lexer(sourceCode);
            var tokens = lexer.Tokenize();
            var parser = new Parser(tokens);
            var program = parser.ParseProgram();

            var result = FormatNode(program, 0);
            // коментарів у дереві нема - форматер їх загубив би: поки що файл з коментарями як є
            if (HasComment(sourceCode))
            {
                Console.Error.WriteLine("nx format: форматер поки не зберігає коментарі - файл виведено без змін");
                return sourceCode;
            }
            // запобіжник: результат має розбиратися в те саме дерево (без номерів рядків), інакше
            // форматування змінило б зміст - тоді вихідний текст як є (tools/nxfmt.nx - так само)
            bool same;
            try
            {
                var program2 = new Parser(new Lexer(result).Tokenize()).ParseProgram();
                same = StripLines(AstSexprDumper.Dump(program)) == StripLines(AstSexprDumper.Dump(program2));
            }
            catch
            {
                same = false;
            }
            if (!same)
            {
                Console.Error.WriteLine("nx format: форматування змінило б зміст коду - файл виведено без змін");
                return sourceCode;
            }
            return result;
        }
        catch
        {
            return sourceCode;
        }
    }

    // чи є // або /* поза рядками в лапках (tools/nxfmt.nx - fmtHasComment)
    public static bool HasComment(string src)
    {
        // стан: 0 - код, 1 - рядок, 2 - вираз ${...} усередині рядка (там лексер теж викидає коментарі)
        int st = 0, depth = 0;
        bool inner = false; // рядок усередині ${...}
        for (int i = 0; i < src.Length; i++)
        {
            char c = src[i];
            bool slashPair = c == '/' && i + 1 < src.Length && (src[i + 1] == '/' || src[i + 1] == '*');
            if (st == 1)
            {
                if (c == '\\') i++;
                else if (c == '"') st = 0;
                else if (c == '$' && i + 1 < src.Length && src[i + 1] == '{') { st = 2; depth = 0; i++; }
            }
            else if (st == 2)
            {
                if (inner) { if (c == '\\') i++; else if (c == '"') inner = false; }
                else if (c == '"') inner = true;
                else if (slashPair) return true;
                else if (c == '{') depth++;
                else if (c == '}') { if (depth == 0) st = 1; else depth--; }
            }
            else if (c == '"') st = 1;
            else if (slashPair) return true;
        }
        return false;
    }

    // дамп дерева без номерів рядків: "@цифри" поза рядками в лапках
    public static string StripLines(string d)
    {
        var sb = new System.Text.StringBuilder(d.Length);
        bool inStr = false;
        for (int i = 0; i < d.Length; i++)
        {
            char c = d[i];
            if (inStr)
            {
                sb.Append(c);
                if (c == '\\' && i + 1 < d.Length) { sb.Append(d[i + 1]); i++; }
                else if (c == '"') inStr = false;
            }
            else if (c == '"') { inStr = true; sb.Append(c); }
            else if (c == '@' && i + 1 < d.Length && char.IsAsciiDigit(d[i + 1]))
            {
                i++;
                while (i + 1 < d.Length && char.IsAsciiDigit(d[i + 1])) i++;
            }
            else sb.Append(c);
        }
        return sb.ToString();
    }

    // рядок назад у літерал: те, що лексер розекранував (\\ \" \n \t \r \0), і "${" (інакше стане
    // інтерполяцією) - знову з екрануванням; без цього format ламав код ("q\"w" -> "q"w")
    public static string EscapeString(string s)
    {
        var sb = new System.Text.StringBuilder(s.Length + 8);
        for (int i = 0; i < s.Length; i++)
        {
            char c = s[i];
            switch (c)
            {
                case '\\': sb.Append("\\\\"); break;
                case '"': sb.Append("\\\""); break;
                case '\n': sb.Append("\\n"); break;
                case '\t': sb.Append("\\t"); break;
                case '\r': sb.Append("\\r"); break;
                case '\0': sb.Append("\\0"); break;
                case '$':
                    sb.Append(i + 1 < s.Length && s[i + 1] == '{' ? "\\$" : "$");
                    break;
                default: sb.Append(c); break;
            }
        }
        return sb.ToString();
    }

    private string FormatNode(AstNode node, int indent)
    {
        var padding = new string(' ', indent * 4);

        switch (node)
        {
            case ProgramNode program:
                var result = "";
                foreach (var stmt in program.Statements)
                    result += FormatNode(stmt, indent) + "\n";
                return result.TrimEnd();

            case VariableDeclaration varDecl:
                var init = varDecl.Initializer != null ? $" = {FormatNode(varDecl.Initializer, 0)}" : "";
                var type = varDecl.TypeAnnotation != null ? $": {varDecl.TypeAnnotation}" : "";
                var mod = varDecl.IsVolatile ? "volatile " : varDecl.IsState ? "state " : "";
                return $"{padding}var {mod}{varDecl.Name}{type}{init}";

            case IfStatement ifStmt:
                var cond = FormatNode(ifStmt.Condition, 0);
                var then = FormatNode(ifStmt.ThenBlock, indent);
                var elsePart = ifStmt.ElseBlock != null ? $" else {FormatNode(ifStmt.ElseBlock, indent)}" : "";
                return $"{padding}if ({cond}) {then}{elsePart}";

            case WhileStatement whileStmt:
                var wCond = FormatNode(whileStmt.Condition, 0);
                var body = FormatNode(whileStmt.Body, indent);
                return $"{padding}while ({wCond}) {body}";

            case ForStatement forStmt:
                var start = FormatNode(forStmt.Start, 0);
                var range = forStmt.End != null ? $"{start}..{FormatNode(forStmt.End, 0)}" : start;
                var forBody = FormatNode(forStmt.Body, indent);
                return $"{padding}for {forStmt.VariableName} in {range} {forBody}";

            case BlockStatement block:
                var blockResult = "{\n";
                foreach (var stmt in block.Statements)
                    blockResult += FormatNode(stmt, indent + 1) + "\n";
                blockResult += $"{padding}}}";
                return blockResult;

            case FunctionDeclaration func:
                var paramsStr = string.Join(", ", func.Parameters.Select(p => $"{p.Name}: {p.Type}"));
                var returnStr = func.ReturnType != null ? $" -> {func.ReturnType}" : "";
                var funcBody = FormatNode(func.Body, indent);
                // унарний мінус зберігається як "operator neg" (Фаза E5), у тексті - operator-()
                var funcName = func.Name.EndsWith(".operator neg") ? func.Name[..^4] + "-" : func.Name;
                return $"{padding}func {funcName}({paramsStr}){returnStr} {funcBody}";

            case ExternFuncDeclaration ext:
                var extParams = string.Join(", ", ext.Parameters.Select(p => p.Type == "any" ? p.Name : $"{p.Name}: {p.Type}"));
                var extRet = ext.ReturnType != null ? $" -> {ext.ReturnType}" : "";
                return $"{padding}extern func {ext.Name}({extParams}){extRet}";

            case PrintStatement print:
                var printExpr = FormatNode(print.Expression, 0);
                return $"{padding}print({printExpr})";

            case ReturnStatement ret:
                var retVal = ret.Value != null ? FormatNode(ret.Value, 0) : "";
                return $"{padding}return {retVal}".TrimEnd();

            case BinaryExpression binary:
                var left = FormatNode(binary.Left, 0);
                var right = FormatNode(binary.Right, 0);
                return $"{left} {binary.Operator} {right}";

            case LiteralExpression literal:
                if (literal.Value is string s)
                    return $"\"{EscapeString(s)}\"";
                return literal.Value?.ToString() ?? "null";

            case VariableExpression varExpr:
                return varExpr.Name;

            case CallExpression call:
                var args = string.Join(", ", call.Arguments.Select(a => FormatNode(a, 0)));
                return $"{call.FunctionName}({args})";

            case ArrayLiteralExpression arr:
                var elements = string.Join(", ", arr.Elements.Select(e => FormatNode(e, 0)));
                return $"[{elements}]";

            case IndexExpression idx:
                var array = FormatNode(idx.Array, 0);
                var index = FormatNode(idx.Index, 0);
                return $"{array}[{index}]";

            case FunctionExpression fnExpr:
                var lambdaParams = string.Join(", ", fnExpr.Parameters.Select(p => p.Name));
                return $"func({lambdaParams}) {FormatNode(fnExpr.Body, indent)}";

            case TryStatement tryStmt:
                var tryBody = FormatNode(tryStmt.TryBlock, indent);
                var catchBody = FormatNode(tryStmt.CatchBlock, indent);
                return $"{padding}try {tryBody} catch ({tryStmt.CatchVariableName}) {catchBody}";

            case ThrowStatement throwStmt:
                return $"{padding}throw {FormatNode(throwStmt.Value, 0)}";

            case ImportStatement importStmt:
                return $"{padding}import \"{importStmt.Path}\"";

            default:
                return node.ToString();
        }
    }
}