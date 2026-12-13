/* nxhost/os.c - ОС і середовище (Runtime/Modules/OsModule.cs): osPlatform,
 * osArchitecture, osMemory, osCpuCount, osEnv, osCwd, nxPath, scriptArgs,
 * scriptDir, osProcessList, osDiskFree. */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   /* sched_getaffinity - як Environment.ProcessorCount */
#endif
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "psapi.lib")
#endif
#else
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#ifdef __linux__
#include <sched.h>
#endif
#endif

char **nxh_script_args;
int nxh_script_argc;
char *nxh_script_dir;

/* ---------- osPlatform: RuntimeInformation.OSDescription ---------- */
NXH_FN(n_osPlatform)
{
    (void)argc; (void)argv; (void)ud;
    char buf[512] = "";
#ifdef _WIN32
    typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOW *);
    OSVERSIONINFOW vi;
    memset(&vi, 0, sizeof vi);
    vi.dwOSVersionInfoSize = sizeof vi;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    RtlGetVersionFn fn = nt ? (RtlGetVersionFn)(void (*)(void))GetProcAddress(nt, "RtlGetVersion") : NULL;
    if (fn && fn(&vi) == 0)
        snprintf(buf, sizeof buf, "Microsoft Windows %lu.%lu.%lu", vi.dwMajorVersion, vi.dwMinorVersion, vi.dwBuildNumber);
    else
        snprintf(buf, sizeof buf, "Microsoft Windows");
#else
    /* .NET на Linux: PRETTY_NAME з /etc/os-release, інакше uname */
    FILE *f = fopen("/etc/os-release", "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, "PRETTY_NAME=", 12) != 0) continue;
            char *v = line + 12;
            size_t n = strcspn(v, "\r\n");
            v[n] = 0;
            if (n >= 2 && (v[0] == '"' || v[0] == '\'') && v[n - 1] == v[0]) { v[n - 1] = 0; v++; }
            snprintf(buf, sizeof buf, "%s", v);
            break;
        }
        fclose(f);
    }
    if (!buf[0]) {
        struct utsname u;
        if (uname(&u) == 0) snprintf(buf, sizeof buf, "%s %s %s", u.sysname, u.release, u.version);
    }
#endif
    *ret = nyx_string(vm, buf);
    return NYX_OK;
}

NXH_FN(n_osArchitecture)
{
    (void)argc; (void)argv; (void)ud;
#if defined(__x86_64__) || defined(_M_X64) || defined(_M_AMD64)
    const char *a = "X64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    const char *a = "Arm64";
#elif defined(__i386__) || defined(_M_IX86)
    const char *a = "X86";
#elif defined(__arm__) || defined(_M_ARM)
    const char *a = "Arm";
#elif defined(__riscv) && __riscv_xlen == 64
    const char *a = "RiscV64";
#else
    const char *a = "Unknown";
#endif
    *ret = nyx_string(vm, a);
    return NYX_OK;
}

/* Робочий набір процесу (як Process.WorkingSet64), байти */
static long long working_set(void)
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return (long long)pmc.WorkingSetSize;
    return 0;
#else
    FILE *f = fopen("/proc/self/statm", "r");
    long long pages = 0, rss = 0;
    if (f) {
        if (fscanf(f, "%lld %lld", &pages, &rss) != 2) rss = 0;
        fclose(f);
    }
    return rss * (long long)sysconf(_SC_PAGESIZE);
#endif
}

NXH_FN(n_osMemory)
{
    (void)vm; (void)argc; (void)argv; (void)ud;
    *ret = nyx_number((double)(working_set() / (1024 * 1024)));
    return NYX_OK;
}

static int cpu_count(void)
{
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (int)si.dwNumberOfProcessors;
#else
#ifdef __linux__
    cpu_set_t set;
    if (sched_getaffinity(0, sizeof set, &set) == 0) {
        int n = CPU_COUNT(&set);
        if (n > 0) return n;
    }
#endif
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
#endif
}

