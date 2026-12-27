using System.Text;
using NyxilumLang.Compiler;
using NyxilumLang.Runtime;
using NyxilumDbLib = NyxilumDb.NyxilumDb;
#if WINDOWS
using System.Windows.Forms;
using System.Drawing;
#endif

namespace NyxilumLang.VM;

// Кидається інструкцією THROW, коли немає жодного активного try/catch —
// піднімається аж до Nx.cs і показується як звичайна Runtime Error.
public class NxThrowException : Exception
{
    public NxThrowException(string message) : base(message) { }
}

// Позначає виняток, чий текст (номер рядка, traceback) уже повністю
// сформований — верхній catch у Run()/RunFunction() НЕ повинен обгортати
// його ще раз своїм префіксом. Без цього маркера помилка воркера
// (RunFunction на ОКРЕМІЙ VM у spawn()), прокинута назовні через
// workerJoin(), обгорталась би ВДРУГЕ зовнішнім Run() головного потоку —
// подвійний "рядок N:" і задвоєний traceback навколо вже готового тексту.
internal sealed class NxFormattedException : Exception
{
    public NxFormattedException(string message, Exception inner) : base(message, inner) { }
}

public partial class VirtualMachine
{
    // UTF-8 без BOM, і "зламаний" символ (половинка емодзі) стає �
    // замість винятку - файл користувача зберігається завжди.
    private static readonly System.Text.UTF8Encoding SafeUtf8 = new(false, false);

    private readonly byte[] _code;
    private readonly List<object> _constants;
    private readonly ValueStack _stack = new();
    private Func<object[], object?>?[]? _nativeCache;

