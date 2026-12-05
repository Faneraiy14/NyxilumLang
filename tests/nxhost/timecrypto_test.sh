#!/bin/bash
# ============================================================
# timecrypto_test.sh - модулі time і crypto господаря: nx на Nyx (nxhost-nx) проти еталона на C
# (nxhost/time.c, crypto.c): now, today, timestamp, timeMs, sleep, formatDate, parseDate,
# secureRandomBytes, pbkdf2Native. Однакові сценарії (різні аргументи й помилки) під TZ=UTC,
# TZ=Europe/Kyiv, TZ=America/New_York, TZ=Australia/Lord_Howe, TZ=EST5EDT,M3.2.0,M11.1.0, TZ=UTC0 і без TZ;
# вивід має збігатися побайтово. Значення, що залежать від поточного часу (now, timestamp, timeMs,
# secureRandomBytes), порівнюються за формою й діапазоном; pbkdf2 - ще й з векторами RFC 6070/7914.
#
# Запуск:  NX_NEXT_C=/шлях/до/nx-next NX_NEXT_NX=/шлях/до/nx bash tests/nxhost/timecrypto_test.sh
# ============================================================
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
C="${NX_NEXT_C:-$ROOT/nxhost/build/nx-next}"
N="${NX_NEXT_NX:?NX_NEXT_NX - nx на Nyx}"
CREF_TEST=timecrypto; . "$ROOT/tests/nxhost/cref.sh"   # без C - його вивід із золота
[ -x "$N" ] || { echo "Не знайдено: $N"; exit 1; }
export NX_NO_CACHE=1
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT

cat > "$W/t.nx" <<'NXEOF'
func tryRun(label, f) {
    try {
        print(label + " -> " + toString(f()))
    } catch (e) {
        print(label + " !! " + toString(e))
    }
}

func fd(ts, fmt) {
    tryRun("formatDate(" + toString(ts) + ", " + toString(fmt) + ")", func() { return formatDate(ts, fmt) })
}

func pd(s, fmt) {
    tryRun("parseDate(" + toString(s) + ", " + toString(fmt) + ")", func() { return parseDate(s, fmt) })
}