NXH_FN(n_osCpuCount)
{
    (void)vm; (void)argc; (void)argv; (void)ud;
    *ret = nyx_number(cpu_count());
    return NYX_OK;
}

NXH_FN(n_osEnv)
{
    (void)ud;
    NXH_NEED(1);
    if (nyx_type(argv[0]) == NYX_T_NULL) return nyx_raise(vm, "Object reference not set to an instance of an object.");
    char *name = nxh_str(vm, argv[0]);
    if (!*name) { free(name); return nyx_raise(vm, "The value cannot be an empty string. (Parameter 'variable')"); }
    char *v = nxh_getenv(name);
    *ret = nyx_string(vm, v ? v : "");
    free(v);
    free(name);
    return NYX_OK;
}

NXH_FN(n_osCwd)
{
    (void)argc; (void)argv; (void)ud;
    char *c = nxh_getcwd();
    *ret = nyx_string(vm, c ? c : "");
    free(c);
    return NYX_OK;
}

NXH_FN(n_nxPath)
{
    (void)argc; (void)argv; (void)ud;
    char *p = nxh_exe_path();
    *ret = nyx_string(vm, p);
    free(p);
    return NYX_OK;
}

NXH_FN(n_scriptArgs)
{
    (void)argc; (void)argv; (void)ud;
    NyxVal a = nyx_array_new(vm);
    for (int i = 0; i < nxh_script_argc; i++) nyx_array_push(vm, a, nyx_string(vm, nxh_script_args[i]));
    *ret = a;
    return NYX_OK;
}

NXH_FN(n_scriptDir)
{
    (void)argc; (void)argv; (void)ud;
    if (nxh_script_dir) *ret = nyx_string(vm, nxh_script_dir);
    else {
        char *c = nxh_getcwd();
        *ret = nyx_string(vm, c ? c : "");
        free(c);
    }
    return NYX_OK;
}

/* ---------- osDiskFree ---------- */
NXH_FN(n_osDiskFree)
{
    (void)ud;
    double freeb = 0, total = 0;
    char *path = argc > 0 ? nxh_str(vm, argv[0]) : nxh_getcwd();
    if (!path) path = calloc(1, 1);
#ifdef _WIN32
    /* том, що містить шлях: корінь повного шляху ("C:\\") */
    char *full = nxh_full_path(*path ? path : ".");
    wchar_t *w = nxh_wide(full);
    wchar_t root[MAX_PATH];
    if (!GetVolumePathNameW(w, root, MAX_PATH)) wcscpy(root, w);
    ULARGE_INTEGER avail, tot, fr;
    BOOL ok = GetDiskFreeSpaceExW(root, &avail, &tot, &fr);
    free(w);
    free(full);
    if (!ok) { free(path); return nyx_raise(vm, nxh_os_error()); }
    freeb = (double)avail.QuadPart;
    total = (double)tot.QuadPart;
#else
    /* .NET на Unix: DriveInfo(Path.GetPathRoot(...)) - це завжди "/" */
    struct statvfs st;
    if (statvfs("/", &st) != 0) { free(path); return nyx_raise(vm, nxh_os_error()); }
    freeb = (double)st.f_bavail * (double)st.f_frsize;
    total = (double)st.f_blocks * (double)st.f_frsize;
#endif
    free(path);
    NyxVal r = nyx_struct_new(vm);
    nyx_field_set(vm, r, "freeGB", nyx_number(nxh_round(freeb / 1024.0 / 1024 / 1024, 2)));
    nyx_field_set(vm, r, "totalGB", nyx_number(nxh_round(total / 1024.0 / 1024 / 1024, 2)));
    *ret = r;
    return NYX_OK;
}

/* ---------- osProcessList: pid, name, memMB, cpuPercent ---------- */
typedef struct { long pid; char name[260]; double mem_mb; double cpu0, cpu1; int seen1; } ProcInfo;

