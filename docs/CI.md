# Continuous integration

`.github/workflows/ci.yml` builds clotho and runs the correctness suite
(`clotho_test`) plus a CLI smoke run on five targets. The performance cases under
`tests/perf/` are deliberately excluded — they are measurement, not pass/fail.

## Triggers

The macOS and Windows runners are slower than the Linux ones and scarcer, so
the matrix is tiered by trigger — a short signal on every push, the full sweep
where a platform regression would otherwise escape:

| trigger | platforms |
|---|---|
| push to a feature branch, pull request | linux-x64 |
| push to `main`, push to a `ci/*` branch, nightly (07:00 UTC), `workflow_dispatch` | all five, plus linux-x64-sanitize |

`ci/*` exists because GitHub only offers `workflow_dispatch` for workflows that
already exist on the default branch — without it there is no way to exercise the
slower platforms while iterating on CI itself.

## Configurations

Every job builds Release, which keeps `assert()` live as shipped builds do.
linux-x64 adds `CLOTHO_EXTRA_ASSERTS`, the checks too slow to ship, so every
push runs them; the other platforms test the shipped configuration.
linux-x64-sanitize adds `CLOTHO_SANITIZE` (ASan and UBSan) on top of the
extra asserts.

The config matrix (`CLOTHO_CONFIG_MATRIX=1`, docs/VERIFICATION.md) is not run in
CI: it runs every design the suite lowers once per backend gate in a process of its
own, which multiplies the suite's time. Run it locally before changing a gate or the
scheduler's wake paths.

## sv-tests

