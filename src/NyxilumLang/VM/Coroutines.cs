using NyxilumLang.Runtime;

namespace NyxilumLang.VM;

// Корутина (EMBED_ROADMAP.md, Фаза E5): функція, яку можна призупинити
// посередині (yield/wait) і продовжити пізніше (resume). Сюжетна сцена
// пишеться як звичайний послідовний код, а програма щокадру робить
// resume(сцена, dt).
//
// Поки корутина призупинена, її «шматок» стану VM (значення на стеку,
// адреси повернення, кадри, обробники try) лежить тут; resume кладе його
// назад на стеки VM і виконує, доки корутина не віддасть керування чи не
// завершиться. Глибини обробників зберігаються ВІДНОСНО основи, бо при
// наступному resume основа може бути на іншій глибині.
public sealed class NxCoroutine
{
    internal const int New = 0, Suspended = 1, Running = 2, Dead = 3;
    internal int State;
    internal NxFunctionRef Func = null!;
    internal object?[] Args = Array.Empty<object?>();
    internal int Ip;
    internal object?[] Stack = Array.Empty<object?>();
    internal int[] Calls = Array.Empty<int>();
    internal Frame[] Frames = Array.Empty<Frame>();
    internal Frame? Cur;
    internal (int CatchAddr, int VarSlot, int StackDepth, int CallStackDepth, int FrameStackDepth)[] Handlers = Array.Empty<(int, int, int, int, int)>();
    internal double WaitLeft;     // wait(сек): скільки ще чекати
    internal int InvokeDepth;     // глибина колбеків нативних функцій на момент resume

    public override string ToString() => "<coroutine>";
}

public partial class VirtualMachine
{
    // Корутини, що зараз виконуються (вкладені resume), найглибша - зверху.
    private readonly Stack<NxCoroutine> _coRunning = new();
    private bool _yieldPending;
    private object? _yieldValue;
    // Глибина InvokeFunctionValue (колбек sort/mapArr/...): yield з колбека
    // неможливий - нативний кадр на стеку C# не призупинити.
    private int _invokeDepth;

    private static void RegisterCoroutineNatives()
    {
        _nativeFunctions["coroutine"] = args =>
        {
            if (args.Length == 0 || args[0] is not NxFunctionRef f || f.NativeName != null)
                throw new Exception("coroutine(f, ...): потрібна функція скрипта");
            return new NxCoroutine { Func = f, Args = args.Skip(1).ToArray() };
        };
        _nativeFunctions["resume"] = args => Current!.Resume(args);
        _nativeFunctions["yield"] = args => Current!.YieldFrom(args.Length > 0 ? args[0] : null, "yield", 0);
        _nativeFunctions["wait"] = args =>
        {
            double sec = args.Length > 0 ? PopNumVal(args[0]) : 0;
            return Current!.YieldFrom(null, "wait", sec);
        };
        _nativeFunctions["coDone"] = args =>
            args.Length > 0 && args[0] is NxCoroutine co ? co.State == NxCoroutine.Dead
                : throw new Exception("coDone(co): потрібна корутина");
    }

    private object? YieldFrom(object? value, string what, double wait)
    {
        if (_coRunning.Count == 0)
            throw new Exception($"{what}() можна лише всередині корутини (coroutine(f) + resume)");
        var co = _coRunning.Peek();
        if (_invokeDepth != co.InvokeDepth)
            throw new Exception($"{what}() не можна з колбека вбудованої функції (sort, mapArr, filter...) - лише з коду самої корутини");
        co.WaitLeft = wait;
        _yieldPending = true;
        _yieldValue = value;
        return null;
    }

    private object? Resume(object?[] args)
    {
        if (args.Length == 0 || args[0] is not NxCoroutine co)
            throw new Exception("resume(co, x): перший аргумент - корутина (coroutine(f))");
        object? x = args.Length > 1 ? args[1] : null;
        if (co.State == NxCoroutine.Dead) throw new Exception("resume: корутина вже завершилась");
        if (co.State == NxCoroutine.Running) throw new Exception("resume: корутина вже виконується");
        if (co.WaitLeft > 0)
        {
            // wait(сек): resume лише відлічує dt, код корутини не запускає
            co.WaitLeft -= x is double dt ? dt : 0;
            if (co.WaitLeft > 0) return null;
            co.WaitLeft = 0;
            x = null;
        }

