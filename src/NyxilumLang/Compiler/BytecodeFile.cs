using System.Text;
using NyxilumLang.Runtime;

namespace NyxilumLang.Compiler;

// Файл байткоду .nxb (Фаза E1 плану EMBED_ROADMAP.md): скомпільована
// програма, яку можна запустити без джерела - C#-VM (nx файл.nxb) або
// nyxvm на C. Повний опис формату - BYTECODE.md у корені; цей файл і є
// еталонна реалізація.
//
// Чому не BinaryWriter.Write(string): той пише довжину 7-бітним
// змінним кодом, а в C хочеться читати фіксовані u32 без хитрощів.
// Тому тут усе руками: little-endian, рядки = u32 довжина в байтах +
// UTF-8 без нуля в кінці.
//
// Той самий формат пише й кеш байткоду (BytecodeCache) - одна
// серіалізація на весь проєкт.
public static class BytecodeFile
{
    public static readonly byte[] Magic = { (byte)'N', (byte)'X', (byte)'B', 0 };
    public const ushort VersionMajor = 1;   // несумісна зміна формату
    public const ushort VersionMinor = 2;   // сумісне доповнення (1.1 - extern, 1.2 - файли)

    // Строгий UTF-8: рядок з «поодиноким» сурогатом не можна записати без
    // втрати - краще помилка на build, ніж тихо інший вивід у nyxvm.
    private static readonly UTF8Encoding Utf8 = new(false, true);

    private enum Tag : byte { Null = 0, String = 1, Double = 2, Bool = 3, Int = 4, FuncRef = 5, List = 6 }

    public static byte[] Serialize(Bytecode bc)
    {
        var ms = new MemoryStream();
        Write(ms, bc);
        return ms.ToArray();
    }

    public static void Write(Stream s, Bytecode bc)
    {
        var w = new BinaryWriter(s, Utf8, leaveOpen: true); // BinaryWriter: завжди little-endian
        w.Write(Magic);
        w.Write(VersionMajor);
        w.Write(VersionMinor);
        w.Write((uint)OpCode.STATE_SKIP + 1);    // скільки опкодів знає компілятор

        var code = bc.ToArray();
        w.Write((uint)code.Length);
        w.Write(code);

        w.Write((uint)bc.Constants.Count);
        foreach (var c in bc.Constants) WriteConst(w, c);

        w.Write((uint)bc.FunctionAddresses.Count);
        foreach (var kv in bc.FunctionAddresses) { WriteStr(w, kv.Key); w.Write(kv.Value); }

        w.Write((uint)bc.LineMap.Count);
        foreach (var (off, line) in bc.LineMap) { w.Write(off); w.Write(line); }

        w.Write((uint)bc.VarDecls.Count);
        foreach (var (off, slot, name) in bc.VarDecls) { w.Write(off); w.Write(slot); WriteStr(w, name); }

        // 1.1: extern-функції (ім'я, кількість параметрів). У кінці файлу -
        // читач 1.0 його просто не читає.
        w.Write((uint)bc.Externs.Count);
        foreach (var (name, arity) in bc.Externs) { WriteStr(w, name); w.Write(arity); }

        w.Write((uint)bc.Files.Count);
        foreach (var f in bc.Files) WriteStr(w, f);
        w.Write((uint)bc.FileMap.Count);
        foreach (var (off, file) in bc.FileMap) { w.Write(off); w.Write(file); }
        w.Flush();
    }

    public static bool HasMagic(string path)
    {
        try
        {
            using var f = File.OpenRead(path);
            Span<byte> head = stackalloc byte[4];
            return f.Read(head) == 4 && head.SequenceEqual(Magic);
        }
        catch { return false; }
    }

    public static Bytecode Load(string path) => Read(new MemoryStream(File.ReadAllBytes(path)));

