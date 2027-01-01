// The library that tests/dpi_shared/lib.c depends on.

#include "svdpi.h"

// The address of every function in the runtime's C API (src/runtime/CApi.def): the
// loader resolves each one when it loads the library, so the design does not start if
// any is missing.
void (*const c_api_functions[])(void) = {
#define CLOTHO_C_API(name) (void (*)(void)) name,
#include "CApi.def"
#undef CLOTHO_C_API
};

int dep_high(const svOpenArrayHandle h) {
    return svHigh(h, 1);
}