#ifdef _WIN32
static double filetime_ms(FILETIME a, FILETIME b)
{
    unsigned long long x = ((unsigned long long)a.dwHighDateTime << 32) | a.dwLowDateTime;
    unsigned long long y = ((unsigned long long)b.dwHighDateTime << 32) | b.dwLowDateTime;
    return (double)(x + y) / 10000.0;
}

static int proc_cpu_ms(DWORD pid, double *ms)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0;
    FILETIME c, e, k, u;
    int ok = GetProcessTimes(h, &c, &e, &k, &u) != 0;
    if (ok) *ms = filetime_ms(k, u);
    CloseHandle(h);
    return ok;
}

static int list_procs(ProcInfo **out)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof pe;
    int n = 0, cap = 256;
    ProcInfo *a = malloc(sizeof(ProcInfo) * (size_t)cap);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (n == cap) { cap *= 2; a = realloc(a, sizeof(ProcInfo) * (size_t)cap); }
            ProcInfo *p = &a[n];
            memset(p, 0, sizeof *p);
            p->pid = (long)pe.th32ProcessID;
            /* ProcessName - без ".exe" */
            char *u = nxh_utf8(pe.szExeFile);
            size_t l = strlen(u);
            if (l > 4 && _stricmp(u + l - 4, ".exe") == 0) u[l - 4] = 0;
            snprintf(p->name, sizeof p->name, "%s", p->pid == 0 ? "Idle" : u);
            free(u);
            p->cpu0 = -1;
            double ms;
            if (proc_cpu_ms(pe.th32ProcessID, &ms)) p->cpu0 = ms;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            if (h) {
                PROCESS_MEMORY_COUNTERS pmc;
                if (GetProcessMemoryInfo(h, &pmc, sizeof pmc)) p->mem_mb = (double)(long long)(pmc.WorkingSetSize / (1024 * 1024));
                CloseHandle(h);
            }
            n++;
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    *out = a;
    return n;
}

