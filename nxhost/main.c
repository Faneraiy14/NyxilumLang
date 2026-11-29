/* nx-next - `nx` на nyxvm (SELFHOST_ROADMAP.md, H3.1; план - запис «H3 план»
 * у .arch/decisions.txt). Окремий бінарник поруч із C#-nx; типовою nx
 * лишається C#-версія, доки не вирішено інакше.
 *
 *   nx-next файл.nx|файл.nxb [аргументи]   - як `nx файл [аргументи]`
 *   nx-next run файл [аргументи]           - те саме
 *   nx-next build --bytecode файл.nx [-o файл.nxb]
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

#define NXH_VERSION "Nx-next (nyxvm) v0.1.0"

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
    nxh_register_net(vm);
    nxh_register_concurrency(vm);
#ifndef NXH_NO_REGEX
    nxh_register_regex(vm);
#endif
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
    if (argc < 2) {
        fputs("Використання: nx-next файл.nx|файл.nxb [аргументи]\n"
              "               nx-next run файл [аргументи]\n"
              "               nx-next build --bytecode файл.nx [-o файл.nxb]\n"
              "(REPL і решта підкоманд nx - поки лише в nx на C#)\n", stderr);
        return 1;
    }
    const char *cmd = argv[1];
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
