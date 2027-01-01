// A --dpi-lib object that loads tests/dpi_shared/lib.c's library while the design runs:
// no link line names the library.

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

#include "svdpi.h"

static void* find(const char* name) {
    void* const library  = dlopen(CLOTHO_DPI_LIB, RTLD_NOW | RTLD_LOCAL);
    void* const function = library != NULL ? dlsym(library, name) : NULL;
    if (function == NULL) {
        printf("%s\n", dlerror());
        exit(1);
    }
    return function;
}

int cnt(const svOpenArrayHandle h) {
    return ((int (*)(const svOpenArrayHandle))find("cnt"))(h);
}

int high(const svOpenArrayHandle h) {
    return ((int (*)(const svOpenArrayHandle))find("high"))(h);
}

const char* here(void) {
    return ((const char* (*)(void))find("here"))();
}
