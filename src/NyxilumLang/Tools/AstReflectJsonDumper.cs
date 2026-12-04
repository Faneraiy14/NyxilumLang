using System.Collections;
using System.Reflection;
using System.Text;
using System.Text.Json;
using NyxilumLang.AST;

namespace NyxilumLang.Tools;

// "nx dump-ast-json файл.nx" (не плутати з AstJsonDumper - то "nx ast" для anylint) - дерево розбору як JSON, механічно (рефлексією):
// кожен вузол - об'єкт {"kind": ім'я класу, <властивості з тими самими іменами>},
// списки - масиви. LiteralExpression ще має "ValueType" (Int32/Double/String/
// Boolean), бо в JSON 1 і 1.0 не розрізнити. Еталон для компілятора на мові в
// compiler/ (EMBED_ROADMAP.md, Фаза E8): його AST - мапи саме такої форми.
public static class AstReflectJsonDumper
{
    public static string Dump(ProgramNode program)
    {
        using var ms = new MemoryStream();
        using (var w = new Utf8JsonWriter(ms, new JsonWriterOptions { Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping }))
            Write(w, program);
        return Encoding.UTF8.GetString(ms.ToArray()) + "\n";
    }

    private static void Write(Utf8JsonWriter w, object? v)
    {
        switch (v)
        {
            case null: w.WriteNullValue(); return;
            case string s: w.WriteStringValue(s); return;
            case bool b: w.WriteBooleanValue(b); return;
            case int i: w.WriteNumberValue(i); return;
            case long l: w.WriteNumberValue(l); return;
            case double d: w.WriteNumberValue(d); return;
            case IDictionary: throw new Exception("словник в AST не очікувався");
            case IEnumerable e:
                w.WriteStartArray();
                foreach (var x in e) Write(w, x);
                w.WriteEndArray();
                return;
        }
        var t = v.GetType();
        w.WriteStartObject();
        w.WriteString("kind", t.Name);
        foreach (var p in t.GetProperties(BindingFlags.Public | BindingFlags.Instance))
        {
            if (p.GetIndexParameters().Length > 0) continue;
            w.WritePropertyName(p.Name);
            Write(w, p.GetValue(v));
        }
        if (v is LiteralExpression lit) w.WriteString("ValueType", lit.Value?.GetType().Name);
        w.WriteEndObject();
    }
}
