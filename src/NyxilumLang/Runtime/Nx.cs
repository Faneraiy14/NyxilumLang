using System.Globalization;
using System.Linq;
using System.Text;
using System.Threading;
using NyxilumLang.AST;
using NyxilumLang.Core;
using NyxilumLang.Compiler;
using NyxilumLang.VM;
using NyxilumLang.Tools;
using NyxilumLang.Packages;

namespace NyxilumLang.Runtime;

public class Nx
{
    public static void Main(string[] args)
    {
        // Числа в NyxilumLang (літерали, JSON, toDouble/toInt("...")) завжди
        // використовують "." як десятковий роздільник, незалежно від локалі
        // ОС. Без цього Convert.ToDouble/ToInt32 підхоплюють поточну культуру
        // ОС (напр. uk-UA використовує ","), і toDouble("0.083") падає з
        // "not in a correct format" на машинах з такою локаллю — поведінка
        // програми не має залежати від того, де її запустили.
        CultureInfo.DefaultThreadCurrentCulture = CultureInfo.InvariantCulture;
        CultureInfo.DefaultThreadCurrentUICulture = CultureInfo.InvariantCulture;
        Thread.CurrentThread.CurrentCulture = CultureInfo.InvariantCulture;

        Console.OutputEncoding = Encoding.UTF8;

        // NX_EXIT_WITH_PARENT=1 (+ NX_PARENT_PID від procStart): завершитись,
        // щойно батьківський процес зник - програма, запущена з Nx IDE, не
        // лишається сиротою, якщо IDE закрилась аварійно.
        if (Environment.GetEnvironmentVariable("NX_EXIT_WITH_PARENT") == "1"
            && int.TryParse(Environment.GetEnvironmentVariable("NX_PARENT_PID"), out var parentPid))
        {
            var watcher = new Thread(() =>
            {
                while (true)
                {
                    Thread.Sleep(1000);
                    bool alive;
                    try { alive = !System.Diagnostics.Process.GetProcessById(parentPid).HasExited; }
                    catch { alive = false; }
                    if (!alive) Environment.Exit(0);
                }
            }) { IsBackground = true };
            watcher.Start();
        }

        if (args.Length == 0)
        {
            RunRepl();
            return;
        }

        SelfUpdate.CleanupOld();
        string command = args[0];
        if (command == "--version" || command == "-v")
        {
            var v = typeof(Nx).Assembly.GetName().Version;
            Console.WriteLine(v != null ? $"Nx v{v.Major}.{v.Minor}.{v.Build}" : "Nx (версія невідома)");
            return;
        }

        if (command == "format" && args.Length > 1)
        {
            RunFormat(args[1]);
            return;
        }

        if (command == "lint" && args.Length > 1)
        {
            RunLint(args[1]);
            return;
        }

        if (command == "check" && args.Length > 1)
        {
            RunCheck(args[1]);
            return;
        }

        if (command == "ast" && args.Length > 1)
        {
            RunAst(args[1]);
            return;
        }

        if (command == "dump-ast" && args.Length > 1)
        {
            RunDumpAst(args[1]);
            return;
        }

        if (command == "dump-ast-json" && args.Length > 1)
        {
            RunDumpAst(args[1], json: true);
            return;
        }

        if (command == "dump-tokens" && args.Length > 1)
        {
            RunDumpTokens(args[1]);
            return;
        }

        if (command == "compile-native" && args.Length > 1)
        {
            string? outPath = null;
            bool objOnly = false;
            var target = NyxilumLang.Native.NativeTarget.Linux;
            for (int i = 2; i < args.Length; i++)
            {
                if (args[i] == "-o" && i + 1 < args.Length) outPath = args[++i];
                else if (args[i] == "--obj") objOnly = true;
                else if (args[i] == "--target" && i + 1 < args.Length)
                {
                    target = args[++i] switch
                    {
                        "nyxos" => NyxilumLang.Native.NativeTarget.NyxOS,
                        "nyxos-kernel" => NyxilumLang.Native.NativeTarget.NyxOSKernel,
                        "linux" => NyxilumLang.Native.NativeTarget.Linux,
                        "linux-arm64" or "android-arm64" => NyxilumLang.Native.NativeTarget.LinuxArm64,
                        "linux-x64" => NyxilumLang.Native.NativeTarget.LinuxX64,
                        "windows-x64" => NyxilumLang.Native.NativeTarget.WindowsX64,
                        var unknown => UnknownNativeTarget(unknown),
                    };
                }
            }
            RunCompileNative(args[1], outPath, target, objOnly);
            return;
        }

        // nx build --bytecode файл.nx [-o файл.nxb] - скомпілювати в байткод
        // і записати у файл (формат - BYTECODE.md). Запуск: nx файл.nxb.
        if (command == "build")
        {
            string? src = null, outPath = null;
            bool bytecode = false;
            for (int i = 1; i < args.Length; i++)
            {
                if (args[i] == "--bytecode") bytecode = true;
                else if (args[i] == "-o" && i + 1 < args.Length) outPath = args[++i];
                else src ??= args[i];
            }
            if (!bytecode || src == null)
            {
                Console.WriteLine("Використання: nx build --bytecode файл.nx [-o файл.nxb]");
                Environment.Exit(1);
                return;
            }
            RunBuildBytecode(src, outPath ?? Path.ChangeExtension(src, ".nxb"));
            return;
        }

        // nx run файл [аргументи] - те саме, що nx файл [аргументи]
        // (і для .nx, і для .nxb).
        if (command == "run" && args.Length > 1 && File.Exists(args[1]))
        {
            args = args.Skip(1).ToArray();
            command = args[0];
        }

        if (command == "install")
        {
            RunInstall(args.Length > 1 ? args[1] : null);
            return;
        }

        if (command == "uninstall")
        {
            if (args.Length < 2)
            {
                Console.WriteLine("Використання: nx uninstall <name>");
                Environment.Exit(1);
                return;
            }
            RunUninstall(args[1]);
            return;
        }

        // nx ide [тека] - Nx IDE (середовище з блоками й кодом, написане на
        // NyxilumLang). Шукається: $NX_IDE_HOME/src/ide.nx, потім ide/src/ide.nx
        // поруч з виконуваним nx (так вона лежить в архіві релізу NyxilumNode).
        if (command == "ide")
        {
            RunIde(args.Skip(1).ToArray());
            return;
        }

        // nx update-self [--check] [--force] - оновити сам nx до останнього релізу
        if (command == "update-self")
        {
            Environment.Exit(SelfUpdate.Run(args.Skip(1).ToArray()));
            return;
        }

        if (command == "update")
        {
            RunUpdate(args.Length > 1 ? args[1] : null);
            return;
        }

        if (File.Exists(command))
        {
            NyxilumLang.Runtime.Modules.OsModule.ScriptArgs = args.Skip(1).ToList();
            NyxilumLang.Runtime.Modules.OsModule.ScriptDir = Path.GetDirectoryName(Path.GetFullPath(command)) ?? Directory.GetCurrentDirectory();
            RunFile(command);
        }
        else
        {
            Console.WriteLine($"Error: Cannot find file '{command}'");
            Environment.Exit(1);
        }
    }

