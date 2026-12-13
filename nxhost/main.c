/* nx-next - новий `nx` на nyxvm (SELFHOST_ROADMAP.md H3.1; H8 крок 11 - стає типовим nx,
 * C#-nx заморожено, тег cs-final). У релізах бінарник зветься `nx`.
 *
 *   nx-next                                 - REPL (tools/nxrepl)
 *   nx-next файл.nx|файл.nxb [аргументи]   - як `nx файл [аргументи]`
 *   nx-next run файл [аргументи]           - те саме
 *   nx-next build --bytecode файл.nx [-o файл.nxb]
 *   nx-next format|lint|check|ast файл     - tools/nxfmt, nxlint, nxcheck
 *   nx-next install|uninstall|update ...   - tools/nxpkg
 *   nx-next compile-native ...             - tools/nxc
 *   NX_SANDBOX=1                           - пісочниця (sandbox.c)
 *
 * Поведінка як у Nx.cs (RunFile): вивід програми в stdout, необроблена
 * помилка (і помилка розбору чи компіляції) - "Runtime Error: ..." і код 1,
 * exit(n) - код n, нема файлу - "Error: Cannot find file '...'" і код 1.
 * .nxb впізнається за сигнатурою "NXB\0", а не за розширенням. import -
 * як у C#: відносно файлу, nx_modules/ з підйомом до кореня, NX_PATH, тека
 * lib/ поруч із nx-next (або вшита в nyxvm стандартна бібліотека).
 * Дозволено все (nyx_allow ALL): це інструмент, а не пісочниця для модів. */
#include "host.h"
#include "concurrency.h"
#include "db.h"
#include "zip.h"
#include "tar.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#define NL "\r\n"
#else
#include <sys/stat.h>
#define NL "\n"
#endif
#ifndef NXH_NO_REGEX
#include "regex.h"
#endif

int nyx_exit_code(const NyxVM *vm);   /* nyxvm: код з exit(n), -1 - не викликали */

/* H8: новий nx; C#-nx - v1.x (тег cs-final). Реліз підставляє номер з тегу: cmake -DNX_VERSION=2.0.0-beta */
#ifndef NXH_VERSION_NUM
#define NXH_VERSION_NUM "2.0.0-dev"
#endif
#define NXH_VERSION "Nx v" NXH_VERSION_NUM " (nyxvm)"
/* платформа релізу (ім'я архіву nx-<rid>) - для update-self */
#if defined(_WIN32)
#define NXH_RID "win-x64"
#elif defined(__APPLE__) && defined(__aarch64__)
#define NXH_RID "osx-arm64"
#elif defined(__APPLE__)
#define NXH_RID "osx-x64"
#elif defined(__aarch64__)
#define NXH_RID "linux-arm64"
#else
#define NXH_RID "linux-x64"
#endif

static int is_file(const char *p)
{
#ifdef _WIN32
    wchar_t *w = nxh_wide(p);
    DWORD a = GetFileAttributesW(w);
    free(w);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(p, &st) == 0 && !S_ISDIR(st.st_mode);
#endif
}

static FILE *open_utf8(const char *p, const char *mode)
{
#ifdef _WIN32
    wchar_t *w = nxh_wide(p), *m = nxh_wide(mode);
    FILE *f = _wfopen(w, m);
    free(w);
    free(m);
    return f;
#else
    return fopen(p, mode);
#endif
}

static int has_magic(const char *p)
{
    FILE *f = open_utf8(p, "rb");
    if (!f) return 0;
    unsigned char m[4];
    int ok = fread(m, 1, 4, f) == 4 && m[0] == 'N' && m[1] == 'X' && m[2] == 'B' && m[3] == 0;
    fclose(f);
    return ok;
}

/* тека lib/ поруч із nx-next (так C#-nx шукає стандартну бібліотеку) */
static char *stdlib_dir(void)
{
    char *exe = nxh_exe_path(), *dir = nxh_dirname(exe);
    free(exe);
    size_t n = strlen(dir);
    char *lib = malloc(n + 6);
    memcpy(lib, dir, n);
#ifdef _WIN32
    strcpy(lib + n, "\\lib");
#else
    strcpy(lib + n, "/lib");
#endif
    free(dir);
#ifdef _WIN32
    wchar_t *w = nxh_wide(lib);
    DWORD a = GetFileAttributesW(w);
    free(w);
    int ok = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    int ok = stat(lib, &st) == 0 && S_ISDIR(st.st_mode);
#endif
    if (ok) return lib;
    free(lib);
    return NULL;
}

