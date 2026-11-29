using System.Text;
using NyxilumLang.Compiler;

namespace NyxilumLang.Runtime;

// Кеш скомпільованого байткоду: другий і наступні запуски того самого .nx
// (і Nx IDE - ~11 тис. рядків у ~20 модулях) не проходять лексер, парсер,
// import і компілятор, якщо жоден файл не змінився.
//
// Файл кешу - ~/.local/share/nyx/cache/<sha256(шлях + версія nx)>.nxc
// (Windows: %LOCALAPPDATA%\nyx\cache). Усередині: версія формату й nx,
// список усіх прочитаних файлів (головний + усі import) з розміром і часом
// зміни, далі байткод. Хоч один файл змінився / інша версія nx / будь-яка
// помилка читання - звичайна компіляція (кеш ніколи не ламає запуск).
// NX_NO_CACHE=1 - вимкнути.
public static class BytecodeCache
{
    private const int FormatVersion = 2;

    public static bool Enabled => Environment.GetEnvironmentVariable("NX_NO_CACHE") != "1";

    private static string NxVersion => typeof(BytecodeCache).Assembly.GetName().Version?.ToString() ?? "?";

    private static string CacheDir()
    {
        var baseDir = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        if (string.IsNullOrEmpty(baseDir)) baseDir = Path.GetTempPath();
        return Path.Combine(baseDir, "nyx", "cache");
    }

    // Ім'я файла кешу - FNV-1a 64 від шляху й версії. Не SHA256: та при
    // першому виклику вантажить криптобібліотеку системи (~35 мс на старті),
    // а тут потрібна лише стабільна коротка назва, не криптографія.
    private static string CachePath(string entry)
    {
        ulong h = 14695981039346656037UL;
        foreach (byte b in Encoding.UTF8.GetBytes(Path.GetFullPath(entry) + "\n" + NxVersion))
        {
            h ^= b;
            h *= 1099511628211UL;
        }
        return Path.Combine(CacheDir(), h.ToString("x16") + ".nxc");
    }

    // Байткод з кешу або null (нема / застарів / зіпсований).
    public static Bytecode? TryLoad(string entry)
    {
        try
        {
            var path = CachePath(entry);
            if (!File.Exists(path)) return null;
            // увесь файл одним читанням (а не дрібними порціями з диска)
            using var r = new BinaryReader(new MemoryStream(File.ReadAllBytes(path)), Encoding.UTF8);
            if (r.ReadString() != "NXBC" || r.ReadInt32() != FormatVersion || r.ReadString() != NxVersion) return null;
            int deps = r.ReadInt32();
            for (int i = 0; i < deps; i++)
            {
                var file = r.ReadString();
                long size = r.ReadInt64();
                long ticks = r.ReadInt64();
                var fi = new FileInfo(file);
                if (!fi.Exists || fi.Length != size || fi.LastWriteTimeUtc.Ticks != ticks) return null;
            }
            return ReadBytecode(r);
        }
        catch
        {
            return null;
        }
    }

    // Зберегти після компіляції. deps - усі прочитані файли (з головним).
    public static void Save(string entry, IEnumerable<string> deps, Bytecode bc)
    {
        try
        {
            var dir = CacheDir();
            Directory.CreateDirectory(dir);
            var path = CachePath(entry);
            var tmp = path + "." + Environment.ProcessId + ".tmp";
            using (var w = new BinaryWriter(File.Create(tmp), Encoding.UTF8))
            {
                w.Write("NXBC");
                w.Write(FormatVersion);
                w.Write(NxVersion);
                var list = deps.Select(Path.GetFullPath).Distinct().ToList();
                w.Write(list.Count);
                foreach (var f in list)
                {
                    var fi = new FileInfo(f);
                    w.Write(f);
                    w.Write(fi.Length);
                    w.Write(fi.LastWriteTimeUtc.Ticks);
                }
                WriteBytecode(w, bc);
            }
            File.Move(tmp, path, true);
        }
        catch
        {
            // нема прав / диск повний / тип константи, якого кеш не знає -
            // нічого страшного, наступного разу просто скомпілюється знову
        }
    }

    // Сам байткод - у форматі .nxb (Compiler/BytecodeFile.cs): одна
    // серіалізація на весь проєкт. До версії 2 кеш мав свою, яка не вміла
    // int-констант і списків, тож програми з лямбдами чи `var x` без
    // значення ніколи не кешувались.
    private static void WriteBytecode(BinaryWriter w, Bytecode bc)
    {
        w.Flush();
        BytecodeFile.Write(w.BaseStream, bc);
    }

    private static Bytecode ReadBytecode(BinaryReader r) => BytecodeFile.Read(r.BaseStream);
}