    // "nx install"            — ставить усе з nx.json у поточній папці
    // "nx install owner/repo" — тягне конкретний пакет і дописує в nx.json
    private static void RunInstall(string? source)
    {
        try
        {
            var projectDir = Directory.GetCurrentDirectory();
            if (source == null) PackageManager.InstallAll(projectDir);
            else PackageManager.InstallSingle(source, projectDir);
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Помилка встановлення: {ex.Message}");
            Environment.Exit(1);
        }
    }

    // "nx uninstall name" — прибирає залежність з nx.json і видаляє nx_modules/<name>/
    private static void RunUninstall(string name)
    {
        try
        {
            PackageManager.Uninstall(name, Directory.GetCurrentDirectory());
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Помилка видалення: {ex.Message}");
            Environment.Exit(1);
        }
    }

    // "nx update"      — усі залежності на поточний default branch
    // "nx update name" — лише одну
    private static void RunUpdate(string? name)
    {
        try
        {
            var projectDir = Directory.GetCurrentDirectory();
            if (name == null) PackageManager.UpdateAll(projectDir);
            else PackageManager.UpdateSingle(name, projectDir);
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Помилка оновлення: {ex.Message}");
            Environment.Exit(1);
        }
    }

    private static void RunFormat(string path)
    {
        if (!File.Exists(path))
        {
            Console.WriteLine($"Error: Cannot find file '{path}'");
            Environment.Exit(1);
            return;
        }
        string code = File.ReadAllText(path, Encoding.UTF8);
        var formatter = new Formatter();
        Console.WriteLine(formatter.Format(code));
    }

