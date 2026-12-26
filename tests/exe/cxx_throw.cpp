// A C++ DPI object whose exception unwinds through a destructor, which calls
// _Unwind_Resume from its landing pad (CMakeLists.txt, test `exe_crv_cxx`).

namespace {

struct Count {
    int* n;
    ~Count() { ++*n; }
};

[[gnu::noinline]] void thrower(int& n) {
    Count c{ &n };
    throw 7;
}

} // namespace

extern "C" int c_cxx_throw(void) {
    int n = 0;
    try {
        thrower(n);
    } catch (int v) {
        return v == 7 && n == 1 ? 0 : 2;
    }
    return 1;
}
