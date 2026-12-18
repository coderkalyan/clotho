# The LLVM that Clotho is built with and links against, from the pinned release
# source (toolchain/build-llvm.sh): static libraries only, so a `clotho` binary
# carries the LLVM it was built with; clang, which builds the runtime's bitcode and
# locates compiler-rt; lld, which `clotho build` runs in-process; compiler-rt's
# builtins and crt objects and libc++'s headers, which the executable runtime is
# compiled against and `clotho build` embeds (docs/design/executables.md).
#
# Nothing of the host is linked in: every optional dependency LLVM would pick up
# when the host has it is off, so two hosts build the same thing.

set(CMAKE_BUILD_TYPE Release CACHE STRING "")
set(LLVM_ENABLE_PROJECTS "clang;lld" CACHE STRING "")
set(LLVM_ENABLE_RUNTIMES "compiler-rt;libcxx;libcxxabi;libunwind" CACHE STRING "")
set(LLVM_TARGETS_TO_BUILD "X86;AArch64" CACHE STRING "")

# clotho_ir derives from LLVM classes with RTTI on.
set(LLVM_ENABLE_RTTI ON CACHE BOOL "")
set(LLVM_ENABLE_ASSERTIONS OFF CACHE BOOL "")
set(LLVM_BUILD_LLVM_DYLIB OFF CACHE BOOL "")
set(LLVM_LINK_LLVM_DYLIB OFF CACHE BOOL "")
set(BUILD_SHARED_LIBS OFF CACHE BOOL "")

foreach(dep ZLIB ZSTD LIBXML2 LIBEDIT LIBPFM CURL HTTPLIB FFI Z3_SOLVER)
  set(LLVM_ENABLE_${dep} OFF CACHE BOOL "")
endforeach()

foreach(part TESTS EXAMPLES BENCHMARKS DOCS)
  set(LLVM_INCLUDE_${part} OFF CACHE BOOL "")
endforeach()
set(LLVM_ENABLE_BINDINGS OFF CACHE BOOL "")
set(CLANG_INCLUDE_TESTS OFF CACHE BOOL "")
set(CLANG_INCLUDE_DOCS OFF CACHE BOOL "")
set(CLANG_ENABLE_STATIC_ANALYZER OFF CACHE BOOL "")
set(CLANG_PLUGIN_SUPPORT OFF CACHE BOOL "")

# The runtimes: static, no tests. compiler-rt's sanitizers are off here; the
# Linux x64 build turns them on for CI's sanitizer job (build-llvm.sh --sanitizers).
foreach(rt LIBCXX LIBCXXABI LIBUNWIND)
  set(${rt}_ENABLE_SHARED OFF CACHE BOOL "")
  set(${rt}_INCLUDE_TESTS OFF CACHE BOOL "")
endforeach()
set(LIBCXX_INCLUDE_BENCHMARKS OFF CACHE BOOL "")
foreach(part SANITIZERS XRAY LIBFUZZER PROFILE MEMPROF ORC GWP_ASAN CTX_PROFILE)
  set(COMPILER_RT_BUILD_${part} OFF CACHE BOOL "")
endforeach()
set(COMPILER_RT_INCLUDE_TESTS OFF CACHE BOOL "")
# Only the target clang builds for by default: an x86-64 Linux host would add i386.
set(COMPILER_RT_DEFAULT_TARGET_ONLY ON CACHE BOOL "")

# A static clang or lld link holds most of LLVM in memory at once.
set(LLVM_PARALLEL_LINK_JOBS 2 CACHE STRING "")
