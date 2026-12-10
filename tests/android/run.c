#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
typedef int (*nxmain_t)(int, char**, char**);
extern char** environ;
int main(int argc, char** argv) {
    void* h = dlopen(argv[1], RTLD_NOW);
    if (!h) { printf("dlopen: %s\n", dlerror()); return 101; }
    nxmain_t f = (nxmain_t)dlsym(h, "nx_main");
    if (!f) return 102;
    int r = f(argc - 1, argv + 1, environ);
    fflush(stdout);
    return r & 255;
}
