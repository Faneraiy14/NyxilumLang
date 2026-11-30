/* nxhost/proc.c - зовнішні процеси ОС (Runtime/Modules/ProcessModule.cs):
 * procStart, procRun, procWait, procIsRunning, procKill, procPid,
 * procExitCode, procOutput, procErrorOutput, procWrite, procCloseInput.
 *
 * Вивід дочірнього процесу читають окремі потоки ОС (як асинхронне читання
 * в .NET) - лише в буфери в C, до VM вони не торкаються: VM живе в одному
 * потоці, як і належить nyxvm. Без interactive вивід збирається рядками
 * (кожен рядок + кінець рядка ОС, як StringBuilder.AppendLine), з
 * interactive - як є, посимвольно. */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#define NL "\r\n"
#else
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <pthread.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#define NL "\n"
extern char **environ;
#endif

typedef struct {
    char *s;
    size_t n, cap;
    int eof;
} Stream;

typedef struct Proc {
    int interactive;
    Stream out, err;
    int exited, exit_code;
    int threads_alive;      /* скільки потоків читання ще працює */
#ifdef _WIN32
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE cond;
    HANDLE hproc, in_w, rd_out, rd_err;
    DWORD pid;
#else
    pthread_mutex_t lock;
    pthread_cond_t cond;
    pid_t pid;
    int in_fd, rd_out, rd_err;
#endif
} Proc;

/* Клас хендла - свій у кожній VM (воркери spawn мають свої VM, H3.2), тож
 * не глобальна змінна, а пошук у VM за іменем. */
#define PROC_CLS(vm) nyx_class_find((vm), "ProcHandle")

#ifdef _WIN32
#define LOCK(p) EnterCriticalSection(&(p)->lock)
#define UNLOCK(p) LeaveCriticalSection(&(p)->lock)
#else
#define LOCK(p) pthread_mutex_lock(&(p)->lock)
#define UNLOCK(p) pthread_mutex_unlock(&(p)->lock)
#endif

static void stream_add(Stream *s, const char *b, size_t n)
{
    if (s->n + n + 1 > s->cap) {
        s->cap = (s->n + n + 1) * 2;
        s->s = realloc(s->s, s->cap);
    }
    memcpy(s->s + s->n, b, n);
    s->n += n;
}

/* ---------- потік читання ---------- */
typedef struct { Proc *p; Stream *st; int which; } ReaderArg;

static void reader_done(Proc *p, Stream *st)
{
    LOCK(p);
    st->eof = 1;
    p->threads_alive--;
#ifdef _WIN32
    WakeAllConditionVariable(&p->cond);
#else
    pthread_cond_broadcast(&p->cond);
#endif
    UNLOCK(p);
}

#ifdef _WIN32
static DWORD WINAPI reader_main(LPVOID arg)
{
    ReaderArg a = *(ReaderArg *)arg;
    free(arg);
    HANDLE h = a.which ? a.p->rd_err : a.p->rd_out;
    char buf[4096];
    DWORD n;
    while (ReadFile(h, buf, sizeof buf, &n, NULL) && n > 0) {
        LOCK(a.p);
        stream_add(a.st, buf, n);
        UNLOCK(a.p);
    }
    CloseHandle(h);
    reader_done(a.p, a.st);
    return 0;
}

static void start_reader(Proc *p, Stream *st, int which)
{
    ReaderArg *a = malloc(sizeof *a);
    a->p = p; a->st = st; a->which = which;
    HANDLE t = CreateThread(NULL, 0, reader_main, a, 0, NULL);
    if (t) CloseHandle(t);
    else { free(a); reader_done(p, st); }
}
#else
static void *reader_main(void *arg)
{
    ReaderArg a = *(ReaderArg *)arg;
    free(arg);
    int fd = a.which ? a.p->rd_err : a.p->rd_out;
    char buf[4096];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        LOCK(a.p);
        stream_add(a.st, buf, (size_t)n);
        UNLOCK(a.p);
    }
    close(fd);
    reader_done(a.p, a.st);
    return NULL;
}

static void start_reader(Proc *p, Stream *st, int which)
{
    ReaderArg *a = malloc(sizeof *a);
    a->p = p; a->st = st; a->which = which;
    pthread_t t;
    if (pthread_create(&t, NULL, reader_main, a) == 0) pthread_detach(t);
    else { free(a); reader_done(p, st); }
}
#endif

/* Текст потоку для скрипта (malloc). Без interactive - рядки (\n, \r\n чи
 * \r) з кінцем рядка ОС; незавершений останній рядок - лише після кінця
 * потоку. З interactive - як є, без обірваного символу UTF-8 у кінці. */
