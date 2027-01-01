// A --dpi-lib object that loads tests/dpi_shared/lib.c's library while the design runs:
// no link line names the library.

#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "svdpi.h"

static void* find(const char* name) {
#ifdef _WIN32
    const HMODULE library  = LoadLibraryA(CLOTHO_DPI_LIB);
    void* const   function = library != NULL ? (void*)GetProcAddress(library, name) : NULL;
#else
    void* const library  = dlopen(CLOTHO_DPI_LIB, RTLD_NOW | RTLD_LOCAL);
    void* const function = library != NULL ? dlsym(library, name) : NULL;
#endif
    if (function == NULL) {
        printf("cannot load %s from %s\n", name, CLOTHO_DPI_LIB);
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
