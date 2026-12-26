# mkwinprelude.py - X64WinPrelude.nx з X64Prelude.nx (H5): спільна частина береться як є, а
# системні функції (syscall) замінюються версіями на kernel32 (wincall). Після зміни X64Prelude.nx:
#   python3 selfhost/prelude/mkwinprelude.py selfhost/prelude/X64Prelude.nx selfhost/prelude/X64WinPrelude.nx
# CI перевіряє, що X64WinPrelude.nx збігається з тим, що дає цей скрипт.
import re, sys
src = open(sys.argv[1]).read()
lines = src.split('\n')
# розбити на верхньорівневі блоки: func/struct/var з попередніми коментарями
blocks = []  # (key, text)
i = 0; cur = []
def key_of(l):
    m = re.match(r'(func|struct|var)\s+([A-Za-z_][A-Za-z0-9_.]*)', l)
    return m.group(1) + ' ' + m.group(2) if m else None
pending = []
while i < len(lines):
    l = lines[i]
    k = key_of(l)
    if k and not l.startswith(' '):
        body = [l]
        if l.rstrip().endswith('{'):
            depth = l.count('{') - l.count('}')
            i += 1
            while depth > 0:
                body.append(lines[i]); depth += lines[i].count('{') - lines[i].count('}'); i += 1
        else:
            i += 1
        blocks.append((k, '\n'.join(pending + body))); pending = []
    else:
        pending.append(l); i += 1
tail = '\n'.join(pending)
R = {}
def r(k, text): R[k] = text.strip('\n')