/* .nx -> байти .nxb; помилка - текст у vm */
static int compile_fs(NyxVM *vm, const char *path, unsigned char **b, size_t *n)
{
    char *cwd = nxh_getcwd(), *lib = stdlib_dir(), *np = nxh_getenv("NX_PATH");
    int rc = nyx_compile_file_fs(vm, path, cwd ? cwd : "/", np, lib, b, n);
    free(cwd);
    free(lib);
    free(np);
    return rc;
}

static void register_all(NyxVM *vm)
{
    /* тести збирача (як у nyxvm_main): 1/2 - збирати на кожній безпечній точці */
    const char *st = getenv("NX_GC_STRESS");
    if (st && (*st == '1' || *st == '2')) nyx_gc_set_stress(vm, *st - '0');
    nxh_register_fs(vm);
    nxh_register_os(vm);
    nxh_register_time(vm);
    nxh_register_proc(vm);
    nxh_register_crypto(vm);
    nxh_register_db(vm);
    nxh_register_zip(vm);
    nxh_register_tar(vm);
    nxh_register_net(vm);
    nxh_register_concurrency(vm);
#ifndef NXH_NO_REGEX
    nxh_register_regex(vm);
#endif
    nxh_register_sandbox(vm);   /* NX_SANDBOX=1: readFile... ядра з перевіркою шляху */
}

static unsigned rd_u32(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }

/* кількість констант після коду (для повідомлення, як у C#) */
static unsigned count_consts(const unsigned char *b, size_t n, unsigned *code_len)
{
    *code_len = 0;
    if (n < 16) return 0;
    *code_len = rd_u32(b + 12);
    size_t off = 16 + (size_t)*code_len;
    return off + 4 <= n ? rd_u32(b + off) : 0;
}

static int cmd_build(int argc, char **argv)
{
    const char *src = NULL, *out = NULL;
    int bytecode = 0;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--bytecode")) bytecode = 1;
        else if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!src) src = argv[i];
    }
    if (!bytecode || !src) {
        printf("Використання: nx build --bytecode файл.nx [-o файл.nxb]" NL);
        return 1;
    }
    char *outp = NULL;
    if (!out) {
        /* Path.ChangeExtension(src, ".nxb") */
        size_t n = strlen(src), dot = n;
        for (size_t i = n; i > 0; i--) {
            if (src[i - 1] == '.') { dot = i - 1; break; }
            if (src[i - 1] == '/' || src[i - 1] == '\\') break;
        }
        outp = malloc(dot + 5);
        memcpy(outp, src, dot);
        strcpy(outp + dot, ".nxb");
        out = outp;
    }
    NyxVM *vm = nyx_new();
    unsigned char *b;
    size_t n;
    int rc = 0;
    if (!is_file(src)) {
        char *full = nxh_full_path(src);
        printf("Помилка збірки: Could not find file '%s'." NL, full);
        free(full);
        rc = 1;
    } else if (compile_fs(vm, src, &b, &n) != NYX_OK) {
        printf("Помилка збірки: %s" NL, nyx_error(vm));
        rc = 1;
    } else {
        FILE *f = open_utf8(out, "wb");
        int ok = f && fwrite(b, 1, n, f) == n;
        if (f && fclose(f) != 0) ok = 0;
        if (!ok) {
            printf("Помилка збірки: не вдалося записати %s" NL, out);
            rc = 1;
        } else {
            unsigned code;
            unsigned consts = count_consts(b, n, &code);
            printf("Байткод записано: %s (%u байт коду, %u констант)" NL, out, code, consts);
        }
        nyx_bytes_free(b);
    }
    nyx_free(vm);
    free(outp);
    return rc;
}