    // Пул кадрів: виклик функції бере готовий кадр замість нового масиву.
    // Після RETURN кадр ніхто не тримає - замикання копіюють значення
    // (MAKE_CLOSURE), а не посилаються на кадр.
    private readonly Stack<Frame> _framePool = new();

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.AggressiveInlining)]
    private Frame RentFrame() => _framePool.Count > 0 ? _framePool.Pop() : new Frame();

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.AggressiveInlining)]
    private void ReturnFrame(Frame f)
    {
        if (_framePool.Count < 256)
        {
            f.Reset();
            _framePool.Push(f);
        }
    }
    // ВИПРАВЛЕНО: раніше всі змінні (параметри й локальні) лежали в ОДНОМУ
    // спільному словнику на всю програму, а номер слота призначався один раз
    // на етапі компіляції. Рекурсивний виклик функції використовував ті самі
    // слоти, що й батьківський виклик, — локальна змінна могла тихо
    // затертись вкладеним викликом. Тепер кожен виклик отримує власний,
    // окремий фрейм змінних; _frameStack зберігає фрейми викликачів.
    private Frame _currentFrame = new();
    private readonly Stack<Frame> _frameStack = new();
    private readonly Stack<int> _callStack = new();

    // Некерована рекурсія (напр. func f(n) { return f(n+1) } без умови
    // виходу) нічим не обмежувалась: _callStack/_frameStack ростуть на
    // керованій купі, а не на нативному стеку ОС, тож native StackOverflow
    // тут не спрацьовує - процес просто мовчки жер пам'ять (виміряно:
    // ~140 МБ/с) аж до вичерпання й OOM-краху чи kill-у ззовні, замість
    // зрозумілої, зловлюваної через try/catch помилки. gc_limit/
    // NX_GC_MAX_OBJECTS тут теж не рятує - він рахує NyxilumLang-виділення
    // (масиви/структури/мапи), не глибину викликів. 10_000 - з запасом
    // для реальних рекурсивних алгоритмів (обхід дерева, наївний Фібоначчі
    // тощо), але ловить втечу задовго до відчутного споживання пам'яті.
    private const int MaxCallDepth = 10_000;

    // Спільна перевірка для CALL/CALL_METHOD/CALL_VALUE - усі три незалежно
    // штовхають _callStack/_frameStack, тож перевірка в лише одному з них
    // (напр. CALL) не захищала б рекурсію через метод (self.method()) чи
    // через замикання/значення-функцію (var f = func(n) {...}; f(n+1)).
    private void CheckCallDepth()
    {
        if (_callStack.Count >= MaxCallDepth)
            throw new Exception($"Перевищено максимальну глибину викликів ({MaxCallDepth}) — схоже на нескінченну рекурсію без умови виходу.");
    }

    // Глобальні змінні (var на верхньому рівні файлу) — окреме сховище за
    // ІМЕНЕМ, а не за номером слота. Слоти _currentFrame нумеруються окремо
    // для кожної функції (Compiler.cs скидає _varCounter=0 при вході в
    // FunctionDeclaration), тому спільний слот для глобальних не спрацював
    // би: два різні виклики просто не бачили б одне значення.
    // Кожна глобальна - комірка; інструкція кешує комірку за номером
    // константи з назвою (раніше - пошук у словнику за рядком на КОЖНЕ
    // читання/запис глобальної).
    private sealed class GlobalCell
    {
        public object? Value;
        public bool IsSet;
    }
    private readonly Dictionary<string, GlobalCell> _globals = new();
    private GlobalCell?[]? _globalCache;

    private GlobalCell CellAt(int constIdx)
    {
        _globalCache ??= new GlobalCell?[Math.Max(_constants.Count, 1)];
        if (constIdx < _globalCache.Length && _globalCache[constIdx] is { } cached) return cached;
        var name = (string)_constants[constIdx];
        if (!_globals.TryGetValue(name, out var cell)) _globals[name] = cell = new GlobalCell();
        if (constIdx < _globalCache.Length) _globalCache[constIdx] = cell;
        return cell;
    }

    private void InitGlobals(IReadOnlyDictionary<string, object>? initial)
    {
        if (initial == null) return;
        foreach (var kv in initial) _globals[kv.Key] = new GlobalCell { Value = kv.Value, IsSet = true };
    }

    // Дозволяє викликачу (напр. REPL в Nx.cs) забрати значення
    // глобальних змінних після Run() і передати їх у КОНСТРУКТОР наступної
    // VM — так глобальна var, оголошена в одному рядку REPL, лишається
    // видимою й зі своїм значенням у наступних рядках.
    public IReadOnlyDictionary<string, object> Globals
    {
        get
        {
            var d = new Dictionary<string, object>();
            foreach (var kv in _globals) if (kv.Value.IsSet) d[kv.Key] = kv.Value.Value!;
            return d;
        }
    }

    // try/catch: кожен активний try запам'ятовує, куди стрибнути і до якої
    // глибини стеку/фреймів/викликів відкотитись, якщо всередині нього
    // станеться помилка (як явний throw, так і внутрішня помилка VM).
    private class ExceptionHandler
    {
        public int CatchAddr;
        public int VarSlot;
        public int StackDepth;
        public int CallStackDepth;
        public int FrameStackDepth;
    }
    private readonly Stack<ExceptionHandler> _handlers = new();

    // "Найпростіший варіант" JIT: справжня компіляція в машинний код тут не
    // має сенсу — значення NyxilumLang все одно боксовані object, тож
    // Reflection.Emit виграв би хіба що в диспетчеризації switch, а не в
    // боксингу/словникових пошуках, які й так домінують. Натомість
    // розпізнаємо 2 конкретні "гарячі" послідовності опкодів (лічильник
    // циклу і порівняння лічильника з межею) і виконуємо їх напряму через
    // C#-арифметику, минаючи стек і бокси, — з guard-перевіркою типів на
    // КОЖНІЙ ітерації, тож будь-яка зміна типу всередині циклу миттєво й
    // безпечно повертає виконання назад у звичайний інтерпретатор.
    private enum SuperOpKind { IncLocal, CmpJump }

    private readonly struct SuperOp
    {
        public required SuperOpKind Kind { get; init; }
        public required int Length { get; init; }
        public required int SlotA { get; init; }
        public int ConstIdx { get; init; }
        public bool RightIsConst { get; init; }
        public int SlotB { get; init; }
        public OpCode CompareOp { get; init; }
        public int JumpTarget { get; init; }
    }

    private const int HotThreshold = 512;
    // Лічильник проходів зворотних переходів (за адресою цілі); після
    // HotThreshold більше не рахується - раніше Dictionary на КОЖНІЙ ітерації.
    private int[]? _backEdgeHits;
    // _hasSuper[ip] - чи стоїть тут superinstruction (дешева перевірка на
    // кожну інструкцію замість копіювання SuperOp? з масиву).
    private bool[]? _hasSuper;
    private SuperOp?[]? _super;
    private readonly bool _jitEnabled = Environment.GetEnvironmentVariable("NX_JIT") != "0";

    // Текстове подання значення для print/toString/конкатенації/join — у тому ж
    // форматі, що й нативний ARM64-бекенд (Arm64Prelude.nx: __arrToStr,
    // __mapToStr, __structToStr): [1, a], {k: v}, <struct Name>. Без цього
    // масив друкувався як "System.Collections.Generic.List`1[...]".
    public static string FormatValue(object? v) => v switch
    {
        null => "null",
        List<object> list => "[" + string.Join(", ", list.Select(FormatValue)) + "]",
        NxMap map => "{" + string.Join(", ", map.Entries.Select(e => FormatValue(e.Key) + ": " + FormatValue(e.Value))) + "}",
        Dictionary<string, object> st when st.TryGetValue("__type", out var t) => "<struct " + t + ">",
        _ => v.ToString() ?? "null"
    };

    // Обробники try нижче цієї межі належать коду ПОЗА поточним колбеком
    // вбудованої функції (sort/mapArr/... через InvokeFunctionValue): помилку
    // в колбеку вони ловлять лише після того, як вона вийде з вбудованої
    // функції, а не посеред її вкладеного циклу (раніше розмотування
    // всередині зрізало стек під ногами sort і catch не спрацьовував).
    private int _handlerFloor;

    private void UnwindToHandler(object? errorValue)
    {
        var handler = _handlers.Pop();
        while (_stack.Count > handler.StackDepth) _stack.Pop();
        while (_callStack.Count > handler.CallStackDepth) _callStack.Pop();
        while (_frameStack.Count > handler.FrameStackDepth) _currentFrame = _frameStack.Pop();
        _currentFrame[handler.VarSlot] = errorValue ?? "";
        _ip = handler.CatchAddr;
    }
    private readonly Dictionary<string, int> _functionAddresses;
    private int _ip;
    public static readonly Dictionary<string, Func<object[], object?>> _nativeFunctions = new();

    static VirtualMachine()
    {
        // Math
        _nativeFunctions["abs"] = args => Math.Abs(PopNumVal(args[0]));
        _nativeFunctions["sqrt"] = args => Math.Sqrt(PopNumVal(args[0]));
        _nativeFunctions["sin"] = args => Math.Sin(PopNumVal(args[0]));
        _nativeFunctions["cos"] = args => Math.Cos(PopNumVal(args[0]));
        _nativeFunctions["tan"] = args => Math.Tan(PopNumVal(args[0]));
        _nativeFunctions["round"] = args => Math.Round(PopNumVal(args[0]));
        _nativeFunctions["floor"] = args => Math.Floor(PopNumVal(args[0]));
        _nativeFunctions["ceil"] = args => Math.Ceiling(PopNumVal(args[0]));
        _nativeFunctions["pow"] = args => Math.Pow(PopNumVal(args[0]), PopNumVal(args[1]));
        // max/min: як len/indexOf/reverse — розрізняють за типом args[0],
        // не за кількістю аргументів. max(3,5) як і раніше; max([3,5,1])
        // рахує максимум по всьому масиву замість вимоги розкладати його
        // вручну через reduce().
        _nativeFunctions["max"] = args => args[0] is List<object> arrMax
            ? arrMax.Select(PopNumVal).Max()
            : Math.Max(PopNumVal(args[0]), PopNumVal(args[1]));
        _nativeFunctions["min"] = args => args[0] is List<object> arrMin
            ? arrMin.Select(PopNumVal).Min()
            : Math.Min(PopNumVal(args[0]), PopNumVal(args[1]));
        _nativeFunctions["clamp"] = args => Math.Max(PopNumVal(args[1]), Math.Min(PopNumVal(args[2]), PopNumVal(args[0])));
        // Фаза E5 (ігри): решта тригонометрії, exp/log, sign, lerp, pi.
        // sign - не Math.Sign (той кидає виняток на NaN), а -1/0/1, NaN -> 0;
        // lerp - саме a + (b - a) * t: nyxvm рахує тією ж формулою.
        _nativeFunctions["asin"] = args => Math.Asin(PopNumVal(args[0]));
        _nativeFunctions["acos"] = args => Math.Acos(PopNumVal(args[0]));
        _nativeFunctions["atan"] = args => Math.Atan(PopNumVal(args[0]));
        _nativeFunctions["atan2"] = args => Math.Atan2(PopNumVal(args[0]), PopNumVal(args[1]));
        _nativeFunctions["exp"] = args => Math.Exp(PopNumVal(args[0]));
        _nativeFunctions["log"] = args => Math.Log(PopNumVal(args[0]));
        _nativeFunctions["sign"] = args => { var x = PopNumVal(args[0]); return x > 0 ? 1.0 : x < 0 ? -1.0 : 0.0; };
        _nativeFunctions["lerp"] = args => { var a = PopNumVal(args[0]); var b = PopNumVal(args[1]); var t = PopNumVal(args[2]); return a + (b - a) * t; };
        _nativeFunctions["pi"] = args => Math.PI;
        RegisterCoroutineNatives();   // coroutine/resume/yield/wait/coDone (Coroutines.cs)
        // ім'я структури значення (Фаза E5: оператор, що приймає різні типи) або null
        _nativeFunctions["structName"] = args => StructTypeOf(args.Length > 0 ? args[0] : null);
        _nativeFunctions["toFixed"] = args => PopNumVal(args[0]).ToString("F" + TruncToInt(args[1]), System.Globalization.CultureInfo.InvariantCulture);
        
        // Random
        // Random.Shared (не власний Random-інстанс): він thread-safe для
        // конкурентних викликів з кількох потоків одразу — звичайний "new
        // Random()", яким користуються кілька воркерів (spawn()) паралельно,
        // не гарантує коректність свого внутрішнього стану під конкуренцією.
        _nativeFunctions["randomInt"] = args => (double)Random.Shared.Next(TruncToInt(args[0]), TruncToInt(args[1]) + 1);
        _nativeFunctions["randomDouble"] = args => PopNumVal(args[0]) + (Random.Shared.NextDouble() * (PopNumVal(args[1]) - PopNumVal(args[0])));
        // "Двері" до криптостійкого генератора ОС (ключі, солі, nonce, паролі).
        // randomInt/randomDouble для цього НЕ годяться - їх можна передбачити.
        _nativeFunctions["secureRandomBytes"] = args => {
            int n = TruncToInt(args[0]);
            if (n < 0 || n > 1048576) throw new Exception("secureRandomBytes: n має бути від 0 до 1048576");
            var buf = System.Security.Cryptography.RandomNumberGenerator.GetBytes(n);
            var list = new List<object>(n);
            foreach (var b in buf) list.Add((double)b);
            return list;
        };
        // "Двері" до PBKDF2-HMAC-SHA256 ОС: те саме, що pbkdf2Sha256 з lib/crypto.nx,
        // але в тисячі разів швидше - для майстер-паролів (сотні тисяч ітерацій).
        // pbkdf2Native(байти пароля, байти солі, ітерації, довжина) -> байти
        _nativeFunctions["pbkdf2Native"] = args => {
            static byte[] ToBytes(object? v, string what) {
                if (v is not List<object> l) throw new Exception("pbkdf2Native: " + what + " має бути масивом байтів");
                var r = new byte[l.Count];
                for (int i = 0; i < l.Count; i++) r[i] = (byte)Convert.ToInt32(l[i]);
                return r;
            }
            int iterations = TruncToInt(args[2]);
            int dkLen = TruncToInt(args[3]);
            if (iterations < 1 || iterations > 10000000) throw new Exception("pbkdf2Native: ітерацій має бути від 1 до 10000000");
            if (dkLen < 1 || dkLen > 1024) throw new Exception("pbkdf2Native: довжина має бути від 1 до 1024");
            var dk = System.Security.Cryptography.Rfc2898DeriveBytes.Pbkdf2(ToBytes(args[0], "пароль"), ToBytes(args[1], "сіль"),
                iterations, System.Security.Cryptography.HashAlgorithmName.SHA256, dkLen);
            var outList = new List<object>(dkLen);
            foreach (var b in dk) outList.Add((double)b);
            return outList;
        };

        // Conversions & Types
        _nativeFunctions["toString"] = args => FormatValue(args[0]);
        _nativeFunctions["toInt"] = args => TruncToInt(args[0]);
        _nativeFunctions["toDouble"] = args => Convert.ToDouble(args[0]);
        _nativeFunctions["typeOf"] = args => args[0] switch {
            List<object> => "array",
            NxMap => "map",
            NxFunctionRef => "function",
            NxCoroutine => "coroutine",
            NyxilumDbLib => "database",
            Dictionary<string, object> => "struct",
            string => "string",
            bool => "bool",
            double => "number",
            int or long or float => "number",
            null => "null",
            _ => args[0].GetType().Name
        };
        _nativeFunctions["isNumber"] = args => args[0] is int || args[0] is double || args[0] is float || args[0] is long;
        _nativeFunctions["isString"] = args => args[0] is string;
        _nativeFunctions["isArray"] = args => args[0] is List<object>;
        _nativeFunctions["isBool"] = args => args[0] is bool;
        _nativeFunctions["isNull"] = args => args[0] == null;

        // Символи
        _nativeFunctions["charCode"] = args => {
            string s = args[0]?.ToString() ?? "";
            if (s.Length == 0) throw new Exception("charCode: очікується непорожній рядок");
            return (double)s[0];
        };
        _nativeFunctions["fromCharCode"] = args => ((char)Convert.ToInt32(args[0])).ToString();

        // Мапи/словники (окремий тип від struct)
        _nativeFunctions["newMap"] = args => { NxGc.Instance.RecordAllocation(); return new NxMap(); };

        // GC-інструментарій: облік NyxilumLang-виділень (ARRAY_NEW/STRUCT_NEW/
        // newMap) і опційний ліміт, щоб некерований цикл виділень у
        // .nx-скрипті не поклав хост-процес. Це НЕ заміна CLR GC — той і
        // так коректно збирає циклічні посилання в наших боксованих object.
        _nativeFunctions["gc_stats"] = args => NxGc.Instance.Stats();
        _nativeFunctions["gc_collect"] = args => { NxGc.Instance.Collect(); return null; };
        _nativeFunctions["gc_limit"] = args => { NxGc.Instance.SetLimit((long)PopNumVal(args[0])); return null; };

        // NyxilumDb: embedded KV-база з WAL (окремий сестринський репозиторій,
        // https://github.com/Faneraiy14/NyxilumDb). Інстанс NyxilumDbLib
        // повертається/приймається як звичайне NyxilumLang-значення — так
        // само, як NxMap. Значення в v1 — лише рядки (UTF8-кодування
        // на Set, декодування на Get): у NyxilumLang немає власного типу
        // "байтовий масив", а більшість реальних застосунків мови й так
        // оперує рядками/JSON, тож розширювати модель значень заради
        // сирих байтів у першій версії не варто.
        //
        // dbOpen() приймає шлях до файлу бази й тому, як і readFile/writeFile
        // вище, проходить через Sandbox.CheckPath — без цього NX_SANDBOX=1
        // не заважав би dbOpen("../outside/escaped_db") відкрити файл поза
        // робочою директорією.
        _nativeFunctions["dbOpen"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            return NyxilumDbLib.Open(path);
        };
        _nativeFunctions["dbClose"] = args => { ((NyxilumDbLib)args[0]).Dispose(); return null; };
        _nativeFunctions["dbSet"] = args => {
            ((NyxilumDbLib)args[0]).Set(args[1]?.ToString() ?? "", System.Text.Encoding.UTF8.GetBytes(args[2]?.ToString() ?? ""));
            return null;
        };
        _nativeFunctions["dbGet"] = args => {
            var bytes = ((NyxilumDbLib)args[0]).Get(args[1]?.ToString() ?? "");
            return bytes == null ? null : System.Text.Encoding.UTF8.GetString(bytes);
        };
        _nativeFunctions["dbHas"] = args => ((NyxilumDbLib)args[0]).ContainsKey(args[1]?.ToString() ?? "");
        _nativeFunctions["dbDelete"] = args => ((NyxilumDbLib)args[0]).Delete(args[1]?.ToString() ?? "");
        _nativeFunctions["dbKeys"] = args => {
            var prefix = args.Length > 1 ? args[1]?.ToString() : null;
            return ((NyxilumDbLib)args[0]).Keys(prefix).Select(k => (object)k).ToList();
        };
        _nativeFunctions["dbCount"] = args => (double)((NyxilumDbLib)args[0]).Count;
        _nativeFunctions["dbCheckpoint"] = args => { ((NyxilumDbLib)args[0]).Checkpoint(); return null; };
        _nativeFunctions["mapSet"] = args => {
            var map = (NxMap)args[0];
            map.Entries[args[1]] = args[2];
            return null;
        };
        _nativeFunctions["mapGet"] = args => {
            var map = (NxMap)args[0];
            return map.Entries.TryGetValue(args[1], out var v) ? v : null;
        };
        _nativeFunctions["mapHas"] = args => {
            var map = (NxMap)args[0];
            return map.Entries.ContainsKey(args[1]);
        };
        _nativeFunctions["mapRemove"] = args => {
            var map = (NxMap)args[0];
            return map.Entries.Remove(args[1]);
        };
        _nativeFunctions["mapKeys"] = args => {
            var map = (NxMap)args[0];
            return map.Entries.Keys.ToList();
        };
        _nativeFunctions["mapValues"] = args => {
            var map = (NxMap)args[0];
            return map.Entries.Values.ToList();
        };

        // Функції вищого порядку над масивами (потребують функцію-значення з Фази 4)
        _nativeFunctions["sort"] = args => {
            var list = new List<object>((List<object>)args[0]);
            // sort(arr) без компаратора раніше падав з незрозумілим "Index was
            // outside the bounds of the array" (args[1] не існувало). Тепер -
            // природний порядок: числа за значенням, решта як рядки (ordinal).
            if (args.Length < 2 || args[1] == null)
            {
                list.Sort((a, b) =>
                    a is double or int or long && b is double or int or long
                        ? Convert.ToDouble(a).CompareTo(Convert.ToDouble(b))
                        : string.CompareOrdinal(a?.ToString(), b?.ToString()));
                return list;
            }
            var funcRef = (NxFunctionRef)args[1];
            var vm = Current!;
            list.Sort((a, b) => Math.Sign(Convert.ToDouble(vm.InvokeFunctionValue(funcRef, new object[] { a, b }))));
            return list;
        };
        _nativeFunctions["mapArr"] = args => {
            var list = (List<object>)args[0];
            var funcRef = (NxFunctionRef)args[1];
            var vm = Current!;
            var result = new List<object>();
            foreach (var item in list) result.Add(vm.InvokeFunctionValue(funcRef, new object[] { item })!);
            return result;
        };
        _nativeFunctions["filter"] = args => {
            var list = (List<object>)args[0];
            var funcRef = (NxFunctionRef)args[1];
            var vm = Current!;
            var result = new List<object>();
            foreach (var item in list)
                if (Convert.ToBoolean(vm.InvokeFunctionValue(funcRef, new object[] { item })))
                    result.Add(item);
            return result;
        };
        _nativeFunctions["reduce"] = args => {
            var list = (List<object>)args[0];
            var funcRef = (NxFunctionRef)args[1];
            object acc = args[2];
            var vm = Current!;
            foreach (var item in list)
                acc = vm.InvokeFunctionValue(funcRef, new object[] { acc, item })!;
            return acc;
        };

        // Виклик функції-значення з масивом аргументів (аналог "apply") -
        // потрібно, коли кількість аргументів невідома на етапі компіляції
        // (напр. узагальнена передача виклику до нативної функції).
        _nativeFunctions["callWithArgs"] = args => {
            var funcRef = (NxFunctionRef)args[0];
            var argList = (List<object>)args[1];
            return Current!.InvokeFunctionValue(funcRef, argList.ToArray());
        };

        // JSON
        _nativeFunctions["toJson"] = args => NxJson.Serialize(args[0]);
        _nativeFunctions["fromJson"] = args => NxJson.Deserialize(args[0]?.ToString() ?? "");

        // Strings & length
        _nativeFunctions["len"] = args => {
            if (args[0] is List<object> arr) return (double)arr.Count;
            if (args[0] is string s) return (double)s.Length;
            if (args[0] is Dictionary<string, object> d) return (double)d.Count;
            if (args[0] is NxMap m) return (double)m.Entries.Count;
            return 0.0;
        };
        _nativeFunctions["substring"] = args => {
            string s = args[0]?.ToString() ?? "";
            int start = TruncToInt(args[1]);
            int len = args.Length > 2 ? TruncToInt(args[2]) : s.Length - start;
            if (start < 0) start = 0;
            if (len < 0) len = s.Length - start;
            if (start + len > s.Length) len = s.Length - start;
            return s.Substring(start, len);
        };
        _nativeFunctions["replace"] = args => (args[0]?.ToString() ?? "").Replace(args[1]?.ToString() ?? "", args[2]?.ToString() ?? "");
        _nativeFunctions["toUpper"] = args => (args[0]?.ToString() ?? "").ToUpper();
        _nativeFunctions["toLower"] = args => (args[0]?.ToString() ?? "").ToLower();
        // contains(масив, x) — пошук елемента за тією ж рівністю, що й indexOf/==;
        // contains(рядок, підрядок) — пошук підрядка.
        _nativeFunctions["contains"] = args => args[0] is List<object> list
            ? list.Any(x => ValuesEqual(x, args[1]))
            : (args[0]?.ToString() ?? "").Contains(args[1]?.ToString() ?? "");
        _nativeFunctions["startsWith"] = args => (args[0]?.ToString() ?? "").StartsWith(args[1]?.ToString() ?? "");
        _nativeFunctions["endsWith"] = args => (args[0]?.ToString() ?? "").EndsWith(args[1]?.ToString() ?? "");
        _nativeFunctions["trim"] = args => (args[0]?.ToString() ?? "").Trim();
        // len(s) рахує UTF-16 code units (.NET string.Length), НЕ байти -
        // для кирилиці/емодзі це майже вдвічі менше за реальний розмір,
        // яким рядок ляже на диск (усе зберігається як UTF-8, напр.
        // dbSet). Ліміт розміру на кшталт "len(text) > MAX_BYTES" тому
        // системно пропускав удвічі більше кирилиці, ніж малось на увазі
        // (живий приклад: nyxilum-paste приймав 400КБ кирилиці при
        // заявленому ліміті 200КБ). utf8ByteCount(s) дає реальний розмір.
        _nativeFunctions["utf8ByteCount"] = args => (double)Encoding.UTF8.GetByteCount(args[0]?.ToString() ?? "");
        _nativeFunctions["repeat"] = args => string.Concat(Enumerable.Repeat(args[0]?.ToString() ?? "", TruncToInt(args[1])));
        _nativeFunctions["indexOf"] = args => {
            if (args[0] is List<object> arr) return (double)arr.FindIndex(item => ValuesEqual(item, args[1]));
            return (double)(args[0]?.ToString() ?? "").IndexOf(args[1]?.ToString() ?? "");
        };
        _nativeFunctions["reverse"] = args => {
            if (args[0] is List<object> arr) { var copy = new List<object>(arr); copy.Reverse(); return copy; }
            var chars = (args[0]?.ToString() ?? "").ToCharArray();
            Array.Reverse(chars);
            return new string(chars);
        };
        _nativeFunctions["split"] = args => {
            string s = args[0]?.ToString() ?? "";
            string sep = args[1]?.ToString() ?? "";
            var parts = s.Split(new[] { sep }, StringSplitOptions.None);
            return parts.Select(p => (object)p).ToList();
        };
        _nativeFunctions["join"] = args => {
            var list = (List<object>)args[0];
            string sep = args[1]?.ToString() ?? "";
            return string.Join(sep, list.Select(FormatValue));
        };

        // Arrays
        _nativeFunctions["append"] = args => {
            var list = (List<object>)args[0];
            list.Add(args[1]);
            return null;
        };
        _nativeFunctions["pop"] = args => {
            var list = (List<object>)args[0];
            if (list.Count == 0) return null;
            var val = list[list.Count - 1];
            list.RemoveAt(list.Count - 1);
            return val;
        };
        _nativeFunctions["removeAt"] = args => {
            var list = (List<object>)args[0];
            int idx = TruncToInt(args[1]);
            list.RemoveAt(idx);
            return null;
        };
        _nativeFunctions["insert"] = args => {
            var list = (List<object>)args[0];
            int idx = TruncToInt(args[1]);
            list.Insert(idx, args[2]);
            return null;
        };
        _nativeFunctions["clear"] = args => {
            var list = (List<object>)args[0];
            list.Clear();
            return null;
        };
        _nativeFunctions["slice"] = args => {
            var list = (List<object>)args[0];
            int start = Math.Clamp(TruncToInt(args[1]), 0, list.Count);
            int end = args.Length > 2 ? Math.Clamp(TruncToInt(args[2]), start, list.Count) : list.Count;
            return list.GetRange(start, end - start);
        };
        _nativeFunctions["unique"] = args => {
            var list = (List<object>)args[0];
            var result = new List<object>();
            foreach (var item in list) if (!result.Any(x => ValuesEqual(x, item))) result.Add(item);
            return result;
        };

        // File I/O — усі шляхи проходять через Sandbox.CheckPath: за
        // замовчуванням це no-op, але під NX_SANDBOX=1 (напр. NyxilumMcp,
        // що виконує потенційно згенерований ШІ код) обмежує доступ
        // поточною робочою директорією.
        _nativeFunctions["readFile"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            return File.ReadAllText(path);
        };
        _nativeFunctions["writeFile"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            File.WriteAllText(path, args[1]?.ToString() ?? "", SafeUtf8);
            return true;
        };
        _nativeFunctions["appendFile"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            File.AppendAllText(path, args[1]?.ToString() ?? "", SafeUtf8);
            return true;
        };
        _nativeFunctions["fileExists"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            return File.Exists(path);
        };
        _nativeFunctions["readLines"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            return File.ReadAllLines(path).Select(l => (object)l).ToList();
        };
        // Двійкові файли (Етап 3, крок 3.8): байти - масив чисел 0..255, як у tcpSend і lib/bytes.nx.
        // Тексти помилок - свої й однакові в усіх реалізаціях (nxhost/fs.c, nxhost-nx/fs.nx).
        _nativeFunctions["readFileBytes"] = args => {
            var path = args.Length > 0 ? args[0]?.ToString() ?? "" : "";
            if (path.Length == 0) throw new Exception("readFileBytes: файл не знайдено ('')");
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            if (!File.Exists(path)) throw new Exception($"readFileBytes: файл не знайдено ('{path}')");
            byte[] data;
            try {
                // до кінця потоку (а не fs.Length: у /proc і пристроїв довжина 0), не більше 256 МБ
                using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite);
                using var ms = new MemoryStream();
                var chunk = new byte[65536];
                while (true) {
                    int r = fs.Read(chunk, 0, chunk.Length);
                    if (r <= 0) break;
                    if (ms.Length + r > BinaryFileMax) throw new Exception("readFileBytes: файл більший за 256 МБ");
                    ms.Write(chunk, 0, r);
                }
                data = ms.ToArray();
            } catch (Exception e) when (e is IOException || e is UnauthorizedAccessException) {
                throw new Exception($"readFileBytes: не вдалося прочитати ('{path}')");
            }
            var list = new List<object>(data.Length);
            foreach (var b in data) list.Add((double)b);
            return list;
        };
        _nativeFunctions["writeFileBytes"] = args => WriteBytes(args, "writeFileBytes", FileMode.Create);
        _nativeFunctions["appendFileBytes"] = args => WriteBytes(args, "appendFileBytes", FileMode.Append);
        // Без цих п'яти видалення/теки не було ЖОДНОГО способу прибрати чи
        // переглянути файли з .nx-коду (лише читати/писати/дізнатись, чи є
        // файл) - лаунчеру, наприклад, треба вміти видалити мод чи цілу
        // теку збірки при видаленні, і перелічити вміст теки mods/.
        _nativeFunctions["deleteFile"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            if (!File.Exists(path)) return false;
            File.Delete(path);
            return true;
        };
        _nativeFunctions["makeDir"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            Directory.CreateDirectory(path); // як mkdir -p - не падає, якщо вже існує чи батьківських тек нема
            return true;
        };
        _nativeFunctions["dirExists"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            return Directory.Exists(path);
        };
        _nativeFunctions["deleteDir"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            if (!Directory.Exists(path)) return false;
            Directory.Delete(path, recursive: true);
            return true;
        };
        // movePath(звідки, куди) - перейменувати/перемістити файл або теку
        // (IDE: "Перейменувати" в Провіднику). Не перезаписує: якщо "куди"
        // вже є - помилка. copyFile(звідки, куди) - копія файла (байти як є).
        _nativeFunctions["movePath"] = args => {
            var from = args[0]?.ToString() ?? "";
            var to = args[1]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(from);
            NyxilumLang.Runtime.Sandbox.CheckPath(to);
            if (File.Exists(to) || Directory.Exists(to)) throw new Exception($"movePath: '{to}' вже існує");
            if (Directory.Exists(from)) Directory.Move(from, to);
            else if (File.Exists(from)) File.Move(from, to);
            else throw new Exception($"movePath: '{from}' не існує");
            return true;
        };
        _nativeFunctions["copyFile"] = args => {
            var from = args[0]?.ToString() ?? "";
            var to = args[1]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(from);
            NyxilumLang.Runtime.Sandbox.CheckPath(to);
            File.Copy(from, to, overwrite: false);
            return true;
        };
        _nativeFunctions["listDir"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            return Directory.GetFileSystemEntries(path).Select(p => (object)Path.GetFileName(p)).ToList();
        };
        // fileModified(шлях) - час останньої зміни файла (мс від 1970, UTC),
        // -1 - файла нема. IDE так помічає, що файл змінили ззовні
        // (термінал, git, anylint --fix) і перечитує відкритий редактор.
        _nativeFunctions["fileModified"] = args => {
            var path = args[0]?.ToString() ?? "";
            NyxilumLang.Runtime.Sandbox.CheckPath(path);
            if (!File.Exists(path)) return -1.0;
            return (double)new DateTimeOffset(File.GetLastWriteTimeUtc(path)).ToUnixTimeMilliseconds();
        };
        _nativeFunctions["printNoNewLine"] = args => {
            Console.Write(args[0]);
            return null;
        };

        // System / Time
        _nativeFunctions["now"] = args => DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss");
        _nativeFunctions["today"] = args => DateTime.Now.ToString("yyyy-MM-dd");
        // (double), а не long: усі числа мови - double. Раніше timestamp()
        // повертав C#-long - typeOf давав "Int64", а toJson писав його
        // РЯДКОМ ("1790766696"), тож час, збережений у JSON і прочитаний
        // назад, ставав рядком, і "t + 3600" склеював рядки (знайдено в
        // лічильниках бота Маяк, 30.09.2026).
        _nativeFunctions["timestamp"] = args => (double)DateTimeOffset.UtcNow.ToUnixTimeSeconds();
        // now()/today() віддавали лише два фіксовані формати - жодного способу
        // ані відформатувати timestamp() у власний вигляд (напр. "dd.MM HH:mm"),
        // ані розпарсити рядок дати назад у число. formatDate/parseDate
        // закривають обидва напрямки через .NET custom date format strings.
        _nativeFunctions["formatDate"] = args => {
            long ts = (long)PopNumVal(args[0]);
            string format = args.Length > 1 && args[1] != null ? args[1].ToString()! : "yyyy-MM-dd HH:mm:ss";
            try
            {
                return DateTimeOffset.FromUnixTimeSeconds(ts).LocalDateTime.ToString(format);
            }
            catch (FormatException ex)
            {
                throw new Exception($"formatDate: неправильний формат \"{format}\": {ex.Message}");
            }
        };
        _nativeFunctions["parseDate"] = args => {
            string s = args[0]?.ToString() ?? "";
            string format = args[1]?.ToString() ?? "";
            if (!DateTime.TryParseExact(s, format, System.Globalization.CultureInfo.InvariantCulture,
                    System.Globalization.DateTimeStyles.None, out var parsed))
            {
                throw new Exception($"parseDate: не вдалось розпарсити \"{s}\" за форматом \"{format}\"");
            }
            return (double)new DateTimeOffset(parsed, TimeZoneInfo.Local.GetUtcOffset(parsed)).ToUnixTimeSeconds();
        };
        _nativeFunctions["sleep"] = args => {
            System.Threading.Thread.Sleep(Convert.ToInt32(args[0]));
            return null;
        };

        // Раніше єдиний спосіб завершити процес з певним кодом — необроблений
        // throw (завжди код 1). Для CI/скриптів, яким треба саме "код 0 при
        // успіху, код 2 при провалених перевірках" тощо, exit(n) дає це напряму,
        // без штучного throw. Environment.Exit не повертається — рядок після
        // виклику exit() у .nx-скрипті просто ніколи не виконається.
        _nativeFunctions["exit"] = args => {
            Environment.Exit(TruncToInt(args[0]));
            return null;
        };

        // GUI (Windows Forms — недоступно поза Windows, тому весь блок
        // під #if WINDOWS; на Linux/Mac ці функції просто не реєструються,
        // а не падають на кожному запуску незалежно від того, чи скрипт
        // взагалі їх використовує).