static char *stream_text(Proc *p, Stream *st)
{
    LOCK(p);
    size_t n = st->n;
    int eof = st->eof;
    char *raw = malloc(n + 1);
    if (n) memcpy(raw, st->s, n);
    UNLOCK(p);
    raw[n] = 0;
    if (p->interactive) {
        if (!eof && n > 0) {
            size_t i = n, k = 0;
            while (i > 0 && k < 4 && ((unsigned char)raw[i - 1] & 0xC0) == 0x80) { i--; k++; }
            if (i > 0) {
                unsigned char c = (unsigned char)raw[i - 1];
                size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
                if (need > k + 1) raw[i - 1] = 0;
            }
        }
        return raw;
    }
    char *o = malloc(n * 2 + 3);
    size_t on = 0, start = 0;
    for (size_t i = 0; i < n; i++) {
        if (raw[i] == '\n' || raw[i] == '\r') {
            if (raw[i] == '\r' && i + 1 >= n && !eof) break;   /* можливо, далі прийде \n */
            memcpy(o + on, raw + start, i - start);
            on += i - start;
            memcpy(o + on, NL, sizeof NL - 1);
            on += sizeof NL - 1;
            if (raw[i] == '\r' && i + 1 < n && raw[i + 1] == '\n') i++;
            start = i + 1;
        }
    }
    if (eof && start < n) {
        memcpy(o + on, raw + start, n - start);
        on += n - start;
        memcpy(o + on, NL, sizeof NL - 1);
        on += sizeof NL - 1;
    }
    o[on] = 0;
    free(raw);
    return o;
}

/* ---------- стан процесу ---------- */
#ifdef _WIN32
static int check_exit(Proc *p, int block)
{
    if (p->exited) return 1;
    if (WaitForSingleObject(p->hproc, block ? INFINITE : 0) != WAIT_OBJECT_0) return 0;
    DWORD code = 0;
    GetExitCodeProcess(p->hproc, &code);
    p->exit_code = (int)code;
    p->exited = 1;
    return 1;
}
#else
static int check_exit(Proc *p, int block)
{
    if (p->exited) return 1;
    int st;
    pid_t r;
    do r = waitpid(p->pid, &st, block ? 0 : WNOHANG);
    while (r < 0 && errno == EINTR);
    if (r == 0) return 0;
    if (r < 0) { p->exited = 1; p->exit_code = -1; return 1; }
    p->exited = 1;
    p->exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? 128 + WTERMSIG(st) : -1;
    return 1;
}
#endif

/* дочекатися кінця виводу (як WaitForExit у .NET з асинхронним читанням) */
static void wait_streams(Proc *p)
{
    LOCK(p);
    while (p->threads_alive > 0) {
#ifdef _WIN32
        SleepConditionVariableCS(&p->cond, &p->lock, INFINITE);
#else
        pthread_cond_wait(&p->cond, &p->lock);
#endif
    }
    UNLOCK(p);
}

static void proc_finalize(void *ptr, void *ud)
{
    (void)ud;
    Proc *p = ptr;
    /* потоки читання ще працюють - пам'ять лишається їм (рідкісний випадок:
     * хендл живого процесу забули без procWait) */
    LOCK(p);
    int alive = p->threads_alive;
    UNLOCK(p);
    if (alive) return;
#ifdef _WIN32
    if (p->in_w) CloseHandle(p->in_w);
    if (p->hproc) CloseHandle(p->hproc);
    DeleteCriticalSection(&p->lock);
#else
    if (p->in_fd >= 0) close(p->in_fd);
    pthread_mutex_destroy(&p->lock);
    pthread_cond_destroy(&p->cond);
#endif
    free(p->out.s);
    free(p->err.s);
    free(p);
}

static int get_proc(NyxVM *vm, NyxVal v, Proc **out)
{
    *out = nyx_object_ptr(v, PROC_CLS(vm));
    if (*out) return NYX_OK;
    if (nyx_type(v) == NYX_T_NULL) return nyx_raise(vm, "Object reference not set to an instance of an object.");
    return nyx_raise(vm, "Unable to cast object to type 'NyxilumLang.Runtime.Modules.ProcessModule+ProcHandle'.");
}

/* ---------- запуск ---------- */
typedef struct {
    char *cmd;
    char **args;
    int nargs;
    int interactive;
    char *cwd;             /* NULL - поточна */
    char *raw_args;        /* NULL - нема */
    char **env_keys, **env_vals;
    int nenv;
} StartOpts;

static void opts_free(StartOpts *o)
{
    free(o->cmd);
    for (int i = 0; i < o->nargs; i++) free(o->args[i]);
    free(o->args);
    free(o->cwd);
    free(o->raw_args);
    for (int i = 0; i < o->nenv; i++) { free(o->env_keys[i]); free(o->env_vals[i]); }
    free(o->env_keys);
    free(o->env_vals);
}