r('func __nx_write', '''
func __nx_write(p: ptr<uint8>, n: int64) {
    fdWrite(1, p, n)
}''')
r('func __nx_mmap', '''
func __nx_mmap(n: int64) -> ptr<uint8> {
    // VirtualAlloc(null, n, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE) - пам'ять уже в нулях
    var r = wincall("VirtualAlloc", 0, n, 12288, 4)
    if r != 0 {
        atomicAdd(addr(__nx_mapped), n)
    }
    return asptr(r)
}''')
r('func __nx_oom_exit', '''
func __nx_oom_exit() {
    wincall("ExitProcess", 1)
}''')
r('func __nx_release_u', '''
func __nx_release_u(p: ptr<void>) {
    if p == null {
        return
    }
    var b: ptr<int64> = asptr(p)
    b = b - 2
    var c = b[0]
    if c < 0 {
        atomicAdd(addr(__nx_mapped), c)
        wincall("VirtualFree", b, 0, 32768)
        return
    }
    b[1] = int64(__nx_freelists[c])
    __nx_freelists[c] = b
}''')
r('func __nx_lock', '''
// замок: 0 - вільний, 1 - зайнятий; поки зайнятий - віддаємо квант іншим (SwitchToThread)
func __nx_lock(s: ptr<int32>) {
    while atomicCas(s, 0, 1) != 0 {
        wincall("SwitchToThread")
    }
}''')
r('func __nx_unlock', '''
func __nx_unlock(s: ptr<int32>) {
    atomicStore(s, 0)
}''')
r('struct Cond', '''
// умовна змінна: лічильник подій; wait чекає, поки лічильник зміниться (дозволені хибні
// пробудження - як і для futex)
struct Cond {
    seq: int32

    func Cond.wait(m: ptr<Mutex>) {
        var q = addr(self.seq)
        var v = atomicLoad(q)
        m.unlock()
        while atomicLoad(q) == v {
            wincall("SwitchToThread")
        }
        m.lock()
    }

    func Cond.signal() {
        atomicAdd(addr(self.seq), 1)
    }

    func Cond.broadcast() {
        atomicAdd(addr(self.seq), 1)
    }
}''')
r('struct Thread', '''
struct Thread {
    tid: int32
    fn: ptr<void>
    arg: ptr<void>
    result: int64
    stack: ptr<uint8>
    tlsBlock: ptr<int64>
    handle: int64
}''')
r('func __nx_tls_init', '''
// старт процесу (Windows): блок TLS (TEB.ArbitraryUserPointer, gs:0x28), аргументи з
// командного рядка, консоль у UTF-8
func __nx_tls_init() {
    __nx_settls(__nx_tls_new(asptr(0)))
    wincall("SetConsoleOutputCP", 65001)
    __nx_win_args()
}''')
r('func __nx_thread_entry', '''
func __nx_thread_entry(t: ptr<Thread>) {
    __nx_settls(t.tlsBlock)
    t.result = callptr(t.fn, t.arg)
}''')
r('func spawn', '''
// spawn(funcaddr(f), arg): f(arg) -> int64 у новому потоці; null - не вдалось
func spawn(f: ptr<void>, arg: ptr<void>) -> ptr<Thread> {
    __nx_threaded = true
    var t = new(Thread)
    t.fn = f
    t.arg = arg
    t.tlsBlock = __nx_tls_new(t)
    // CreateThread(null, 1 МБ стеку, точка входу Win64 -> __nx_thread_entry, t, 0, &tid)
    t.handle = wincall("CreateThread", 0, 1048576, __nx_threadproc(), t, 0, addr(t.tid))
    if t.handle == 0 {
        // NOT_ENOUGH_MEMORY, OUTOFMEMORY, COMMITMENT_LIMIT: на стек забракло пам'яті
        var e = wincall("GetLastError") & 4294967295
        if e == 8 || e == 14 || e == 1455 {
            __nx_oom()
        }
        wincall("VirtualFree", t.tlsBlock, 0, 32768)
        free(t)
        return asptr(0)
    }
    return t
}''')
r('func join', '''
// дочекатися кінця потоку і повернути результат f
func join(t: ptr<Thread>) -> int64 {
    wincall("WaitForSingleObject", t.handle, 4294967295)
    wincall("CloseHandle", t.handle)
    var r = t.result
    wincall("VirtualFree", t.tlsBlock, 0, 32768)
    atomicAdd(addr(__nx_mapped), 0 - 4096)
    free(t)
    return r
}''')
r('func threadId', '''
func threadId() -> int64 {
    return wincall("GetCurrentThreadId") & 4294967295
}''')
r('func envSetOver', '''
// додати "K=V" у справжнє оточення процесу (nx --env; на Windows - SetEnvironmentVariableW, тож бачать і
// дочірні процеси); false - не "K=V"
func envSetOver(kv: ptr<uint8>) -> bool {
    var n = strLen(kv)
    var eq: int64 = -1
    var i: int64 = 0
    while i < n {
        if kv[i] == 61 {
            eq = i
            break
        }
        i = i + 1
    }
    if eq <= 0 {
        return false
    }
    var k: ptr<uint8> = asptr(__nx_must(alloc(eq + 1)))
    memcpy(k, kv, eq)
    k[eq] = 0
    var wk = __nx_wide(k)
    var wv = __nx_wide(kv + eq + 1)
    var ok = (wincall("SetEnvironmentVariableW", wk, wv) & 4294967295) != 0
    free(wk)
    free(wv)
    free(k)
    return ok
}''')
r('func envGet', '''
// значення змінної оточення або null (рядок з alloc, живе до кінця програми)
func envGet(name: ptr<uint8>) -> ptr<uint8> {
    var w = __nx_wide(name)
    var cap: int64 = 512
    while true {
        var buf: ptr<uint16> = asptr(__nx_must(alloc(cap * 2)))
        var n = wincall("GetEnvironmentVariableW", w, buf, cap) & 4294967295
        if n == 0 {
            free(buf)
            free(w)
            return asptr(0)
        }
        if n < cap {
            var s = __nx_utf8(buf)
            free(buf)
            free(w)
            return s
        }
        free(buf)
        cap = n + 1
    }
    return asptr(0)
}''')
WINIO = '''
// ---------- Windows: дескриптори, рядки UTF-16, помилки ----------
// fd 0/1/2 - стандартні потоки (GetStdHandle), решта - HANDLE з CreateFileW як є.
func __nx_h(fd: int64) -> int64 {
    if fd >= 0 && fd <= 2 {
        return wincall("GetStdHandle", -10 - fd)
    }
    return fd
}

// код останньої помилки Windows -> -errno, як на Linux (-2 нема, -13 доступ, -17 вже є)
func __nx_winerr() -> int64 {
    var e = wincall("GetLastError") & 4294967295
    if e == 2 || e == 3 || e == 123 {
        return -2
    }
    if e == 5 || e == 32 {
        return -13
    }
    if e == 80 || e == 183 {
        return -17
    }
    if e == 145 {
        return -39
    }
    return -5
}

// шлях Windows (C:\\a\\b) -> вигляд усередині програми (/C:/a/b); s звільняється
func __nx_unixpath(s: ptr<uint8>) -> ptr<uint8> {
    var n = strLen(s)
    var o: ptr<uint8> = asptr(__nx_must(alloc(n + 2)))
    var k: int64 = 0
    if n >= 2 && s[1] == 58 {
        o[0] = 47
        k = 1
    }
    for i in 0..n {
        var c = s[i]
        if c == 92 {
            c = 47
        }
        o[k + i] = c
    }
    o[k + n] = 0
    free(s)
    return o
}

// шлях програми -> UTF-16 для Windows API: /C:/a -> C:/a (решта - як є; '/' Windows розуміє)
func __nx_wpath(p: ptr<uint8>) -> ptr<uint16> {
    if p[0] == 47 && p[1] != 0 && p[2] == 58 {
        return __nx_wide(p + 1)
    }
    return __nx_wide(p)
}

// UTF-8 -> UTF-16 з нулем (alloc)
func __nx_wide(s: ptr<uint8>) -> ptr<uint16> {
    var n = wincall("MultiByteToWideChar", 65001, 0, s, -1, 0, 0) & 4294967295
    var w: ptr<uint16> = asptr(__nx_must(alloc(n * 2 + 2)))
    wincall("MultiByteToWideChar", 65001, 0, s, -1, w, n)
    return w
}

// UTF-16 з нулем -> UTF-8 з нулем (alloc)
func __nx_utf8(w: ptr<uint16>) -> ptr<uint8> {
    var n = wincall("WideCharToMultiByte", 65001, 0, w, -1, 0, 0, 0, 0) & 4294967295
    var s: ptr<uint8> = asptr(__nx_must(alloc(n + 1)))
    wincall("WideCharToMultiByte", 65001, 0, w, -1, s, n, 0, 0)
    return s
}

// командний рядок -> __nx_args = [argc, argv..., 0] за правилами Windows (лапки, \\\\")
func __nx_win_args() {
    var line = __nx_utf8(asptr(wincall("GetCommandLineW")))
    var n = strLen(line)
    var out: ptr<uint8> = asptr(__nx_must(alloc(n + 2)))
    var list: ptr<int64> = asptr(__nx_must(alloc((n + 3) * 8)))
    var argc: int64 = 0
    var i: int64 = 0
    var o: int64 = 0
    while true {
        while i < n && (line[i] == 32 || line[i] == 9) {
            i = i + 1
        }
        if i >= n {
            break
        }
        list[1 + argc] = int64(out + o)
        argc = argc + 1
        var quoted = false
        while i < n {
            var c = line[i]
            if !quoted && (c == 32 || c == 9) {
                break
            }
            if c == 92 && argc > 1 {
                var bs: int64 = 0
                while i < n && line[i] == 92 {
                    bs = bs + 1
                    i = i + 1
                }
                if i < n && line[i] == 34 {
                    for k in 0..bs / 2 {
                        out[o] = 92
                        o = o + 1
                    }
                    if bs % 2 == 1 {
                        out[o] = 34
                        o = o + 1
                        i = i + 1
                    }
                } else {
                    for k in 0..bs {
                        out[o] = 92
                        o = o + 1
                    }
                }
                continue
            }
            if c == 34 {
                if quoted && argc > 1 && i + 1 < n && line[i + 1] == 34 {
                    out[o] = 34
                    o = o + 1
                    i = i + 2
                    continue
                }
                quoted = !quoted
                i = i + 1
                continue
            }
            out[o] = c
            o = o + 1
            i = i + 1
        }
        out[o] = 0
        o = o + 1
    }
    list[0] = argc
    list[1 + argc] = 0
    // порожній список оточення - формат той самий, що від ядра Linux ([argc, argv..., 0, envp..., 0]);
    // оточення на Windows - GetEnvironmentVariableW, але код, що проходить блок до кінця (nx --env), не вийде за межі
    list[2 + argc] = 0
    __nx_args = list
}
'''
r('func fileOpen', '''
func fileOpen(path: ptr<uint8>) -> int64 {
    return __nx_create(path, 2147483648, 3)
}

// CreateFileW(шлях, доступ, спільний доступ на все, null, як відкривати, звичайний файл, null)
func __nx_create(path: ptr<uint8>, access: int64, disp: int64) -> int64 {
    var w = __nx_wpath(path)
    var h = wincall("CreateFileW", w, access, 7, 0, disp, 128, 0)
    free(w)
    if h == -1 {
        return __nx_winerr()
    }
    return h
}''')
r('func fileCreate', '''
// створити/перезаписати файл для запису
func fileCreate(path: ptr<uint8>) -> int64 {
    return __nx_create(path, 1073741824, 2)
}''')
r('func fileAppend', '''
// дописувати в кінець (створить, якщо нема): FILE_APPEND_DATA, OPEN_ALWAYS
func fileAppend(path: ptr<uint8>) -> int64 {
    return __nx_create(path, 4, 4)
}''')
r('func fdRead', '''
func fdRead(fd: int64, buf: ptr<void>, n: int64) -> int64 {
    if __nx_issock(fd) {
        while true {
            var r = __nx_recv(fd, asptr(buf), n)
            if r != -4 {
                return r
            }
        }
    }
    var got = stackbuf(8)
    var g: ptr<int64> = asptr(got)
    g[0] = 0
    var k = n
    if k > 1073741824 {
        k = 1073741824
    }
    if (wincall("ReadFile", __nx_h(fd), buf, k, got, 0) & 4294967295) == 0 {
        var e = wincall("GetLastError") & 4294967295
        if e == 109 {
            return 0   // канал закрито - кінець даних
        }
        return -5
    }
    return g[0] & 4294967295
}''')
r('func fdWrite', '''
// записати все (повторює, поки не запише n байтів); повертає n або -errno
func fdWrite(fd: int64, buf: ptr<void>, n: int64) -> int64 {
    var p: ptr<uint8> = asptr(buf)
    var done: int64 = 0
    if __nx_issock(fd) {
        while done < n {
            var r = __nx_send(fd, p + done, n - done)
            if r == -4 {
                continue
            }
            if r <= 0 {
                if r == 0 {
                    return -5
                }
                return r
            }
            done = done + r
        }
        return n
    }
    var h = __nx_h(fd)
    var got = stackbuf(8)
    var g: ptr<int64> = asptr(got)
    while done < n {
        var k = n - done
        if k > 1073741824 {
            k = 1073741824
        }
        g[0] = 0
        if (wincall("WriteFile", h, p + done, k, got, 0) & 4294967295) == 0 {
            return -5
        }
        var w = g[0] & 4294967295
        if w == 0 {
            return -5
        }
        done = done + w
    }
    return n
}''')
r('func fdClose', '''
func fdClose(fd: int64) -> int64 {
    if fd >= 0 && fd <= 2 {
        return 0
    }
    if __nx_issock(fd) {
        if __nx_i32(wincall("ws2_32.dll!closesocket", fd)) != 0 {
            return __nx_wsaerr()
        }
        return 0
    }
    if (wincall("CloseHandle", fd) & 4294967295) == 0 {
        return -9
    }
    return 0
}''')
r('func fdSeek', '''
// перейти на позицію (whence: 0 від початку, 1 від поточної, 2 від кінця)
func fdSeek(fd: int64, off: int64, whence: int64) -> int64 {
    var np = stackbuf(8)
    var q: ptr<int64> = asptr(np)
    if (wincall("SetFilePointerEx", __nx_h(fd), off, np, whence) & 4294967295) == 0 {
        return -22
    }
    return q[0]
}''')
r('func fileInfo', '''
func fileInfo(path: ptr<uint8>, out: ptr<FileInfo>) -> int64 {
    // GetFileAttributesExW(шлях, GetFileExInfoStandard): атрибути, часи, розмір
    var d = stackbuf(40)
    var w = __nx_wpath(path)
    var ok = wincall("GetFileAttributesExW", w, 0, d) & 4294967295
    free(w)
    if ok == 0 {
        return __nx_winerr()
    }
    var a: ptr<uint32> = asptr(d)
    var hi: ptr<uint32> = asptr(d + 28)
    var lo: ptr<uint32> = asptr(d + 32)
    var ftp: ptr<int64> = asptr(d + 20)
    out.size = (int64(hi[0]) << 32) | int64(lo[0])
    out.isDir = (a[0] & 16) != 0
    out.isFile = !out.isDir
    if out.isDir {
        out.mode = 16877
    } else {
        out.mode = 33188
    }
    out.mtime = (ftp[0] - 116444736000000000) / 10000000
    return 0
}''')
r('func makeDir', '''
func makeDir(path: ptr<uint8>) -> int64 {
    var w = __nx_wpath(path)
    var ok = wincall("CreateDirectoryW", w, 0) & 4294967295
    free(w)
    if ok == 0 {
        return __nx_winerr()
    }
    return 0
}''')
for nm, fn in [('removeFile', 'DeleteFileW'), ('removeDir', 'RemoveDirectoryW')]:
    r('func ' + nm, f'''
func {nm}(path: ptr<uint8>) -> int64 {{
    var w = __nx_wpath(path)
    var ok = wincall("{fn}", w) & 4294967295
    free(w)
    if ok == 0 {{
        return __nx_winerr()
    }}
    return 0
}}''')
r('func renamePath', '''
func renamePath(from: ptr<uint8>, to: ptr<uint8>) -> int64 {
    var a = __nx_wpath(from)
    var b = __nx_wpath(to)
    // MoveFileExW(.., MOVEFILE_REPLACE_EXISTING): як rename на Linux - замінює наявний файл
    var ok = wincall("MoveFileExW", a, b, 1) & 4294967295
    free(a)
    free(b)
    if ok == 0 {
        return __nx_winerr()
    }
    return 0
}''')
r('struct Dir', '''
// var d = dirOpen("шлях"); while (name = d.next()) != null {...}; d.close()
// next() пропускає "." і ".."; ім'я дійсне до наступного next(). (FindFirstFileW/FindNextFileW)
struct Dir {
    fd: int64
    buf: ptr<uint8>
    pos: int64
    len: int64
    lastType: uint8
    name: ptr<uint8>

    func Dir.next() -> ptr<uint8> {
        while true {
            if self.pos == 0 {
                self.pos = 1   // перший запис уже в buf (від FindFirstFileW)
            } else if (wincall("FindNextFileW", self.fd, self.buf) & 4294967295) == 0 {
                return asptr(0)
            }
            if self.name != null {
                free(self.name)
            }
            self.name = __nx_utf8(asptr(self.buf + 44))
            var a: ptr<uint32> = asptr(self.buf)
            self.lastType = 8
            if (a[0] & 16) != 0 {
                self.lastType = 4
            }
            var nm = self.name
            if !(nm[0] == 46 && (nm[1] == 0 || (nm[1] == 46 && nm[2] == 0))) {
                return nm
            }
        }
        return asptr(0)
    }

    // тип останнього запису з next(): тека?
    func Dir.lastIsDir() -> bool {
        return self.lastType == 4
    }

    func Dir.close() {
        wincall("FindClose", self.fd)
        if self.name != null {
            free(self.name)
        }
        free(self.buf)
        free(self)
    }
}''')
r('func dirOpen', '''
// null, якщо теки нема
func dirOpen(path: ptr<uint8>) -> ptr<Dir> {
    var pat = pathJoin(path, "*")
    var w = __nx_wpath(pat)
    free(pat)
    var buf: ptr<uint8> = asptr(alloc(600))
    var h = wincall("FindFirstFileW", w, buf)
    free(w)
    if h == -1 {
        free(buf)
        return asptr(0)
    }
    var d = new(Dir)
    d.fd = h
    d.buf = buf
    return d
}''')
r('func nowNanos', '''
// наносекунди з 1970 (реальний годинник; FILETIME - сотні нс з 1601)
func nowNanos() -> int64 {
    var ft = stackbuf(8)
    wincall("GetSystemTimePreciseAsFileTime", ft)
    var p: ptr<int64> = asptr(ft)
    return (p[0] - 116444736000000000) * 100
}''')
r('func monoNanos', '''
// наносекунди монотонного годинника (QueryPerformanceCounter)
func monoNanos() -> int64 {
    var b = stackbuf(16)
    var p: ptr<int64> = asptr(b)
    wincall("QueryPerformanceCounter", b)
    wincall("QueryPerformanceFrequency", b + 8)
    var c = p[0]
    var f = p[1]
    return (c / f) * 1000000000 + (c % f) * 1000000000 / f
}''')
r('func sleepMs', '''
func sleepMs(ms: int64) {
    wincall("Sleep", ms)
}''')
r('func pid', '''
func pid() -> int64 {
    return wincall("GetCurrentProcessId") & 4294967295
}''')
r('func cwd', '''
// поточна тека (alloc) у вигляді /X:/тека/... (шляхи всередині програми - як на Unix; прелюдія
// прибирає перший '/' перед літерою диска, коли передає шлях у Windows API)
func cwd() -> ptr<uint8> {
    var buf: ptr<uint16> = asptr(alloc(65536))
    if buf == null {
        __nx_oom()
    }
    var n = wincall("GetCurrentDirectoryW", 32767, buf) & 4294967295
    if n == 0 {
        free(buf)
        return strCat("/", "")
    }
    var s = __nx_unixpath(__nx_utf8(buf))
    free(buf)
    return s
}''')
r('func exePath', '''
// повний шлях до виконуваного файла цієї програми (alloc, /X:/...) або null
func exePath() -> ptr<uint8> {
    var buf: ptr<uint16> = asptr(alloc(65536))
    if buf == null {
        __nx_oom()
    }
    var n = wincall("GetModuleFileNameW", 0, buf, 32767) & 4294967295
    if n == 0 {
        free(buf)
        return asptr(0)
    }
    var s = __nx_unixpath(__nx_utf8(buf))
    free(buf)
    return s
}''')
r('func fileSetExec', '''
// зробити файл виконуваним: на Windows виконуваність - за розширенням .exe, тож нічого
func fileSetExec(path: ptr<uint8>) -> int64 {
    return 0
}''')
r('func exit', '''
func exit(code: int64) {
    wincall("ExitProcess", code)
}''')
WINNET = '''
// ---------- Windows: мережа (Winsock, ws2_32.dll) ----------
// Сокет Windows (SOCKET) - теж дескриптор ядра, але ReadFile/WriteFile/CloseHandle для нього
// ненадійні (overlapped-сокети, шари LSP). Рішення: fdRead/fdWrite/fdClose/pollIn спершу
// питають «це сокет?» (getsockopt SO_TYPE: для будь-чого іншого - WSAENOTSOCK) і для сокетів
// кличуть recv/send/closesocket/select. Питають лише після першого WSAStartup: доки програма не
// торкалась мережі, сокетів у неї немає, і файли не платять нічого. Без реєстру й міток у числі
// дескриптора - тож так само працюють і сокети, створені в обхід прелюдії
// (wincall("ws2_32.dll!socket", ...)). Помилки - у -errno Linux (__nx_wsamap), бо на ці коди
// спираються lib/sys і програми (-111 відмовлено, -110 тайм-аут, -104 скинуто...).
var __nx_wsa_on: int32 = 0
var __nx_wsa_lock: int32 = 0

// WSAStartup(2.2) один раз - ліниво, з першої мережевої функції; false - Winsock недоступний
func __nx_wsa() -> bool {
    if atomicLoad(addr(__nx_wsa_on)) != 0 {
        return true
    }
    __nx_lock(addr(__nx_wsa_lock))
    if atomicLoad(addr(__nx_wsa_on)) == 0 {
        var d: ptr<uint8> = asptr(alloc(512))   // WSADATA (408 байтів на x64)
        if __nx_i32(wincall("ws2_32.dll!WSAStartup", 514, d)) == 0 {
            atomicStore(addr(__nx_wsa_on), 1)
        }
        free(d)
    }
    __nx_unlock(addr(__nx_wsa_lock))
    return atomicLoad(addr(__nx_wsa_on)) != 0
}

// int Winsock (молодші 32 біти rax) -> int64 зі знаком
func __nx_i32(v: int64) -> int64 {
    var x = v & 4294967295
    if x >= 2147483648 {
        x = x - 4294967296
    }
    return x
}

// код WSA -> -errno Linux
func __nx_wsamap(e: int64) -> int64 {
    if e >= 10038 && e <= 10058 {
        return 9950 - e   // WSAENOTSOCK..WSAESHUTDOWN = ENOTSOCK(88)..ESHUTDOWN(108) по порядку
    }
    if e >= 10060 && e <= 10061 {
        return 9950 - e   // ETIMEDOUT -110, ECONNREFUSED -111
    }
    if e >= 10064 && e <= 10065 {
        return 9952 - e   // EHOSTDOWN -112, EHOSTUNREACH -113
    }
    if e == 10035 {
        return -11        // WSAEWOULDBLOCK -> EAGAIN
    }
    if e == 10036 {
        return -115       // EINPROGRESS
    }
    if e == 10037 {
        return -114       // EALREADY
    }
    if e == 10004 || e == 10009 || e == 10013 || e == 10014 || e == 10022 || e == 10024 {
        return 10000 - e  // EINTR, EBADF, EACCES, EFAULT, EINVAL, EMFILE
    }
    return -5
}

func __nx_wsaerr() -> int64 {
    return __nx_wsamap(wincall("ws2_32.dll!WSAGetLastError") & 4294967295)
}

// це сокет? (див. вище; 0..2 - стандартні потоки, не сокети)
func __nx_issock(fd: int64) -> bool {
    if fd <= 2 || atomicLoad(addr(__nx_wsa_on)) == 0 {
        return false
    }
    var v: int32 = 0
    var len: int32 = 4
    return __nx_i32(wincall("ws2_32.dll!getsockopt", fd, 65535, 4104, addr(v), addr(len))) == 0
}

// socket(af, type, proto) -> fd або -errno; не успадковується дочірніми процесами (як SOCK_CLOEXEC)
func __nx_socket(af: int64, ty: int64, proto: int64) -> int64 {
    if !__nx_wsa() {
        return -97
    }
    var s = wincall("ws2_32.dll!socket", af, ty, proto)
    if s == -1 {
        return __nx_wsaerr()
    }
    wincall("SetHandleInformation", s, 1, 0)
    return s
}

// закрити сокет, не зіпсувавши код помилки r (повертає r)
func __nx_sockfail(fd: int64, r: int64) -> int64 {
    wincall("ws2_32.dll!closesocket", fd)
    return r
}

// connect -> 0 або -errno
func __nx_connect(fd: int64, sa: ptr<uint8>, salen: int64) -> int64 {
    if __nx_i32(wincall("ws2_32.dll!connect", fd, sa, salen)) != 0 {
        return __nx_wsaerr()
    }
    return 0
}

// один send/recv: байти або -errno (recv: 0 - співрозмовник закрив)
func __nx_send(fd: int64, p: ptr<uint8>, n: int64) -> int64 {
    var k = n
    if k > 1073741824 {
        k = 1073741824
    }
    var r = __nx_i32(wincall("ws2_32.dll!send", fd, p, k, 0))
    if r < 0 {
        return __nx_wsaerr()
    }
    return r
}

func __nx_recv(fd: int64, p: ptr<uint8>, n: int64) -> int64 {
    var k = n
    if k > 1073741824 {
        k = 1073741824
    }
    var r = __nx_i32(wincall("ws2_32.dll!recv", fd, p, k, 0))
    if r < 0 {
        return __nx_wsaerr()
    }
    return r
}

// чекати готовності сокета: wr=false - дані/з'єднання, wr=true - запис або помилка (для connect).
// select, а не WSAPoll: WSAPoll старих Windows не повідомляє про невдалий connect.
// 1 - готовий, 0 - минув час (ms; -1 - без кінця), <0 - помилка
func __nx_select(fd: int64, wr: bool, ms: int64) -> int64 {
    var b = stackbuf(48)
    var a: ptr<int64> = asptr(b)          // fd_set: u_int кількість (+ вирівнювання), SOCKET[1]
    a[0] = 1
    a[1] = fd
    a[2] = 1
    a[3] = fd
    var tv: ptr<int32> = asptr(b + 32)    // timeval: секунди, мікросекунди
    var tvp: ptr<uint8> = asptr(0)
    if ms >= 0 {
        tv[0] = int32(ms / 1000)
        tv[1] = int32((ms % 1000) * 1000)
        tvp = b + 32
    }
    var r: int64 = 0
    if wr {
        r = wincall("ws2_32.dll!select", 0, 0, b, b + 16, tvp)
    } else {
        r = wincall("ws2_32.dll!select", 0, b, 0, 0, tvp)
    }
    r = __nx_i32(r)
    if r < 0 {
        return __nx_wsaerr()
    }
    return r
}

func __nx_nodelay(fd: int64) {
    var one: int32 = 1
    wincall("ws2_32.dll!setsockopt", fd, 6, 1, addr(one), 4)   // IPPROTO_TCP, TCP_NODELAY
}

// TCP-з'єднання з адресою sa (sockaddr_in або sockaddr_in6; родина - як на Linux: 2 або 10) з
// тайм-аутом ms: неблокувальний connect + select. fd (знову блокувальний, TCP_NODELAY) або
// -errno (-110 - тайм-аут). Для sys/http.
func __nx_dial(sa: ptr<uint8>, salen: int64, ms: int64) -> int64 {
    var s = stackbuf(32)
    memcpy(s, sa, salen)
    var af: int64 = 2
    if s[0] == 10 {
        af = 23        // AF_INET6 на Windows - 23 (sockaddr_in6 - ті самі 28 байтів)
        s[0] = 23
        s[1] = 0
    }
    var fd = __nx_socket(af, 1, 6)
    if fd < 0 {
        return fd
    }
    var nb: int32 = 1
    wincall("ws2_32.dll!ioctlsocket", fd, 2147772030, addr(nb))   // FIONBIO
    var r = __nx_connect(fd, s, salen)
    if r == -11 || r == -115 {
        var w = __nx_select(fd, true, ms)
        if w <= 0 {
            return __nx_sockfail(fd, -110)
        }
        var soerr: int32 = 0
        var slen: int32 = 4
        wincall("ws2_32.dll!getsockopt", fd, 65535, 4103, addr(soerr), addr(slen))   // SO_ERROR
        r = 0
        if soerr != 0 {
            r = __nx_wsamap(int64(soerr))
        }
    }
    if r < 0 {
        return __nx_sockfail(fd, r)
    }
    nb = 0
    wincall("ws2_32.dll!ioctlsocket", fd, 2147772030, addr(nb))
    __nx_nodelay(fd)
    return fd
}

// n випадкових байтів з системного ГВЧ (BCryptGenRandom, BCRYPT_USE_SYSTEM_PREFERRED_RNG)
func __nx_random(p: ptr<uint8>, n: int64) -> bool {
    var got: int64 = 0
    while got < n {
        var k = n - got
        if k > 1073741824 {
            k = 1073741824
        }
        if (wincall("bcrypt.dll!BCryptGenRandom", 0, p + got, k, 2) & 4294967295) != 0 {
            return false
        }
        got = got + k
    }
    return true
}
'''
r('func tcpListen', '''
// слухати порт (0 - будь-який вільний, дізнатись - sockPort); fd або -errno.
// SO_REUSEADDR не ставимо: на Windows він дозволяє зайняти чужий зайнятий порт.
func tcpListen(ip: uint32, port: int64) -> int64 {
    var fd = __nx_socket(2, 1, 6)
    if fd < 0 {
        return fd
    }
    var sa = stackbuf(16)
    __nx_sockaddr(sa, ip, port)
    if __nx_i32(wincall("ws2_32.dll!bind", fd, sa, 16)) != 0 {
        return __nx_sockfail(fd, __nx_wsaerr())
    }
    if __nx_i32(wincall("ws2_32.dll!listen", fd, 128)) != 0 {
        return __nx_sockfail(fd, __nx_wsaerr())
    }
    return fd
}''')
r('func sockPort', '''
// порт, на якому сокет (після tcpListen з портом 0)
func sockPort(fd: int64) -> int64 {
    var sa = stackbuf(32)
    var len: int32 = 28
    if __nx_i32(wincall("ws2_32.dll!getsockname", fd, sa, addr(len))) != 0 {
        return -1
    }
    return (int64(sa[2]) << 8) | int64(sa[3])
}''')
r('func tcpAccept', '''
func tcpAccept(fd: int64) -> int64 {
    while true {
        var c = wincall("ws2_32.dll!accept", fd, 0, 0)
        if c != -1 {
            wincall("SetHandleInformation", c, 1, 0)
            return c
        }
        var e = __nx_wsaerr()
        if e != -4 {
            return e
        }
    }
    return -1
}''')
r('func tcpConnect', '''
func tcpConnect(ip: uint32, port: int64) -> int64 {
    var fd = __nx_socket(2, 1, 6)
    if fd < 0 {
        return fd
    }
    var sa = stackbuf(16)
    __nx_sockaddr(sa, ip, port)
    var r = __nx_connect(fd, sa, 16)
    if r < 0 {
        return __nx_sockfail(fd, r)
    }
    return fd
}''')
r('func pollIn', '''
// чекати, поки в fd з'являться дані (або з'єднання для слухача); false - минув час (ms; -1 - без кінця).
// Сокет - select; канал - PeekNamedPipe раз на 1 мс; інше (файл, консоль) - дані «є» одразу.
func pollIn(fd: int64, ms: int64) -> bool {
    if __nx_issock(fd) {
        return __nx_select(fd, false, ms) > 0
    }
    var h = __nx_h(fd)
    var deadline = monoNanos() + ms * 1000000
    var avail: int32 = 0
    while true {
        avail = 0
        if (wincall("PeekNamedPipe", h, 0, 0, 0, addr(avail), 0) & 4294967295) == 0 || avail != 0 {
            return true   // не канал, канал закрито (read дасть кінець) або є дані
        }
        if ms >= 0 && monoNanos() >= deadline {
            return false
        }
        wincall("Sleep", 1)
    }
    return false
}''')
out = []
used = set()
for k, t in blocks:
    if k in R:
        # зберегти коментарі перед блоком, якщо заміна свого коментаря не має
        rt = R[k]
        out.append(rt); used.add(k)
        if k == 'func __nx_tls_init':
            pass
    else:
        out.append(t)
    if k == 'func envGet':
        out.append(WINIO.strip('\n'))
    if k == 'func ipv4':
        out.append(WINNET.strip('\n'))