#if WINDOWS
        _nativeFunctions["guiWindow"] = args => {
            NyxilumLang.Runtime.Sandbox.CheckGui();
            var form = new Form {
                Text = args[0].ToString(),
                Width = Convert.ToInt32(args[1]),
                Height = Convert.ToInt32(args[2]),
                StartPosition = FormStartPosition.CenterScreen
            };
            return form;
        };
        _nativeFunctions["guiButton"] = args => {
            var btn = new Button {
                Text = args[0].ToString(),
                Left = Convert.ToInt32(args[1]),
                Top = Convert.ToInt32(args[2]),
                Width = Convert.ToInt32(args[3]),
                Height = Convert.ToInt32(args[4])
            };
            return btn;
        };
        _nativeFunctions["guiLabel"] = args => {
            var label = new Label {
                Text = args[0].ToString(),
                Left = Convert.ToInt32(args[1]),
                Top = Convert.ToInt32(args[2]),
                Width = Convert.ToInt32(args[3]),
                Height = Convert.ToInt32(args[4]),
                Font = new Font("Arial", 12)
            };
            return label;
        };
        _nativeFunctions["guiTextBox"] = args => {
            var tb = new TextBox {
                Left = Convert.ToInt32(args[0]),
                Top = Convert.ToInt32(args[1]),
                Width = Convert.ToInt32(args[2]),
                Height = Convert.ToInt32(args[3]),
                Font = new Font("Arial", 14),
                ReadOnly = true,
                TextAlign = HorizontalAlignment.Right
            };
            return tb;
        };
        _nativeFunctions["guiAdd"] = args => {
            var parent = (Control)args[0];
            var child = (Control)args[1];
            GuiThreadGuard.Ensure(parent);
            parent.Controls.Add(child);
            return null;
        };
        _nativeFunctions["guiSetText"] = args => {
            var control = (Control)args[0];
            GuiThreadGuard.Ensure(control);
            control.Text = args[1]?.ToString() ?? "";
            return null;
        };
        _nativeFunctions["guiGetText"] = args => {
            var control = (Control)args[0];
            GuiThreadGuard.Ensure(control);
            return control.Text;
        };
        _nativeFunctions["guiOnAction"] = args => {
            // Другий аргумент — функція-ЗНАЧЕННЯ (як cmp у sort(arr,cmp)),
            // не рядок з іменем. Раніше клік просто нічого не робив —
            // обробник підписувався, але його тіло було порожнім, бо не
            // мав доступу до VM, щоб реально викликати NyxilumLang-функцію.
            var control = (Control)args[0];
            var funcRef = (NxFunctionRef)args[1];
            var vm = Current!;
            GuiThreadGuard.Ensure(control);

            if (control is Button btn) {
                btn.Click += (s, e) => vm.InvokeFunctionValue(funcRef, Array.Empty<object>());
            }
            return null;
        };
        _nativeFunctions["guiShow"] = args => {
            var form = (Form)args[0];
            GuiThreadGuard.Ensure(form);
            Application.Run(form);
            return null;
        };