/* exe - знайдений шлях до програми (NULL - як у команді) */
static int start_error_at(NyxVM *vm, const StartOpts *o, const char *exe, const char *why)
{
    char *wd = o->cwd ? NULL : nxh_getcwd();
    int rc = nxh_raisef(vm, "Не вдалося запустити процес '%s': An error occurred trying to start process '%s' with working directory '%s'. %s",
                        o->cmd, exe ? exe : o->cmd, o->cwd ? o->cwd : (wd ? wd : ""), why);
    free(wd);
    return rc;
}

static int start_error(NyxVM *vm, const StartOpts *o, const char *why) { return start_error_at(vm, o, NULL, why); }

#ifdef _WIN32
/* Аргумент для командного рядка Windows - як PasteArguments у .NET */
static void append_arg(wchar_t **buf, size_t *n, size_t *cap, const wchar_t *a)
{
    size_t al = wcslen(a);
    if (*n + al * 2 + 4 > *cap) {
        *cap = (*n + al * 2 + 4) * 2;
        *buf = realloc(*buf, *cap * sizeof(wchar_t));
    }
    wchar_t *o = *buf;
    if (*n) o[(*n)++] = L' ';
    int quote = al == 0;
    for (size_t i = 0; i < al; i++)
        if (a[i] == L' ' || a[i] == L'\t' || a[i] == L'"') quote = 1;
    if (!quote) {
        memcpy(o + *n, a, al * sizeof(wchar_t));
        *n += al;
        return;
    }
    o[(*n)++] = L'"';
    for (size_t i = 0; i < al;) {
        size_t bs = 0;
        while (i < al && a[i] == L'\\') { bs++; i++; }
        if (i == al) { for (size_t k = 0; k < bs * 2; k++) o[(*n)++] = L'\\'; break; }
        if (a[i] == L'"') { for (size_t k = 0; k < bs * 2 + 1; k++) o[(*n)++] = L'\\'; o[(*n)++] = L'"'; }
        else { for (size_t k = 0; k < bs; k++) o[(*n)++] = L'\\'; o[(*n)++] = a[i]; }
        i++;
    }
    o[(*n)++] = L'"';
}

static int env_key_eq(const wchar_t *entry, const wchar_t *key)
{
    size_t kl = wcslen(key);
    return _wcsnicmp(entry, key, kl) == 0 && entry[kl] == L'=';
}

static wchar_t *build_env(const StartOpts *o)
{
    /* копія середовища без перевизначених змінних, потім нові */
    wchar_t *cur = GetEnvironmentStringsW();
    size_t cap = 4096, n = 0;
    wchar_t *blk = malloc(cap * sizeof(wchar_t));
    wchar_t **keys = malloc((size_t)(o->nenv + 1) * sizeof(wchar_t *));
    wchar_t **vals = malloc((size_t)(o->nenv + 1) * sizeof(wchar_t *));
    for (int i = 0; i < o->nenv; i++) { keys[i] = nxh_wide(o->env_keys[i]); vals[i] = nxh_wide(o->env_vals[i]); }
    wchar_t pidbuf[32];
    swprintf(pidbuf, 32, L"%lu", (unsigned long)GetCurrentProcessId());
    keys[o->nenv] = _wcsdup(L"NX_PARENT_PID");
    vals[o->nenv] = _wcsdup(pidbuf);
    int total = o->nenv + 1;
    for (wchar_t *e = cur; e && *e; e += wcslen(e) + 1) {
        int skip = 0;
        for (int i = 0; i < total; i++) if (env_key_eq(e, keys[i])) skip = 1;
        if (skip) continue;
        size_t l = wcslen(e) + 1;
        if (n + l + 1 > cap) { cap = (n + l + 1) * 2; blk = realloc(blk, cap * sizeof(wchar_t)); }
        memcpy(blk + n, e, l * sizeof(wchar_t));
        n += l;
    }
    if (cur) FreeEnvironmentStringsW(cur);
    for (int i = 0; i < total; i++) {
        /* та сама змінна двічі (env і NX_PARENT_PID) - лишається остання */
        int later = 0;
        for (int j = i + 1; j < total; j++) if (!_wcsicmp(keys[i], keys[j])) later = 1;
        if (!later) {
            size_t l = wcslen(keys[i]) + wcslen(vals[i]) + 2;
            if (n + l + 1 > cap) { cap = (n + l + 1) * 2; blk = realloc(blk, cap * sizeof(wchar_t)); }
            n += (size_t)swprintf(blk + n, l, L"%ls=%ls", keys[i], vals[i]) + 1;
        }
        free(keys[i]);
        free(vals[i]);
    }
    free(keys);
    free(vals);
    blk[n++] = 0;
    return blk;
}

