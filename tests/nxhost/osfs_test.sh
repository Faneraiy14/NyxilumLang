#!/bin/bash
# nxhost: os.c/fs.c (C) проти nxhost-nx/os.nx, fs.nx (Nyx) - вивід має збігатися побайтово
# (крім значень, що залежать від часу/процесу/машини).
#   NX_NEXT_C=/tmp/osfs-c/nx-next NX_NEXT_NX=/tmp/osfs-out/nx bash tests/nxhost/osfs_test.sh
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
C="${NX_NEXT_C:-$ROOT/nxhost/build/nx-next}"
N="${NX_NEXT_NX:-/tmp/osfs-out/nx}"
CREF_TEST=osfs; . "$ROOT/tests/nxhost/cref.sh"   # без C - його вивід із золота
[ -x "$N" ] || { echo "нема $N"; exit 1; }
export NX_NO_CACHE=1 NX_HEADLESS=1 TZ=UTC
WORK="$(mktemp -d)"
trap '[ -n "$KEEP" ] && { echo "$WORK"; exit; }; chmod -R u+rwx "$WORK" 2>/dev/null; rm -rf "$WORK"' EXIT
KEEP=${KEEP:-}
mkdir -p "$WORK/c" "$WORK/n"
cat > "$WORK/t.nx" <<'EOF'
func t(name, f) {
    try {
        print(name + " => " + toString(f()))
    } catch (e) {
        print(name + " !! " + toString(e))
    }
}