#endif

        // Runtime Registration (Auto-load if available)
        NyxilumLang.Runtime.Modules.HttpModule.Register(_nativeFunctions);
        NyxilumLang.Runtime.Modules.OsModule.Register(_nativeFunctions);
        NyxilumLang.Runtime.Modules.RegexModule.Register(_nativeFunctions);
        NyxilumLang.Runtime.Modules.WebSocketModule.Register(_nativeFunctions);
        NyxilumLang.Runtime.Modules.ConcurrencyModule.Register(_nativeFunctions);
        // System.Diagnostics.Process не залежить від Windows Forms - працює
        // однаково на всіх платформах, тому поза #if WINDOWS (на відміну
        // від guiWindow/GraphicsModule нижче).
        NyxilumLang.Runtime.Modules.ProcessModule.Register(_nativeFunctions);
        NyxilumLang.Runtime.Modules.PtyModule.Register(_nativeFunctions);
        NyxilumLang.Runtime.Modules.ArchiveModule.Register(_nativeFunctions);
        NyxilumLang.Runtime.Modules.NotificationModule.Register(_nativeFunctions);
        NyxilumLang.Runtime.Modules.TcpModule.Register(_nativeFunctions);
#if WINDOWS
        NyxilumLang.Runtime.Modules.GraphicsModule.Register(_nativeFunctions);
#else
        // Linux/Mac: guiWindow/guiButton/... (той самий набір імен, що й
        // Windows Forms-версія вище) - тут поверх власного X11-протоколу
        // (Runtime/X11/), портованого з сестринського проєкту rawgui
        // (github.com/Faneraiy14/rawgui, уже перевірений на реальному
        // X-сервері). 2D/3D-канвас (createCanvas тощо, GraphicsModule) поки
        // лишається лише для Windows - GUI-вікна для лаунчера важливіші.
        NyxilumLang.Runtime.X11.X11Gui.Register(_nativeFunctions);