static int run_file(const char *path)
{
    NyxVM *vm = nyx_new();
    nyx_allow(vm, NYX_ALLOW_ALL);
    const char *lim = getenv("NX_GC_MAX_OBJECTS");
    if (lim && *lim) nyx_set_alloc_limit(vm, atoll(lim));
    register_all(vm);
    int rc;
    if (has_magic(path)) rc = nyx_load_file(vm, path);
    else {
        unsigned char *b;
        size_t n;
        rc = compile_fs(vm, path, &b, &n);
        if (rc == NYX_OK) {
            rc = nyx_load_bytes(vm, b, n);
            nyx_bytes_free(b);
        }
    }
    if (rc != NYX_OK) {
        printf("Runtime Error: %s" NL, nyx_error(vm));
        fflush(stdout);
        return 1;
    }
    rc = nyx_run(vm);
    int code = nyx_exit_code(vm);
    if (rc == NYX_ERR_RUNTIME || rc == NYX_ERR_LIMIT) {
        printf("Runtime Error: %s" NL, nyx_error(vm));
        fflush(stdout);
        return 1;
    }
    fflush(stdout);
    /* nyx_free не викликаємо: процес однаково завершується, а дочірні
     * процеси й потоки читання їхнього виводу хай доживають як у C# */
    return code >= 0 ? code : 0;
}

/* ---------- підкоманди-інструменти (H8 крок 11) ----------
 * Новий `nx` = nx-next. Підкоманди, які в C#-nx були вшиті, тут - окремі програми на самій
 * мові (зібрані nxc): format -> nxfmt, lint -> nxlint, check/ast -> nxcheck, install/uninstall/
 * update -> nxpkg, без аргументів -> nxrepl, compile-native -> nxc. Шукаються в $NX_TOOLS,
 * у теці tools/ поруч із nx, поруч із самим nx. nxc бере прелюдію з prelude/ поруч із собою. */
#ifdef _WIN32
#define EXE_SUFFIX ".exe"
#define DSEP "\\"
#else
#define EXE_SUFFIX ""
#define DSEP "/"
#endif

static char *join3(const char *a, const char *b, const char *c)
{
    size_t la = strlen(a), lb = strlen(b), lc = strlen(c);
    char *r = malloc(la + lb + lc + 1);
    memcpy(r, a, la);
    memcpy(r + la, b, lb);
    memcpy(r + la + lb, c, lc + 1);
    return r;
}

static char *find_tool(const char *name)
{
    char *exe = nxh_exe_path(), *dir = nxh_dirname(exe);
    free(exe);
    const char *env = getenv("NX_TOOLS");
    char *cands[3];
    int k = 0;
    if (env && *env) cands[k++] = join3(env, DSEP, name);
    char *td = join3(dir, DSEP, "tools");
    cands[k++] = join3(td, DSEP, name);
    cands[k++] = join3(dir, DSEP, name);
    free(td);
    free(dir);
    char *found = NULL;
    for (int i = 0; i < k; i++) {
        char *c = join3(cands[i], EXE_SUFFIX, "");
        if (!found && is_file(c)) found = c;
        else free(c);
        free(cands[i]);
    }
    return found;
}

#ifdef _WIN32
#include <process.h>
/* аргумент для командного рядка Windows (правила CommandLineToArgvW) */
static wchar_t *win_quote(const char *a)
{
    wchar_t *w = nxh_wide(a);
    size_t n = wcslen(w);
    int need = n == 0 || wcspbrk(w, L" \t\"") != NULL;
    if (!need) return w;
    wchar_t *r = malloc((n * 2 + 3) * sizeof(wchar_t));
    size_t o = 0, bs = 0;
    r[o++] = L'"';
    for (size_t i = 0; i < n; i++) {
        if (w[i] == L'\\') { bs++; continue; }
        if (w[i] == L'"') { while (bs) { r[o++] = L'\\'; r[o++] = L'\\'; bs--; } r[o++] = L'\\'; r[o++] = L'"'; continue; }
        while (bs) { r[o++] = L'\\'; bs--; }
        r[o++] = w[i];
    }
    while (bs) { r[o++] = L'\\'; r[o++] = L'\\'; bs--; }
    r[o++] = L'"';
    r[o] = 0;
    free(w);
    return r;
}
#else
#include <unistd.h>
#endif