static int spawn(NyxVM *vm, StartOpts *o, Proc *p)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE out_r, out_w, err_r, err_w, in_r = NULL, in_w = NULL;
    if (!CreatePipe(&out_r, &out_w, &sa, 0)) return start_error(vm, o, nxh_os_error());
    if (!CreatePipe(&err_r, &err_w, &sa, 0)) { CloseHandle(out_r); CloseHandle(out_w); return start_error(vm, o, nxh_os_error()); }
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
    if (o->interactive) {
        CreatePipe(&in_r, &in_w, &sa, 0);
        SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
    }
    size_t cap = 256, n = 0;
    wchar_t *cl = malloc(cap * sizeof(wchar_t));
    cl[0] = 0;
    wchar_t *wc = nxh_wide(o->cmd);
    append_arg(&cl, &n, &cap, wc);
    free(wc);
    if (o->raw_args) {
        wchar_t *ra = nxh_wide(o->raw_args);
        size_t rl = wcslen(ra);
        if (n + rl + 2 > cap) { cap = n + rl + 2; cl = realloc(cl, cap * sizeof(wchar_t)); }
        if (rl) { cl[n++] = L' '; memcpy(cl + n, ra, rl * sizeof(wchar_t)); n += rl; }
        free(ra);
    } else {
        for (int i = 0; i < o->nargs; i++) {
            wchar_t *wa = nxh_wide(o->args[i]);
            append_arg(&cl, &n, &cap, wa);
            free(wa);
        }
    }
    if (n + 1 > cap) cl = realloc(cl, (n + 1) * sizeof(wchar_t));
    cl[n] = 0;
    wchar_t *env = build_env(o);
    wchar_t *wcwd = o->cwd ? nxh_wide(o->cwd) : NULL;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = o->interactive ? in_r : GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = out_w;
    si.hStdError = err_w;
    BOOL ok = CreateProcessW(NULL, cl, NULL, NULL, TRUE, CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW, env, wcwd, &si, &pi);
    char why[1024];
    if (!ok) snprintf(why, sizeof why, "%s", nxh_os_error());
    free(cl);
    free(env);
    free(wcwd);
    CloseHandle(out_w);
    CloseHandle(err_w);
    if (in_r) CloseHandle(in_r);
    if (!ok) {
        CloseHandle(out_r);
        CloseHandle(err_r);
        if (in_w) CloseHandle(in_w);
        return start_error(vm, o, why);
    }
    CloseHandle(pi.hThread);
    p->hproc = pi.hProcess;
    p->pid = pi.dwProcessId;
    p->in_w = in_w;
    p->rd_out = out_r;
    p->rd_err = err_r;
    return NYX_OK;
}

static void kill_tree(Proc *p)
{
    /* нащадки за знімком процесів ОС, потім сам процес (як Kill(entireProcessTree)) */
    DWORD *pids = malloc(sizeof(DWORD) * 4096), *ppids = malloc(sizeof(DWORD) * 4096);
    int n = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe;
        pe.dwSize = sizeof pe;
        if (Process32FirstW(snap, &pe))
            do { if (n < 4096) { pids[n] = pe.th32ProcessID; ppids[n] = pe.th32ParentProcessID; n++; } } while (Process32NextW(snap, &pe));
        CloseHandle(snap);
    }
    DWORD *tree = malloc(sizeof(DWORD) * 4097);
    int tn = 0;
    tree[tn++] = p->pid;
    for (int k = 0; k < tn; k++)
        for (int i = 0; i < n; i++)
            if (ppids[i] == tree[k] && pids[i] != tree[k] && tn < 4097) tree[tn++] = pids[i];
    TerminateProcess(p->hproc, (UINT)-1);
    for (int k = 1; k < tn; k++) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, tree[k]);
        if (h) { TerminateProcess(h, (UINT)-1); CloseHandle(h); }
    }
    free(pids);
    free(ppids);
    free(tree);
}
#else
/* Аргументи з рядка (ProcessStartInfo.Arguments на Unix): пробіли розділяють,
 * лапки "..." групують, \" - лапка, правила зворотних скісних - як у Windows. */