    private static void RunLint(string path)
    {
        if (!File.Exists(path))
        {
            Console.WriteLine($"Error: Cannot find file '{path}'");
            Environment.Exit(1);
            return;
        }
        string code = File.ReadAllText(path, Encoding.UTF8);
        var linter = new Linter();
        linter.Lint(code);
    }

    // "nx check файл.nx" — лише Lexer+Parser, БЕЗ Compiler і БЕЗ VM.Run().
    // На відміну від "nx файл.nx" (реально виконує код — небезпечно для
    // перевірки "на льоту" в редакторі, поки текст ще не дописаний: може
    // писати файли, лізти в мережу, зациклитись) і "nx format"/"nx lint"
    // (жоден не будує справжній AST — format лише форматує вже валідний
    // текст, lint працює по токенах поверхнево), check — єдиний спосіб
    // дізнатись "чи взагалі валідний синтаксис" без побічних ефектів.
    // Не резолвить import (ModuleResolver) — це вже семантика, не синтаксис,
    // і для незбереженого/тимчасового буфера шлях однаково не мав би сенсу.
    private static void RunCheck(string path)
    {
        if (!File.Exists(path))
        {
            Console.WriteLine($"Error: Cannot find file '{path}'");
            Environment.Exit(1);
            return;
        }
        try
        {
            string code = File.ReadAllText(path, Encoding.UTF8);
            var lexer = new Lexer(code);
            var tokens = lexer.Tokenize();
            var parser = new Parser(tokens);
            parser.ParseProgram();
            Console.WriteLine("OK");
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Parse Error: {ex.Message}");
            Environment.Exit(1);
        }
    }

    // "nx ast файл.nx" — той самий Lexer+Parser, що й "nx check" (без
    // Compiler/VM), але замість "OK" виводить AST у JSON за канонічною
    // схемою, яку читає anylint (github.com/Faneraiy14/anylint) через свій
    // NyxilumProvider - див. AstJsonDumper.cs, чому саме ця форма.
    private static void RunAst(string path)
    {
        if (!File.Exists(path))
        {
            Console.WriteLine($"Error: Cannot find file '{path}'");
            Environment.Exit(1);
            return;
        }
        try
        {
            string code = File.ReadAllText(path, Encoding.UTF8);
            var lexer = new Lexer(code);
            var tokens = lexer.Tokenize();
            var parser = new Parser(tokens);
            var program = parser.ParseProgram();
            Console.WriteLine(NyxilumLang.Tools.AstJsonDumper.Dump(program));
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Parse Error: {ex.Message}");
            Environment.Exit(1);
        }
    }

