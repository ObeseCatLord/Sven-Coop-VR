#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    bool expect_hook = !strcmp(argv[2], "verified");
    void *client = dlopen(argv[1], RTLD_LAZY | RTLD_LOCAL);
    if (!client) {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
    void *(*stock_resolve)(void *, const char *) = dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.0");
    if (!stock_resolve) return 2;
    bool passed = true;
    const char *const callbacks[] = {"Initialize", "CL_CreateMove", "V_CalcRefdef"};
    for (unsigned i = 0; i < sizeof(callbacks)/sizeof(callbacks[0]); ++i) {
        void *stock = stock_resolve(client, callbacks[i]);
        void *actual = dlsym(client, callbacks[i]);
        if (!stock || !actual || (stock != actual) != expect_hook) {
            fprintf(stderr, "%s has the wrong hook state for %s client\n", callbacks[i], argv[2]);
            passed = false;
        }
    }
    dlclose(client);
    return passed ? 0 : 1;
}