static char **split_raw(const char *s, int *count)
{
    int cap = 8, n = 0;
    char **v = malloc(sizeof(char *) * (size_t)cap);
    size_t sl = strlen(s);
    char *cur = malloc(sl + 1);
    size_t i = 0;
    while (i < sl) {
        while (i < sl && (s[i] == ' ' || s[i] == '\t')) i++;
        if (i >= sl) break;
        size_t cn = 0;
        int inq = 0;
        while (i < sl && (inq || (s[i] != ' ' && s[i] != '\t'))) {
            if (s[i] == '\\') {
                size_t bs = 0;
                while (i < sl && s[i] == '\\') { bs++; i++; }
                if (i < sl && s[i] == '"') {
                    for (size_t k = 0; k < bs / 2; k++) cur[cn++] = '\\';
                    if (bs % 2) { cur[cn++] = '"'; i++; }
                } else for (size_t k = 0; k < bs; k++) cur[cn++] = '\\';
            } else if (s[i] == '"') {
                if (inq && i + 1 < sl && s[i + 1] == '"') { cur[cn++] = '"'; i += 2; }
                else { inq = !inq; i++; }
            } else cur[cn++] = s[i++];
        }
        if (n + 1 >= cap) { cap *= 2; v = realloc(v, sizeof(char *) * (size_t)cap); }
        v[n] = malloc(cn + 1);
        memcpy(v[n], cur, cn);
        v[n][cn] = 0;
        n++;
    }
    free(cur);
    *count = n;
    return v;
}

static int file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && !S_ISDIR(st.st_mode);
}

static char *join_path(const char *d, const char *f)
{
    size_t a = strlen(d), b = strlen(f);
    char *r = malloc(a + b + 2);
    memcpy(r, d, a);
    size_t k = a;
    if (a && d[a - 1] != '/') r[k++] = '/';
    memcpy(r + k, f, b + 1);
    return r;
}

/* Process.ResolvePath у .NET: абсолютний - як є; тека nx; поточна тека;
 * PATH (лише виконувані). NULL - не знайдено. */
static char *resolve_exe(const char *cmd)
{
    if (cmd[0] == '/') return strdup(cmd);
    char *exe = nxh_exe_path(), *dir = nxh_dirname(exe);
    char *c = join_path(dir, cmd);
    free(exe);
    free(dir);
    if (file_exists(c)) return c;
    free(c);
    char *cwd = nxh_getcwd();
    if (cwd) {
        c = join_path(cwd, cmd);
        free(cwd);
        if (file_exists(c)) return c;
        free(c);
    }
    if (strchr(cmd, '/')) return NULL;
    const char *path = getenv("PATH");
    if (!path) return NULL;
    char *pd = strdup(path), *save = NULL;
    for (char *d = strtok_r(pd, ":", &save); d; d = strtok_r(NULL, ":", &save)) {
        c = join_path(d, cmd);
        if (file_exists(c) && access(c, X_OK) == 0) { free(pd); return c; }
        free(c);
    }
    free(pd);
    return NULL;
}

static char **build_env(const StartOpts *o)
{
    int n = 0;
    while (environ[n]) n++;
    char **e = malloc(sizeof(char *) * (size_t)(n + o->nenv + 2));
    int k = 0;
    for (int i = 0; i < n; i++) {
        int skip = !strncmp(environ[i], "NX_PARENT_PID=", 14);
        for (int j = 0; j < o->nenv && !skip; j++) {
            size_t kl = strlen(o->env_keys[j]);
            if (!strncmp(environ[i], o->env_keys[j], kl) && environ[i][kl] == '=') skip = 1;
        }
        if (!skip) e[k++] = strdup(environ[i]);
    }
    for (int j = 0; j < o->nenv; j++) {
        if (!strcmp(o->env_keys[j], "NX_PARENT_PID")) continue;
        int dup = 0;
        for (int i = j + 1; i < o->nenv; i++) if (!strcmp(o->env_keys[i], o->env_keys[j])) dup = 1;
        if (dup) continue;
        size_t l = strlen(o->env_keys[j]) + strlen(o->env_vals[j]) + 2;
        e[k] = malloc(l);
        snprintf(e[k], l, "%s=%s", o->env_keys[j], o->env_vals[j]);
        k++;
    }
    char pidbuf[64];
    snprintf(pidbuf, sizeof pidbuf, "NX_PARENT_PID=%ld", (long)getpid());
    e[k++] = strdup(pidbuf);
    e[k] = NULL;
    return e;
}

static void cloexec(int fd) { fcntl(fd, F_SETFD, FD_CLOEXEC); }