Nightly, and on `workflow_dispatch` with `sv_tests` set, the `sv-tests` job runs
the linux-x64 binary over [sv-tests](https://github.com/chipsalliance/sv-tests)
with the clotho runner from the `coderkalyan/sv-tests` fork, pinned by
`SV_TESTS_REF`. `.github/scripts/sv-tests-summary.py` classifies each test as
pass, self-check (sv-tests counts a pass but the design printed `FAILED`, as
ivtest designs do when their own checks fail), crash, timeout, ran (exit 0 but
failed: a wrong result or an accepted invalid design), rejected, trace (the
binary's scheduler trace check, which the extra asserts turn on, ended the run
at a broken rule and printed `clotho: scheduler trace violation:`; read before
pass and rejected) or xz-audit (the binary's x/z audit, which the extra asserts
also turn on, found a value breaking a claim of the x/z analysis and printed
`internal error: a value the x/z analysis`; read first, never on the known list),
and fails the job on any crash, timeout or xz-audit, and on any
self-check, ran or trace outcome the known list below does not explain, or on
an out-of-date known entry. The report and logs are uploaded as the
`sv-tests-report` artifact.

`.github/scripts/sv-tests-known.txt` lists the self-check, ran and trace tests that are
understood and not Clotho defects to fix now, one `<category> <test> <reason>`
line each: `race` (outcome rests on an order LRM 4.7 leaves open; each reviewed,
and no design may rely on it), `oracle` (the test's expectation contradicts the LRM),
`known-ran` and `trace` (a Clotho bug with a row in docs/design/scheduler-rules.md,
or a rule to reword). The summary prints each category in its own section and leaves
those tests out of the self-check, ran and trace counts, so a non-zero count there is
new. An entry whose test now passes, fails another way or has left the report is
listed under "known list out of date": delete or correct it. Removing a test
from the list is the only way to make it count again; a new entry needs a
reason that cites the LRM.

## The LLVM dependency

LLVM is never built in CI. A source build is tens of minutes and the pin moves
at most twice a year, so each platform takes the cheapest prebuilt that ships
both the CMake package and the development libraries:

| platform | source of LLVM 23 |
|---|---|
| linux-x64, linux-arm64 | `apt.llvm.org` `llvm-23-dev` (the repo publishes amd64 and arm64) |
| macos-arm64 | Homebrew `llvm@23` |
| windows-x64, windows-arm64 | MSYS2 `CLANG64` / `CLANGARM64` `llvm` 23.1.8, from MSYS2's package archive |

Windows deliberately does *not* use LLVM's own release tarball. The only
prebuilt LLVM 23 development libraries LLVM ships for Windows are MSVC-ABI,
and every Windows-specific workaround this build needed came from that: a DIA
SDK path baked into `LLVMDebugInfoPDB`'s exported target (pointing at the
Visual Studio version on LLVM's build machine, not the runner's), an
expected-lite/`std::expected` divergence in the MSVC STL, mimalloc colliding
with the CRT's allocator symbols, compiler-rt's builtins going unlinked, and
an import library clobbering a static archive of the same name. MSYS2 packages
the same LLVM 23.1.8 as a MinGW-w64/UCRT build, so none of those arise — and
it is a ~600 MB pacman install rather than an 862 MB download plus a 3.5 GB
extraction.

What is cached is `ccache`, the FetchContent sources — slang is pinned to a
SHA, so its clone cannot be shallow, and it dominates cold-build time far more
than LLVM acquisition does — and Zig's build of libsva, keyed on the Zig and
libsva pins. Caches live in GitHub's own Actions cache service, 10 GB per
repository, scoped per ref: a branch restores from its own ref or the default
branch, never from a sibling, so a new branch cold-builds once until `main` has
a cache.

Every run restores; only `main` and `ci/*` save, so pull requests and feature
branches add nothing. A save happens even when the tests fail. Before saving,
ccache is trimmed to the entries this build used (ccache updates an entry's time
on every hit), so the saved cache is one build's worth however many commits fed
it. Entries are immutable, so each save adds one; the `prune-caches` job keeps the
newest entry of each cache on the ref and deletes the rest.

ccache cannot be trusted with `#embed`: it keys a translation unit on its
preprocessed text and headers, not on the bytes `#embed` reads, so a cached
object of `LinkKit.cpp` or `RuntimeBitcodeImage.cpp` would embed the runtime or
the queue bitcode of the commit the cache was filled from, and CI would build
and test a `clotho` whose executables link a stale runtime. Both files are
therefore generated by `cmake/StampEmbeds.cmake`, which adds a digest of the
embedded files to the text. Any new `#embed` of a build product goes through it.

If `apt.llvm.org` or Homebrew ever drift off major 23, the fallback is a manual
workflow that builds LLVM once per platform and publishes the result as a
release asset on this repository, which CI then pulls. That is strictly more
robust and strictly more setup; it is not worth it until the drift happens.

## Toolchains

- **Linux: clang, not GCC.** Ubuntu 24.04 caps out at GCC 14, which rejects the
  implicit capture of an enclosing-class member inside a deducing-`this` lambda
  (`ir/llvm/Analyses.cpp`'s `close_fn`) — a GCC 14 defect fixed in 15, and no
  GitHub-hosted image carries 15. `clang-23` comes from the same apt repository
  as the LLVM being linked. Restoring a GCC build (valuable for a compiler
  project — a second front end catches different mistakes) needs either a
  GCC 15 image or a workaround at that call site.
- **macOS: Homebrew LLVM's clang and its libc++**, with
  `-D_LIBCPP_DISABLE_AVAILABILITY`. libc++ annotates declarations whose
  implementation lives in the shared library with the macOS version that first
  shipped them, and floating-point `std::from_chars` (which `src/runtime/` uses
  to parse reals) is marked macOS 26. Those annotations describe Apple's system
  libc++; we link Homebrew's, which has the symbol.
- **Windows: MSYS2's clang, with no MSVC anywhere.** MSVC proper cannot build
  clotho at all — the runtime's wide arithmetic uses `unsigned __int128`, which
  only GCC and Clang provide — and the MSVC *ABI* brought the whole class of
  problems described above. The MSVC-only workarounds that remain in
  `CMakeLists.txt` are scoped to `if(MSVC)` so they cost nothing on this
  toolchain, but they document what a clang-cl build would still need.

Each matrix entry carries its own shell, applied as the job's
`defaults.run.shell`, so Windows steps run inside the MSYS2 environment and
everything else in plain bash. It has to be a job default rather than a
per-step `shell:` — that field cannot see the `matrix` context, and a workflow
that tries is rejected outright with no jobs scheduled at all.

## Releases

`.github/workflows/release.yml` builds the archives `install.sh` and `install.ps1`
install: `clotho-<tag>-<platform>.tar.gz` (Linux, macOS) or `.zip` (Windows), each
holding `bin/clotho`, the README and the license files, and `SHA256SUMS`.

- **Build.** Against the toolchain release (`toolchain/`, `toolchain.yml`), with
  `CLOTHO_STATIC_RUNTIME`: the C++ runtime is linked in, so the binary needs only
  libc, libm and the loader on Linux, libSystem on macOS, and system DLLs on
  Windows; the Package step prints the list. Linux builds in the manylinux_2_28
  container, so glibc 2.28 is the oldest it runs on; macOS targets 13.0. The full
  suite runs on each.
- **Check.** Each archive is installed by the install script, from the run's own
  files (`CLOTHO_BASE_URL=file://...`), on a machine with nothing to lend it: a
  bare AlmaLinux 8 container, and the stock macOS runner and Windows runner (in
  Windows PowerShell 5.1). There it must simulate `examples/initial.v` and build an
  executable that prints the same.
- **Publish.** Only for a `v*` tag, which must name the version `CMakeLists.txt`
  declares (`v0.1.0-alpha` for 0.1.0 with suffix `alpha`); a version with a suffix
  is a pre-release. A run by hand builds and checks, and keeps the archives as
  artifacts.

The binaries are unsigned. Files curl writes carry no quarantine attribute, which
is what makes Gatekeeper check a binary, and `install.ps1` clears any mark of the
web (`Unblock-File`), which is what makes SmartScreen check one. An archive
downloaded with a browser carries the mark, so its `clotho` is stopped.

## Platform status

`main` at `ebe5e6e3` (run 45543738163), 2026-11-25: every target passes,
windows-arm64 included (106 of 106 ctest entries).

Only windows-arm64 is advisory (`continue-on-error`); every other target gates.

**macOS on Intel is not built.** Homebrew stopped building bottles for it in
September 2026, so `brew install` compiled LLVM and its dependencies from source
and ran into GitHub's six-hour job limit; LLVM publishes no x86_64 macOS release
of 22; and GitHub retires its Intel macOS runners in 2027.

**windows-arm64 never built libsva** before `c7978f9d`: every run from
2026-10-19, when Zig entered CI, until then crashed (exit `0xC0000005`) in the
official aarch64-windows zig 0.16.0, which access-violates on any compile
([zig#31865](https://codeberg.org/ziglang/zig/issues/31865), worked around in zig
0.17.0). CI now builds libsva with the x86_64 zig, emulated, targeting arm64
(`CLOTHO_LIBSVA_ZIG_TARGET`).

**Its suite run before that** (before 2026-08-17, when configuring started to
need Zig) failed three cases, all value-correctness: `interface_test:95` and
`packed_range_test:226` produced `X` where a definite value is expected, and
`string_test:415` printed the *third* `$display` argument's value for the first.
That last one looks like argument marshalling rather than arithmetic, and Windows
on ARM64 differs from AAPCS64 in how variadic and floating-point arguments are
passed. Those three files now pass.

**The JIT mislinked a load at an offset from a symbol**, which segfaulted every
windows-arm64 design with an `always_comb` and crashed `clotho run -O` on several
examples until `847b6c0d`. Windows on Arm links JIT
objects with RuntimeDyld, and its COFF/AArch64 support in LLVM 22 and 23 reads a
`PAGEOFFSET_12L` addend (an LDR/STR imm12, in access-size units) as bytes, so a
load of `sym+0x430` as an 8-byte value reads `sym+0x80`. Fixed upstream for LLVM
24 ([811ba37d61f4](https://github.com/llvm/llvm-project/commit/811ba37d61f4)).
Every design with an `always_comb` loads its seed table's late handle that way;
`clotho build` executables link with lld and are unaffected.
`fix_coff_arm64_ldr_addends` (`src/ir/CoffArm64.cpp`) rewrites each such addend
to bytes before RuntimeDyld sees the object.

**The crash that used to halt it after 338 cases** was a JITLink defect, worked
around in the backend. Every design using `assign #d`, a gate delay, or
`<= #d` segfaulted the moment the delay fired. The wheel has four schedule
sites and they split perfectly: process `#delay` and delayed event triggers
pass a JIT-emitted function as the expiry callback and work, while the
intra-assignment and inertial records passed a *native* runtime function
(`rt_intra_cb` / `rt_inertial_cb`) and were exactly the two that crashed. The
callback is stored into the timer node, so its address must be materialized
into memory -- a different relocation from calling the same symbol, which is
why JIT'd code calls `rt_fwrite` all day on the same host. AArch64 COFF gets
that wrong; x86-64 COFF and AArch64 ELF, both older combinations, do not.
Routing the two native callbacks through JIT-local forwarders puts all four
sites on the footing that already works. Worth reporting upstream with the
reduced case rather than leaving as folklore.

What it took to get Windows this far, in case any of it recurs:

- `longjmp` had to go entirely (`docs/design/cooperative-finish.md`); that alone
  moved x64 from 7 cases to a complete run.
- CRLF, from *three* independent sources: cmd.exe's `>` redirect giving the
  re-executed child a text-mode stdout; clotho's own `$fopen` opening `"w"`
  rather than `"wb"`; and two C++ test fixtures doing the same.
- `/tmp` hardcoded in three tests, once in C++, once as a raw `char path[]`,
  and once inside a SystemVerilog source string.
- `ENABLE_EXPORTS` exports nothing from a PE executable, so DPI-C imports
  defined in the test TUs were invisible to the JIT: `-Wl,--export-all-symbols`.
- `__udivti3` / `__umodti3` / `___chkstk_ms` had to be named explicitly. A
  host linked against libgcc_s finds them in the process symbol table; MinGW
  links libgcc statically and clotho's native code never divides a 128-bit
  integer, so nothing pulled them in to be exported. A release build links
  libgcc statically everywhere (`CLOTHO_STATIC_RUNTIME`), so the division
  helpers are now named on every platform.
- `$system`'s return encoding is platform-defined.

## Designs run out of process

A design whose run ends the process (a runtime fatal ends with `std::exit`) is
simulated in a child process (`tests/Subprocess.h`) that re-executes the test
binary rather than forking. Some callers still spawn only because their design
ends in `$finish`, which was required while `$finish` longjmped out of live
coroutine frames. `$finish` now returns cooperatively
(`docs/design/cooperative-finish.md`, phases 0-2); phase 3, runtime teardown and
reset so those designs can run in-process, is open.
