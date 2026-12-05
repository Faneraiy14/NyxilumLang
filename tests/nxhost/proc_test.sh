#!/bin/bash
# nxhost: proc.c (C) проти nxhost-nx/hostproc.nx (Nyx) - вивід має збігатися побайтово.
#   NX_NEXT_C=/tmp/proc-c/nx-next NX_NEXT_NX=/tmp/proc-out/nx bash tests/nxhost/proc_test.sh
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
C="${NX_NEXT_C:-$ROOT/nxhost/build/nx-next}"
N="${NX_NEXT_NX:-/tmp/proc-out/nx}"
CREF_TEST=proc; . "$ROOT/tests/nxhost/cref.sh"   # без C - його вивід із золота
[ -x "$N" ] || { echo "нема $N"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1 TZ=UTC
WORK="$(mktemp -d)"
trap '[ -n "$KEEP" ] && { echo "$WORK"; exit; }; rm -rf "$WORK"' EXIT
cat > "$WORK/t.nx" <<'EOF'
func t(name, f) {
    try {
        print(name + " => " + toString(f()))
    } catch (e) {
        print(name + " !! " + toString(e))
    }
}
func show(name, r) {
    print(name + ": code=" + toString(r.exitCode) + " out=[" + r.stdout + "] err=[" + r.stderr + "]")
}
func om(k, v) { var m = newMap()
    mapSet(m, k, v)
    return m
}
func envm(a, b, c) { var m = newMap()
    mapSet(m, a[0], a[1])
    if b != null { mapSet(m, b[0], b[1]) }
    if c != null { mapSet(m, c[0], c[1]) }
    return m
}
func sh(s) { return procRun("sh", ["-c", s]) }

func main() {
    // --- procRun ---
    show("echo", procRun("echo", ["hi", "there"]))
    show("sh out+err", sh("echo out; echo err >&2; exit 3"))
    show("no newline", sh("printf abc; printf def >&2"))
    show("crlf", sh("printf 'a\\r\\nb\\rc\\n\\nd'"))
    show("empty", sh("true"))
    show("exit 255", sh("exit 255"))
    show("exit 256", sh("exit 256"))
    show("sigkill self", sh("kill -9 $$"))
    show("sigterm self", sh("kill -15 $$"))
    show("unicode arg", procRun("echo", ["Привіт, світе ☃ 日本"]))
    show("unicode env", procRun("sh", ["-c", "echo $UV"], om("env", envm(["UV", "значення ☃"], null, null))))
    show("cwd", procRun("pwd", [], om("cwd", "/tmp")))
    show("env order", procRun("sh", ["-c", "env | grep -v -e '^_=' -e PWD -e SHLVL -e NX_PARENT_PID | sort | grep -e ^AA -e ^BB -e ^CC"], om("env", envm(["AA", "1"], ["BB", "2"], ["CC", "3"]))))
    show("env dup", procRun("sh", ["-c", "echo $AA"], om("env", envm(["AA", "1"], null, null))))
    show("env num", procRun("sh", ["-c", "echo $AA"], om("env", envm(["AA", 42], null, null))))
    show("parent pid set", sh("test -n \"$NX_PARENT_PID\" && echo yes"))
    show("parent pid override", procRun("sh", ["-c", "test \"$NX_PARENT_PID\" != 5 && echo notfive"], om("env", envm(["NX_PARENT_PID", "5"], null, null))))
    show("rawArgs", procRun("printf", [], om("rawArgs", "[%s]\\n a \"b c\" d\\\"e")))
    show("rawArgs empty", procRun("echo", ["ignored"], om("rawArgs", "")))
    show("argv0", sh("echo $0"))
    show("no args", procRun("true"))
    show("args non-array", procRun("echo", "x"))
    show("number arg", procRun("echo", [1, 2.5, true, null]))
    // великий вивід у stdout і stderr одночасно
    var big = sh("i=0; while [ $i -lt 40000 ]; do echo 0123456789012345678901234567890123456789; echo ABCDEFGHIJABCDEFGHIJABCDEFGHIJABCDEFGHIJ >&2; i=$((i+1)); done")
    print("big: code=" + toString(big.exitCode) + " outlen=" + toString(len(big.stdout)) + " errlen=" + toString(len(big.stderr)))
    print("big head: " + substring(big.stdout, 0, 41) + substring(big.stderr, len(big.stderr) - 42, 42))
    var b2 = procRun("head", ["-c", "3000000", "/dev/zero"])
    print("zeros: " + toString(len(b2.stdout) > 0))
    // помилки запуску
    t("nonexist", func() { return procRun("no-such-program-xyz") })
    t("nonexist abs", func() { return procRun("/no/such/prog") })
    t("nonexist rel", func() { return procRun("./no/such") })
    t("empty cmd", func() { return procRun("") })
    t("null cmd", func() { return procRun(null) })
    t("no args fn", func() { return procRun() })
    t("start no args", func() { return procStart() })
    t("dir as cmd", func() { return procRun("/tmp") })
    t("bad cwd", func() { return procRun("true", [], om("cwd", "/no/such/dir")) })
    t("noexec", func() { return procRun("/etc/passwd") })
    t("number cmd", func() { return procRun(5) })
    // --- procStart та інше ---
    var p = procStart("sh", ["-c", "echo one; sleep 0.3; echo two; echo e1 >&2; exit 7"])
    t("pid positive", func() { return procPid(p) > 0 })
    t("running", func() { return procIsRunning(p) })
    t("exitCode running", func() { return procExitCode(p) })
    t("wait", func() { return procWait(p) })
    t("running after", func() { return procIsRunning(p) })
    t("exitCode after", func() { return procExitCode(p) })
    t("output", func() { return procOutput(p) })
    t("erroutput", func() { return procErrorOutput(p) })
    t("wait again", func() { return procWait(p) })
    t("write non-interactive", func() { return procWrite(p, "x") })
    t("closeInput non-interactive", func() { return procCloseInput(p) })
    t("kill finished", func() { return procKill(p) })
    t("exitCode after kill", func() { return procExitCode(p) })
    // kill
    var k = procStart("sh", ["-c", "sleep 30 & sleep 30; echo never"])
    t("k running", func() { return procIsRunning(k) })
    t("kill", func() { return procKill(k) })
    t("k wait", func() { return procWait(k) })
    t("k output", func() { return procOutput(k) })
    var k2 = procStart("sleep", ["30"])
    procKill(k2)
    t("k2 wait", func() { return procWait(k2) })
    var k3 = procStart("sh", ["-c", "trap '' TERM; sleep 30"])
    procKill(k3)
    procKill(k3)
    t("k3 wait", func() { return procWait(k3) })
    // interactive
    var c = procStart("cat", [], om("interactive", true))
    t("write", func() { return procWrite(c, "Привіт\n") })
    t("write2", func() { return procWrite(c, "part") })
    t("write num", func() { return procWrite(c, 12) })
    t("write null", func() { return procWrite(c, null) })
    t("write noarg", func() { return procWrite(c) })
    t("closeInput", func() { return procCloseInput(c) })
    t("closeInput again", func() { return procCloseInput(c) })
    t("write after close", func() { return procWrite(c, "zzz") })
    t("wait cat", func() { return procWait(c) })
    t("cat output", func() { return procOutput(c) })
    var c2 = procStart("tr", ["a-z", "A-Z"], om("interactive", true))
    procWrite(c2, "hello\nworld")
    procCloseInput(c2)
    t("tr wait", func() { return procWait(c2) })
    t("tr out", func() { return procOutput(c2) })
    // interactive: вивід як є, без обробки рядків
    var i1 = procStart("sh", ["-c", "printf 'a\\r\\nb'; printf 'x' >&2"], om("interactive", true))
    procWait(i1)
    sleep(100)
    t("i out", func() { return toString(procOutput(i1)) + "|" + toString(procErrorOutput(i1)) })
    // не interactive, з stdin з /dev/null (вхід наслідується)
    var w = procStart("sh", ["-c", "echo late"], om("interactive", false))
    t("w wait", func() { return procWait(w) })
    t("w out", func() { return procOutput(w) })
    // запис у процес, що закрив ввід (SIGPIPE не вбиває)
    var d = procStart("sh", ["-c", "exec 0<&-; sleep 0.2"], om("interactive", true))
    sleep(100)
    t("write to closed", func() { return procWrite(d, "data data data") })
    t("d wait", func() { return procWait(d) })
    // помилки хендла
    t("pid null", func() { return procPid(null) })
    t("pid num", func() { return procPid(5) })
    t("pid str", func() { return procPid("x") })
    t("wait noargs", func() { return procWait() })
    t("kill null", func() { return procKill(null) })
    t("running str", func() { return procIsRunning("s") })
    t("exitCode null", func() { return procExitCode(null) })
    t("output num", func() { return procOutput(1) })
    t("erroutput noargs", func() { return procErrorOutput() })
    t("write null h", func() { return procWrite(null, "x") })
    t("closeInput num", func() { return procCloseInput(1) })
    // проміжний вивід ще працюючого процесу
    var m = procStart("sh", ["-c", "echo first; printf partial; sleep 0.5; echo done"])
    sleep(250)
    t("mid out", func() { return procOutput(m) })
    t("mid wait", func() { return procWait(m) })
    t("final out", func() { return procOutput(m) })
    // багато запусків поспіль (потоки й дескриптори не течуть)
    var total = 0
    for i in 0..300 {
        var r = procRun("echo", [toString(i)])
        total = total + r.exitCode + len(r.stdout)
    }
    print("loop total " + toString(total))
    var hs = []
    for i in 0..30 {
        append(hs, procStart("echo", ["h" + toString(i)]))
    }
    var all = ""
    for h in hs {
        procWait(h)
        all = all + procOutput(h)
    }
    print(len(all))
}
EOF
# під NX_GC_STRESS збирач працює на кожному виділенні - зменшуємо важкі місця (вивід, цикли)
if [ -n "${NX_GC_STRESS:-}" ]; then
    sed -i -e 's/-lt 40000/-lt 300/' -e 's/for i in 0..300/for i in 0..10/' -e 's/3000000/30000/' "$WORK/t.nx"
fi
fail=0
for w in c n; do
    bin=$C; [ $w = n ] && bin=$N
    [ $w = c ] && ! have_c && continue
    mkdir -p "$WORK/$w"; ln -sfn "$ROOT/lib" "$WORK/$w/lib"
    (cd "$WORK/$w" && timeout 500 "$bin" "$WORK/t.nx" 2>&1 </dev/null; echo "exit=$?") | sed -e "s#$WORK/$w#@W@#g" > "$WORK/$w.out"
done
cref "out${NX_GC_STRESS:+.gcstress}" "$WORK/c.out"
if cmp -s "$WORK/c.out" "$WORK/n.out"; then echo "OK proc ($(wc -l < "$WORK/c.out") рядків)"
else echo "РІЗНЕ proc"; diff "$WORK/c.out" "$WORK/n.out" | head -40; fail=1; fi
[ $(wc -l < "$WORK/c.out") -gt 100 ] || { echo "підозріло короткий вивід C:"; tail "$WORK/c.out"; fail=1; }
[ $fail = 0 ] && echo "proc_test: усе збігається"
exit $fail