static int spawn(NyxVM *vm, StartOpts *o, Proc *p)
{
    if (!*o->cmd) return nxh_raisef(vm, "Не вдалося запустити процес '': Cannot start process because a file name has not been provided.");
    char *exe = resolve_exe(o->cmd);
    if (!exe) return start_error(vm, o, strerror(ENOENT));
    char **argv;
    int nargv;
    if (o->raw_args) {
        int nr;
        char **ra = split_raw(o->raw_args, &nr);
        argv = malloc(sizeof(char *) * (size_t)(nr + 2));
        argv[0] = strdup(o->cmd);
        for (int i = 0; i < nr; i++) argv[i + 1] = ra[i];
        free(ra);
        nargv = nr + 1;
    } else {
        argv = malloc(sizeof(char *) * (size_t)(o->nargs + 2));
        argv[0] = strdup(o->cmd);
        for (int i = 0; i < o->nargs; i++) argv[i + 1] = strdup(o->args[i]);
        nargv = o->nargs + 1;
    }
    argv[nargv] = NULL;
    char **envp = build_env(o);
    int po[2], pe[2], pi[2] = { -1, -1 }, perr[2];
    int ok = pipe(po) == 0;
    if (ok && pipe(pe) != 0) { close(po[0]); close(po[1]); ok = 0; }
    if (ok && o->interactive && pipe(pi) != 0) { close(po[0]); close(po[1]); close(pe[0]); close(pe[1]); ok = 0; }
    if (ok && pipe(perr) != 0) {
        close(po[0]); close(po[1]); close(pe[0]); close(pe[1]);
        if (pi[0] >= 0) { close(pi[0]); close(pi[1]); }
        ok = 0;
    }
    int rc = NYX_OK;
    if (!ok) rc = start_error_at(vm, o, exe, strerror(errno));
    else {
        cloexec(po[0]); cloexec(pe[0]); cloexec(perr[0]); cloexec(perr[1]);
        if (pi[1] >= 0) cloexec(pi[1]);
        pid_t pid = fork();
        if (pid == 0) {
            /* дочірній: лише async-signal-safe виклики */
            struct sigaction sa;
            memset(&sa, 0, sizeof sa);
            sa.sa_handler = SIG_DFL;
            sigaction(SIGPIPE, &sa, NULL);
            if (pi[0] >= 0) dup2(pi[0], 0);
            dup2(po[1], 1);
            dup2(pe[1], 2);
            if (o->cwd && chdir(o->cwd) != 0) {
                int e = errno;
                if (write(perr[1], &e, sizeof e) < 0) { /* нічого не вдієш */ }
                _exit(127);
            }
            execve(exe, argv, envp);
            int e = errno;
            if (write(perr[1], &e, sizeof e) < 0) { /* нічого не вдієш */ }
            _exit(127);
        }
        close(po[1]);
        close(pe[1]);
        if (pi[0] >= 0) close(pi[0]);
        close(perr[1]);
        if (pid < 0) {
            rc = start_error_at(vm, o, exe, strerror(errno));
            close(po[0]); close(pe[0]);
            if (pi[1] >= 0) close(pi[1]);
        } else {
            int e = 0;
            ssize_t r;
            do r = read(perr[0], &e, sizeof e);
            while (r < 0 && errno == EINTR);
            if (r == (ssize_t)sizeof e) {
                int st;
                waitpid(pid, &st, 0);
                rc = start_error_at(vm, o, exe, strerror(e));
                close(po[0]); close(pe[0]);
                if (pi[1] >= 0) close(pi[1]);
            } else {
                p->pid = pid;
                p->rd_out = po[0];
                p->rd_err = pe[0];
                p->in_fd = pi[1];
            }
        }
        close(perr[0]);
    }
    for (int i = 0; i < nargv; i++) free(argv[i]);
    free(argv);
    for (int i = 0; envp[i]; i++) free(envp[i]);
    free(envp);
    free(exe);
    return rc;
}

/* Kill(entireProcessTree: true): дерево нащадків (за /proc на Linux) і SIGKILL */
static void kill_tree(Proc *p)
{
    int cap = 64, n = 0;
    pid_t *tree = malloc(sizeof(pid_t) * (size_t)cap);
    tree[n++] = p->pid;
#ifdef __linux__
    int cnt = 0, pcap = 1024;
    pid_t *pids = malloc(sizeof(pid_t) * (size_t)pcap), *ppids = malloc(sizeof(pid_t) * (size_t)pcap);
    DIR *d = opendir("/proc");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            char *end;
            long pid = strtol(e->d_name, &end, 10);
            if (*end || pid <= 0) continue;
            char path[64], buf[1024];
            snprintf(path, sizeof path, "/proc/%ld/stat", pid);
            FILE *f = fopen(path, "r");
            if (!f) continue;
            size_t k = fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
            buf[k] = 0;
            char *r = strrchr(buf, ')');
            long ppid;
            char state;
            if (!r || sscanf(r + 1, " %c %ld", &state, &ppid) != 2) continue;
            if (cnt == pcap) {
                pcap *= 2;
                pids = realloc(pids, sizeof(pid_t) * (size_t)pcap);
                ppids = realloc(ppids, sizeof(pid_t) * (size_t)pcap);
            }
            pids[cnt] = (pid_t)pid;
            ppids[cnt] = (pid_t)ppid;
            cnt++;
        }
        closedir(d);
    }
    for (int k = 0; k < n; k++)
        for (int i = 0; i < cnt; i++)
            if (ppids[i] == tree[k]) {
                if (n == cap) { cap *= 2; tree = realloc(tree, sizeof(pid_t) * (size_t)cap); }
                tree[n++] = pids[i];
            }
    free(pids);
    free(ppids);
