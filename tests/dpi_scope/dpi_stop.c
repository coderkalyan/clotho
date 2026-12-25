// The C side of the tests in tests/dpi_test.cpp of an export that ends, or takes the
// handle of, the thread that called the import (LRM 35.8).

// The export every one of those designs declares, `function void sv_stop()`.
extern void sv_stop(void);

void c_stop(void) {
    sv_stop();
}
