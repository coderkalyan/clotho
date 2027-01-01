// The --dpi-lib library of tests/dpi_shared/design.sv.

#include "svdpi.h"

extern int dep_high(const svOpenArrayHandle h);

int cnt(const svOpenArrayHandle h) {
    return svSize(h, 1);
}

int high(const svOpenArrayHandle h) {
    return dep_high(h);
}

// The simulator's current scope, which a copy of the runtime in a library would not have.
const char* here(void) {
    return svGetNameFromScope(svGetScope());
}