/* запустити інструмент name з аргументами av[0..ac-1] (без імені програми); код його виходу */
static int run_tool(const char *name, const char *what, int ac, char **av)
{
    char *t = find_tool(name);
    if (!t) {
        fprintf(stderr, "nx: «%s» - інструмент %s" EXE_SUFFIX " не знайдено (шукаю в $NX_TOOLS, tools/ поруч із nx і поруч із nx)\n", what, name);
        return 1;
    }
    fflush(stdout);
#ifdef _WIN32
    wchar_t **wv = malloc((size_t)(ac + 2) * sizeof(wchar_t *));
    wv[0] = win_quote(t);
    for (int i = 0; i < ac; i++) wv[i + 1] = win_quote(av[i]);
    wv[ac + 1] = NULL;
    wchar_t *wt = nxh_wide(t);
    intptr_t rc = _wspawnv(_P_WAIT, wt, (const wchar_t *const *)wv);
    if (rc == -1) { fprintf(stderr, "nx: не вдалося запустити %s\n", t); return 1; }
    return (int)rc;
#else
    char **v = malloc((size_t)(ac + 2) * sizeof(char *));
    v[0] = t;
    for (int i = 0; i < ac; i++) v[i + 1] = av[i];
    v[ac + 1] = NULL;
    execv(t, v);
    fprintf(stderr, "nx: не вдалося запустити %s: %s\n", t, nxh_os_error());
    return 1;
#endif
}

/* nx update-self [--check] [--force] [--version vX] -> скрипт tools/update-self.nx (на самій мові,
 * виконується цим самим nx): аргументи скрипта - шлях до nx, версія, платформа, далі - як є */
static int cmd_update_self(int argc, char **argv)
{
    char *exe = nxh_exe_path(), *dir = nxh_dirname(exe);
    const char *env = getenv("NX_TOOLS");
    char *cands[2];
    int k = 0;
    if (env && *env) cands[k++] = join3(env, DSEP, "update-self.nx");
    char *td = join3(dir, DSEP, "tools");
    cands[k++] = join3(td, DSEP, "update-self.nx");
    free(td);
    char *script = NULL;
    for (int i = 0; i < k; i++) {
        if (!script && is_file(cands[i])) script = cands[i];
        else free(cands[i]);
    }
    if (!script) {
        fprintf(stderr, "nx: «update-self» - tools/update-self.nx не знайдено поруч із nx\n");
        return 1;
    }
    int n = argc - 2;
    char **av = malloc((size_t)(n + 4) * sizeof(char *));
    av[0] = exe;
    av[1] = NXH_VERSION_NUM;
    av[2] = NXH_RID;
    for (int i = 0; i < n; i++) av[3 + i] = argv[2 + i];
    av[3 + n] = NULL;
    nxh_script_args = av;
    nxh_script_argc = n + 3;
    char *full = nxh_full_path(script);
    nxh_script_dir = nxh_dirname(full);
    free(full);
    free(dir);
    return run_file(script);
}

/* nx compile-native файл.nx -o вихід [--target linux-x64|windows-x64] [--obj] -> nxc */
static int cmd_compile_native(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "використання: nx compile-native файл.nx -o вихід [--target linux-x64|windows-x64] [--obj]\n");
        return 1;
    }
#ifdef _WIN32
    const char *target = "windows-x64";
#else
    const char *target = "linux-x64";
#endif
    const char *out = NULL;
    int obj = 0;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "--obj")) obj = 1;
        else if (!strcmp(argv[i], "--target") && i + 1 < argc) target = argv[++i];
    }
    if (strcmp(target, "linux-x64") && strcmp(target, "windows-x64")) {
        printf("Native compile error: ціль '%s' є лише в старому nx на C# (новий nx: linux-x64, windows-x64)" NL, target);
        return 1;
    }
    char *av[10];
    int k = 0;
    av[k++] = argv[2];
    av[k++] = "-o";
    av[k++] = (char *)(out ? out : "a.out");
    if (obj) av[k++] = "--obj";
    else av[k++] = strcmp(target, "linux-x64") ? "--pe" : "--elf";
    av[k++] = "--target";
    av[k++] = (char *)target;
    /* стандартна бібліотека (import "strings") - тека lib/ поруч із nx, як при `nx файл.nx` */
    char *lib = stdlib_dir();
    if (lib) {
        av[k++] = "--lib";
        av[k++] = lib;
    }
    return run_tool("nxc", "compile-native", k, av);
}