#endif
    for (int k = 0; k < n; k++) kill(tree[k], SIGKILL);
    free(tree);
}
#endif

/* procStart(команда, [аргументи]?, мапа_опцій?) -> хендл */
static int do_start(NyxVM *vm, int argc, const NyxVal *argv, Proc **out)
{
    NXH_NEED(1);
    if (nyx_type(argv[0]) == NYX_T_NULL) return nyx_raise(vm, "procStart: порожня команда");
    StartOpts o;
    memset(&o, 0, sizeof o);
    o.cmd = nxh_str(vm, argv[0]);
    if (argc > 1 && nyx_type(argv[1]) == NYX_T_ARRAY) {
        int n = nyx_array_len(argv[1]);
        o.args = malloc(sizeof(char *) * (size_t)(n > 0 ? n : 1));
        for (int i = 0; i < n; i++) o.args[i] = nxh_str(vm, nyx_array_get(argv[1], i));
        o.nargs = n;
    }
    NyxVal opts = argc > 2 && nyx_type(argv[2]) == NYX_T_MAP ? argv[2] : nyx_null();
    if (nyx_type(opts) == NYX_T_MAP) {
        NyxVal v;
        if (nyx_field_get(vm, opts, "interactive", &v) && nyx_type(v) == NYX_T_BOOL && nyx_to_bool(v)) o.interactive = 1;
        if (nyx_field_get(vm, opts, "cwd", &v) && nyx_type(v) != NYX_T_NULL) o.cwd = nxh_str(vm, v);
        if (nyx_field_get(vm, opts, "env", &v) && nyx_type(v) == NYX_T_MAP) {
            NyxVal keys = nyx_map_keys(vm, v);
            int n = nyx_array_len(keys);
            o.env_keys = malloc(sizeof(char *) * (size_t)(n > 0 ? n : 1));
            o.env_vals = malloc(sizeof(char *) * (size_t)(n > 0 ? n : 1));
            for (int i = 0; i < n; i++) {
                NyxVal k = nyx_array_get(keys, i), val = nyx_null();
                o.env_keys[i] = nxh_str(vm, k);
                nyx_field_get(vm, v, o.env_keys[i], &val);
                o.env_vals[i] = nxh_str(vm, val);
            }
            o.nenv = n;
        }
        if (nyx_field_get(vm, opts, "rawArgs", &v) && nyx_type(v) != NYX_T_NULL) o.raw_args = nxh_str(vm, v);
    }
    Proc *p = calloc(1, sizeof *p);
    p->interactive = o.interactive;
#ifdef _WIN32
    InitializeCriticalSection(&p->lock);
    InitializeConditionVariable(&p->cond);
#else
    p->in_fd = -1;
    pthread_mutex_init(&p->lock, NULL);
    pthread_cond_init(&p->cond, NULL);
#endif
    int rc = spawn(vm, &o, p);
    opts_free(&o);
    if (rc != NYX_OK) {
#ifdef _WIN32
        DeleteCriticalSection(&p->lock);
#else
        pthread_mutex_destroy(&p->lock);
        pthread_cond_destroy(&p->cond);
#endif
        free(p);
        return rc;
    }
    p->threads_alive = 2;
    start_reader(p, &p->out, 0);
    start_reader(p, &p->err, 1);
    *out = p;
    return NYX_OK;
}

NXH_FN(n_procStart)
{
    (void)ud;
    Proc *p;
    int rc = do_start(vm, argc, argv, &p);
    if (rc != NYX_OK) return rc;
    *ret = nyx_object(vm, PROC_CLS(vm), p);
    return NYX_OK;
}

NXH_FN(n_procRun)
{
    (void)ud;
    Proc *p;
    int rc = do_start(vm, argc, argv, &p);
    if (rc != NYX_OK) return rc;
    NyxVal h = nyx_object(vm, PROC_CLS(vm), p);   /* збирач звільнить разом з об'єктом */
    (void)h;
    check_exit(p, 1);
    wait_streams(p);
    char *so = stream_text(p, &p->out), *se = stream_text(p, &p->err);
    NyxVal r = nyx_struct_new(vm);
    nyx_field_set(vm, r, "exitCode", nyx_number(p->exit_code));
    nyx_field_set(vm, r, "stdout", nyx_string(vm, so));
    nyx_field_set(vm, r, "stderr", nyx_string(vm, se));
    free(so);
    free(se);
    *ret = r;
    return NYX_OK;
}