#endif
        // surface* - вікно-полотно для ОБОХ платформ (Runtime/Canvas/):
        // однакові пікселі на Linux і Windows, події миші/клавіатури.
        NyxilumLang.Runtime.Canvas.SurfaceModule.Register(_nativeFunctions);
    }

    // Готові однолітерні рядки для s[i] (ASCII + кирилиця) - без алокації.
    private static readonly string[] CharStrings = Enumerable.Range(0, 0x500).Select(c => ((char)c).ToString()).ToArray();

    private static double PopNumVal(object val) => Convert.ToDouble(val);

    // Convert.ToInt32() округлює до найближчого ЦІЛОГО за банківським правилом
    // (round half to even): 5.9->6, 5.5->6, АЛЕ 4.5->4, 2.5->2. Для toInt(),
    // індексів масиву, довжин substring тощо очікується звичайне ВІДКИДАННЯ
    // дробової частини (як (int) у C/C#, parseInt у JS): 5.9->5, -5.9->-5.
    // Різниця непомітна на цілих числах і виринає лише на дробових аргументах.
    private static int TruncToInt(object val) => (int)Convert.ToDouble(val);

    private readonly List<(int Offset, int Line)> _lineMap;
    private readonly List<string> _files;
    private readonly List<(int Offset, int File)> _fileMap;
    private readonly HashSet<string> _externNames = new(StringComparer.Ordinal);

    // Вбудована функція за іменем для посилання-значення (var f = sqrt).
    private Func<object[], object?> NativeByName(string name)
    {
        if (_nativeFunctions.TryGetValue(name, out var fn)) return fn;
        throw new Exception(_externNames.Contains(name)
            ? $"extern-функцію '{name}' дає програма-господар (nyxvm), у nx її нема"
            : $"Функція '{name}' недоступна на цій платформі");
    }

    public VirtualMachine(Bytecode bytecode, IReadOnlyDictionary<string, object>? initialGlobals = null)
    {
        _code = bytecode.ToArray();
        _constants = bytecode.Constants;
        _functionAddresses = bytecode.FunctionAddresses;
        _lineMap = bytecode.LineMap;
        _files = bytecode.Files;
        _fileMap = bytecode.FileMap;
        _varDecls = bytecode.VarDecls;
        foreach (var (n, _) in bytecode.Externs) _externNames.Add(n);
        _debug = Environment.GetEnvironmentVariable("NX_DEBUG") == "1";
        if (_debug) foreach (var (off, _) in _lineMap) _lineStarts.Add(off);
        InitGlobals(initialGlobals);
    }

    // Використовується spawn() (ConcurrencyModule.cs): нова VM для окремого
    // потоку-воркера з ТИМ САМИМ байткодом, що й у "template" (_code/
    // _constants/_functionAddresses/_lineMap — усі readonly й незмінні
    // після компіляції, тому безпечно спільні між потоками), але повністю
    // окремим виконуваним станом (стек/фрейми/глобальні) — жодного
    // спільного мутабельного стану з батьківською VM чи іншими воркерами.
    internal VirtualMachine(VirtualMachine template, IReadOnlyDictionary<string, object>? initialGlobals)
    {
        _code = template._code;
        _constants = template._constants;
        _functionAddresses = template._functionAddresses;
        _lineMap = template._lineMap;
        _files = template._files;
        _fileMap = template._fileMap;
        _externNames = template._externNames;
        InitGlobals(initialGlobals);
    }

    // Дозволяє нативним функціям (sort/mapArr/filter/reduce тощо) знайти
    // поточну VM і викликати NyxilumLang-функцію-значення як колбек.
    // [ThreadStatic]: з появою spawn() (ConcurrencyModule.cs) кілька VM
    // виконуються одночасно на різних потоках — звичайний static тут
    // означав би, що воркер на мить перезаписує Current головного потоку
    // (чи навпаки), і колбек виконується не в тій VM. Кожен потік бачить
    // власне значення.
    [ThreadStatic]
    public static VirtualMachine? Current;

    // Останній запис у _lineMap з Offset <= заданого ip. _lineMap
    // відсортована за зростанням Offset (компілюється послідовно), тому
    // проходимо з кінця й беремо перший підходящий — просте О(n), для
    // помилки виконання (не гарячий шлях) цього достатньо.
    private int LineAt(int ip)
    {
        for (int i = _lineMap.Count - 1; i >= 0; i--)
        {
            if (_lineMap[i].Offset <= ip) return _lineMap[i].Line;
        }
        return -1;
    }

    private int CurrentLine() => LineAt(_ip);

    // Фаза E9: "vec.nx: " для коду з імпортованого модуля, "" - для
    // вхідного файлу (повідомлення однофайлових програм не змінились).
    private string FilePrefix(int ip)
    {
        int file = 0;
        for (int i = _fileMap.Count - 1; i >= 0; i--)
            if (_fileMap[i].Offset <= ip) { file = _fileMap[i].File; break; }
        return file > 0 && file < _files.Count ? _files[file] + ": " : "";
    }

    // Функція, чиє тіло містить заданий ip — та з _functionAddresses з
    // НАЙБІЛЬШОЮ адресою, що все ще <= ip (компілятор кладе тіла функцій
    // послідовно одне за одним, тож "останній старт перед ip" і є
    // функцією, всередині якої ми зараз). null-адреса (ip до першої
    // функції, тобто код верхнього рівня файлу) — не помилка, а
    // "<основний код>".
    // ---------- налагоджувач (NX_DEBUG=1, для покрокового запуску в Nx IDE) ----------
    //
    // Перед першим байтом кожного нового рядка джерела (LineMap) VM вирішує,
    // чи зупинитись: крок (s), крок без заходу у функції (n), вийти з функції
    // (o), до точки зупинки (c). Зупинка - один рядок JSON у stderr з
    // префіксом \u0001NXDBG (IDE відрізняє його від звичайного виводу), далі
    // VM читає команду зі stdin. На старті - рукостискання: IDE надсилає
    // точки зупинки ("b 3,7") і перший режим. stdin у паузі належить
    // налагоджувачу, поза паузою - програмі (readLine) - IDE не змішує їх.
    // Номери рядків - без назви файлу: точно для програм з одного файла.
    private readonly List<(int Offset, int Slot, string Name)> _varDecls = new();
    private readonly bool _debug;
    private readonly HashSet<int> _lineStarts = new();
    private readonly HashSet<int> _breakpoints = new();
    private string _dbgMode = "step";
    private int _dbgDepth;

    private void DebugHandshake()
    {
        Console.Error.WriteLine("\u0001NXDBG {\"event\":\"ready\"}");
        Console.Error.Flush();
        DebugReadCommand();
    }

    private void DebugHook()
    {
        int depth = _callStack.Count;
        // код верхнього рівня (ініціалізація глобальних, службові слоти VM) -
        // не для покрокового перегляду: зупинки лише всередині функцій
        if (depth == 0) return;
        int line = LineAt(_ip);
        bool pause = _dbgMode switch
        {
            "step" => true,
            "next" => depth <= _dbgDepth,
            "out" => depth < _dbgDepth,
            _ => _breakpoints.Contains(line)
        };
        if (!pause) return;
        var ev = new Dictionary<string, object?>
        {
            ["event"] = "paused",
            ["line"] = line,
            ["func"] = FunctionNameAt(_ip),
            ["depth"] = depth,
            ["locals"] = DebugLocals(),
            ["globals"] = DebugGlobals()
        };
        Console.Out.Flush();
        Console.Error.WriteLine("\u0001NXDBG " + System.Text.Json.JsonSerializer.Serialize(ev));
        Console.Error.Flush();
        DebugReadCommand();
    }

    private void DebugReadCommand()
    {
        while (true)
        {
            var cmd = Console.In.ReadLine();
            if (cmd == null) { _dbgMode = "off"; return; }
            cmd = cmd.Trim();
            if (cmd.StartsWith("b"))
            {
                _breakpoints.Clear();
                foreach (var part in cmd.Substring(1).Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
                    if (int.TryParse(part, out var ln)) _breakpoints.Add(ln);
                continue;
            }
            switch (cmd)
            {
                case "s": _dbgMode = "step"; return;
                case "n": _dbgMode = "next"; _dbgDepth = _callStack.Count; return;
                case "o": _dbgMode = "out"; _dbgDepth = _callStack.Count; return;
                case "c": _dbgMode = "cont"; return;
                case "q": Environment.Exit(0); return;
            }
        }
    }

    private static string DebugType(object? v) => v switch
    {
        null => "null",
        double or int or long => "число",
        string => "текст",
        bool => "так/ні",
        List<object> => "масив",
        NxMap => "мапа",
        Dictionary<string, object> => "структура",
        NxFunctionRef => "функція",
        _ => v.GetType().Name
    };

    private static string DebugShort(object? v)
    {
        var s = v is string str ? "\"" + str + "\"" : (v == null ? "null" : FormatValue(v));
        return s.Length > 120 ? s.Substring(0, 117) + "..." : s;
    }

    private List<object> DebugLocals()
    {
        int start = 0, end = int.MaxValue;
        foreach (var (_, addr) in _functionAddresses)
        {
            if (addr <= _ip && addr > start) start = addr;
        }
        foreach (var (_, addr) in _functionAddresses)
        {
            if (addr > start && addr < end) end = addr;
        }
        var names = new Dictionary<int, string>();
        foreach (var (off, slot, name) in _varDecls)
            if (off >= start && off < end && off <= _ip) names[slot] = name;
        var list = new List<object>();
        foreach (var (slot, value) in _currentFrame.Entries())
            if (names.TryGetValue(slot, out var n)) list.Add(new[] { n, DebugShort(value), DebugType(value) });
        return list;
    }

    private List<object> DebugGlobals()
    {
        var list = new List<object>();
        foreach (var kv in _globals)
            if (kv.Value.IsSet && kv.Value.Value is not NxFunctionRef)
                list.Add(new[] { kv.Key, DebugShort(kv.Value.Value), DebugType(kv.Value.Value) });
        return list;
    }

    private string FunctionNameAt(int ip)
    {
        // перша інструкція (JUMP) перестрибує тіла всіх функцій: усе після її цілі - основний код
        if (_code.Length >= 5 && _code[0] == (byte)OpCode.JUMP && ip >= BitConverter.ToInt32(_code, 1)) return "<основний код>";
        string? best = null;
        int bestAddr = -1;
        foreach (var (name, addr) in _functionAddresses)
        {
            if (addr <= ip && addr > bestAddr)
            {
                bestAddr = addr;
                best = name;
            }
        }
        return best ?? "<основний код>";
    }

    // Traceback у стилі Python: найглибший виклик (де стались помилка)
    // — останній рядок. _callStack зберігає адреси ПОВЕРНЕННЯ (позиція
    // одразу після CALL) — вони лежать усередині функції-ВИКЛИКАЧА, тому
    // FunctionNameAt/LineAt на кожному записі дають "хто й де викликав
    // наступний рівень вкладеності". Порожній рядок, якщо виклик один
    // (немає сенсу показувати traceback з одного кадру — досить "рядок N:").
    private string BuildTraceback()
    {
        if (_callStack.Count == 0) return "";

        var frames = new List<(string Name, int Line, string File)> { (FunctionNameAt(_ip), LineAt(_ip), FilePrefix(_ip)) };
        foreach (var returnIp in _callStack)
            frames.Add((FunctionNameAt(returnIp), LineAt(returnIp), FilePrefix(returnIp)));

        // Line == -1 — синтетичний маркер глибини (RunFunction/
        // InvokeFunctionValue штовхають поточний _ip у _callStack ПЕРЕД
        // переходом у функцію; для щойно створеної VM воркера це _ip=0,
        // до будь-якого реального рядка) — не справжній сайт виклику.
        frames.RemoveAll(f => f.Line <= 0);

        // Дедублікація суміжних однакових кадрів: авто-виклик main() з
        // синтетичного коду верхнього рівня (компілятор сам додає CALL
        // main наприкінці, якщо скрипт — самі функції без top-level коду)
        // не має власної адреси-межі "де закінчується main і починається
        // верхній рівень" — FunctionNameAt тоді приписує обидва тому самому
        // "main", і без дедублікації кадр показувався б двічі поспіль.
        var deduped = new List<(string Name, int Line, string File)>();
        foreach (var f in frames)
            if (deduped.Count == 0 || deduped[^1] != f) deduped.Add(f);
        frames = deduped;

        if (frames.Count <= 1) return "";

        var sb = new System.Text.StringBuilder("Traceback (найглибший виклик — останній):\n");
        for (int i = frames.Count - 1; i >= 0; i--)
            sb.Append($"  {frames[i].File}рядок {frames[i].Line}, у {frames[i].Name}{(frames[i].Name[0] == '<' ? "" : "()")}\n");
        return sb.ToString();
    }

    public void Run()
    {
        Current = this;
        _currentFrame[0] = this; // Store VM in globals for callbacks if needed
        _currentFrame[1] = _nativeFunctions; // Allow access to native functions if needed

        if (_debug) DebugHandshake();
        while (_ip < _code.Length)
        {
            try
            {
                if (_debug && _lineStarts.Contains(_ip)) DebugHook();
                if (!Step()) return;
            }
            // _handlers.Count == 0 тут означає "жоден NyxilumLang try/catch це
            // не зловить" — той самий виняток однаково вилетить з Run()
            // необробленим, тож маємо єдиний шанс додати номер рядка й
            // traceback, перш ніж повідомлення дійде до Nx.cs як "Runtime
            // Error". Traceback НЕ додається до значення try/catch зловленої
            // помилки (див. UnwindToHandler нижче) — лише сюди, до того, що
            // реально впаде необробленим і покажеться користувачу.
            catch (Exception ex) when (_handlers.Count == 0)
            {
                if (ex is NxFormattedException) throw;
                int line = CurrentLine();
                string prefix = line > 0 ? $"{FilePrefix(_ip)}рядок {line}: " : "";
                throw new NxFormattedException(BuildTraceback() + prefix + ex.Message, ex);
            }
        }
    }

    // Виконує рекурсивний виклик NyxilumLang-функції-значення (з нативної
    // функції, напр. sort/mapArr/filter/reduce) і повертає її результат.
    // Використовує ту саму Step()-логіку, що й основний цикл Run(), просто
    // зупиняється, щойно стек викликів повертається до глибини, з якої
    // почався цей вкладений виклик (тобто після RETURN колбека).
    public object? InvokeFunctionValue(NxFunctionRef funcRef, object[] args)
    {
        if (funcRef.NativeName != null)
        {
            return NativeByName(funcRef.NativeName)(args);
        }

        int savedIp = _ip;
        int targetCallDepth = _callStack.Count;

        _callStack.Push(_ip);
        _frameStack.Push(_currentFrame);
        _currentFrame = new Frame();
        if (funcRef.Captured != null)
            foreach (var kv in funcRef.Captured) _currentFrame[kv.Key] = kv.Value;
        foreach (var a in args) _stack.Push(a);
        _ip = funcRef.Address;

        _invokeDepth++;
        int savedFloor = _handlerFloor;
        _handlerFloor = _handlers.Count;
        try
        {
            while (_callStack.Count > targetCallDepth)
            {
                if (!Step()) break;
            }
        }
        catch
        {
            // НЕ finally: фільтри `catch ... when` зовнішнього Step .NET рахує
            // в першому проході, ДО finally - вони б побачили ще внутрішню
            // межу і пропустили помилку. catch + throw відновлює межу раніше.
            _invokeDepth--;
            _handlerFloor = savedFloor;
            throw;
        }
        _invokeDepth--;
        _handlerFloor = savedFloor;

        var result = _stack.Count > 0 ? _stack.Pop() : null;
        _ip = savedIp;
        return result;
    }

    // Використовується spawn() (ConcurrencyModule.cs): на відміну від
    // InvokeFunctionValue (виклик УСЕРЕДИНІ вже запущеного Run() на цьому
    // самому потоці), тут funcRef — ЄДИНА програма для щойно створеної VM
    // на новому потоці, тому сама виставляє Current (thread-local — див.
    // коментар біля поля) і сама обгортає необроблені помилки номером
    // рядка, як це інакше робив би Run().
    //
    // AggressiveOptimization: інакше метод (цикл Step на воркері) JIT-иться
    // спершу без оптимізацій і посеред циклу переходить в оптимізований код
    // через OSR. Десятки воркерів роблять цей перехід одночасно, і .NET з
    // пакетів Ubuntu (системна libunwind) падав "Internal CLR error
    // (0x80131506)" або зависав - ~25% запусків stress_concurrency.nx.
    // Викликається лише spawn(), тож на старт звичайних програм не впливає.
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.AggressiveOptimization)]
    public object? RunFunction(NxFunctionRef funcRef, object[] args)
    {
        Current = this;

        if (funcRef.NativeName != null)
            return NativeByName(funcRef.NativeName)(args);

        int targetCallDepth = _callStack.Count;
        _callStack.Push(_ip);
        _frameStack.Push(_currentFrame);
        _currentFrame = new Frame();
        if (funcRef.Captured != null)
            foreach (var kv in funcRef.Captured) _currentFrame[kv.Key] = kv.Value;
        foreach (var a in args) _stack.Push(a);
        _ip = funcRef.Address;

        while (_callStack.Count > targetCallDepth)
        {
            try
            {
                if (!Step()) break;
            }
            catch (Exception ex) when (_handlers.Count == 0)
            {
                if (ex is NxFormattedException) throw;
                int line = CurrentLine();
                string prefix = line > 0 ? $"{FilePrefix(_ip)}рядок {line}: " : "";
                throw new NxFormattedException(BuildTraceback() + prefix + ex.Message, ex);
            }
        }

        return _stack.Count > 0 ? _stack.Pop() : null;
    }

    // [AggressiveOptimization] прибрано: такі методи не беруться з ReadyToRun і JIT-яться при кожному старті (+~100 мс)
    private bool Step()
    {
            if (_hasSuper != null && _hasSuper[_ip] && TryExecSuper(_super![_ip]!.Value)) return true;

            try
            {
            var op = (OpCode)_code[_ip++];
            switch (op)
            {
                // Часті інструкції - тут, решта - у StepRest: інакше метод
                // з усіма ~70 інструкціями завеликий, і .NET JIT компілює його
                // без оптимізацій (MinOpts) - кожна інструкція в рази повільніша.
                case OpCode.LOAD_CONST: _stack.Push(_constants[ReadArg()]); break;
                case OpCode.LOAD_VAR:
                    {
                        int idx = ReadArg();
                        _stack.Push(_currentFrame.TryGetValue(idx, out var v) ? v : 0);
                    }
                    break;
                case OpCode.STORE_VAR: _currentFrame[ReadArg()] = _stack.Pop(); break;
                case OpCode.GET_GLOBAL:
                    {
                        var cell = CellAt(ReadArg());
                        _stack.Push(cell.IsSet ? cell.Value : 0);
                    }
                    break;
                case OpCode.SET_GLOBAL:
                    {
                        var cell = CellAt(ReadArg());
                        cell.Value = _stack.Pop();
                        cell.IsSet = true;
                    }
                    break;
                case OpCode.ADD:
                    {
                        var b = _stack.Pop();
                        var a = _stack.Pop();
                        if (a is double da && b is double db) _stack.Push(Box(da + db));
                        else if ((a is Dictionary<string, object> || b is Dictionary<string, object>) && StructOp("+", a, b)) { }
                        else if (a is string || b is string) _stack.Push(FormatValue(a) + FormatValue(b));
                        else _stack.Push(Box(Convert.ToDouble(a) + Convert.ToDouble(b)));
                    }
                    break;
                case OpCode.SUB: { var bo = _stack.Pop(); var ao = _stack.Pop(); if (ao is double x && bo is double y) _stack.Push(Box(x - y)); else if ((ao is Dictionary<string, object> || bo is Dictionary<string, object>) && StructOp("-", ao, bo)) { } else { var y2 = PopNumVal(bo); var x2 = PopNumVal(ao); _stack.Push(Box(x2 - y2)); } } break;
                case OpCode.MUL: { var bo = _stack.Pop(); var ao = _stack.Pop(); if (ao is double x && bo is double y) _stack.Push(Box(x * y)); else if ((ao is Dictionary<string, object> || bo is Dictionary<string, object>) && StructOp("*", ao, bo)) { } else { var y2 = PopNumVal(bo); var x2 = PopNumVal(ao); _stack.Push(Box(x2 * y2)); } } break;
                case OpCode.LT: { var bo = _stack.Pop(); var ao = _stack.Pop(); _stack.Push(BoxBool(ao is string sa && bo is string sb ? CompareCodePoints(sa, sb) < 0 : CmpNum(bo, ao, out var na) is var nb && na < nb)); } break;
                case OpCode.LTE: { var bo = _stack.Pop(); var ao = _stack.Pop(); _stack.Push(BoxBool(ao is string sa && bo is string sb ? CompareCodePoints(sa, sb) <= 0 : CmpNum(bo, ao, out var na) is var nb && na <= nb)); } break;
                case OpCode.GT: { var bo = _stack.Pop(); var ao = _stack.Pop(); _stack.Push(BoxBool(ao is string sa && bo is string sb ? CompareCodePoints(sa, sb) > 0 : CmpNum(bo, ao, out var na) is var nb && na > nb)); } break;
                case OpCode.GTE: { var bo = _stack.Pop(); var ao = _stack.Pop(); _stack.Push(BoxBool(ao is string sa && bo is string sb ? CompareCodePoints(sa, sb) >= 0 : CmpNum(bo, ao, out var na) is var nb && na >= nb)); } break;
                case OpCode.EQ: { var b = _stack.Pop(); var a = _stack.Pop(); if ((a is Dictionary<string, object> || b is Dictionary<string, object>) && StructOp("==", a, b)) break; _stack.Push(BoxBool(ValuesEqual(a, b))); } break;
                case OpCode.NEQ: { var b = _stack.Pop(); var a = _stack.Pop(); if ((a is Dictionary<string, object> || b is Dictionary<string, object>) && StructOp("!=", a, b)) break; _stack.Push(BoxBool(!ValuesEqual(a, b))); } break;
                case OpCode.NOT: _stack.Push(BoxBool(!PopBool())); break;
                case OpCode.JUMP_IF_FALSE:
                    {
                        int addr2 = ReadArg();
                        if (!PopBool()) _ip = addr2;
                    }
                    break;
                case OpCode.POP: if (_stack.Count > 0) _stack.Pop(); break;
                case OpCode.JUMP:
                    {
                        int jumpInstrAddr = _ip - 1;
                        int target = ReadArg();
                        // Зворотний перехід (target ще раніше по коду, ніж сам
                        // JUMP) — це саме те, у що компілюються while/for
                        // (Compiler.cs: JUMP на startPos/forStart). Рахуємо
                        // скільки разів пройшли через кожен такий заголовок
                        // циклу і після HotThreshold ітерацій пробуємо
                        // встановити superinstruction-и для нього.
                        if (_jitEnabled && target < jumpInstrAddr)
                        {
                            _backEdgeHits ??= new int[_code.Length];
                            int hits = _backEdgeHits[target];
                            if (hits < HotThreshold)
                            {
                                _backEdgeHits[target] = ++hits;
                                if (hits == HotThreshold) InstallSuperOps(target, jumpInstrAddr);
                            }
                        }
                        _ip = target;
                    }
                    break;
                case OpCode.CALL:
                    {
                        int addr = ReadArg();
                        CheckCallDepth();
                        _callStack.Push(_ip);
                        _frameStack.Push(_currentFrame);
                        _currentFrame = RentFrame();
                        _ip = addr;
                    }
                    break;
                case OpCode.RETURN:
                    if (_callStack.Count > 0)
                    {
                        // Компілятор гарантує, що кожен RETURN кладе власне
                        // значення (див. Compiler.cs), тому стек тут порожнім
                        // бути не має. Якщо все ж порожній — це помилка VM, і
                        // повертати 0 було б тихим приховуванням: раніше саме
                        // так "Stack empty" перетворювалось на значення функції.
                        var returnVal = _stack.Count > 0 ? _stack.Pop() : null;
                        // Якщо return стався всередині try (без TRY_END), приберемо
                        // обробники, що належали фрейму, який зараз завершується —
                        // інакше вони лишились би "висіти" і зловили б чужу помилку.
                        while (_handlers.Count > 0 && _handlers.Peek().CallStackDepth >= _callStack.Count) _handlers.Pop();
                        _ip = _callStack.Pop();
                        var finished = _currentFrame;
                        _currentFrame = _frameStack.Pop();
                        ReturnFrame(finished);
                        _stack.Push(returnVal);
                    }
                    break;
                default: return StepRest(op);
            }
            }
            catch (NxThrowException) when (_handlers.Count <= _handlerFloor)
            {
                // Явний throw без активного обробника — це вже вирішено в THROW
                // (там або UnwindToHandler, або кидається саме цей виняток нагору,
                // тому тут його просто пропускаємо далі, до Nx.cs). Якщо ж він
                // вийшов з колбека вбудованої функції, а тут обробник є, -
                // ловиться нижче, як будь-яка помилка вбудованої функції.
                throw;
            }
            catch (Exception ex) when (_handlers.Count > _handlerFloor)
            {
                // Внутрішня помилка VM (ділення на нуль, вихід за межі масиву,
                // помилка нативної функції тощо) під час активного try —
                // перехоплюємо її так само, як явний throw. Номер рядка тут
                // так само корисний, як і в необробленому Runtime Error —
                // catch(e) у самому NyxilumLang-скрипті теж хоче знати ДЕ.
                int line = CurrentLine();
                string prefix = line > 0 ? $"{FilePrefix(_ip)}рядок {line}: " : "";
                UnwindToHandler(prefix + ex.Message);
            }
        return true;
    }

    // Рідші інструкції (див. коментар у Step). Винятки звідси летять у
    // try/catch самого Step - обробка помилок та сама.
    // [AggressiveOptimization] прибрано: такі методи не беруться з ReadyToRun і JIT-яться при кожному старті (+~100 мс)
    private bool StepRest(OpCode op)
    {
            switch (op)
            {
                case OpCode.LOAD_CONST: _stack.Push(_constants[ReadArg()]); break;
                case OpCode.LOAD_VAR:
                    int idx = ReadArg();
                    _stack.Push(_currentFrame.TryGetValue(idx, out var v) ? v : 0);
                    break;
                case OpCode.STORE_VAR: _currentFrame[ReadArg()] = _stack.Pop(); break;
                case OpCode.GET_GLOBAL:
                    {
                        var cell = CellAt(ReadArg());
                        _stack.Push(cell.IsSet ? cell.Value : 0);
                    }
                    break;
                case OpCode.SET_GLOBAL:
                    {
                        var cell = CellAt(ReadArg());
                        cell.Value = _stack.Pop();
                        cell.IsSet = true;
                    }
                    break;
                case OpCode.ADD:
                    {
                        var b = _stack.Pop();
                        var a = _stack.Pop();
                        // null у конкатенації друкується як "null" (так само, як
                        // це робить print), а не валить програму NullReference:
                        // "текст" + f(), де f нічого не повернула, — надто
                        // звичайна ситуація, щоб бути аварійною.
                        if ((a is Dictionary<string, object> || b is Dictionary<string, object>) && StructOp("+", a, b)) { }
                        else if (a is string || b is string) _stack.Push(FormatValue(a) + FormatValue(b));
                        else if (a is double da && b is double db) _stack.Push(Box(da + db));
                        else _stack.Push(Box(Convert.ToDouble(a) + Convert.ToDouble(b)));
                    }
                    break;
                case OpCode.SUB: { var bo = _stack.Pop(); var ao = _stack.Pop(); if (ao is double x && bo is double y) _stack.Push(Box(x - y)); else if ((ao is Dictionary<string, object> || bo is Dictionary<string, object>) && StructOp("-", ao, bo)) { } else { var y2 = PopNumVal(bo); var x2 = PopNumVal(ao); _stack.Push(Box(x2 - y2)); } } break;
                case OpCode.MUL: { var bo = _stack.Pop(); var ao = _stack.Pop(); if (ao is double x && bo is double y) _stack.Push(Box(x * y)); else if ((ao is Dictionary<string, object> || bo is Dictionary<string, object>) && StructOp("*", ao, bo)) { } else { var y2 = PopNumVal(bo); var x2 = PopNumVal(ao); _stack.Push(Box(x2 * y2)); } } break;
                case OpCode.DIV: { var bo = _stack.Pop(); var ao = _stack.Pop(); if (ao is double x && bo is double y) _stack.Push(Box(x / y)); else if ((ao is Dictionary<string, object> || bo is Dictionary<string, object>) && StructOp("/", ao, bo)) { } else { var y2 = PopNumVal(bo); var x2 = PopNumVal(ao); _stack.Push(Box(x2 / y2)); } } break;
                case OpCode.MOD: { var bo = _stack.Pop(); var ao = _stack.Pop(); if (ao is double x && bo is double y) _stack.Push(Box(x % y)); else if ((ao is Dictionary<string, object> || bo is Dictionary<string, object>) && StructOp("%", ao, bo)) { } else { var y2 = PopNumVal(bo); var x2 = PopNumVal(ao); _stack.Push(Box(x2 % y2)); } } break;
                case OpCode.EQ: { var b = _stack.Pop(); var a = _stack.Pop(); if ((a is Dictionary<string, object> || b is Dictionary<string, object>) && StructOp("==", a, b)) break; _stack.Push(BoxBool(ValuesEqual(a, b))); } break;
                case OpCode.NEQ: { var b = _stack.Pop(); var a = _stack.Pop(); if ((a is Dictionary<string, object> || b is Dictionary<string, object>) && StructOp("!=", a, b)) break; _stack.Push(BoxBool(!ValuesEqual(a, b))); } break;
                case OpCode.LT: { var bo = _stack.Pop(); var ao = _stack.Pop(); _stack.Push(BoxBool(ao is string sa && bo is string sb ? CompareCodePoints(sa, sb) < 0 : CmpNum(bo, ao, out var na) is var nb && na < nb)); } break;
                case OpCode.LTE: { var bo = _stack.Pop(); var ao = _stack.Pop(); _stack.Push(BoxBool(ao is string sa && bo is string sb ? CompareCodePoints(sa, sb) <= 0 : CmpNum(bo, ao, out var na) is var nb && na <= nb)); } break;
                case OpCode.GT: { var bo = _stack.Pop(); var ao = _stack.Pop(); _stack.Push(BoxBool(ao is string sa && bo is string sb ? CompareCodePoints(sa, sb) > 0 : CmpNum(bo, ao, out var na) is var nb && na > nb)); } break;
                case OpCode.GTE: { var bo = _stack.Pop(); var ao = _stack.Pop(); _stack.Push(BoxBool(ao is string sa && bo is string sb ? CompareCodePoints(sa, sb) >= 0 : CmpNum(bo, ao, out var na) is var nb && na >= nb)); } break;
                case OpCode.AND: { var b = PopBool(); var a = PopBool(); _stack.Push(BoxBool(a && b)); } break;
                case OpCode.OR: { var b = PopBool(); var a = PopBool(); _stack.Push(BoxBool(a || b)); } break;
                case OpCode.NOT: _stack.Push(BoxBool(!PopBool())); break;
                // Побітові (Фаза N8, 16.09.2026) - числа тут усе одно boxed
                // double, тож конвертуємо через (int) - ЗВИЧАЙНЕ, СИГНАЛЬНЕ
                // 32-бітне ціле, точнісінько те, що native-компілятор дає
                // через cvttsd2si (щоб VM і native давали ІДЕНТИЧНИЙ
                // результат на тих самих вхідних числах - той самий принцип
                // побайтової звірки, що й для % раніше). Лічильник зсуву
                // маскуємо на 5 біт (& 31) - так само, як реальна x86
                // shl/shr з CL-регістром робить апаратно, а НЕ як C#'s <<
                // (який маскує на 6 біт для long, тут не той тип).
                case OpCode.BIT_AND: { var b = (int) PopNum(); var a = (int) PopNum(); _stack.Push((double) (a & b)); } break;
                case OpCode.BIT_OR: { var b = (int) PopNum(); var a = (int) PopNum(); _stack.Push((double) (a | b)); } break;
                case OpCode.BIT_XOR: { var b = (int) PopNum(); var a = (int) PopNum(); _stack.Push((double) (a ^ b)); } break;
                case OpCode.SHL: { var b = (int) PopNum() & 31; var a = (int) PopNum(); _stack.Push((double) (a << b)); } break;
                case OpCode.SHR: { var b = (int) PopNum() & 31; var a = (int) PopNum(); _stack.Push((double) (a >> b)); } break;
                case OpCode.BIT_NOT: { var a = (int) PopNum(); _stack.Push((double) (~a)); } break;
                case OpCode.JUMP:
                    {
                        int jumpInstrAddr = _ip - 1;
                        int target = ReadArg();
                        // Зворотний перехід (target ще раніше по коду, ніж сам
                        // JUMP) — це саме те, у що компілюються while/for
                        // (Compiler.cs: JUMP на startPos/forStart). Рахуємо
                        // скільки разів пройшли через кожен такий заголовок
                        // циклу і після HotThreshold ітерацій пробуємо
                        // встановити superinstruction-и для нього.
                        if (_jitEnabled && target < jumpInstrAddr)
                        {
                            _backEdgeHits ??= new int[_code.Length];
                            int hits = _backEdgeHits[target];
                            if (hits < HotThreshold)
                            {
                                _backEdgeHits[target] = ++hits;
                                if (hits == HotThreshold) InstallSuperOps(target, jumpInstrAddr);
                            }
                        }
                        _ip = target;
                    }
                    break;
                case OpCode.JUMP_IF_FALSE:
                    int addr2 = ReadArg();
                    if (!PopBool()) _ip = addr2;
                    break;
                case OpCode.PRINT: { var printed = _stack.Pop(); Console.WriteLine(printed == null ? null : FormatValue(printed)); } break;
                
                // ВВІД
                case OpCode.READ_LINE: _stack.Push(Console.ReadLine() ?? ""); break;
                case OpCode.READ_INT:
                    while (true)
                    {
                        var input = Console.ReadLine();
                        // null = ввід закінчився (Ctrl+Z, конвеєр, перенаправлення
                        // файлу). Раніше цикл у такому разі друкував запит
                        // нескінченно, бо чекав на ввід, якого вже не буде.
                        if (input == null) throw new Exception("Ввід закінчився: readInt() не отримав числа");
                        // Штовхаємо double, а не int: усі інші числа в мові -
                        // double, а порівняння int з double через object.Equals
                        // давало false навіть для однакових значень.
                        if (int.TryParse(input, out var result)) { _stack.Push((double)result); break; }
                        Console.Write("Введіть число: ");
                    }
                    break;
                case OpCode.READ_DOUBLE:
                    while (true)
                    {
                        var input = Console.ReadLine();
                        if (input == null) throw new Exception("Ввід закінчився: readDouble() не отримав числа");
                        if (double.TryParse(input, out var result)) { _stack.Push(result); break; }
                        Console.Write("Введіть число: ");
                    }
                    break;
                
                // ФАЙЛИ
                case OpCode.READ_FILE:
                    var path = _stack.Pop()?.ToString() ?? "";
                    try { _stack.Push(File.ReadAllText(path)); }
                    catch { _stack.Push(""); }
                    break;
                case OpCode.WRITE_FILE:
                    var content = _stack.Pop()?.ToString() ?? "";
                    var filePath = _stack.Pop()?.ToString() ?? "";
                    try { File.WriteAllText(filePath, content, SafeUtf8); _stack.Push(true); }
                    catch { _stack.Push(false); }
                    break;
                case OpCode.APPEND_FILE:
                    content = _stack.Pop()?.ToString() ?? "";
                    filePath = _stack.Pop()?.ToString() ?? "";
                    try { File.AppendAllText(filePath, content, SafeUtf8); _stack.Push(true); }
                    catch { _stack.Push(false); }
                    break;
                case OpCode.FILE_EXISTS:
                    filePath = _stack.Pop()?.ToString() ?? "";
                    _stack.Push(File.Exists(filePath));
                    break;
                
                // МАТЕМАТИКА
                case OpCode.SQRT: _stack.Push(Math.Sqrt(PopNum())); break;
                case OpCode.ABS: _stack.Push(Math.Abs(PopNum())); break;
                case OpCode.POW: { var b = PopNum(); var a = PopNum(); _stack.Push(Math.Pow(a, b)); } break;
                case OpCode.SIN: _stack.Push(Math.Sin(PopNum())); break;
                case OpCode.COS: _stack.Push(Math.Cos(PopNum())); break;
                case OpCode.TAN: _stack.Push(Math.Tan(PopNum())); break;
                case OpCode.ROUND: _stack.Push(Math.Round(PopNum())); break;
                case OpCode.FLOOR: _stack.Push(Math.Floor(PopNum())); break;
                case OpCode.CEIL: _stack.Push(Math.Ceiling(PopNum())); break;
                case OpCode.MAX: { var b = PopNum(); var a = PopNum(); _stack.Push(Math.Max(a, b)); } break;
                case OpCode.MIN: { var b = PopNum(); var a = PopNum(); _stack.Push(Math.Min(a, b)); } break;
                case OpCode.TO_STRING: _stack.Push(_stack.Pop()?.ToString() ?? "null"); break;
                case OpCode.TO_INT: _stack.Push(TruncToInt(_stack.Pop())); break;
                case OpCode.TO_DOUBLE: _stack.Push(Convert.ToDouble(_stack.Pop())); break;
                case OpCode.LEN:
                    {
                        var val = _stack.Pop();
                        if (val is List<object> arr) _stack.Push((double)arr.Count);
                        else if (val is string s) _stack.Push((double)s.Length);
                        else if (val is Dictionary<string, object> d) _stack.Push((double)d.Count);
                        else _stack.Push(0.0);
                    }
                    break;

                case OpCode.ARRAY_NEW:
                    {
                        int size = ReadArg();
                        var arr = new List<object>(size);
                        for (int i = 0; i < size; i++) arr.Add(0);
                        for (int i = size - 1; i >= 0; i--) arr[i] = _stack.Pop();
                        NxGc.Instance.RecordAllocation();
                        _stack.Push(arr);
                    }
                    break;
                case OpCode.ARRAY_GET:
                    {
                        int index = TruncToInt(_stack.Pop());
                        var arrObj = _stack.Pop();
                        // s[i] - символ рядка (рядок довжини 1; індекс - як у
                        // len/substring, по UTF-16 одиницях). Для токенізаторів
                        // (підсвітка коду в IDE), без substring(s, i, 1) на кожен символ.
                        if (arrObj is string str)
                        {
                            if (index < 0 || index >= str.Length)
                                throw new Exception($"Індекс {index} поза межами рядка (довжина {str.Length}).");
                            char ch = str[index];
                            _stack.Push(ch < CharStrings.Length ? CharStrings[ch] : ch.ToString());
                            break;
                        }
                        if (arrObj is not List<object> arr)
                            throw new Exception("Спроба звернутися до елемента масиву, але значення зліва - null або не масив.");
                        if (index < 0 || index >= arr.Count)
                            throw new Exception($"Індекс {index} поза межами масиву (довжина {arr.Count}).");
                        _stack.Push(arr[index]);
                    }
                    break;
                case OpCode.ARRAY_SET:
                    {
                        var val = _stack.Pop();
                        int index = TruncToInt(_stack.Pop());
                        var arrObj = _stack.Pop();
                        if (arrObj is not List<object> arr)
                            throw new Exception("Спроба присвоїти елемент масиву, але значення зліва - null або не масив.");
                        if (index < 0 || index >= arr.Count)
                            throw new Exception($"Індекс {index} поза межами масиву (довжина {arr.Count}).");
                        arr[index] = val;
                    }
                    break;
                case OpCode.STRUCT_NEW:
                    {
                        int fieldCount = ReadArg();
                        var fields = new Dictionary<string, object>();
                        for (int i = 0; i < fieldCount; i++)
                        {
                            var val = _stack.Pop();
                            var name = (string)_stack.Pop();
                            fields[name] = val;
                        }
                        NxGc.Instance.RecordAllocation();
                        _stack.Push(fields);
                    }
                    break;
                case OpCode.STRUCT_GET:
                    {
                        var fieldName = (string)_stack.Pop();
                        var fieldsObj = _stack.Pop();
                        if (fieldsObj is not Dictionary<string, object> fields)
                            throw new Exception($"Спроба звернутися до поля '{fieldName}', але значення зліва - null або не структура.");
                        if (!fields.TryGetValue(fieldName, out var val))
                            throw new Exception($"У структурі немає поля '{fieldName}'.");
                        _stack.Push(val);
                    }
                    break;
                case OpCode.STRUCT_SET:
                    {
                        var val = _stack.Pop();
                        var fieldName = (string)_stack.Pop();
                        var fieldsObj = _stack.Pop();
                        if (fieldsObj is not Dictionary<string, object> fields)
                            throw new Exception($"Спроба присвоїти поле '{fieldName}', але значення зліва - null або не структура.");
                        fields[fieldName] = val;
                    }
                    break;
                case OpCode.CALL_NATIVE:
                    {
                        int nameIdx = ReadArg();
                        int argCount = ReadArg();
                        var args = new object[argCount];
                        for (int i = argCount - 1; i >= 0; i--)
                            args[i] = _stack.Count > 0 ? _stack.Pop() : null!;
                        // Делегат вбудованої функції - з кешу за номером константи
                        // (раніше пошук за назвою в словнику на кожен виклик).
                        _nativeCache ??= new Func<object[], object?>?[_constants.Count];
                        var native = nameIdx < _nativeCache.Length ? _nativeCache[nameIdx] : null;
                        if (native == null)
                        {
                            var name = (string)_constants[nameIdx];
                            if (!_nativeFunctions.TryGetValue(name, out native))
                                throw new Exception(_externNames.Contains(name)
                                    ? $"extern-функцію '{name}' дає програма-господар (nyxvm), у nx її нема"
                                    : $"Функція '{name}' недоступна на цій платформі (потребує Windows — GUI/графіка на Windows Forms)");
                            if (nameIdx < _nativeCache.Length) _nativeCache[nameIdx] = native;
                        }
                        // Компілятор реєструє gui*/canvas*-функції як "оголошені"
                        // на всіх платформах (щоб .nx-файл однаково компілювався
                        // скрізь), але сама реалізація доступна лише на Windows
                        // (Windows Forms). Без цієї перевірки виклик на Linux/Mac
                        // впав би з сирим .NET KeyNotFoundException.
                        var result = native(args);
                        // ВИПРАВЛЕНО: раніше `result ?? 0` тихо перетворював БУДЬ-ЯКЕ
                        // легітимне null-значення, повернуте нативною функцією
                        // (напр. mapGet на відсутньому ключі), на 0. Це було
                        // непомітно, поки null не став справжнім значенням мови
                        // (Фаза 8+); тепер null з нативної функції має лишатись null.
                        _stack.Push(result!);
                    }
                    break;
                case OpCode.CALL_METHOD:
                    {
                        int nameIdx = ReadArg();
                        int argCount = ReadArg();
                        var methodName = (string)_constants[nameIdx];
                        
                        // Object is at stack depth argCount
                        var obj = _stack.ElementAt(argCount);
                        if (obj is Dictionary<string, object> dict && dict.TryGetValue("__type", out var typeVal))
                        {
                            var typeName = typeVal.ToString();
                            var fullName = $"{typeName}.{methodName}";
                            if (_functionAddresses.TryGetValue(fullName, out int methodAddr))
                            {
                                CheckCallDepth();
                                _callStack.Push(_ip);
                                _frameStack.Push(_currentFrame);
                                _currentFrame = new Frame();
                                _ip = methodAddr;
                            }
                            else
                            {
                                throw new Exception($"Метод '{methodName}' не знайдено у структурі '{typeName}'");
                            }
                        }
                        else
                        {
                            throw new Exception($"Спроба виклику методу '{methodName}' на об'єкті, що не є структурою");
                        }
                    }
                    break;
                
                case OpCode.MAKE_CLOSURE:
                    {
                        int closureAddr = ReadArg();
                        int slotsConstIdx = ReadArg();
                        var slotsList = (List<object>)_constants[slotsConstIdx];
                        var captured = new Dictionary<int, object>();
                        foreach (var slotObj in slotsList)
                        {
                            int slot = Convert.ToInt32(slotObj);
                            if (_currentFrame.TryGetValue(slot, out var val)) captured[slot] = val;
                        }
                        _stack.Push(new NxFunctionRef { Address = closureAddr, Captured = captured });
                    }
                    break;
                case OpCode.CALL_VALUE:
                    {
                        int argCount = ReadArg();
                        var callArgs = new object[argCount];
                        for (int i = argCount - 1; i >= 0; i--) callArgs[i] = _stack.Count > 0 ? _stack.Pop() : null!;
                        var funcRef = (NxFunctionRef)_stack.Pop();

                        if (funcRef.NativeName != null)
                        {
                            // Посилання на нативну функцію - немає байткод-адреси,
                            // викликаємо напряму, як CALL_NATIVE.
                            var nativeResult = NativeByName(funcRef.NativeName)(callArgs);
                            _stack.Push(nativeResult!);
                            break;
                        }

                        CheckCallDepth();
                        _callStack.Push(_ip);
                        _frameStack.Push(_currentFrame);
                        _currentFrame = new Frame();
                        if (funcRef.Captured != null)
                            foreach (var kv in funcRef.Captured) _currentFrame[kv.Key] = kv.Value;
                        foreach (var a in callArgs) _stack.Push(a);
                        _ip = funcRef.Address;
                    }
                    break;

                case OpCode.TRY_BEGIN:
                    {
                        int catchAddr = ReadArg();
                        int varSlot = ReadArg();
                        _handlers.Push(new ExceptionHandler
                        {
                            CatchAddr = catchAddr,
                            VarSlot = varSlot,
                            StackDepth = _stack.Count,
                            CallStackDepth = _callStack.Count,
                            FrameStackDepth = _frameStack.Count
                        });
                    }
                    break;
                case OpCode.TRY_END:
                    if (_handlers.Count > 0) _handlers.Pop();
                    break;
                case OpCode.THROW:
                    {
                        var thrown = _stack.Count > 0 ? _stack.Pop() : "помилка";
                        if (_handlers.Count > _handlerFloor) UnwindToHandler(thrown);
                        else throw new NxThrowException(thrown?.ToString() ?? "помилка");
                    }
                    break;

                case OpCode.POP: if (_stack.Count > 0) _stack.Pop(); break;

                case OpCode.HALT: return false;
                case OpCode.STATE_SKIP:
                    {
                        // "var state": значення з попередньої версії скрипта
                        // (гаряче перезавантаження у вбудованій VM) лишається
                        var cell = CellAt(ReadArg());
                        int target = ReadArg();
                        if (cell.IsSet) _ip = target;
                    }
                    break;
            }
        return true;
    }

    // Виконує вже встановлену superinstruction напряму через C#-арифметику,
    // минаючи стек/бокси. Повертає false БЕЗ жодного побічного ефекту
    // (нічого не займає з _stack, не рухає _ip), якщо guard типів не
    // пройшов, — тоді Step() просто продовжує звичайний switch з того ж
    // самого _ip, наче superinstruction тут і не було.
    // [AggressiveOptimization] прибрано: такі методи не беруться з ReadyToRun і JIT-яться при кожному старті (+~100 мс)
    private bool TryExecSuper(SuperOp s)
    {
        switch (s.Kind)
        {
            case SuperOpKind.IncLocal:
            {
                if (!_currentFrame.TryGetValue(s.SlotA, out var av) || av is not double da) return false;
                if (_constants[s.ConstIdx] is not double dc) return false;
                _currentFrame[s.SlotA] = da + dc;
                _ip += s.Length;
                return true;
            }
            case SuperOpKind.CmpJump:
            {
                if (!_currentFrame.TryGetValue(s.SlotA, out var av) || av is not double da) return false;
                double db;
                if (s.RightIsConst)
                {
                    if (_constants[s.ConstIdx] is not double dc) return false;
                    db = dc;
                }
                else
                {
                    if (!_currentFrame.TryGetValue(s.SlotB, out var bv) || bv is not double dbv) return false;
                    db = dbv;
                }
                bool cond = s.CompareOp switch
                {
                    OpCode.LT => da < db,
                    OpCode.LTE => da <= db,
                    OpCode.GT => da > db,
                    OpCode.GTE => da >= db,
                    _ => false
                };
                _ip = cond ? _ip + s.Length : s.JumpTarget;
                return true;
            }
            default:
                return false;
        }
    }

    // Розмір інструкції в байтах (1 байт опкод + операнди), потрібен щоб
    // коректно пройти байткод циклу інструкція-за-інструкцією замість
    // наївного побайтового сканування — інакше байт операнда іншої
    // інструкції міг би хибно "збігтись" зі значенням TRY_BEGIN/THROW.
    private static int InstrLength(OpCode op) => op switch
    {
        OpCode.CALL_NATIVE or OpCode.CALL_METHOD or OpCode.MAKE_CLOSURE or OpCode.TRY_BEGIN => 1 + 2 * Bytecode.ArgSize,
        OpCode.LOAD_CONST or OpCode.LOAD_VAR or OpCode.STORE_VAR or OpCode.GET_GLOBAL or OpCode.SET_GLOBAL
            or OpCode.CALL or OpCode.JUMP or OpCode.JUMP_IF_FALSE or OpCode.ARRAY_NEW or OpCode.STRUCT_NEW
            or OpCode.CALL_VALUE => 1 + Bytecode.ArgSize,
        _ => 1
    };

    // Гарячий зворотний перехід (backward JUMP) знайдено вдруге за
    // HotThreshold ітерацій — пробуємо розпізнати 2 безпечні патерни:
    // CMP_JMP у заголовку циклу (loopStart) і INC_LOCAL одразу перед самим
    // JUMP (jumpInstrAddr). Якщо десь у тілі циклу є try/catch/throw —
    // ліпше взагалі нічого не встановлювати: superinstruction обходить
    // звичайний switch, а разом з ним і всю логіку _handlers/UnwindToHandler.
    private void InstallSuperOps(int loopStart, int jumpInstrAddr)
    {
        _super ??= new SuperOp?[_code.Length];
        _hasSuper ??= new bool[_code.Length];

        for (int i = loopStart; i < jumpInstrAddr;)
        {
            var op = (OpCode)_code[i];
            if (op is OpCode.TRY_BEGIN or OpCode.TRY_END or OpCode.THROW) return;
            i += InstrLength(op);
        }

        TryInstallCmpJump(loopStart, jumpInstrAddr);
        TryInstallIncLocal(loopStart, jumpInstrAddr);
    }

    private void TryInstallCmpJump(int loopStart, int loopEndExclusive)
    {
        int i = loopStart;
        if (!TryReadOperand(ref i, loopEndExclusive, out var leftOp, out var leftArg)) return;
        if (leftOp != OpCode.LOAD_VAR) return;
        if (!TryReadOperand(ref i, loopEndExclusive, out var rightOp, out var rightArg)) return;
        if (rightOp != OpCode.LOAD_VAR && rightOp != OpCode.LOAD_CONST) return;
        if (i >= loopEndExclusive) return;
        var cmpOp = (OpCode)_code[i];
        if (cmpOp is not (OpCode.LT or OpCode.LTE or OpCode.GT or OpCode.GTE)) return;
        i += 1;
        if (!TryReadOperand(ref i, loopEndExclusive, out var jmpOp, out var jmpArg)) return;
        if (jmpOp != OpCode.JUMP_IF_FALSE) return;

        _hasSuper![loopStart] = true;
        _super![loopStart] = new SuperOp
        {
            Kind = SuperOpKind.CmpJump,
            Length = i - loopStart,
            SlotA = leftArg,
            RightIsConst = rightOp == OpCode.LOAD_CONST,
            SlotB = rightArg,
            ConstIdx = rightArg,
            CompareOp = cmpOp,
            JumpTarget = jmpArg
        };
    }

    private void TryInstallIncLocal(int loopStart, int jumpInstrAddr)
    {
        const int patternLen = 3 * (1 + Bytecode.ArgSize) + 1; // LOAD_VAR + LOAD_CONST + ADD(1) + STORE_VAR
        int start = jumpInstrAddr - patternLen;
        if (start < loopStart) return;

        int i = start;
        if (!TryReadOperand(ref i, jumpInstrAddr, out var op1, out var slot1)) return;
        if (op1 != OpCode.LOAD_VAR) return;
        if (!TryReadOperand(ref i, jumpInstrAddr, out var op2, out var constIdx)) return;
        if (op2 != OpCode.LOAD_CONST) return;
        if (i >= jumpInstrAddr || (OpCode)_code[i] != OpCode.ADD) return;
        i += 1;
        if (!TryReadOperand(ref i, jumpInstrAddr, out var op3, out var slot2)) return;
        if (op3 != OpCode.STORE_VAR) return;
        if (slot1 != slot2) return;
        if (i != jumpInstrAddr) return;

        _hasSuper![start] = true;
        _super![start] = new SuperOp
        {
            Kind = SuperOpKind.IncLocal,
            Length = patternLen,
            SlotA = slot1,
            ConstIdx = constIdx
        };
    }

    // Читає одну інструкцію з операндом (LOAD_VAR/LOAD_CONST/STORE_VAR/
    // JUMP_IF_FALSE тощо — опкод + один операнд Bytecode.ArgSize байт),
    // не виходячи за межі [i, limit).
    private bool TryReadOperand(ref int i, int limit, out OpCode op, out int arg)
    {
        op = default; arg = 0;
        if (i + 1 + Bytecode.ArgSize > limit) return false;
        op = (OpCode)_code[i];
        arg = _code[i + 1] | (_code[i + 2] << 8) | (_code[i + 3] << 16) | (_code[i + 4] << 24);
        i += 1 + Bytecode.ArgSize;
        return true;
    }

    // Операнд інструкції - 4 байти (див. Bytecode.ArgSize)
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.AggressiveInlining)]
    private int ReadArg()
    {
        int val = _code[_ip] | (_code[_ip + 1] << 8) | (_code[_ip + 2] << 16) | (_code[_ip + 3] << 24);
        _ip += 4;
        return val;
    }

    // Швидкі шляхи: майже завжди значення вже double / bool - Convert (через
    // IConvertible, з перевірками типу) лише для решти.
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.AggressiveInlining)]
    // Порівняння рядків < > <= >=: за кодпоінтами Unicode - те саме, що
    // побайтово в UTF-8 (як strcmp), однаково в обох VM. string.CompareOrdinal
    // порівнює одиниці UTF-16 - сурогатні пари (емодзі) стали б меншими за
    // U+E000..U+FFFF; тут перша відмінна одиниця переводиться в порядок
    // кодпоінтів.
    public static int CompareCodePoints(string a, string b)
    {
        int n = Math.Min(a.Length, b.Length);
        for (int i = 0; i < n; i++)
        {
            int x = a[i], y = b[i];
            if (x == y) continue;
            if (x >= 0xD800) x = x <= 0xDFFF ? x + 0x2000 : x - 0x800;
            if (y >= 0xD800) y = y <= 0xDFFF ? y + 0x2000 : y - 0x800;
            return x < y ? -1 : 1;
        }
        return a.Length.CompareTo(b.Length);
    }

    // Числове порівняння, як раніше: спершу правий операнд (той самий текст
    // помилки .NET, що й до порівняння рядків), повертає лівий у a.
    private static double CmpNum(object b, object a, out double av)
    {
        double bv = b is double db ? db : Convert.ToDouble(b);
        av = a is double da ? da : Convert.ToDouble(a);
        return bv;
    }

    private double PopNum()
    {
        var o = _stack.Pop();
        return o is double d ? d : Convert.ToDouble(o);
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.AggressiveInlining)]
    private bool PopBool()
    {
        var o = _stack.Pop();
        return o is bool b ? b : Convert.ToBoolean(o);
    }

    // Готові "коробки" для цілих -256..4095 і true/false: i + 1, лічильники
    // циклів, індекси - без нової алокації на кожну операцію.
    private static readonly object[] SmallInts = Enumerable.Range(-256, 4352).Select(i => (object)(double)i).ToArray();
    private static readonly object BoxedTrue = true, BoxedFalse = false;

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.AggressiveInlining)]
    internal static object Box(double d)
    {
        if (d >= -256 && d < 4096)
        {
            int i = (int)d;
            if (i == d && !(d == 0 && double.IsNegative(d))) return SmallInts[i + 256];
        }
        return d;
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.AggressiveInlining)]
    internal static object BoxBool(bool b) => b ? BoxedTrue : BoxedFalse;

    // Порівняння на рівність. Раніше тут був object.Equals, який порівнює ще й
    // ТИПИ "коробок": int 2 та double 2.0 вважались різними, тому x == 2 давало
    // false для числа з readInt(). При цьому < і > працювали правильно, бо
    // зводять обидва боки до double через PopNum - через цю різницю баг і був
    // непомітним: підказки "більше/менше" діяли, а перевірка на рівність ні.
    // Перевантаження операторів (Фаза E5). a op b, де хоч один операнд - мапа:
    // якщо це структура з методом operatorX, ставимо виклик цього методу
    // (self = a, аргумент = b; результат повертає сам метод) і кажемо true.
    // false - звичайна семантика оператора (== для структур - за посиланням,
    // "текст" + структура - конкатенація). Тексти помилок = nyxvm (vm.c).
    private bool StructOp(string op, object? a, object? b)
    {
        string? ta = StructTypeOf(a), tb = StructTypeOf(b);
        if (ta == null && tb == null) return false;
        bool eq = op == "==" || op == "!=";
        if (eq && (a == null || b == null)) return false;
        if (ta != null)
        {
            if (_functionAddresses.TryGetValue($"{ta}.operator{op}", out int addr))
            {
                _stack.Push(a!);
                _stack.Push(b!);
                CallMethodAt(addr);
                return true;
            }
            if (eq || (op == "+" && b is string)) return false;
            throw new Exception($"Оператор '{op}' не визначено для структури '{ta}' (потрібен метод func {ta}.operator{op}(o))");
        }
        if (eq || (op == "+" && a is string)) return false;
        if (op == "-" && a != null && IsNumber(a) && Convert.ToDouble(a) == 0)
        {
            // унарний мінус компілюється як 0 - x
            if (_functionAddresses.TryGetValue($"{tb}.operator neg", out int naddr))
            {
                _stack.Push(b!);
                CallMethodAt(naddr);
                return true;
            }
            throw new Exception($"Унарний '-' не визначено для структури '{tb}' (потрібен метод func {tb}.operator-())");
        }
        throw new Exception($"Оператор '{op}': структура '{tb}' праворуч, а ліворуч - ні; пиши структуру ліворуч (v * 2, а не 2 * v)");
    }

    private static string? StructTypeOf(object? v) =>
        v is Dictionary<string, object> d && d.TryGetValue("__type", out var t) ? t?.ToString() : null;

    private void CallMethodAt(int addr)
    {
        CheckCallDepth();
        _callStack.Push(_ip);
        _frameStack.Push(_currentFrame);
        _currentFrame = new Frame();
        _ip = addr;
    }

    // 256 МБ: масив чисел у пам'яті вже в рази більший за файл
    private const long BinaryFileMax = 256L * 1024 * 1024;

    private static object WriteBytes(object[] args, string fn, FileMode mode)
    {
        var path = args.Length > 0 ? args[0]?.ToString() ?? "" : "";
        if (path.Length > 0) NyxilumLang.Runtime.Sandbox.CheckPath(path);
        if (args.Length < 2 || args[1] is not List<object> list) throw new Exception($"{fn}: другий аргумент - масив байтів (0..255)");
        var data = new byte[list.Count];
        for (int i = 0; i < list.Count; i++) {
            double d = list[i] switch { double x => x, int x => x, long x => x, _ => -1 };
            if (d < 0 || d > 255 || d != Math.Floor(d))
                throw new Exception($"{fn}: елемент [{i}] має бути цілим числом 0..255");
            data[i] = (byte)d;
        }
        if (path.Length == 0 || Directory.Exists(path)) throw new Exception($"{fn}: не вдалося записати ('{path}')");
        try {
            using var fs = new FileStream(path, mode, FileAccess.Write, FileShare.Read);
            fs.Write(data, 0, data.Length);
        } catch (Exception e) when (e is IOException || e is UnauthorizedAccessException) {
            throw new Exception($"{fn}: не вдалося записати ('{path}')");
        }
        return true;
    }

    private static bool ValuesEqual(object? a, object? b)
    {
        if (a == null || b == null) return a == null && b == null;

        if (IsNumber(a) && IsNumber(b))
            return Convert.ToDouble(a) == Convert.ToDouble(b);

        return Equals(a, b);
    }

    private static bool IsNumber(object v) =>
        v is double || v is float || v is decimal ||
        v is int || v is long || v is short || v is sbyte ||
        v is uint || v is ulong || v is ushort || v is byte;
}