missing = set(R) - used
if missing: print('НЕ ЗНАЙДЕНО:', missing, file=sys.stderr); sys.exit(1)
res = '\n'.join(out) + '\n' + tail
res = res.replace('''// Прелюдія системного бекенда x86-64 (NativeCodegenX64) - написана на самій
// NyxilumLang у системному режимі: друк значень і alloc. Компілюється разом
// із кожною програмою. Без libc: лише syscall (write 1, mmap 9).''', '''// Прелюдія системного бекенда x86-64 для Windows (NativeCodegenX64, --target windows-x64; H5).
// Той самий API, що X64Prelude.nx (Linux), але ОС - через kernel32.dll (wincall), а не syscall:
// файли - CreateFileW/ReadFile/WriteFile, пам'ять - VirtualAlloc, потоки - CreateThread, час -
// GetSystemTimePreciseAsFileTime. Шляхи й аргументи - UTF-8 (у Windows API - UTF-16).
// Мережа - Winsock (ws2_32.dll), див. «Windows: мережа». Зміни в спільній частині - в обох прелюдіях.''')
if 'syscall(' in res:
    bad = [l for l in res.split('\n') if 'syscall(' in l]
    print('лишились syscall:', bad, file=sys.stderr); sys.exit(1)
open(sys.argv[2], 'w').write(res)
print('ok', len(res.split('\n')), 'рядків')
