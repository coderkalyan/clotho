# Executables (`clotho build`) decisions

Decisions for `clotho build design.sv`, which writes an executable that simulates the
design and needs nothing where it runs beyond the C library, and nothing to build
beyond clotho (no compiler, linker or libc dev files). Normative; code that disagrees
is drift unless the decision here changes first. **Not yet** marks decisions the code
does not follow. Landed for the host platform: Linux x86-64/AArch64 (glibc), macOS,
Windows (MinGW-w64).

Pipeline: front end + backend → one object per LLVM module → in-process lld →
executable; the runtime, compiler-rt and C startup objects are embedded in clotho.

## One run, two hosts

- `run` and an executable simulate identically, so everything a host does around the
  design goes through the runtime: `rt_run(config, design_main)` arms the run
  (plusargs, `$system` tier, `--loose-stale-ref`, `--stop-time`) and returns the exit
  status; the JIT and `ExeMain.cpp`'s `main` both call it.
- The design's entry is `clotho_main`; the executable's `main` is the runtime's.
- The backend emits `clotho_design` (`rt_design`): tick, `--allow-system` tier and
  top name, fixed at compile time. An executable cannot be asked for a different
  `$system` tier than it was generated for. `--stop-time` is parsed by the runtime
  (`rt_parse_stop_time`) for both.
- `tests/exe_test.cpp` builds every example and SVA fixture as baseline code and in
  LLVM O3 mode and requires the executable's stdout and exit status to equal
  `run`'s, and `run`'s stderr to equal `build`'s compile output followed by the
  executable's output.

## Runtime links only the C library

- `clotho_runtime_exe` is the runtime's sources compiled a second time against libc++
  headers, so no C++ library is left to link. Rejected: shipping a C++ library —
  libstdc++/libgcc would put GPL object code in every release, and any C++ library
  must be built per cross-compile target whereas libc++ headers are
  target-independent.
- Runtime source (both builds) avoids what a header-only build cannot provide: VCD
  writer thread/mutex/condvar are pthreads or Win32 (`Os.h`); aligned allocation is
  `posix_memalign`/`_aligned_malloc`; float `std::to_chars`/`from_chars` are
  `shortest_double`/`parse_double` (`runtime/Strings.cpp`, byte-identical to
  libstdc++ on 26M doubles and 6M strings); `std::unordered_map` is ankerl's; the one
  guarded static is an atomic.
- The exe build (`ExeConfig.h`, CMake): no exceptions/RTTI, libc++ hardening off,
  {fmt} header-only without locales and with a `FMT_THROW` naming the failed
  expression. `ExeSupport.cpp` supplies `operator new/delete` over `malloc`,
  `__libcpp_verbose_abort` and libc++'s extern-template `std::string` members.
  Undefined symbols must be only libc, libm, pthreads, compiler-rt builtins.

## Linking

- Each module is optimized and emitted to `design.<i>.o` on its own thread of the
  `-j`-sized pool `run` uses, root first; lld runs in process (`lld::lldMain`,
  `src/link/Link.cpp`) with the link line a compiler driver would build, per
  platform, over the objects in module order. Link inputs are embedded at clotho
  build time (`#embed`, generated `LinkKit.cpp`) and extracted to a temp dir.
- Linux embeds the runtime, compiler-rt, crtbegin/crtend and glibc's `Scrt1.o`,
  `crti.o`, `crtn.o`, `libc_nonshared.a`; at link time it takes the dynamic linker,
  `libc.so.6`, `libm.so.6` and, if present, `libpthread.so.0` (the runtime's threads
  before glibc 2.34; an empty stub after) clotho itself runs with
  (`dl_iterate_phdr`). A static clotho uses the fixed ELF ABI path for the loader
  and the first standard directory (multiarch first) that has the libraries. macOS
  embeds runtime + compiler-rt and links a generated libSystem stub of exactly the
  needed symbols,
  each checked against the host libSystem. Windows embeds runtime, compiler-rt,
  `crt2.o`, crtbegin/crtend and MinGW-w64 CRT/import libs; nothing from the host.
- An executable therefore needs a C library at least as new as the one clotho was
  built against (glibc ≥ builder's; macOS ≥ the version clotho targets).
- Objects use an ordinary `TargetMachine` (PIC, platform default code model), not
  ORC's: a JIT target machine on x86-64 defaults to the large code model, whose
  absolute addresses in `.text` are text relocations a macOS link refuses.
- `--cpu` default is a baseline every machine of the kind has (`x86-64-v2`,
  `apple-m1`, generic Armv8-A) so a CI-built executable runs on older runners;
  `native` is the build machine. The JIT keeps targeting the host.

## DPI-C

- `--dpi-lib` objects/archives are linked in; a shared library links dynamically with
  an rpath. A design with `export "DPI-C"` links the executable `--export-dynamic` so
  the library can call back, which the JIT cannot offer. Windows DLLs resolve imports
  at their own build time, so `build` refuses a DLL for a design with exports.

## Source locations

- Messages carry locations as compiled, relative to `build`'s cwd. Run from that
  directory or use `--path-prefix-map <dir>=<new>` (`SourceContext::shown_file`) to
  name sources independent of checkout location (`--path-prefix-map "$PWD="`).

## Not built

- Cross-compilation (`--target`): each target needs its own executable runtime and C
  startup files; the link itself is unchanged.
- A clotho built with MSVC: the executable runtime's flags are GCC/clang's.
- A per-definition object cache for incremental builds (module-split.md).