func main() {
    // --- makeDir ---
    t("mk empty", func() { return makeDir("") })
    t("mk a/b/c", func() { return makeDir("a/b/c") })
    t("mk again", func() { return makeDir("a/b/c") })
    t("mk trailing", func() { return makeDir("tr/x/") })
    t("mk dotdot", func() { return makeDir("a/b/../d") })
    writeFile("file.txt", "hello")
    t("mk on file", func() { return makeDir("file.txt") })
    t("mk under file", func() { return makeDir("file.txt/sub") })
    t("mk no args", func() { return makeDir() })
    t("mk number", func() { return makeDir(5) })
    t("mk null", func() { return makeDir(null) })
    t("dirExists a/b", func() { return dirExists("a/b") })
    t("dirExists file", func() { return dirExists("file.txt") })
    t("dirExists none", func() { return dirExists("nope") })
    t("dirExists empty", func() { return dirExists("") })
    t("dirExists noargs", func() { return dirExists() })
    // --- listDir ---
    writeFile("a/b/c/f1.txt", "1")
    writeFile("a/b/c/f2.txt", "22")
    makeDir("a/b/c/sub")
    writeFile("a/b/c/sub/z.txt", "z")
    writeFile("a/b/c/.hidden", "h")
    t("list c", func() { var l = listDir("a/b/c"); if typeOf(l) == "array" { return sort(l) }; return l })
    t("list empty arg", func() { return listDir("") })
    t("list none", func() { return listDir("nope") })
    t("list file", func() { return listDir("file.txt") })
    t("list noargs", func() { return listDir() })
    t("list /proc/self/..", func() { return len(listDir("/proc/self")) > 10 })
    makeDir("locked")
    writeFile("locked/x", "x")
    // --- fileModified ---
    t("mod none", func() { return fileModified("nope") })
    t("mod dir", func() { return fileModified("a") })
    t("mod empty", func() { return fileModified("") })
    t("mod file", func() { return fileModified("file.txt") > 1000000000000 })
    t("mod noargs", func() { return fileModified() })
    // --- copyFile ---
    t("cp ok", func() { return copyFile("file.txt", "copy.txt") })
    t("cp content", func() { return readFile("copy.txt") })
    t("cp exists", func() { return copyFile("file.txt", "copy.txt") })
    t("cp to dir", func() { return copyFile("file.txt", "a") })
    t("cp empty from", func() { return copyFile("", "q") })
    t("cp empty to", func() { return copyFile("file.txt", "") })
    t("cp from none", func() { return copyFile("nope", "q") })
    t("cp from dir", func() { return copyFile("a", "q") })
    t("cp to missing dir", func() { return copyFile("file.txt", "nodir/q") })
    t("cp to under file", func() { return copyFile("file.txt", "file.txt/q") })
    t("cp noargs", func() { return copyFile("file.txt") })
    var big = ""
    for i in 0..3000 { big = big + "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n" }
    writeFile("big.txt", big)
    t("cp big", func() { return copyFile("big.txt", "big2.txt") })
    t("cp big same", func() { return readFile("big2.txt") == big })
    // --- movePath ---
    t("mv ok", func() { return movePath("copy.txt", "moved.txt") })
    t("mv content", func() { return readFile("moved.txt") })
    t("mv to exists", func() { return movePath("file.txt", "moved.txt") })
    t("mv from none", func() { return movePath("nope", "zz") })
    t("mv to missing dir", func() { return movePath("file.txt", "nodir/zz") })
    t("mv dir", func() { return movePath("a/b/c/sub", "a/b/subm") })
    t("mv dir list", func() { var l = listDir("a/b/subm"); if typeOf(l) == "array" { return sort(l) }; return l })
    t("mv noargs", func() { return movePath("file.txt") })
    t("mv empty", func() { return movePath("", "x") })
    // --- deleteDir ---
    t("del none", func() { return deleteDir("nope") })
    t("del file", func() { return deleteDir("file.txt") })
    t("del empty", func() { return deleteDir("") })
    t("del tree", func() { return deleteDir("a") })
    t("del tree exists", func() { return dirExists("a") })
    t("del noargs", func() { return deleteDir() })
    // --- os ---
    t("platform", func() { return typeOf(osPlatform()) + " " + toString(len(osPlatform()) > 0) })   // Етап 4: без імені машини - золото
    t("arch", func() { return osArchitecture() })
    t("cpu", func() { return osCpuCount() > 0 })
    t("mem>0", func() { return osMemory() > 0 })
    t("memtype", func() { return typeOf(osMemory()) })
    t("disk", func() { var d = osDiskFree("."); return typeOf(d.freeGB) + typeOf(d.totalGB) + toString(d.totalGB > 0) })
    t("disk noargs", func() { var d = osDiskFree(); return d.totalGB > 0 })
    t("proc", func() {
        var ps = osProcessList()
        var me = 0
        for p in ps { if p.name == "nx" || p.name == "nx-next" { me = me + 1 } }
        return (len(ps) > 3) + " " + (me >= 1) + " " + typeOf(ps[0].pid) + typeOf(ps[0].name) + typeOf(ps[0].memMB) + typeOf(ps[0].cpuPercent)
    })
    t("proc 1", func() { var ps = osProcessList(); for p in ps { if p.pid == 1 { return "init " + typeOf(p.name) } } return "no pid 1" })
}
EOF
cat > "$WORK/perm.nx" <<'EOF'
func t(name, f) {
    try { print(name + " => " + toString(f())) } catch (e) { print(name + " !! " + toString(e)) }
}
func main() {
    t("del ro", func() { return deleteDir("ro") })
    t("del ro still", func() { return dirExists("ro/inner") })
    t("mk in ro", func() { return makeDir("ro/new/deeper") })
    t("cp into ro", func() { return copyFile("src.txt", "ro/dst.txt") })
    t("mv into ro", func() { return movePath("src.txt", "ro/mv.txt") })
    t("list noperm", func() { return listDir("noperm") })
    t("cp unreadable", func() { return copyFile("nr.txt", "nr2.txt") })
    t("mod unreadable", func() { return fileModified("nr.txt") > 1000000000000 })
    t("del noperm", func() { return deleteDir("noperm") })
}
EOF
# підготовка для перевірки прав (скрипт мовою не вміє chmod)
prep_perm() {
    mkdir -p "$1/ro/inner" "$1/noperm"
    echo x > "$1/ro/x"; echo y > "$1/ro/inner/y"; echo s > "$1/src.txt"; echo secret > "$1/nr.txt"
    chmod 555 "$1/ro/inner" "$1/ro"; chmod 000 "$1/noperm" "$1/nr.txt"
}
fail=0
for w in c n; do
    bin=$C; [ $w = n ] && bin=$N
    [ $w = c ] && ! have_c && continue
    mkdir -p "$WORK/$w/r" "$WORK/$w/p"; ln -sfn "$ROOT/lib" "$WORK/$w/lib"
    prep_perm "$WORK/$w/p"
    (cd "$WORK/$w/r" && timeout 60 "$bin" "$WORK/t.nx" 2>&1 </dev/null) | sed -e "s#$WORK/$w#@W@#g" > "$WORK/$w.t.out"
    (cd "$WORK/$w/p" && timeout 60 "$bin" "$WORK/perm.nx" 2>&1 </dev/null) | sed -e "s#$WORK/$w#@W@#g" > "$WORK/$w.perm.out"
done
SETS="t perm"
# root обходить chmod 000/555 - перевірка прав без C (золото записано не від root) не має сенсу
if ! have_c && [ "$(id -u)" = 0 ]; then SETS="t"; echo "ПРОПУЩЕНО perm: root, а еталон C - золото не від root"; fi
for s in $SETS; do cref "$s.out" "$WORK/c.$s.out"; done
for s in $SETS; do
    if cmp -s "$WORK/c.$s.out" "$WORK/n.$s.out"; then echo "OK $s ($(wc -l < "$WORK/c.$s.out") рядків)"
    else echo "РІЗНЕ $s"; diff "$WORK/c.$s.out" "$WORK/n.$s.out" | head -30; fail=1; fi
done
# sanity: не порожній вивід
[ $(wc -l < "$WORK/c.t.out") -gt 60 ] || { echo "підозріло короткий вивід C:"; head "$WORK/c.t.out"; fail=1; }
[ $fail = 0 ] && echo "osfs_test: усе збігається"
exit $fail