    public static Bytecode Read(Stream s)
    {
        var r = new BinaryReader(s, Utf8, leaveOpen: true);
        if (!r.ReadBytes(4).AsSpan().SequenceEqual(Magic))
            throw new InvalidDataException("це не файл байткоду NyxilumLang (.nxb)");
        ushort major = r.ReadUInt16();
        ushort minor = r.ReadUInt16(); // доповнення, які старий читач може ігнорувати
        if (major != VersionMajor)
            throw new InvalidDataException($"версія формату .nxb {major} не підтримується (ця nx читає {VersionMajor})");
        uint opCount = r.ReadUInt32();
        if (opCount > (uint)OpCode.STATE_SKIP + 1)
            throw new InvalidDataException("файл .nxb зібрано новішою nx (невідомі опкоди)");

        var bc = new Bytecode();
        int n = checked((int)r.ReadUInt32());
        var code = r.ReadBytes(n);
        if (code.Length != n) throw new EndOfStreamException();
        bc.Code.AddRange(code);

        uint consts = r.ReadUInt32();
        for (uint i = 0; i < consts; i++) bc.Constants.Add(ReadConst(r)!);

        uint funcs = r.ReadUInt32();
        for (uint i = 0; i < funcs; i++) { var name = ReadStr(r); bc.FunctionAddresses[name] = r.ReadInt32(); }

        uint lines = r.ReadUInt32();
        for (uint i = 0; i < lines; i++) bc.LineMap.Add((r.ReadInt32(), r.ReadInt32()));

        uint vars = r.ReadUInt32();
        for (uint i = 0; i < vars; i++) { int off = r.ReadInt32(); int slot = r.ReadInt32(); bc.VarDecls.Add((off, slot, ReadStr(r))); }

        if (minor >= 1)
        {
            uint ext = r.ReadUInt32();
            for (uint i = 0; i < ext; i++) { var name = ReadStr(r); bc.Externs.Add((name, r.ReadInt32())); }
        }
        if (minor >= 2)
        {
            uint files = r.ReadUInt32();
            for (uint i = 0; i < files; i++) bc.Files.Add(ReadStr(r));
            uint fm = r.ReadUInt32();
            for (uint i = 0; i < fm; i++) bc.FileMap.Add((r.ReadInt32(), r.ReadInt32()));
        }
        return bc;
    }

    private static void WriteStr(BinaryWriter w, string s)
    {
        var bytes = Utf8.GetBytes(s);
        w.Write((uint)bytes.Length);
        w.Write(bytes);
    }

    private static string ReadStr(BinaryReader r)
    {
        int n = checked((int)r.ReadUInt32());
        var bytes = r.ReadBytes(n);
        if (bytes.Length != n) throw new EndOfStreamException();
        return Utf8.GetString(bytes);
    }

    // Типи констант, які кладе Compiler.cs: null, рядок, double, bool, int
    // (лише 0 для `var x` без ініціалізатора - лишаємо int, бо C#-VM може
    // поводитись з ним інакше, ніж з 0.0), посилання на функцію без
    // захоплених значень, список (слоти захоплених змінних лямбди).
    private static void WriteConst(BinaryWriter w, object? c)
    {
        switch (c)
        {
            case null: w.Write((byte)Tag.Null); break;
            case string s: w.Write((byte)Tag.String); WriteStr(w, s); break;
            case double d: w.Write((byte)Tag.Double); w.Write(d); break;
            case bool b: w.Write((byte)Tag.Bool); w.Write((byte)(b ? 1 : 0)); break;
            case int i: w.Write((byte)Tag.Int); w.Write(i); break;
            case NxFunctionRef f when f.Captured == null:
                w.Write((byte)Tag.FuncRef);
                w.Write((byte)((f.Name != null ? 1 : 0) | (f.NativeName != null ? 2 : 0)));
                if (f.Name != null) WriteStr(w, f.Name);
                if (f.NativeName != null) WriteStr(w, f.NativeName);
                w.Write(f.Address);
                break;
            case List<object> list:
                w.Write((byte)Tag.List);
                w.Write((uint)list.Count);
                foreach (var x in list) WriteConst(w, x);
                break;
            default:
                throw new NotSupportedException("константу типу " + c.GetType().Name + " не можна записати в .nxb");
        }
    }

    private static object? ReadConst(BinaryReader r)
    {
        var tag = (Tag)r.ReadByte();
        switch (tag)
        {
            case Tag.Null: return null;
            case Tag.String: return ReadStr(r);
            case Tag.Double: return r.ReadDouble();
            case Tag.Bool: return r.ReadByte() != 0;
            case Tag.Int: return r.ReadInt32();
            case Tag.FuncRef:
                {
                    byte flags = r.ReadByte();
                    string? name = (flags & 1) != 0 ? ReadStr(r) : null;
                    string? native = (flags & 2) != 0 ? ReadStr(r) : null;
                    return new NxFunctionRef { Name = name, NativeName = native, Address = r.ReadInt32() };
                }
            case Tag.List:
                {
                    uint n = r.ReadUInt32();
                    var list = new List<object>();
                    for (uint i = 0; i < n; i++) list.Add(ReadConst(r)!);
                    return list;
                }
            default: throw new InvalidDataException($"невідомий тип константи {(byte)tag} у .nxb");
        }
    }
}
