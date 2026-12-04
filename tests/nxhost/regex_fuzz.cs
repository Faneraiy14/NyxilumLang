// Диференційний фазинг regex: еталон на .NET (tests/nxhost/regex_fuzz.sh).
// Читає випадки (regex_fuzz_gen.py), друкує для кожного всі збіги з групами і
// результат Replace - або текст помилки шаблону. Той самий формат друкує
// regex_fuzz.c для nxhost/regex.c.
//   dotnet run regex_fuzz.cs випадки.txt
using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;   // як у nx
CultureInfo.DefaultThreadCurrentCulture = CultureInfo.InvariantCulture;

static string Dec(string h)
{
    var sb = new StringBuilder();
    for (int i = 0; i + 4 <= h.Length; i += 4) sb.Append((char)Convert.ToInt32(h.Substring(i, 4), 16));
    return sb.ToString();
}
static string Enc(string s)
{
    var sb = new StringBuilder();
    foreach (char c in s) sb.Append(((int)c).ToString("X4"));
    return sb.ToString();
}

var outp = new StringBuilder();
foreach (var line in File.ReadLines(args[0]))
{
    var f = line.Split('\t');
    string pat = Dec(f[0]), inp = Dec(f[1]), rep = Dec(f[2]);
    try
    {
        // тайм-аут лише для фазингу: .NET теж буває катастрофічним
        var re = new Regex(pat, RegexOptions.None, TimeSpan.FromSeconds(2));
        var sb = new StringBuilder("M:");
        int[] nums = re.GetGroupNumbers();
        foreach (Match m in re.Matches(inp))
        {
            sb.Append(m.Index).Append(',').Append(m.Length);
            foreach (int g in nums)
            {
                if (g == 0) continue;
                var gr = m.Groups[g];
                sb.Append(gr.Success ? $"[{gr.Index},{gr.Length}]" : "[-]");
            }
            sb.Append(' ');
        }
        string r;
        try { r = Enc(re.Replace(inp, rep)); }
        catch (RegexMatchTimeoutException) { r = "TIMEOUT"; }
        catch (Exception e) { r = "E:" + e.Message; }
        outp.Append(sb).Append(" R:").Append(r).Append('\n');
    }
    catch (RegexMatchTimeoutException) { outp.Append("TIMEOUT\n"); }
    catch (Exception e) { outp.Append("E:").Append(e.Message.Replace("\n", " ")).Append('\n'); }
}
Console.Write(outp.ToString());
