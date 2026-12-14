using System.IO.Compression;
using System.Text;

namespace NyxilumLang.Runtime.Modules;

// tarExtract / tarEntries: потоковий розбір tar і tar.gz (gzip - за байтами 1f 8b). Така сама
// поведінка й тексти помилок, що в nx-next (nxhost/tar.c) і lib/sys/tar.nx; формат і захист описано
// в GUIDE. Архів із інтернету недовірений: жоден запис не потрапляє поза destDir (шляхи без "..",
// абсолютних, "X:", '\'; посилання лише всередину; ніколи не пишемо крізь символічне посилання),
// розпаковане обмежене maxBytes, записи - 200000, службові записи - 1 МБ.
internal sealed class TarExtractor
{
    const long MaxFiles = 200000, MaxMeta = 1048576, DefMax = 4294967296;
    enum St { Hdr, Data, Meta, Pad, End }

    readonly bool _extract;
    readonly string _fn;
    readonly string _dest;
    readonly long _maxBytes;
    readonly byte[] _hdr = new byte[512];
    readonly MemoryStream _meta = new();
    readonly List<string> _names = new();
    St _state = St.Hdr;
    int _hn, _zeros;
    long _remain, _pad, _total, _entries, _count, _paxSize = -1;
    int _metaKind;
    string? _longName, _longLink, _paxPath, _paxLink, _lastDir, _curPath;
    bool _curExec;
    FileStream? _out;

    TarExtractor(bool extract, string fn, string dest, long maxBytes)
    {
        _extract = extract; _fn = fn; _dest = dest;
        _maxBytes = maxBytes <= 0 ? DefMax : maxBytes;
    }

    Exception Fail(string a, string b = "", string c = "") => new Exception($"{_fn}: {a}{b}{c}");
    Exception Unsafe(string name) => Fail("підозрілий шлях у архіві ('", name, "') - можлива атака через шляхи");

    public static long Extract(string archive, string destDir, long maxBytes)
    {
        Directory.CreateDirectory(destDir);
        var t = new TarExtractor(true, "tarExtract", Path.GetFullPath(destDir), maxBytes);
        try { t.Run(archive); }
        finally { t._out?.Dispose(); }
        return t._count;
    }

    public static List<object> Entries(string archive)
    {
        var t = new TarExtractor(false, "tarEntries", "", 0);
        t.Run(archive);
        return t._names.Cast<object>().ToList();
    }

    // ---------- вхід ----------

    sealed class CountStream : Stream
    {
        readonly Stream _s; public bool Eof;
        public CountStream(Stream s) { _s = s; }
        public override int Read(byte[] b, int o, int c) { int n = _s.Read(b, o, c); if (n == 0) Eof = true; return n; }
        public override bool CanRead => true; public override bool CanSeek => false; public override bool CanWrite => false;
        public override long Length => throw new NotSupportedException();
        public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
        public override void Flush() { }
        public override long Seek(long o, SeekOrigin so) => throw new NotSupportedException();
        public override void SetLength(long v) => throw new NotSupportedException();
        public override void Write(byte[] b, int o, int c) => throw new NotSupportedException();
    }

    void Run(string path)
    {
        using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
        var b = new byte[2];
        int n = fs.Read(b, 0, 2);
        fs.Position = 0;
        var buf = new byte[65536];
        if (n == 2 && b[0] == 0x1f && b[1] == 0x8b)
        {
            var cs = new CountStream(fs);
            using var gz = new GZipStream(cs, CompressionMode.Decompress);
            try
            {
                // після кінця tar потік дочитується до кінця (.NET звіряє CRC32 і довжину в хвості gzip),
                // але не більше 1 МБ добивки - далі зупиняємось без перевірки хвоста
                int k;
                long post = 0;
                bool ended = false;
                while ((k = gz.Read(buf, 0, buf.Length)) > 0)
                {
                    if (!ended && Feed(buf, k)) ended = true;
                    if (ended && (post += k) > 1048576) break;
                }
            }
            catch (InvalidDataException e)
            {
                throw Fail(cs.Eof || e.Message.Contains("end of stream", StringComparison.OrdinalIgnoreCase)
                    ? "архів обрізано" : "пошкоджені дані gzip");
            }
            catch (EndOfStreamException)
            {
                throw Fail("архів обрізано");
            }
        }
        else
        {
            int k;
            while ((k = fs.Read(buf, 0, buf.Length)) > 0)
                if (Feed(buf, k)) break;
        }
        // чистий кінець: після кінцевих блоків або на межі запису (як GNU tar)
        if (_state != St.End && !(_state == St.Hdr && _hn == 0)) throw Fail("архів обрізано");
    }