func main() {
    // формат: усі стандартні літери й багато власних, різні миті (в т.ч. переходи DST, до 1970, далекі)
    var tss = [0, 1, -1, 86399, 951782400, 1109635200, 1711846799, 1711846800, 1711850400, 1730000000,
               1699153199, 1699153200, 1699156800, 1700000000, 2000000000, 2140000000, 2200000000, 4102444800,
               -86400, -2208988800, -62135596800, 253402300799, 1e12, 1.9, -1.9]
    var fmts = ["", "d", "D", "f", "F", "g", "G", "m", "M", "o", "O", "r", "R", "s", "t", "T", "u", "U", "y", "Y",
                "x", "yyyy-MM-dd HH:mm:ss", "yy/M/d h:m:s t tt", "dddd ddd dd d MMMM MMM MM M", "hh:mm tt",
                "zzz zz z K", "'lit' \"x y\" \\q %d", "fffffff FFFFFFF ff F", "gg g", "yyyyy yyy y", "a b c",
                "'abc", "%", "%%", "\\", "ffffffff", "H:mm:ss.fff"]
    for ts in tss {
        for fmt in fmts {
            fd(ts, fmt)
        }
        tryRun("formatDate(" + toString(ts) + ")", func() { return formatDate(ts) })
    }
    fd(null, "G")
    fd("123", "s")
    fd("abc", "s")
    fd(true, "s")
    fd(253402300800, "s")
    fd(-62135596801, "s")
    fd(1e30, "s")
    fd(-1e30, "s")
    fd([1], "s")
    fd(86400.7, null)
    fd(5, 5)
    tryRun("formatDate()", func() { return formatDate() })

    // розбір: стандартні, власні, помилки, чужі формати, DST (пропущений/неоднозначний час)
    var strs = [["2024-03-31 03:30:00", "yyyy-MM-dd HH:mm:ss"], ["2024-03-31 04:30:00", "yyyy-MM-dd HH:mm:ss"],
                ["2024-10-27 03:30:00", "yyyy-MM-dd HH:mm:ss"], ["2024-03-10 02:30:00", "yyyy-MM-dd HH:mm:ss"],
                ["2024-11-03 01:30:00", "yyyy-MM-dd HH:mm:ss"], ["2024-02-30 00:00:00", "yyyy-MM-dd HH:mm:ss"],
                ["2024-02-29", "yyyy-MM-dd"], ["2023-02-29", "yyyy-MM-dd"], ["0001-01-01", "yyyy-MM-dd"],
                ["9999-12-31 23:59:59", "yyyy-MM-dd HH:mm:ss"], ["0000-01-01", "yyyy-MM-dd"],
                ["1969-07-20 20:17:40", "yyyy-MM-dd HH:mm:ss"], ["1900-01-01", "yyyy-MM-dd"], ["1850-06-01", "yyyy-MM-dd"],
                ["2500-07-01 12:00", "yyyy-MM-dd HH:mm"], ["2100-01-01 00:00", "yyyy-MM-dd HH:mm"],
                ["01/15/2024", "d"], ["01/15/2024 10:30", "g"], ["01/15/2024 10:30:45", "G"],
                ["Monday, 15 January 2024", "D"], ["Monday, 15 January 2024 10:30", "f"],
                ["Monday, 15 January 2024 10:30:45", "F"], ["Tuesday, 15 January 2024", "D"],
                ["January 15", "m"], ["10:30", "t"], ["10:30:45", "T"], ["2024-01-15T10:30:45", "s"],
                ["2024-01-15T10:30:45.1234567+02:00", "o"], ["2024-01-15T10:30:45.1234567Z", "o"],
                ["2024-01-15T10:30:45.1234567", "o"], ["Mon, 15 Jan 2024 10:30:45 GMT", "r"],
                ["2024-01-15 10:30:45Z", "u"], ["2024 January", "y"], ["x", "x"], ["", ""], ["1", "yyyy"],
                ["24-1-5", "yy-M-d"], ["50-1-5", "yy-M-d"], ["49-1-5", "yy-M-d"],
                ["10:30 PM", "hh:mm tt"], ["12:30 AM", "hh:mm tt"], ["12:30 pm", "hh:mm tt"], ["13:30 PM", "hh:mm tt"],
                ["10:30 P", "h:mm t"], ["2024-01-15 +05:30", "yyyy-MM-dd zzz"], ["2024-01-15 -08", "yyyy-MM-dd zz"],
                ["2024-01-15 +5", "yyyy-MM-dd z"], ["2024-01-15 +15:00", "yyyy-MM-dd zzz"],
                ["15 Jan 2024", "dd MMM yyyy"], ["15 jan 2024", "dd MMM yyyy"], ["15 Sept 2024", "dd MMM yyyy"],
                ["Jan 15, 2024", "MMM dd, yyyy"], ["Mon 15", "ddd dd"], ["Tue 15", "ddd dd"],
                ["12 'q'", "dd 'q'"], ["12q", "dd\\q"], ["12 %", "dd %"], ["5", "%d"], ["5", "%%"],
                ["12.5", "dd.f"], ["12.", "dd.F"], ["12.123", "dd.FFF"], ["12.12345678", "dd.ffffffff"],
                ["A.D. 2024", "g yyyy"], ["AD 2024", "g yyyy"], ["2024-01-15 10:30", "yyyy-MM-dd HH:mm:ss"],
                ["2024-01-15 10:30:00 extra", "yyyy-MM-dd HH:mm:ss"], ["2024-1-5", "yyyy-MM-dd"],
                ["2024-13-01", "yyyy-MM-dd"], ["2024-00-01", "yyyy-MM-dd"], ["2024-01-32", "yyyy-MM-dd"],
                ["2024-01-15 24:00:00", "yyyy-MM-dd HH:mm:ss"], ["2024-01-15 10:60:00", "yyyy-MM-dd HH:mm:ss"],
                ["2024-01-15 10:30:60", "yyyy-MM-dd HH:mm:ss"], ["2024-01-15 2024", "yyyy-MM-dd yyyy"],
                ["2024-01-15 2023", "yyyy-MM-dd yyyy"], [123, "yyy"], [null, "yyyy"], ["2024", null],
                ["abc", "'abc"], ["x", "\\"], ["2024-01-15", "yyyy-MM-dd'"]]
    for p in strs {
        pd(p[0], p[1])
    }
    tryRun("parseDate()", func() { return parseDate() })
    tryRun("parseDate(1)", func() { return parseDate("2024") })

    // форма значень, що залежать від часу
    var n = now()
    print("now форма: " + toString(len(n)) + " " + toString(n[4]) + toString(n[7]) + toString(n[10]) + toString(n[13]) + toString(n[16]))
    print("today форма: " + toString(len(today())) + " " + toString(today() == substring(n, 0, 10)))
    var t = timestamp()
    print("timestamp: " + toString(t > 1.7e9 && t < 4e9 && t == floor(t)))
    print("parseDate(now)==timestamp: " + toString(abs(parseDate(n, "yyyy-MM-dd HH:mm:ss") - t) <= 2))
    print("round-trip: " + toString(formatDate(parseDate("2024-05-05 05:05:05", "yyyy-MM-dd HH:mm:ss"))))
    var m = timeMs()
    sleep(60)
    var m2 = timeMs()
    print("timeMs: " + toString(m >= 0 && m < 5000 && m2 - m >= 55 && m2 - m < 400 && m == floor(m)))
    print("parseDate(HH:mm) день: " + toString(formatDate(parseDate("10:30", "HH:mm"), "yyyy-MM-dd") == today()))

    // sleep
    tryRun("sleep(0)", func() { return sleep(0) })
    tryRun("sleep(0.4)", func() { return sleep(0.4) })
    tryRun("sleep('1')", func() { return sleep("1") })
    tryRun("sleep(null)", func() { return sleep(null) })
    tryRun("sleep(-2)", func() { return sleep(-2) })
    tryRun("sleep(-1000000)", func() { return sleep(-1000000) })
    tryRun("sleep('x')", func() { return sleep("x") })
    tryRun("sleep(1e10)", func() { return sleep(1e10) })
    tryRun("sleep([])", func() { return sleep([]) })
    tryRun("sleep()", func() { return sleep() })

    // secureRandomBytes
    var r = secureRandomBytes(1000)
    var ok = len(r) == 1000
    var distinct = 0
    var seen = newMap()
    for b in r {
        if (!(b >= 0 && b <= 255 && b == floor(b))) {
            ok = false
        }
        mapSet(seen, toString(b), 1)
    }
    print("secureRandomBytes(1000): " + toString(ok) + " різних>150: " + toString(len(mapKeys(seen)) > 150))
    print("secureRandomBytes(0): " + toString(secureRandomBytes(0)))
    print("secureRandomBytes(2.7): " + toString(len(secureRandomBytes(2.7))))
    print("secureRandomBytes('5'): " + toString(len(secureRandomBytes("5"))))
    print("secureRandomBytes(null): " + toString(secureRandomBytes(null)))
    print("secureRandomBytes(1048576): " + toString(len(secureRandomBytes(1048576))))
    tryRun("srb(-1)", func() { return secureRandomBytes(-1) })
    tryRun("srb(1048577)", func() { return secureRandomBytes(1048577) })
    tryRun("srb('x')", func() { return secureRandomBytes("x") })
    tryRun("srb([])", func() { return secureRandomBytes([]) })
    tryRun("srb(1e30)", func() { return secureRandomBytes(1e30) })
    tryRun("srb()", func() { return secureRandomBytes() })

    // pbkdf2Native
    var pw = [112, 97, 115, 115, 119, 111, 114, 100]
    var salt = [115, 97, 108, 116]
    tryRun("pbkdf2 RFC6070 c=1", func() { return pbkdf2Native(pw, salt, 1, 20) })
    tryRun("pbkdf2 RFC6070 c=2", func() { return pbkdf2Native(pw, salt, 2, 20) })
    tryRun("pbkdf2 RFC6070 c=4096", func() { return pbkdf2Native(pw, salt, 4096, 20) })
    tryRun("pbkdf2 c=1 len32", func() { return pbkdf2Native(pw, salt, 1, 32) })
    tryRun("pbkdf2 c=3 len33", func() { return pbkdf2Native(pw, salt, 3, 33) })
    tryRun("pbkdf2 len1", func() { return pbkdf2Native(pw, salt, 5, 1) })
    tryRun("pbkdf2 len64", func() { return pbkdf2Native(pw, salt, 5, 64) })
    tryRun("pbkdf2 len1024", func() { return len(pbkdf2Native(pw, salt, 2, 1024)) })
    tryRun("pbkdf2 c=100000", func() { return pbkdf2Native(pw, salt, 100000, 32) })
    tryRun("pbkdf2 порожні", func() { return pbkdf2Native([], [], 3, 32) })
    tryRun("pbkdf2 порожній пароль", func() { return pbkdf2Native([], salt, 3, 32) })
    tryRun("pbkdf2 порожня сіль", func() { return pbkdf2Native(pw, [], 3, 32) })
    var long = []
    for i in 0..200 {
        append(long, i)
    }
    tryRun("pbkdf2 довгий пароль 200", func() { return pbkdf2Native(long, salt, 3, 32) })
    tryRun("pbkdf2 довгий пароль 64", func() { return pbkdf2Native(slice(long, 0, 64), salt, 3, 32) })
    tryRun("pbkdf2 довгий пароль 65", func() { return pbkdf2Native(slice(long, 0, 65), salt, 3, 32) })
    tryRun("pbkdf2 довга сіль", func() { return pbkdf2Native(pw, long, 3, 40) })
    tryRun("pbkdf2 байти по модулю", func() { return pbkdf2Native([256, -1, 300.5, 1.5, 2.5, "7", true, null], salt, 2, 16) })
    tryRun("pbkdf2 дробові", func() { return pbkdf2Native(pw, salt, 2.9, 16.9) })
    tryRun("pbkdf2 рядкові числа", func() { return pbkdf2Native(pw, salt, "2", "16") })
    tryRun("pbkdf2 iter 0", func() { return pbkdf2Native(pw, salt, 0, 16) })
    tryRun("pbkdf2 iter -1", func() { return pbkdf2Native(pw, salt, -1, 16) })
    tryRun("pbkdf2 iter 10000001", func() { return pbkdf2Native(pw, salt, 10000001, 16) })
    tryRun("pbkdf2 len 0", func() { return pbkdf2Native(pw, salt, 1, 0) })
    tryRun("pbkdf2 len 1025", func() { return pbkdf2Native(pw, salt, 1, 1025) })
    tryRun("pbkdf2 iter 'x'", func() { return pbkdf2Native(pw, salt, "x", 16) })
    tryRun("pbkdf2 len 'x'", func() { return pbkdf2Native(pw, salt, 1, "x") })
    tryRun("pbkdf2 iter [] len 'x'", func() { return pbkdf2Native(pw, salt, [], "x") })
    tryRun("pbkdf2 iter 1e30", func() { return pbkdf2Native(pw, salt, 1e30, 16) })
    tryRun("pbkdf2 пароль рядок", func() { return pbkdf2Native("pass", salt, 1, 16) })
    tryRun("pbkdf2 пароль null", func() { return pbkdf2Native(null, salt, 1, 16) })
    tryRun("pbkdf2 сіль рядок", func() { return pbkdf2Native(pw, "salt", 1, 16) })
    tryRun("pbkdf2 сіль число", func() { return pbkdf2Native(pw, 5, 1, 16) })
    tryRun("pbkdf2 елемент рядок", func() { return pbkdf2Native(["x"], salt, 1, 16) })
    tryRun("pbkdf2 елемент масив", func() { return pbkdf2Native([[1]], salt, 1, 16) })
    tryRun("pbkdf2 елемент 3e9", func() { return pbkdf2Native([3e9], salt, 1, 16) })
    tryRun("pbkdf2 мало арг", func() { return pbkdf2Native(pw, salt, 1) })
    tryRun("pbkdf2 0 арг", func() { return pbkdf2Native() })
}
NXEOF