        int savedIp = _ip, baseCalls = _callStack.Count, baseFrames = _frameStack.Count, baseStack = _stack.Count;
        var outer = _handlers.ToArray();   // зверху вниз
        _handlers.Clear();                 // обробники ззовні корутина не бачить
        int savedFloor = _handlerFloor;    // і межа колбека зовнішнього коду теж не її
        _handlerFloor = 0;
        _callStack.Push(savedIp);
        _frameStack.Push(_currentFrame);
        if (co.State == NxCoroutine.New)
        {
            _currentFrame = new Frame();
            if (co.Func.Captured != null)
                foreach (var kv in co.Func.Captured) _currentFrame[kv.Key] = kv.Value;
            foreach (var a in co.Args) _stack.Push(a);
            _ip = co.Func.Address;
        }
        else
        {
            foreach (var c in co.Calls) _callStack.Push(c);
            foreach (var f in co.Frames) _frameStack.Push(f);
            _currentFrame = co.Cur!;
            foreach (var v in co.Stack) _stack.Push(v);
            _stack.Push(x);   // результат yield() усередині корутини
            foreach (var h in co.Handlers)
                _handlers.Push(new ExceptionHandler
                {
                    CatchAddr = h.CatchAddr,
                    VarSlot = h.VarSlot,
                    StackDepth = h.StackDepth + baseStack,
                    CallStackDepth = h.CallStackDepth + baseCalls,
                    FrameStackDepth = h.FrameStackDepth + baseFrames
                });
            _ip = co.Ip;
            co.Stack = Array.Empty<object?>();
            co.Calls = Array.Empty<int>();
            co.Frames = Array.Empty<Frame>();
            co.Cur = null;
        }
        co.State = NxCoroutine.Running;
        co.InvokeDepth = _invokeDepth;
        _coRunning.Push(co);

        try
        {
            while (_callStack.Count > baseCalls)
            {
                if (!Step()) break;
                if (_yieldPending) break;
            }
        }
        catch (Exception ex)
        {
            // Помилка, яку корутина не зловила: корутина мертва, стан VM -
            // як до resume, а помилка летить далі вже з місця виклику resume.
            int line = CurrentLine();
            string file = FilePrefix(_ip);
            while (_stack.Count > baseStack) _stack.Pop();
            while (_callStack.Count > baseCalls) _callStack.Pop();
            while (_frameStack.Count > baseFrames) _currentFrame = _frameStack.Pop();
            RestoreHandlers(outer);
            _handlerFloor = savedFloor;
            _ip = savedIp;
            _yieldPending = false;
            _coRunning.Pop();
            co.State = NxCoroutine.Dead;
            string where = line > 0 ? $"у корутині, {file}рядок {line}: " : "у корутині: ";
            throw new Exception(where + ex.Message);
        }

        _coRunning.Pop();
        if (_yieldPending)
        {
            _yieldPending = false;
            var value = _yieldValue;
            _yieldValue = null;
            _stack.Pop();   // null, який CALL_NATIVE поклав як результат yield()
            co.Ip = _ip;
            co.Stack = PopN(_stack.Count - baseStack);
            int nCalls = _callStack.Count - baseCalls - 1;
            var calls = new int[nCalls];
            for (int i = nCalls - 1; i >= 0; i--) calls[i] = _callStack.Pop();
            _callStack.Pop();   // savedIp
            co.Calls = calls;
            co.Cur = _currentFrame;
            int nFrames = _frameStack.Count - baseFrames - 1;
            var frames = new Frame[nFrames];
            for (int i = nFrames - 1; i >= 0; i--) frames[i] = _frameStack.Pop();
            _currentFrame = _frameStack.Pop();   // кадр того, хто викликав resume
            co.Frames = frames;
            var hs = _handlers.ToArray();       // зверху вниз
            co.Handlers = new (int, int, int, int, int)[hs.Length];
            for (int i = 0; i < hs.Length; i++)
            {
                var h = hs[hs.Length - 1 - i];
                co.Handlers[i] = (h.CatchAddr, h.VarSlot, h.StackDepth - baseStack, h.CallStackDepth - baseCalls, h.FrameStackDepth - baseFrames);
            }
            RestoreHandlers(outer);
            _handlerFloor = savedFloor;
            _ip = savedIp;
            co.State = NxCoroutine.Suspended;
            return value;
        }

        // Завершилась: RETURN уже повернув ip і кадр того, хто викликав resume.
        var result = _stack.Count > baseStack ? _stack.Pop() : null;
        RestoreHandlers(outer);
        _handlerFloor = savedFloor;
        _ip = savedIp;
        co.State = NxCoroutine.Dead;
        co.Args = Array.Empty<object?>();
        return result;
    }

    private object?[] PopN(int n)
    {
        var a = new object?[n];
        for (int i = n - 1; i >= 0; i--) a[i] = _stack.Pop();
        return a;
    }

    private void RestoreHandlers(ExceptionHandler[] topFirst)
    {
        _handlers.Clear();
        for (int i = topFirst.Length - 1; i >= 0; i--) _handlers.Push(topFirst[i]);
    }
}
