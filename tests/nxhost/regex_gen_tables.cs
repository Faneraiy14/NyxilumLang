// Генератор Юнікодних таблиць для nxhost/regex.c. Дані беруться прямо з
// .NET (категорії символів, блоки \p{IsXxx}, рівнозначність під (?i)), щоб
// збіг із System.Text.RegularExpressions був точний; культура інваріантна,
// як у nx. Таблиці вписуються в regex.c між GENERATED-BEGIN і GENERATED-END.
//
// Запуск (з кореня репо):  dotnet run tests/nxhost/regex_gen_tables.cs nxhost/regex.c
using System.Globalization;
using System.Reflection;
using System.Text;
using System.Text.RegularExpressions;
#pragma warning disable IL2026, IL2075

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var o = new StringBuilder();
o.Append("/* GENERATED-BEGIN */\n/* Згенеровано tests/nxhost/regex_gen_tables.cs з .NET " + Environment.Version + " - не редагувати руками */\n");

// 1. Категорії: відрізки однакової категорії в BMP
var starts = new List<int>(); var cats = new List<int>();
int prev = -1;
for (int c = 0; c < 65536; c++) {
    int cat = (int)CharUnicodeInfo.GetUnicodeCategory((char)c);
    if (cat != prev) { starts.Add(c); cats.Add(cat); prev = cat; }
}
o.Append($"#define UC_NRUNS {starts.Count}\n");
o.Append("static const uint16_t uc_run_start[UC_NRUNS] = {");
for (int i = 0; i < starts.Count; i++) o.Append((i % 12 == 0 ? "\n    " : " ") + $"0x{starts[i]:X4},");
o.Append("\n};\nstatic const uint8_t uc_run_cat[UC_NRUNS] = {");
for (int i = 0; i < cats.Count; i++) o.Append((i % 24 == 0 ? "\n    " : " ") + $"{cats[i]},");
o.Append("\n};\n");

// 2. Блоки \p{IsXxx}
var t = typeof(Regex).Assembly.GetType("System.Text.RegularExpressions.RegexCharClass")!;
var pt = (string[][])t.GetField("s_propTable", BindingFlags.Static | BindingFlags.NonPublic)!.GetValue(null)!;
pt = pt.Where(e => !e[0].StartsWith("_")).ToArray();
o.Append($"#define UC_NBLOCKS {pt.Length}\n");
o.Append("static const struct { const char *name; uint16_t lo, hi; } uc_blocks[UC_NBLOCKS] = {\n");
foreach (var e in pt) {
    if (e[1].Length > 2) throw new Exception("блок з кількома відрізками: " + e[0]);
    int lo = e[1][0], hi = e[1].Length == 2 ? e[1][1] - 1 : 0xFFFF;
    o.Append($"    {{ \"{e[0]}\", 0x{lo:X4}, 0x{hi:X4} }},\n");
}
o.Append("};\n");

// 3. Рівнозначність без урахування регістру: (?i)c збігається з d
var all = new StringBuilder();
for (int c = 0; c < 65536; c++) all.Append((char)c);
string allS = all.ToString();
var eq = new SortedDictionary<int, List<int>>();
for (int c = 0; c < 65536; c++) {
    if (c >= 0xD800 && c <= 0xDFFF) continue;
    var r = new Regex("(?i)" + Regex.Escape(((char)c).ToString()));
    var l = new List<int>();
    foreach (Match m in r.Matches(allS)) if (m.Index != c) l.Add(m.Index);
    if (l.Count > 0) eq[c] = l;
}
// групи - мають бути класами еквівалентності
var flat = new List<int>(); var keys = new List<int>(); var offs = new List<int>();
var classOf = new Dictionary<string, int>();
foreach (var kv in eq) {
    var mem = new List<int>(kv.Value) { kv.Key }; mem.Sort();
    string k = string.Join(",", mem);
    if (!classOf.TryGetValue(k, out int off)) {
        off = flat.Count; classOf[k] = off;
        flat.Add(mem.Count); flat.AddRange(mem);
    }
    keys.Add(kv.Key); offs.Add(off);
}
o.Append($"#define UC_NFOLD {keys.Count}\n");
o.Append("static const uint16_t uc_fold_char[UC_NFOLD] = {");
for (int i = 0; i < keys.Count; i++) o.Append((i % 12 == 0 ? "\n    " : " ") + $"0x{keys[i]:X4},");
o.Append("\n};\nstatic const uint16_t uc_fold_class[UC_NFOLD] = {");
for (int i = 0; i < offs.Count; i++) o.Append((i % 12 == 0 ? "\n    " : " ") + $"{offs[i]},");
o.Append($"\n}};\n/* клас: кількість, далі члени за зростанням */\nstatic const uint16_t uc_fold_members[{flat.Count}] = {{");
for (int i = 0; i < flat.Count; i++) o.Append((i % 12 == 0 ? "\n    " : " ") + $"0x{flat[i]:X4},");
o.Append("\n};\n/* GENERATED-END */");
if (args.Length != 1) { Console.Error.WriteLine("Використання: dotnet run regex_gen_tables.cs шлях/до/regex.c"); return 2; }
string src = File.ReadAllText(args[0]);
int bi = src.IndexOf("/* GENERATED-BEGIN */"), ei = src.IndexOf("/* GENERATED-END */");
if (bi < 0 || ei < bi) { Console.Error.WriteLine("у файлі нема позначок GENERATED-BEGIN/END"); return 1; }
src = src.Substring(0, bi) + o.ToString() + src.Substring(ei + "/* GENERATED-END */".Length);
File.WriteAllText(args[0], src);
Console.WriteLine($"таблиці вписано: {starts.Count} відрізків категорій, {pt.Length} блоків, {keys.Count} символів з рівнозначними");
return 0;
