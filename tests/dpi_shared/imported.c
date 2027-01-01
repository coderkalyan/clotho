// Part of tests/dpi_shared/lib.c's library that declares svSize `dllimport` on Windows, as
// the standard svdpi.h does there, and so calls it another way than through Clotho's header.

#ifdef _WIN32
__declspec(dllimport)
#endif
int svSize(void* h, int d);

int cnt(void* h) {
    return svSize(h, 1);
}