    // ---------- числа ----------

    static long Oct(byte[] p, int off, int n)
    {
        int i = 0;
        while (i < n && p[off + i] == 32) i++;
        long v = 0; int digits = 0;
        while (i < n && p[off + i] >= '0' && p[off + i] <= '7')
        {
            if (v > 1152921504606846975L) return -1;
            v = v * 8 + (p[off + i] - '0'); digits++; i++;
        }
        if (digits == 0) return -1;
        while (i < n && (p[off + i] == 32 || p[off + i] == 0)) i++;
        return i < n ? -1 : v;
    }

    static long SizeField(byte[] p, int off, int n)
    {
        if ((p[off] & 128) == 0) return Oct(p, off, n);
        if ((p[off] & 64) != 0) return -1;
        long v = p[off] & 63;
        for (int i = 1; i < n; i++)
        {
            if (v > 36028797018963967L) return -1;
            v = v * 256 + p[off + i];
        }
        return v;
    }

    // ---------- шляхи ----------

    static bool IsAlpha(char c) => (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');

    // відносний нормалізований шлях; null - небезпечний
    static string? Norm(string name)
    {
        if (name.Length == 0) return "";
        if (name[0] == '/') return null;
        if (name.Length >= 2 && name[1] == ':' && IsAlpha(name[0])) return null;
        var sb = new StringBuilder();
        int comps = 0;
        foreach (var comp in name.Split('/'))
        {
            if (comp.IndexOf('\\') >= 0) return null;
            if (comp.IndexOf(':') >= 0 && OperatingSystem.IsWindows()) return null;
            if (comp.Length == 0 || comp == ".") continue;
            if (comp == "..") return null;
            if (sb.Length > 0) sb.Append('/');
            sb.Append(comp);
            if (++comps > 128) return null;
        }
        return sb.Length > 2048 ? null : sb.ToString();
    }

    static bool LinkOk(string rel, string target)
    {
        if (target.Length == 0 || target[0] == '/') return false;
        if (target.Length >= 2 && target[1] == ':' && IsAlpha(target[0])) return false;
        int depth = rel.Count(c => c == '/');
        bool names = false;
        foreach (var comp in target.Split('/'))
        {
            if (comp.IndexOf('\\') >= 0) return false;
            if (comp.Length == 0 || comp == ".") continue;
            if (comp == "..")
            {
                if (names) return false;
                if (--depth < 0) return false;
            }
            else names = true;
        }
        return true;
    }

    string Join(string rel) => _dest.EndsWith('/') ? _dest + rel : _dest + "/" + rel;

    // 0 - нема, 1 - звичайний файл, 2 - тека, 3 - посилання чи інше (lstat)
    static int Lstat(string p)
    {
        try
        {
            var a = File.GetAttributes(p);
            if ((a & FileAttributes.ReparsePoint) != 0) return 3;
            if ((a & FileAttributes.Directory) != 0) return 2;
            var ft = new FileInfo(p);
            return ft.Exists ? 1 : 3;
        }
        catch (FileNotFoundException) { return 0; }
        catch (DirectoryNotFoundException) { return 0; }
    }

    // індекс першої неперевіреної складової rel щодо уже перевіреної теки ld (порівняння порядкове, не
    // культурне: "e"+U+0301 і "é" - різні теки); > rel.Length - усе перевірено
    static int Common(string rel, string ld)
    {
        int j = 0, from = 0;
        while (j < rel.Length && j < ld.Length && rel[j] == ld[j])
        {
            if (rel[j] == '/') from = j + 1;
            j++;
        }
        if (j == rel.Length && (j == ld.Length || ld[j] == '/')) return j + 1;
        if (j == ld.Length && rel[j] == '/') return j + 1;
        return from;
    }

    void Walk(string rel, bool create, bool includeLast)
    {
        int n = rel.Length, from = 0;
        if (_lastDir != null && create)
        {
            from = Common(rel, _lastDir);
            if (from > n) return;       // усе вже перевірено
        }
        int i = from;
        while (i < n)
        {
            int j = rel.IndexOf('/', i);
            bool last = j < 0;
            if (last) j = n;
            if (last && !includeLast) break;
            var sub = rel.Substring(0, j);
            var full = Join(sub);
            int k = Lstat(full);
            if (k == 0)
            {
                if (!create) throw Fail("не знайдено '", rel, "'");
                if (OperatingSystem.IsWindows()) Directory.CreateDirectory(full);
                else Directory.CreateDirectory(full, (UnixFileMode)0b111_101_101);
            }
            else if (k != 2) throw Fail("'", rel, "' проходить крізь символічне посилання або файл");
            i = j + 1;
        }
        if (create)
        {
            if (includeLast) _lastDir = rel;
            else { int s = rel.LastIndexOf('/'); if (s > 0) _lastDir = rel.Substring(0, s); }
        }
    }

    void Clear(string full, string rel, bool forFile)
    {
        int k = Lstat(full);
        if (k == 0) return;
        if (k == 2) throw Fail("'", rel, "' - тека, а в архіві не тека");
        File.Delete(full);
    }

    FileStream Create(string full)
    {
        // CreateNew = O_EXCL: не йде за посиланням; наявний звичайний файл прибрано заздалегідь
        return new FileStream(full, FileMode.CreateNew, FileAccess.Write, FileShare.None);
    }

    static void Chmod(string full, bool exec)
    {
        if (OperatingSystem.IsWindows()) return;
        File.SetUnixFileMode(full, exec
            ? (UnixFileMode)0b111_101_101 : (UnixFileMode)0b110_100_100);
    }

    // ---------- автомат ----------

    long _namesBytes;

    // ім'я в список tarEntries; бюджет пам'яті на імена - 64 МБ
    void AddName(string rel)
    {
        _namesBytes += rel.Length + 16;
        if (_namesBytes > 67108864) throw Fail("імена файлів перевищують 64 МБ");
        _names.Add(rel);
    }

    void Limit(long size)
    {
        if (size < 0 || size > _maxBytes - _total)
            throw Fail($"розпаковане перевищує ліміт ({_maxBytes} байтів)");
        _total += size;
    }

    // true - кінець архіву
    bool Feed(byte[] p, int n)
    {
        int o = 0;
        while (o < n)
        {
            if (_state == St.End) return true;
            if (_state == St.Hdr)
            {
                int k = Math.Min(512 - _hn, n - o);
                Array.Copy(p, o, _hdr, _hn, k);
                _hn += k; o += k;
                if (_hn == 512) { _hn = 0; Header(); }
            }
            else
            {
                int k = (int)Math.Min(_remain, n - o);
                if (_state == St.Data) _out?.Write(p, o, k);
                else if (_state == St.Meta) _meta.Write(p, o, k);
                o += k; _remain -= k;
                if (_remain == 0) Done();
            }
        }
        return _state == St.End;
    }

    void Begin(St st, long size)
    {
        _state = st; _remain = size;
        long r = size % 512;
        _pad = r == 0 ? 0 : 512 - r;
        if (size == 0) Done();
    }

    void Skip(long size)
    {
        long r = size % 512;
        _pad = r == 0 ? 0 : 512 - r;
        _state = St.Pad; _remain = size + _pad;
        if (_remain == 0) _state = St.Hdr;
    }

    void Done()
    {
        var st = _state;
        if (st == St.Data)
        {
            if (_out != null)
            {
                _out.Dispose(); _out = null;
                Chmod(_curPath!, _curExec);
            }
            _curPath = null;
            _count++;
        }
        else if (st == St.Meta)
        {
            var data = _meta.ToArray();
            _meta.SetLength(0);
            if (_metaKind == 'L' || _metaKind == 'K')
            {
                int z = Array.IndexOf(data, (byte)0);
                var s = Encoding.UTF8.GetString(data, 0, z < 0 ? data.Length : z);
                if (_metaKind == 'L') _longName = s; else _longLink = s;
            }
            else Pax(data);
        }
        if (st != St.Pad && _pad > 0) { _state = St.Pad; _remain = _pad; return; }
        _state = St.Hdr;
    }

    void Pax(byte[] d)
    {
        int n = d.Length, i = 0;
        while (i < n)
        {
            long l = 0; int j = i;
            while (j < n && d[j] >= '0' && d[j] <= '9')
            {
                l = l * 10 + (d[j] - '0');
                if (l > 2000000) throw Fail("неправильний pax-запис");
                j++;
            }
            long end = i + l;
            if (j == i || j >= n || d[j] != ' ' || end > n || end <= j + 2 || d[end - 1] != '\n')
                throw Fail("неправильний pax-запис");
            int ks = j + 1, ke = ks;
            while (ke < end - 1 && d[ke] != '=') ke++;
            if (ke >= end - 1) throw Fail("неправильний pax-запис");
            int vs = ke + 1, vl = (int)end - 1 - vs;
            var key = Encoding.ASCII.GetString(d, ks, ke - ks);
            if (key.StartsWith("GNU.sparse", StringComparison.Ordinal)) throw Fail("розріджені файли не підтримуються");
            if (key == "path" || key == "linkpath")
            {
                if (Array.IndexOf(d, (byte)0, vs, vl) >= 0) throw Fail("нуль-байт в імені pax");
                var v = Encoding.UTF8.GetString(d, vs, vl);
                if (key == "path") _paxPath = v; else _paxLink = v;
            }
            else if (key == "size")
            {
                long sz = 0;
                if (vl == 0) throw Fail("неправильний розмір у заголовку");
                for (int k = 0; k < vl; k++)
                {
                    int c = d[vs + k];
                    if (c < '0' || c > '9' || sz > 460000000000000000L) throw Fail("неправильний розмір у заголовку");
                    sz = sz * 10 + (c - '0');
                }
                _paxSize = sz;
            }
            i = (int)end;
        }
    }

    static string CStr(byte[] p, int off, int max)
    {
        int n = 0;
        while (n < max && p[off + n] != 0) n++;
        return Encoding.UTF8.GetString(p, off, n);
    }

    static long Sum(byte[] h, bool signed)
    {
        long s = 0;
        for (int i = 0; i < 512; i++)
        {
            long c = (i >= 148 && i < 156) ? 32 : h[i];
            if (signed && c > 127) c -= 256;
            s += c;
        }
        return s;
    }

    void Header()
    {
        var h = _hdr;
        if (h.All(x => x == 0))
        {
            if (++_zeros >= 2) _state = St.End;
            return;
        }
        _zeros = 0;
        long want = Oct(h, 148, 8);
        if (want < 0 || (want != Sum(h, false) && want != Sum(h, true)))
            throw Fail("неправильна контрольна сума заголовка");
        Limit(512);   // заголовок теж рахується в ліміт: нескінченна черга порожніх записів - теж бомба
        long size = SizeField(h, 124, 12);
        if (size < 0) throw Fail("неправильний розмір у заголовку");
        int tf = h[156];
        if (tf == 'L' || tf == 'K' || tf == 'x')
        {
            if (size > MaxMeta) throw Fail("завеликий службовий запис");
            Limit(size);
            _metaKind = tf; _meta.SetLength(0);
            Begin(St.Meta, size);
            return;
        }
        if (tf == 'S') throw Fail("розріджені файли не підтримуються");
        if (tf == 'g') { Limit(size); Skip(size); return; }
        if (++_entries > MaxFiles) throw Fail("забагато записів (більше 200000)");
        string nm;
        if (_paxPath != null) { nm = _paxPath; _paxPath = null; }
        else if (_longName != null) { nm = _longName; _longName = null; }
        else
        {
            nm = CStr(h, 0, 100);
            if (h[257] == 'u' && h[258] == 's' && h[259] == 't' && h[260] == 'a' && h[261] == 'r' && h[262] == 0 && h[345] != 0)
                nm = CStr(h, 345, 155) + "/" + nm;
        }
        string lk;
        if (_paxLink != null) { lk = _paxLink; _paxLink = null; }
        else if (_longLink != null) { lk = _longLink; _longLink = null; }
        else lk = CStr(h, 157, 100);
        // ім'я з L/K/pax діє лише на цей запис, хто б його не дав
        _paxPath = _longName = _paxLink = _longLink = null;
        if (_paxSize >= 0) size = _paxSize;
        _paxSize = -1;
        long mode = Oct(h, 100, 8);
        if (mode < 0) mode = 0;
        Entry(tf, nm, lk, size, (mode & 73) != 0);
    }

    void Entry(int tf, string nm, string lk, long size, bool exec)
    {
        bool isFile = tf == '0' || tf == 0 || tf == '7';
        bool isDir = tf == '5' || (isFile && nm.Length > 0 && nm[^1] == '/');
        if (isDir) isFile = false;
        bool isSym = tf == '2', isHard = tf == '1';
        if (isHard) size = 0;
        var rel = Norm(nm) ?? throw Unsafe(nm);
        if (!isFile && !isDir && !isSym && !isHard) { Limit(size); Skip(size); return; }
        if (isFile)
        {
            if (rel.Length == 0) throw Fail("порожнє ім'я файлу в архіві");
            Limit(size);
            if (_extract)
            {
                var full = Join(rel);
                Walk(rel, true, false);
                Clear(full, rel, true);
                _out = Create(full);
                _curPath = full; _curExec = exec;
            }
            else AddName(rel);
            Begin(St.Data, size);
            return;
        }
        if (isDir)
        {
            Limit(size);
            if (_extract && rel.Length > 0) Walk(rel, true, true);
            Skip(size);
            return;
        }
        if (isSym)
        {
            if (rel.Length == 0 || !LinkOk(rel, lk))
                throw Fail("символічне посилання '", nm, "' веде за межі теки призначення або неправильне");
            Limit(size);
            if (_extract && !OperatingSystem.IsWindows())
            {
                var full = Join(rel);
                Walk(rel, true, false);
                Clear(full, rel, false);
                File.CreateSymbolicLink(full, lk);
            }
            Skip(size);
            return;
        }
        var src = Norm(lk) ?? throw Unsafe(lk);
        if (rel.Length == 0 || src.Length == 0) throw Fail("неправильне жорстке посилання '", nm, "'");
        if (_extract) { if (rel != src) Copy(src, rel, exec); _count++; }
        else { AddName(rel); _count++; }
    }

    void Copy(string srcRel, string rel, bool exec)
    {
        Walk(srcRel, false, false);
        var sfull = Join(srcRel);
        if (Lstat(sfull) != 1) throw Fail("ціль жорсткого посилання '", srcRel, "' не є розпакованим файлом");
        using var src = new FileStream(sfull, FileMode.Open, FileAccess.Read, FileShare.Read);
        var full = Join(rel);
        Walk(rel, true, false);
        Clear(full, rel, true);
        using (var dst = Create(full))
        {
            var buf = new byte[65536];
            int k;
            while ((k = src.Read(buf, 0, buf.Length)) > 0)
            {
                Limit(k);
                dst.Write(buf, 0, k);
            }
        }
        Chmod(full, exec);
    }
}