fail=0
check() {   # $1 - підпис, $2 - TZ (значення або -)
    local tz="$2"
    local envc=(env)
    if [ "$tz" = "-" ]; then envc+=(-u TZ); else envc+=("TZ=$tz"); fi
    if [ "$tz" = "-" ] && ! have_c; then
        echo "ПРОПУЩЕНО $1: /etc/localtime у кожної машини свій, а C nx нема"; return
    fi
    local rc=0
    if have_c; then "${envc[@]}" "$C" "$W/t.nx" > "$W/c.out" 2>&1; rc=$?; python3 -I "$HERE/normdate.py" "$W/c.out" "$tz"; echo "[код $rc]" >> "$W/c.out"; fi
    cref "tz-$(printf %s "${tz:-empty}" | tr -c 'A-Za-z0-9_.-' _)" "$W/c.out"
    rc=$(tail -1 "$W/c.out" | sed -n 's/^\[код \([0-9]*\)\]$/\1/p'); sed -i '$d' "$W/c.out"
    "${envc[@]}" "$N" "$W/t.nx" > "$W/n.out" 2>&1; local rn=$?
    python3 -I "$HERE/normdate.py" "$W/n.out" "$tz"
    if [ "$(wc -l < "$W/c.out")" -lt 500 ] || grep -q '^Runtime Error' "$W/c.out"; then
        echo "ПОМИЛКА $1: сценарій не відпрацював на C:"; head -3 "$W/c.out"; fail=1; return
    fi
    if [ $rc -eq $rn ] && cmp -s "$W/c.out" "$W/n.out"; then
        echo "OK   $1 ($(wc -l < "$W/c.out") рядків)"
    else
        echo "ПОМИЛКА $1: код C=$rc Nyx=$rn"
        diff "$W/c.out" "$W/n.out" | head -15
        fail=1
    fi
}
check "TZ=UTC" UTC
check "TZ=Europe/Kyiv" Europe/Kyiv
check "TZ=America/New_York" America/New_York
check "TZ=Australia/Lord_Howe" Australia/Lord_Howe
check "TZ=Asia/Kolkata" Asia/Kolkata
check "TZ=:Europe/London" :Europe/London
check "TZ=EST5EDT,M3.2.0,M11.1.0" "EST5EDT,M3.2.0,M11.1.0"
check "TZ=CET-1CEST,M3.5.0,M10.5.0/3" "CET-1CEST,M3.5.0,M10.5.0/3"
check "TZ=UTC0" UTC0
check "TZ=Nonexistent/Zone" Nonexistent/Zone
check "TZ='' (порожній)" ""
check "без TZ (/etc/localtime)" -

