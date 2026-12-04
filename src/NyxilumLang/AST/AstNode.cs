namespace NyxilumLang.AST;

public abstract class AstNode
{
    public abstract string ToString(int indent = 0);
}

public class ProgramNode : AstNode
{
    public List<StatementNode> Statements { get; } = new();

    // Після ModuleResolver.ResolveImports (Фаза E9): з якого файлу кожен
    // статемент (паралельно Statements). [0] - ім'я вхідного файлу, далі -
    // null для статементів вхідного файлу або ім'я модуля для повідомлень
    // ("vec.nx", "частини/рахунок.nx"). Поля, а не властивості - щоб не
    // потрапляли в дамп AST (nx dump-ast-json - рефлексія властивостей).
    public string? EntryName;
    public List<string?>? StatementFiles;

    public override string ToString(int indent = 0)
    {
        var result = $"ProgramNode:\n";
        foreach (var stmt in Statements)
            result += $"  {stmt.ToString(indent + 1)}\n";
        return result;
    }
}

public abstract class StatementNode : AstNode
{
    // Рядок вихідного файлу, з якого почався цей statement — Parser
    // проставляє це один раз, у центральному ParseStatement(), а не в
    // кожному окремому ParseXxxStatement(): так номер рядка гарантовано
    // є на КОЖНОМУ statement-вузлі без ризику забути десь одну гілку.
    public int Line { get; set; }
}
public abstract class ExpressionNode : AstNode { }