    // "nx dump-ast файл.nx" - повне дерево S-виразами (Tools/AstSexprDumper.cs), еталон для
    // selfhost/parser.nx. Помилка розбору - "Parse Error: ..." у stderr, код 1.
    private static void RunDumpAst(string path, bool json = false)
    {
        if (!File.Exists(path))
        {
            Console.Error.WriteLine($"Error: Cannot find file '{path}'");
            Environment.Exit(1);
            return;
        }
        string text;
        try
        {
            var program = new Parser(new Lexer(File.ReadAllText(path, Encoding.UTF8)).Tokenize()).ParseProgram();
            text = json ? NyxilumLang.Tools.AstReflectJsonDumper.Dump(program) : NyxilumLang.Tools.AstSexprDumper.Dump(program);
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine((ex.Message.StartsWith("Невідомий символ") || ex.Message.StartsWith("Незакрита інтерполяція") ? "Lexer Error: " : "Parse Error: ") + ex.Message);
            Environment.Exit(1);
            return;
        }
        using var stdout = Console.OpenStandardOutput();
        var bytes = new UTF8Encoding(false).GetBytes(text);
        stdout.Write(bytes, 0, bytes.Length);
    }

    // "nx dump-tokens файл.nx" - токени лексера рядками «Тип<TAB>значення<TAB>рядок»
    // (\\ \n \t \r \0 у значенні екрановані). Еталон для selfhost/lexer.nx (S8).
    private static void RunDumpTokens(string path)
    {
        if (!File.Exists(path))
        {
            Console.Error.WriteLine($"Error: Cannot find file '{path}'");
            Environment.Exit(1);
            return;
        }
        List<Token> tokens;
        try { tokens = new Lexer(File.ReadAllText(path, Encoding.UTF8)).Tokenize(); }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"Lexer Error: {ex.Message}");
            Environment.Exit(1);
            return;
        }
        var sb = new StringBuilder();
        foreach (var t in tokens)
        {
            sb.Append(t.Type).Append('\t');
            foreach (char ch in t.Value)
            {
                sb.Append(ch switch
                {
                    '\\' => "\\\\", '\n' => "\\n", '\t' => "\\t", '\r' => "\\r", '\0' => "\\0",
                    _ => ch.ToString()
                });
            }
            sb.Append('\t').Append(t.Line).Append('\n');
        }
        using var stdout = Console.OpenStandardOutput();
        var bytes = new UTF8Encoding(false).GetBytes(sb.ToString());
        stdout.Write(bytes, 0, bytes.Length);
    }

    // "nx compile-native <file.nx> [-o output] [--target linux|nyxos|nyxos-kernel]" —
    // Фаза N1-N7 (NATIVE_ROADMAP.md): компілює підмножину мови у СПРАВЖНІЙ
    // x86 (32-біт) машинний код через NativeCodegen.cs + `as`/`ld` (той
    // самий інструментарій, що збирає NyxOS) - НЕ через VirtualMachine.cs.
    //
    // --target linux (типово) - звичайний ELF, запускається напряму з
    // Linux-термінала (`./output`), сирі Linux-syscall'и (int 0x80), БЕЗ
    // libc.
    // --target nyxos - ПЛАСКИЙ бінарник (objcopy -O binary, БЕЗ ELF-
    // заголовків узагалі) за адресою 0xC00000 (PROC_CODE_BASE в
    // src/process.c репозиторію NyxOS) - готовий для NyxOS-команди
    // "install"/"run" (той самий формат, що programs/hello.c там),
    // NyxOS-syscall'и замість Linux - user-процес (Ring3).
    // --target nyxos-kernel (Фаза N7) - ЗОВСІМ ІНША модель: НЕ виконуваний
    // файл узагалі, а звичайний РЕЛОКОВАНИЙ .o з C-ABI-сумісними
    // символами (немає main/_start, немає syscall'ів) - призначений
    // влитись у РЕАЛЬНУ збірку ядра NyxOS (Ring0) поряд з рештою .o
    // файлів (build.sh у репозиторії NyxOS), НЕ лінкується тут узагалі.
    private static NyxilumLang.Native.NativeTarget UnknownNativeTarget(string name)
    {
        Console.WriteLine($"Error: невідома ціль '{name}'. Доступні: linux, linux-x64 (системний режим), linux-arm64 (= android-arm64), nyxos, nyxos-kernel");
        Environment.Exit(1);
        return NyxilumLang.Native.NativeTarget.Linux;
    }

    private static void RunCompileNative(string path, string? outPath, NyxilumLang.Native.NativeTarget target, bool objOnly = false)
    {
        if (!File.Exists(path))
        {
            Console.WriteLine($"Error: Cannot find file '{path}'");
            Environment.Exit(1);
            return;
        }
        outPath ??= Path.GetFileNameWithoutExtension(path);
        string asmPath = outPath + ".s";
        string objPath = outPath + ".o";

        try
        {
            string code = File.ReadAllText(path, Encoding.UTF8);
            var lexer = new Lexer(code);
            var tokens = lexer.Tokenize();
            var parser = new Parser(tokens);
            var program = parser.ParseProgram();

            if (target == NyxilumLang.Native.NativeTarget.WindowsX64)
            {
                // Windows x64 (H5): лише асемблер-текст; .exe з нього пише власний асемблер nxc:
                // nxc --asm файл.s -o програма.exe --pe (GNU ld для PE не потрібен)
                program = ModuleResolver.ResolveImports(program, path);
                string winAsm = new NyxilumLang.Native.NativeCodegenX64(windows: true).Compile(program, objOnly);
                string sPath = outPath.EndsWith(".s") ? outPath : asmPath;
                File.WriteAllText(sPath, winAsm);
                Console.WriteLine($"✅ Асемблер для Windows x64: {sPath} (.exe: nxc --asm {sPath} -o програма.exe --pe)");
                return;
            }
            if (target == NyxilumLang.Native.NativeTarget.LinuxX64)
            {
                // Системний режим x86-64 (SYSTEMS_ROADMAP.md, S1): статичні типи «як C»,
                // System V ABI; --obj - лише .o без _start (щоб зшити з C чи іншим кодом).
                // import "файл.nx" [{ імена }] - той самий ModuleResolver, що й VM/ARM64
                // (S8: компілятор на Nx складається з кількох файлів).
                program = ModuleResolver.ResolveImports(program, path);
                string x64Asm = new NyxilumLang.Native.NativeCodegenX64().Compile(program, objOnly);
                File.WriteAllText(asmPath, x64Asm);
                RunShell("as", "--64", asmPath, "-o", objPath);
                if (objOnly)
                {
                    Console.WriteLine($"✅ Об'єкт x86-64 (System V ABI): {objPath}");
                    return;
                }
                RunShell("ld", "-m", "elf_x86_64", objPath, "-o", outPath);
                Console.WriteLine($"✅ Скомпільовано в ELF x86-64: {outPath}");
                return;
            }

            if (target == NyxilumLang.Native.NativeTarget.LinuxArm64)
            {
                // ARM64 (телефони Android / Linux на ARM): статичний ELF без libc.
                // max-page-size=16384 - Android 15 має 16-KB сторінки пам'яті.
                // import "lib/..." працює так само, як у VM (ARM64-бекенд
                // динамічний, тож бібліотеки на .nx компілюються як є)
                program = ModuleResolver.ResolveImports(program, path);
                string armAsm = new NyxilumLang.Native.NativeCodegenArm64().Compile(program);
                File.WriteAllText(asmPath, armAsm);
                Console.WriteLine($"Асемблер записано: {asmPath}");
                RunShell("aarch64-linux-gnu-as", asmPath, "-o", objPath);
                RunShell("aarch64-linux-gnu-ld", "-static", "-z", "max-page-size=16384", objPath, "-o", outPath);
                Console.WriteLine($"✅ Скомпільовано в ARM64 ELF-бінарник: {outPath} (Android: Termux чи adb shell)");
                return;
            }

            var codegen = new NyxilumLang.Native.NativeCodegen();
            string asmText = codegen.Compile(program, target);
            File.WriteAllText(asmPath, asmText);
            Console.WriteLine($"Асемблер записано: {asmPath}");

            RunShell("as", "--32", asmPath, "-o", objPath);

            if (target == NyxilumLang.Native.NativeTarget.Linux)
            {
                RunShell("ld", "-m", "elf_i386", objPath, "-o", outPath);
                Console.WriteLine($"✅ Скомпільовано в СПРАВЖНІЙ ELF-бінарник: {outPath}");
            }
            else if (target == NyxilumLang.Native.NativeTarget.NyxOSKernel)
            {
                // Фаза N7: НЕ виконуваний файл - звичайний релокований .o
                // з C-ABI-сумісними символами (немає main/_start - жодного
                // лінкування тут НЕ робимо, `as` уже дав готовий .o,
                // призначений влитись у РЕАЛЬНУ збірку ядра поряд з
                // рештою `.o` файлів (дивись build.sh у репозиторії NyxOS)).
                Console.WriteLine($"✅ Скомпільовано в C-ABI-сумісний об'єкт для ядра NyxOS: {objPath}");
                Console.WriteLine("   Додай його до ld-виклику збірки ядра (build.sh у репозиторії NyxOS) поряд з рештою .o файлів.");
            }
            else
            {
                // Той самий підхід, що programs/user.ld у репозиторії
                // NyxOS - СЕКЦІЇ БЕЗ вирівнювання на межу сторінки
                // (стандартне `-Ttext=...` роздуло б файл нулями між
                // .text/.rodata/.bss - РЕАЛЬНИЙ БАГ, уже спійманий раніше
                // ЦІЄЮ сесією саме на programs/hello.c в NyxOS - hello.bin
                // тоді вийшов 4360 байтів замість 472 з тієї самої причини).
                string ldScriptPath = outPath + ".nyxos.ld";
                File.WriteAllText(ldScriptPath, """
                    ENTRY(_start)
                    SECTIONS
                    {
                        . = 0xC00000;
                        .text : { *(.text) }
                        .rodata : { *(.rodata*) }
                        .data : { *(.data) }
                        .bss : { *(.bss) }
                    }
                    """);
                string elfPath = outPath + ".elf";
                RunShell("ld", "-m", "elf_i386", "-T", ldScriptPath, "-o", elfPath, objPath);
                RunShell("objcopy", "-O", "binary", elfPath, $"{outPath}.bin");
                Console.WriteLine($"✅ Скомпільовано в ПЛАСКИЙ бінарник для NyxOS: {outPath}.bin");
                Console.WriteLine("   Встанови на NyxOS через пакетний менеджер (make-pkg.py у репозиторії NyxOS) чи install-hello-стиль вбудовування, потім \"run <файл>.bin\".");
            }
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Native compile error: {ex.Message}");
            Environment.Exit(1);
        }
    }

    // кожен аргумент окремо (ArgumentList) - шляхи з пробілами не розпадаються
    private static void RunShell(string cmd, params string[] argv)
    {
        string args = string.Join(" ", argv);
        var psi = new System.Diagnostics.ProcessStartInfo(cmd)
        {
            RedirectStandardError = true,
            RedirectStandardOutput = true,
            UseShellExecute = false,
        };
        foreach (var a in argv) psi.ArgumentList.Add(a);
        using var proc = System.Diagnostics.Process.Start(psi)!;
        string stderr = proc.StandardError.ReadToEnd();
        proc.WaitForExit();
        if (proc.ExitCode != 0)
        {
            throw new Exception($"{cmd} {args} -> код {proc.ExitCode}\n{stderr}");
        }
    }

    private static void RunIde(string[] ideArgs)
    {
        // параметр, що починається з "-", - не тека з програмами
        if (ideArgs.Length > 0 && ideArgs[0].StartsWith("-"))
        {
            Console.WriteLine("Використання: nx ide [тека з програмами]");
            Console.WriteLine("  без теки - та, з якою працювали минулого разу (уперше - ~/NyxПрограми); Nx IDE: блоки (як Scratch) і код, уроки, приклади.");
            return;
        }
        var candidates = new List<string>();
        var home = Environment.GetEnvironmentVariable("NX_IDE_HOME");
        if (!string.IsNullOrEmpty(home)) candidates.Add(Path.Combine(home, "src", "ide.nx"));
        var exeDir = Path.GetDirectoryName(Environment.ProcessPath ?? AppContext.BaseDirectory) ?? ".";
        candidates.Add(Path.Combine(exeDir, "ide", "src", "ide.nx"));
        candidates.Add(Path.Combine(AppContext.BaseDirectory, "ide", "src", "ide.nx"));
        var ide = candidates.FirstOrDefault(File.Exists);
        if (ide == null)
        {
            Console.WriteLine("Nx IDE не знайдено. Шукав:");
            foreach (var c in candidates.Distinct()) Console.WriteLine("  " + c);
            Console.WriteLine("Вона входить в архів релізу NyxilumNode (тека ide/ поруч з nx),");
            Console.WriteLine("або вкажи теку клону NyxilumIDE: NX_IDE_HOME=/шлях/до/NyxilumIDE nx ide");
            Environment.Exit(1);
            return;
        }
        NyxilumLang.Runtime.Modules.OsModule.ScriptArgs = ideArgs.ToList();
        NyxilumLang.Runtime.Modules.OsModule.ScriptDir = Path.GetDirectoryName(Path.GetFullPath(ide)) ?? ".";
        RunFile(ide);
    }

    private static void RunBuildBytecode(string src, string outPath)
    {
        try
        {
            var program = new Parser(new Lexer(File.ReadAllText(src, Encoding.UTF8)).Tokenize()).ParseProgram();
            program = ModuleResolver.ResolveImports(program, src);
            var bytecode = new Compiler.Compiler().Compile(program);
            File.WriteAllBytes(outPath, Compiler.BytecodeFile.Serialize(bytecode));
            Console.WriteLine($"Байткод записано: {outPath} ({bytecode.Code.Count} байт коду, {bytecode.Constants.Count} констант)");
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Помилка збірки: {ex.Message}");
            Environment.Exit(1);
        }
    }

    private static void RunFile(string path)
    {
        try
        {
            // .nxb впізнаємо за сигнатурою "NXB\0", а не за розширенням
            if (Compiler.BytecodeFile.HasMagic(path))
            {
                RunBytecode(Compiler.BytecodeFile.Load(path));
                return;
            }
            string code = File.ReadAllText(path, Encoding.UTF8);
            Execute(code, path);
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Runtime Error: {ex.Message}");
            // Без цього процес завершувався кодом 0 навіть після
            // необробленої помилки — жоден CI/shell-скрипт, що перевіряє
            // $?/ERRORLEVEL після запуску .nx-файлу, не міг побачити
            // провал: скрипт з throw без catch виглядав як успішний запуск.
            Environment.Exit(1);
        }
    }

    private static void RunRepl()
    {
        Console.WriteLine("Nx REPL v1.0.0");
        Console.WriteLine("Type 'exit()' to quit.");

        // Стан, що зберігається МІЖ рядками REPL:
        //  - globals: значення глобальних var з попередніх рядків — кожен
        //    новий рядок компілюється й виконується окремою VM, тож без
        //    цього "var x = 5", а тоді "print(x)" на наступному рядку
        //    давало б "Змінна 'x' не оголошена".
        //  - priorDecls: сирий текст рядків, що складаються ЛИШЕ з func/
        //    struct-оголошень — щоб функцію з одного рядка можна було
        //    викликати з наступного. Рядки зі звичайними виразами (напр.
        //    print(...)) сюди НЕ потрапляють: інакше побічний ефект
        //    (друк, запис у файл) виконувався б повторно щоразу.
        var globals = new Dictionary<string, object>();
        var priorDecls = new List<string>();

        while (true)
        {
            Console.Write("> ");
            string? line = Console.ReadLine();
            if (line == null || line == "exit()") break;
            if (string.IsNullOrWhiteSpace(line)) continue;

            try
            {
                var lineProgram = new Parser(new Lexer(line).Tokenize()).ParseProgram();
                bool isDeclOnly = lineProgram.Statements.Count > 0 &&
                    lineProgram.Statements.All(s => s is FunctionDeclaration || s is StructDeclaration);

                string combinedSource = string.Join("\n", priorDecls) + "\n" + line;
                var program = new Parser(new Lexer(combinedSource).Tokenize()).ParseProgram();

                var compiler = new Compiler.Compiler();
                var bytecode = compiler.Compile(program, globals.Keys);

                var vm = new VirtualMachine(bytecode, globals);
                vm.Run();

                foreach (var (name, value) in vm.Globals)
                    globals[name] = value;

                if (isDeclOnly)
                    priorDecls.Add(line);
            }
            catch (Exception ex)
            {
                Console.WriteLine($"Error: {ex.Message}");
            }
        }
    }

    // NX_TRACE_STARTUP=1 - скільки займає кожен етап запуску (stderr):
    // для пошуку, що сповільнює старт програм і Nx IDE.
    private static readonly bool TraceStartup = Environment.GetEnvironmentVariable("NX_TRACE_STARTUP") == "1";
    private static System.Diagnostics.Stopwatch? _traceSw;
    private static void Trace(string stage)
    {
        if (!TraceStartup) return;
        if (_traceSw == null)
        {
            var sinceStart = DateTime.Now - System.Diagnostics.Process.GetCurrentProcess().StartTime;
            Console.Error.WriteLine($"[старт] від запуску процесу до Main-етапів: {sinceStart.TotalMilliseconds:F0} мс");
            _traceSw = System.Diagnostics.Stopwatch.StartNew();
        }
        Console.Error.WriteLine($"[старт] {stage}: {_traceSw.Elapsed.TotalMilliseconds:F1} мс");
        _traceSw.Restart();
    }

    private static void Execute(string code, string? sourcePath = null)
    {
        // скомпільований раніше байткод, якщо жоден файл не змінився
        Trace("старт");
        bool cacheable = sourcePath != null && BytecodeCache.Enabled;
        Compiler.Bytecode? bytecode = cacheable ? BytecodeCache.TryLoad(sourcePath!) : null;
        if (bytecode != null) Trace("байткод з кешу");
        else
        {
            Trace("до лексера");
            var lexer = new Lexer(code);
            var tokens = lexer.Tokenize();
            Trace("лексер");
            var parser = new Parser(tokens);
            var program = parser.ParseProgram();
            Trace("парсер");

            ModuleResolver.LastFiles = null;
            if (sourcePath != null)
                program = ModuleResolver.ResolveImports(program, sourcePath);
            Trace("import (модулі)");

            var compiler = new Compiler.Compiler();
            bytecode = compiler.Compile(program);
            Trace("компілятор");
            if (cacheable)
            {
                var deps = new List<string> { sourcePath! };
                if (ModuleResolver.LastFiles != null) deps.AddRange(ModuleResolver.LastFiles);
                BytecodeCache.Save(sourcePath!, deps, bytecode);
                Trace("запис у кеш");
            }
        }

        RunBytecode(bytecode);
    }

    private static void RunBytecode(Compiler.Bytecode bytecode)
    {
        // Опційний ліміт на кількість NyxilumLang-виділень (масиви/структури/
        // мапи) за весь запуск — захист від некерованого циклу виділень
        // у .nx-скрипті, що інакше поклав би хост-процес.
        var gcLimitEnv = Environment.GetEnvironmentVariable("NX_GC_MAX_OBJECTS");
        if (!string.IsNullOrEmpty(gcLimitEnv) && long.TryParse(gcLimitEnv, out var gcLimit))
            NxGc.Instance.SetLimit(gcLimit);

        var vm = new VirtualMachine(bytecode);
        Trace("створення VM");
        vm.Run();
        Trace("виконання");
    }
}