# векторні перевірки pbkdf2 (RFC 6070 для HMAC-SHA1 тут не годяться; SHA-256 - відомі значення)
cat > "$W/v.nx" <<'NXEOF'
func hex(a) {
    var d = "0123456789abcdef"
    var s = ""
    for b in a {
        s = s + d[floor(b / 16)] + d[b % 16]
    }
    return s
}
func main() {
    var pw = [112, 97, 115, 115, 119, 111, 114, 100]
    var salt = [115, 97, 108, 116]
    print(hex(pbkdf2Native(pw, salt, 1, 32)))
    print(hex(pbkdf2Native(pw, salt, 2, 32)))
    print(hex(pbkdf2Native(pw, salt, 4096, 32)))
    print(hex(pbkdf2Native([112,97,115,115,119,111,114,100,80,65,83,83,87,79,82,68,112,97,115,115,119,111,114,100], [115,97,108,116,83,65,76,84,115,97,108,116,83,65,76,84,115,97,108,116,83,65,76,84,115,97,108,116,83,65,76,84,115,97,108,116], 4096, 40)))
}
NXEOF
exp="120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b
ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43
c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a
348c89dbcbd32b2f32d814b8116e84cf2b17347ebc1800181c4e2a1fb8dd53e1c635518c7dac47e9"
for who in "$C" "$N"; do
    [ "$who" = "$C" ] && ! have_c && continue
    got="$("$who" "$W/v.nx" 2>&1)"
    if [ "$got" = "$exp" ]; then echo "OK   pbkdf2 вектори (PBKDF2-HMAC-SHA256, відомі значення): $(basename "$who")"
    else echo "ПОМИЛКА pbkdf2 вектори: $who"; echo "$got"; fail=1; fi
done
[ $fail -eq 0 ] && echo "УСЕ ГАРАЗД" || { echo "ЄСТЬ РОЗБІЖНОСТІ"; exit 1; }