static void sample_again(ProcInfo *a, int n)
{
    for (int i = 0; i < n; i++) {
        double ms;
        if (proc_cpu_ms((DWORD)a[i].pid, &ms)) { a[i].cpu1 = ms; a[i].seen1 = 1; }
    }
}
#else
/* /proc/<pid>/stat: ім'я (comm), utime+stime (тіки), rss (сторінки) */
static int read_stat(long pid, char *name, size_t nl, double *cpu_ms, double *mem_mb)
{
    char path[64], buf[4096];
    snprintf(path, sizeof path, "/proc/%ld/stat", pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    char *l = strchr(buf, '('), *r = strrchr(buf, ')');
    if (!l || !r || r < l) return 0;
    if (name) {
        size_t k = (size_t)(r - l - 1);
        if (k >= nl) k = nl - 1;
        memcpy(name, l + 1, k);
        name[k] = 0;
    }
    /* після ")": стан(3) ... utime(14) stime(15) ... rss(24) */
    unsigned long long ut = 0, st = 0;
    long long rss = 0;
    char *p = r + 2;
    int field = 3;
    while (*p && field <= 24) {
        char *e;
        if (field == 14) ut = strtoull(p, &e, 10);
        else if (field == 15) st = strtoull(p, &e, 10);
        else if (field == 24) rss = strtoll(p, &e, 10);
        e = strchr(p, ' ');
        if (!e) break;
        p = e + 1;
        field++;
    }
    long hz = sysconf(_SC_CLK_TCK);
    if (cpu_ms) *cpu_ms = (double)(ut + st) * 1000.0 / (double)(hz > 0 ? hz : 100);
    if (mem_mb) *mem_mb = (double)((rss * (long long)sysconf(_SC_PAGESIZE)) / (1024 * 1024));
    return 1;
}

static int list_procs(ProcInfo **out)
{
    DIR *d = opendir("/proc");
    if (!d) return 0;
    int n = 0, cap = 256;
    ProcInfo *a = malloc(sizeof(ProcInfo) * (size_t)cap);
    struct dirent *e;
    while ((e = readdir(d))) {
        char *end;
        long pid = strtol(e->d_name, &end, 10);
        if (*end || pid <= 0) continue;
        if (n == cap) { cap *= 2; a = realloc(a, sizeof(ProcInfo) * (size_t)cap); }
        ProcInfo *p = &a[n];
        memset(p, 0, sizeof *p);
        p->pid = pid;
        p->cpu0 = -1;
        if (!read_stat(pid, p->name, sizeof p->name, &p->cpu0, NULL)) continue;
        n++;
    }
    closedir(d);
    *out = a;
    return n;
}

static void sample_again(ProcInfo *a, int n)
{
    for (int i = 0; i < n; i++) {
        double ms, mem;
        if (read_stat(a[i].pid, NULL, 0, &ms, &mem)) { a[i].cpu1 = ms; a[i].mem_mb = mem; a[i].seen1 = 1; }
    }
}
#endif

NXH_FN(n_osProcessList)
{
    (void)argc; (void)argv; (void)ud;
    ProcInfo *a = NULL;
    int n = list_procs(&a);
    const int sample_ms = 200;
    nxh_flush(vm);
#ifdef _WIN32
    Sleep(sample_ms);
#else
    struct timespec ts = { 0, sample_ms * 1000000L };
    nanosleep(&ts, NULL);
#endif
    sample_again(a, n);
    int cpus = cpu_count();
    NyxVal list = nyx_array_new(vm);
    for (int i = 0; i < n; i++) {
        if (!a[i].seen1) continue;   /* процес завершився між замірами */
        double cpu = a[i].cpu0 >= 0 ? nxh_round((a[i].cpu1 - a[i].cpu0) / sample_ms / cpus * 100.0, 1) : 0.0;
        NyxVal r = nyx_struct_new(vm);
        nyx_array_push(vm, list, r);
        nyx_field_set(vm, r, "pid", nyx_number((double)a[i].pid));
        nyx_field_set(vm, r, "name", nyx_string(vm, a[i].name));
        nyx_field_set(vm, r, "memMB", nyx_number(a[i].mem_mb));
        nyx_field_set(vm, r, "cpuPercent", nyx_number(cpu));
    }
    free(a);
    *ret = list;
    return NYX_OK;
}

/* stdinEnded() - чи дійшов readLine/readInt до кінця вводу (readLine() повертає "" і для порожнього рядка) */
NXH_FN(n_stdinEnded)
{
    (void)ud; (void)argc; (void)argv;
    *ret = nyx_bool(nyx_stdin_ended(vm));
    return NYX_OK;
}

void nxh_register_os(NyxVM *vm)
{
    nyx_register(vm, "stdinEnded", -1, n_stdinEnded, NULL);
    nyx_register(vm, "osPlatform", -1, n_osPlatform, NULL);
    nyx_register(vm, "osArchitecture", -1, n_osArchitecture, NULL);
    nyx_register(vm, "osMemory", -1, n_osMemory, NULL);
    nyx_register(vm, "osCpuCount", -1, n_osCpuCount, NULL);
    nyx_register(vm, "osEnv", -1, n_osEnv, NULL);
    nyx_register(vm, "osCwd", -1, n_osCwd, NULL);
    nyx_register(vm, "nxPath", -1, n_nxPath, NULL);
    nyx_register(vm, "scriptArgs", -1, n_scriptArgs, NULL);
    nyx_register(vm, "scriptDir", -1, n_scriptDir, NULL);
    nyx_register(vm, "osDiskFree", -1, n_osDiskFree, NULL);
    nyx_register(vm, "osProcessList", -1, n_osProcessList, NULL);
}