NXH_FN(n_procWait)
{
    (void)ud;
    Proc *p;
    NXH_NEED(1);
    int rc = get_proc(vm, argv[0], &p);
    if (rc != NYX_OK) return rc;
    nxh_flush(vm);
    check_exit(p, 1);
    if (!p->interactive) wait_streams(p);
    *ret = nyx_number(p->exit_code);
    return NYX_OK;
}

NXH_FN(n_procIsRunning)
{
    (void)ud;
    Proc *p;
    NXH_NEED(1);
    int rc = get_proc(vm, argv[0], &p);
    if (rc != NYX_OK) return rc;
    *ret = nyx_bool(!check_exit(p, 0));
    return NYX_OK;
}

NXH_FN(n_procKill)
{
    (void)ud;
    Proc *p;
    NXH_NEED(1);
    int rc = get_proc(vm, argv[0], &p);
    if (rc != NYX_OK) return rc;
    if (!check_exit(p, 0)) kill_tree(p);
    *ret = nyx_null();
    return NYX_OK;
}

NXH_FN(n_procPid)
{
    (void)ud;
    Proc *p;
    NXH_NEED(1);
    int rc = get_proc(vm, argv[0], &p);
    if (rc != NYX_OK) return rc;
    *ret = nyx_number((double)p->pid);
    return NYX_OK;
}

NXH_FN(n_procExitCode)
{
    (void)ud;
    Proc *p;
    NXH_NEED(1);
    int rc = get_proc(vm, argv[0], &p);
    if (rc != NYX_OK) return rc;
    *ret = check_exit(p, 0) ? nyx_number(p->exit_code) : nyx_null();
    return NYX_OK;
}

static int output(NyxVM *vm, int argc, const NyxVal *argv, NyxVal *ret, int err)
{
    Proc *p;
    NXH_NEED(1);
    int rc = get_proc(vm, argv[0], &p);
    if (rc != NYX_OK) return rc;
    char *s = stream_text(p, err ? &p->err : &p->out);
    *ret = nyx_string(vm, s);
    free(s);
    return NYX_OK;
}

NXH_FN(n_procOutput) { (void)ud; return output(vm, argc, argv, ret, 0); }
NXH_FN(n_procErrorOutput) { (void)ud; return output(vm, argc, argv, ret, 1); }

NXH_FN(n_procWrite)
{
    (void)ud;
    Proc *p;
    NXH_NEED(1);
    int rc = get_proc(vm, argv[0], &p);
    if (rc != NYX_OK) return rc;
    if (!p->interactive) return nyx_raise(vm, "procWrite: процес запущено без опції interactive: true");
    NXH_NEED(2);
    char *s = nxh_str(vm, argv[1]);
    size_t n = strlen(s), w = 0;
#ifdef _WIN32
    while (p->in_w && w < n) {
        DWORD k;
        if (!WriteFile(p->in_w, s + w, (DWORD)(n - w), &k, NULL) || k == 0) break;
        w += k;
    }
#else
    while (p->in_fd >= 0 && w < n) {
        ssize_t k = write(p->in_fd, s + w, n - w);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) break;   /* процес закрив ввід - як IOException, яку C# ковтає */
        w += (size_t)k;
    }
#endif
    free(s);
    *ret = nyx_null();
    return NYX_OK;
}

NXH_FN(n_procCloseInput)
{
    (void)ud;
    Proc *p;
    NXH_NEED(1);
    int rc = get_proc(vm, argv[0], &p);
    if (rc != NYX_OK) return rc;
#ifdef _WIN32
    if (p->in_w) { CloseHandle(p->in_w); p->in_w = NULL; }
#else
    if (p->in_fd >= 0) { close(p->in_fd); p->in_fd = -1; }
#endif
    *ret = nyx_null();
    return NYX_OK;
}

void nxh_register_proc(NyxVM *vm)
{
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);   /* запис у закритий ввід процесу - не смерть nx-next */
#endif
    nyx_class_new(vm, "ProcHandle", proc_finalize, NULL);
    nyx_register(vm, "procStart", -1, n_procStart, NULL);
    nyx_register(vm, "procRun", -1, n_procRun, NULL);
    nyx_register(vm, "procWait", -1, n_procWait, NULL);
    nyx_register(vm, "procIsRunning", -1, n_procIsRunning, NULL);
    nyx_register(vm, "procKill", -1, n_procKill, NULL);
    nyx_register(vm, "procPid", -1, n_procPid, NULL);
    nyx_register(vm, "procExitCode", -1, n_procExitCode, NULL);
    nyx_register(vm, "procOutput", -1, n_procOutput, NULL);
    nyx_register(vm, "procErrorOutput", -1, n_procErrorOutput, NULL);
    nyx_register(vm, "procWrite", -1, n_procWrite, NULL);
    nyx_register(vm, "procCloseInput", -1, n_procCloseInput, NULL);
}