static int cli_main(int argc, char **argv)
{
    nxh_time_init();
    nxh_concurrency_set_worker_init(register_all);
    nxh_net_set_worker_init(register_all);
#ifdef _WIN32
    /* двійковий stdout: \n усередині тексту лишається \n, як у .NET;
     * кінець рядка print nyxvm пише сама як \r\n */
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    if (argc < 2) return run_tool("nxrepl", "REPL", 0, NULL);
    const char *cmd = argv[1];
    if (!strcmp(cmd, "help") || !strcmp(cmd, "--help") || !strcmp(cmd, "-h")) {
        fputs("Використання: nx                               - REPL\n"
              "              nx файл.nx|файл.nxb [аргументи]  - виконати (або: nx run файл ...)\n"
              "              nx build --bytecode файл.nx [-o файл.nxb]\n"
              "              nx compile-native файл.nx -o програма [--target linux-x64|windows-x64] [--obj]\n"
              "              nx format|lint|check|ast файл.nx\n"
              "              nx install [owner/repo[@ref]] | uninstall ім'я | update [ім'я]\n"
              "              nx update-self [--check] [--force]  - оновити nx до нового релізу\n"
              "              nx --version\n"
              "NX_SANDBOX=1 - пісочниця: файли лише в робочій теці, без мережі й процесів\n", stdout);
        return 0;
    }
    if (argc > 2 && !strcmp(cmd, "format")) return run_tool("nxfmt", cmd, argc - 2, argv + 2);
    if (argc > 2 && !strcmp(cmd, "lint")) return run_tool("nxlint", cmd, argc - 2, argv + 2);
    if (argc > 2 && !strcmp(cmd, "check")) return run_tool("nxcheck", cmd, argc - 2, argv + 2);
    if (argc > 2 && !strcmp(cmd, "ast")) {
        char *av[2] = { "--ast", argv[2] };
        return run_tool("nxcheck", cmd, 2, av);
    }
    if (!strcmp(cmd, "install") || (argc > 2 && !strcmp(cmd, "uninstall")) || !strcmp(cmd, "update"))
        return run_tool("nxpkg", cmd, argc - 1, argv + 1);
    if (!strcmp(cmd, "compile-native")) return cmd_compile_native(argc, argv);
    if (!strcmp(cmd, "update-self")) return cmd_update_self(argc, argv);
    if (!strcmp(cmd, "--version") || !strcmp(cmd, "-v")) {
        printf("%s" NL, NXH_VERSION);
        return 0;
    }
    if (!strcmp(cmd, "build")) return cmd_build(argc, argv);
    int first = 1;
    if (!strcmp(cmd, "run") && argc > 2 && is_file(argv[2])) first = 2;
    cmd = argv[first];
    if (!is_file(cmd)) {
        printf("Error: Cannot find file '%s'" NL, cmd);
        return 1;
    }
    nxh_script_args = argv + first + 1;
    nxh_script_argc = argc - first - 1;
    char *full = nxh_full_path(cmd);
    nxh_script_dir = nxh_dirname(full);
    free(full);
    return run_file(cmd);
}

#ifdef _WIN32
/* argv у main - кодова сторінка ANSI, а nyxvm чекає UTF-8 (шляхи з
 * кирилицею): wmain дає UTF-16. */
int wmain(int argc, wchar_t **wargv)
{
    char **argv = malloc((size_t)(argc + 1) * sizeof(char *));
    for (int i = 0; i < argc; i++) argv[i] = nxh_utf8(wargv[i]);
    argv[argc] = NULL;
    return cli_main(argc, argv);
}
#else
int main(int argc, char **argv) { return cli_main(argc, argv); }
#endif
