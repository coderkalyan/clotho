cmake_minimum_required(VERSION 3.20)
project(clotho VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# CMake's own default is an EMPTY build type: no -O, no -g, no NDEBUG. That is
# slower than Debug and less debuggable than RelWithDebInfo, and it is silently not
# what anyone meant, so pick one and say which.
#
# Debug, because a bare `cmake` is someone about to work on clotho, and Debug is the
# build for that: every assert() live, frames that have not been inlined away, and
# unfinished work (the `synth` command) reachable without extra flags.
#
# The full matrix, since the three types mean different things per target:
#
#   toplevel          frontend                  clotho_runtime
#   Debug             Debug      (-O0 -g)       -O2 -g  (optimized, asserts ON)
#   RelWithDebInfo    RelWithDebInfo            RelWithDebInfo
#   Release           Release, stripped         Release, stripped
#
# Debug is for iterating on the compiler, so only the frontend is unoptimized; the
# runtime is not part of that loop and -O0 there would distort every profile. Every
# build type keeps assert() live (below); Debug also turns on
# CLOTHO_EXTRA_ASSERTS.
#
# The cost of that default, measured on hazard3 (21 files, 1418 processes):
#
#   full test suite         17.7 s -> 19.7 s   (1.1x)
#   clotho lint             0.146 s -> 0.521 s (3.6x)
#   clotho build --emit=ir  0.107 s -> 0.425 s (4.0x)
#
# The suite barely moves because it is LLVM-bound, and LLVM is a prebuilt shared
# library at its own optimization level -- how clotho is compiled does not touch it.
# The frontend alone is 3.6-4x slower, which is the number to remember when working
# on `lint` latency or the language server: pass -DCMAKE_BUILD_TYPE=RelWithDebInfo
# for that, and for any performance measurement. CI and tests/perf/perf.py already
# pin Release explicitly, so neither is affected by this default.
#
# Not covered by any of the above, and easy to conflate with it: the JIT-compiled
# DESIGN's optimization level is a run-time decision (`-O` on the command line), and
# LLVM is prebuilt and linked at whatever level it was packaged with.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  message(STATUS "No CMAKE_BUILD_TYPE set; defaulting to Debug")
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# Builds use ccache and lld where they are installed, unless CMake is given a launcher or
# a linker.
#
# The cache is shared between checkouts in one directory (worktrees): ccache makes paths
# below it relative and leaves the build directory out of the key. The debug info then
# names the sources relative to the build directory, or a cached object would name the
# checkout that compiled it. Targets with a precompiled header do not share
# (clotho_cache_per_checkout).
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND NOT MSVC)
  find_program(CLOTHO_CCACHE ccache)
  if(CLOTHO_CCACHE AND NOT DEFINED CMAKE_C_COMPILER_LAUNCHER AND NOT DEFINED CMAKE_CXX_COMPILER_LAUNCHER)
    execute_process(COMMAND "${CLOTHO_CCACHE}" --version OUTPUT_VARIABLE clotho_ccache_version)
    string(REGEX MATCH "[0-9]+[.][0-9]+" clotho_ccache_version "${clotho_ccache_version}")
    if(clotho_ccache_version VERSION_GREATER_EQUAL 4.8) # the first to take settings as arguments
      get_filename_component(clotho_checkouts "${CMAKE_CURRENT_SOURCE_DIR}" DIRECTORY)
      set(CMAKE_CXX_COMPILER_LAUNCHER
          "${CLOTHO_CCACHE}" "base_dir=${clotho_checkouts}" hash_dir=false
          sloppiness=pch_defines,time_macros,include_file_mtime,include_file_ctime)
      set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_CXX_COMPILER_LAUNCHER})
      if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # ccache caches a file compiled against a GCC PCH only with -fpch-preprocess.
        add_compile_options("-ffile-prefix-map=${CMAKE_BINARY_DIR}=." -fpch-preprocess)
      else()
        add_compile_options(-ffile-compilation-dir=.)
      endif()
      set(clotho_shares_ccache ON)
      message(STATUS "Compiling through ${CLOTHO_CCACHE}")
    endif()
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT DEFINED CMAKE_LINKER_TYPE)
    get_filename_component(clotho_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(CLOTHO_LLD ld.lld HINTS "${clotho_compiler_dir}")
    if(CLOTHO_LLD)
      set(CMAKE_LINKER_TYPE LLD) # ignored by CMake before 3.29
      message(STATUS "Linking with ${CLOTHO_LLD}")
    endif()
  endif()
endif()

# A Debug build is optimized at -O1: the tests spend their time in the compiler, so this
# saves far more than it adds to a rebuild. For stepping through in a debugger, configure
# with -DCMAKE_CXX_FLAGS_DEBUG="-g -O0". Flags other than CMake's default are kept.
if(NOT MSVC AND CMAKE_CXX_FLAGS_DEBUG STREQUAL "-g")
  set(CMAKE_CXX_FLAGS_DEBUG "-g -O1")
endif()

# Every build type keeps assert() live, shipped builds included: a violated
# invariant stops the program and reports where (docs/PRINCIPLES.md), and an
# assertion compiled out of the binary users run cannot. Measured against
# -DNDEBUG (clang 22, -O3): every tests/perf case and a UVM compile moved by less
# than run-to-run noise; a microbenchmark that is mostly garbage collection runs
# 1.35x the instructions, from the collector's per-object field assertions. Checks
# too slow to ship -- heap lookups and whole-structure verifiers such as the GC's
# heap verify, 2.3x on that microbenchmark -- are behind CLOTHO_EXTRA_ASSERTS
# instead. CMake's defaults put NDEBUG in the flags of every non-Debug type, so it
# is removed there; a normal variable shadows the cache entry for this project and
# every dependency it fetches.
foreach(lang C CXX)
  foreach(config RELEASE RELWITHDEBINFO MINSIZEREL)
    string(REGEX REPLACE "[-/]DNDEBUG" "" CMAKE_${lang}_FLAGS_${config} "${CMAKE_${lang}_FLAGS_${config}}")
  endforeach()
endforeach()

# Checks too slow for a shipped build. On by default in Debug; CI also runs the
# suite with them on.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(clotho_extra_asserts_default ON)
else()
  set(clotho_extra_asserts_default OFF)
endif()
option(CLOTHO_EXTRA_ASSERTS "Build in checks too slow for a shipped build (GC heap verify)"
       ${clotho_extra_asserts_default})
if(CLOTHO_EXTRA_ASSERTS)
  add_compile_definitions(CLOTHO_EXTRA_ASSERTS)
endif()

# Release ships stripped: CMake's Release already omits -g, and this drops the
# symbol table too. Profiling or debugging clotho itself is what RelWithDebInfo
# is for.
#
# This is the host binary only. The JIT'd design's optimization level is a run-time
# decision (`-O` on the command line), and LLVM is a prebuilt library at whatever
# level it was packaged with; neither is affected by any of this.
if(NOT MSVC)
  add_link_options($<$<CONFIG:Release>:-s>)
endif()

# Warnings apply to clotho targets only, not fetched dependencies. The flags are
# GCC/Clang spelling; a cl-style driver (MSVC, or clang-cl) takes the /-forms.
# Note clotho cannot be built by MSVC proper regardless — the runtime's wide
# arithmetic uses `unsigned __int128`, which only GCC and Clang provide — so the
# cl-style branch exists for clang-cl.

add_library(clotho_warnings INTERFACE)
if(MSVC)
  target_compile_options(clotho_warnings INTERFACE
    /W4
    # See the -Werror=switch rationale below.
    /we4062
  )
else()
  target_compile_options(clotho_warnings INTERFACE
    -Wall -Wextra
    # Omitted aggregate members value-initialize; flagging them fights the
    # designated-initializer style used throughout.
    -Wno-missing-field-initializers
    # The IR layer's correctness story for adding ops rests on exhaustive
    # switches over Inst::Tag in several consumers; a silently non-exhaustive
    # switch is a miscompile factory, so promote it to an error.
    -Werror=switch
  )
endif()

option(CLOTHO_SANITIZE "Build with AddressSanitizer + UndefinedBehaviorSanitizer" OFF)

# Work in progress, Debug-only. An unfinished command or check is offered only by
# a Debug build; Debug is the default, so it is reachable by default, and neither
# shipped configuration exposes something that is not ready.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(CLOTHO_WIP_DEFAULT ON)
else()
  set(CLOTHO_WIP_DEFAULT OFF)
endif()

# `synth`: only the CLI wiring is conditional. clotho_legalize is always built and
# always linked into clotho_test, so the analysis and the writer are covered by
# the full suite in every configuration -- what the others skip is argument
# plumbing.
option(CLOTHO_SYNTH "Expose the unfinished `synth` command in the CLI" ${CLOTHO_WIP_DEFAULT})

# `lsp` and `dap`: unfinished servers, offered the same way as `synth`, except
# that the whole server is conditional, not just its CLI wiring. Off, the server
# libraries and the JSON library behind them (glaze, and the notices it carries)
# are neither built nor linked, and their tests are not part of the suite.
option(CLOTHO_LSP "Build and expose the unfinished `lsp` command (language server)" ${CLOTHO_WIP_DEFAULT})
option(CLOTHO_DAP "Build and expose the unfinished `dap` command (debug adapter)" ${CLOTHO_WIP_DEFAULT})

# `--sanitize=xprov`: the flag is parsed and carried in SimulationConfig, but no
# backend pass reads the bit yet, so it instruments nothing. An operator who
# reaches for a sanitizer and gets silence is worse served than one told the check
# does not exist. As with `synth`, the `Sanitizer::XProv` bit and everything
# behind it stay unconditional; what the shipped configurations drop is the CLI
# wiring.
option(CLOTHO_XSAN "Expose the unfinished `--sanitize=xprov` check in the CLI" ${CLOTHO_WIP_DEFAULT})
if(CLOTHO_SANITIZE)
  if(MSVC)
    message(FATAL_ERROR "CLOTHO_SANITIZE requires a GCC/Clang driver")
  endif()
  # UBSan only prints and continues by default, which leaves the exit status of a
  # test that hit undefined behavior unchanged; make every finding stop the run.
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined
                      -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined)
endif()

include(FetchContent)

# System LLVM. Used by the backend for native codegen. This install ships LLVM
# as a single shared library, so prefer the `LLVM` imported target; fall back
# to per-component static libs if only those are present.
# NO_SYSTEM_ENVIRONMENT_PATH: do not infer LLVM's location from PATH.
#
# CMake otherwise searches the parent of every PATH entry, so a machine with ROCm
# installed (/opt/rocm/bin on PATH) finds /opt/rocm/llvm before the system LLVM.
# That copy is built without RTTI and cannot link clotho_ir. Which LLVM to use is
# not something PATH should decide -- pass -DLLVM_DIR=... to choose deliberately.
find_package(LLVM REQUIRED CONFIG NO_SYSTEM_ENVIRONMENT_PATH)
message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION} at ${LLVM_DIR}")
if(NOT LLVM_VERSION_MAJOR EQUAL 23)
  message(FATAL_ERROR "Clotho requires LLVM 23, found ${LLVM_PACKAGE_VERSION}")
endif()
if(TARGET LLVM)
  set(LLVM_LIBS LLVM)
else()
  llvm_map_components_to_libnames(LLVM_LIBS core support orcjit jitlink native bitwriter bitreader
                                  linker)
  get_target_property(clotho_llvm_type LLVMCore TYPE)
  if(clotho_llvm_type STREQUAL "SHARED_LIBRARY")
    set(CLOTHO_LLVM_SPLIT ON)
  endif()
endif()

# A `clotho` that runs where the toolchain that built it is absent, as a release
# needs: the C++ runtime linked in, as LLVM already is when the LLVM found ships only
# static libraries (toolchain/). The C library stays the system's. On macOS the C++
# library is the one beside LLVM, which toolchain/ builds for this: the system's is
# older than what Clotho uses.
option(CLOTHO_STATIC_RUNTIME "Link the C++ runtime into clotho (a release build)" OFF)
if(CLOTHO_STATIC_RUNTIME)
  if(APPLE)
    list(GET LLVM_LIBRARY_DIRS 0 clotho_llvm_lib_dir)
    foreach(lib libc++.a libc++abi.a)
      if(NOT EXISTS "${clotho_llvm_lib_dir}/${lib}")
        message(FATAL_ERROR "CLOTHO_STATIC_RUNTIME: ${lib} is not beside LLVM in ${clotho_llvm_lib_dir}")
      endif()
    endforeach()
    # dyld coalesces each exported weak definition with the other loaded images'
    # definitions of the symbol, preferring a strong one. The system libc++ is loaded
    # even though clotho links only libSystem (CoreFoundation and Foundation, which
    # dyld loads into the process, bring it in), so an exported libc++ template
    # instantiation, typeinfo or operator new in `clotho` was bound to the system's:
    # doctest's std::basic_filebuf constructor ran in /usr/lib/libc++.1.dylib, whose
    # allocation check aborted ("typed operator new being invoked before its static
    # initializer in libcxx has been executed"). The C++ runtime's symbols are
    # therefore kept out of the export table (macos-private-cxx-runtime.exp), so
    # clotho's code binds only to its own copy.
    add_link_options(-nostdlib++ "${clotho_llvm_lib_dir}/libc++.a" "${clotho_llvm_lib_dir}/libc++abi.a"
                     "LINKER:-unexported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos-private-cxx-runtime.exp")
  elseif(WIN32)
    add_link_options(-static)
  else()
    add_link_options(-static-libstdc++ -static-libgcc)
  endif()
endif()

# slang declares fmt, mimalloc and tomlplusplus with FIND_PACKAGE_ARGS, and looks
# for a system Boost, so a host package silently replaces the pinned source it would
# otherwise fetch. That makes the build depend on whatever the host distro ships: a
# host fmt that is ABI- or API-divergent from the pin breaks the slang build outright
# (Arch's 12.1.0 does — `fmt::format` is not visible through the headers slang
# includes), a host mimalloc or tomlplusplus is a shared library the binary then
# needs at run time, and the toolchain varies across CI platforms. Force the pinned
# sources so every host resolves them identically.
foreach(pkg fmt mimalloc tomlplusplus Boost)
  set(CMAKE_DISABLE_FIND_PACKAGE_${pkg} ON)
endforeach()

if(WIN32 AND NOT MSVC)
  # Generated code recurses on the main thread's stack, as a stream does through up to
  # 4096 objects one inside the other. Windows gives a program 1 MB unless it asks for more;
  # this is what Linux and macOS give. src/link/Link.cpp does the same for the executables
  # that clotho makes.
  add_link_options("LINKER:--stack=8388608")

  # $finish longjmps out of the middle of a simulation, back to the setjmp in
  # run_jit, deliberately abandoning the JIT'd coroutine frames it jumps over.
  # Windows' longjmp is SEH-based: it *unwinds*, which needs valid unwind data
  # for every frame in between, and JIT'd code registers none — so the unwind
  # aborts the process instead of returning to the host. mingw-w64 selects the
  # plain non-unwinding `_setjmp(buf, NULL)` when this is defined, which is the
  # semantics clotho wants (and what glibc and Darwin already give it). Applied
  # as a compile definition rather than a #define so it precedes every
  # transitive <setjmp.h>.
  add_compile_definitions(__USE_MINGW_SETJMP_NON_APP_CONTEXT)
endif()

if(WIN32)
  # slang defaults to mimalloc, whose malloc/free/realloc/_msize overrides
  # collide with the Windows CRT's own at link time (lld-link reports every one
  # as a duplicate symbol). It is an allocator speedup, not a dependency of any
  # slang API clotho uses.
  set(SLANG_USE_MIMALLOC OFF CACHE BOOL "" FORCE)
endif()

# Elsewhere mimalloc replaces malloc and free for the whole process. slang pins
# v3.3.2, whose free indexes a page map that its first allocation creates; glibc 2.44
# calls free(NULL) from libstdc++'s static initializers before any allocation, so a
# clotho built with it crashes before main on such a system
# (https://github.com/microsoft/mimalloc/issues/1341). v3.4.4 starts from a static
# page map that maps NULL. The first declaration of a dependency is the one
# FetchContent uses, so this one precedes slang's.
FetchContent_Declare(
  mimalloc
  GIT_REPOSITORY https://github.com/microsoft/mimalloc.git
  GIT_TAG        1f06f694972279bbc7ec72902e8570f5784d0fc9 # v3.4.4
)

# CMake reruns a FetchContent patch step only when its command changes, so a new or
# edited patch would never reach an existing build's slang checkout. The command
# therefore carries a hash of the whole patch set; ApplySlangPatch.cmake ignores it.
file(GLOB clotho_slang_patches "${CMAKE_CURRENT_SOURCE_DIR}/patches/slang-*.patch")
list(SORT clotho_slang_patches)
set(clotho_slang_patch_text "")
foreach(p IN LISTS clotho_slang_patches)
  file(READ "${p}" clotho_patch_body)
  string(APPEND clotho_slang_patch_text "${p}\n${clotho_patch_body}")
endforeach()
string(SHA256 clotho_slang_patch_hash "${clotho_slang_patch_text}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${clotho_slang_patches})

FetchContent_Declare(
  slang
  GIT_REPOSITORY https://github.com/MikePopoloski/slang.git
  # Post-8.0: the v8.0 release tag predates the slang analysis library
  # (AnalysisManager, dataflow diagnostics like inferred-latch), which the
  # frontend runs after elaboration.
  GIT_TAG        6933832c97c39976890e5f12b69245f061d60a9a # v10.0-360-g6933832c9
  # Every patches/slang-*.patch is applied, in name order:
  #
  # slang-stream-operands: LRM 11.4.14 streaming concatenations. A `with` operand may
  # follow a dynamically sized one; it is a one-dimensional array, whose elements need
  # not have a fixed size, and its range may be empty; an untagged union contributes its
  # first member; an unpack can write an associative array's entries, but not
  # nonblocking; a source stream may be wider than an unpack takes; and a target holds
  # no nested stream (A.10 item 52). No `with` range is an error for its values until it is
  # evaluated. Constant evaluation follows the same rules, or reports that the expression is
  # not constant. A target's `with` operand is one write, of the selected elements if they
  # are constant, for which a slice of an unpacked array covers all of its elements; its
  # range is read before the writes. Not upstream.
  #
  # slang-stream-positions: where a stream may stand (LRM 11.4.14). It is allowed as an
  # output or inout argument, as the target of force, release, assign and deassign when
  # every operand is a whole singular variable, and cast to a wider type; it is an error
  # as an arm of ?: and as a target that holds a net. A cast of a stream to an integral
  # type is allowed in a constraint. The fields and widths of the built-in coverage
  # option structures are set. Not upstream.
  #
  # slang-streamed-objects: class handles in a stream (LRM 11.4.14.1, 11.4.14.3). A
  # target can hold them, classes can be cyclic, and a member that cannot be streamed is
  # left to run time, as are the sizes. A cast can take `this` with hidden members, and
  # no other such handle (6.24.3). A stream takes any class handle; a cast, `$bits` and
  # the bit vector functions take a class made of bit-stream types, cycles included.
  # `$bits` of a call that returns a handle, and an unpack into `this` that assigns a
  # constant its constructor cannot, are errors; a member that the unpack does not write,
  # such as a handle, is no such constant. An embedded covergroup and a static property are
  # no members. A value with a member handle has no size known from its type. Taking a
  # handle as bits counts as use of its object's properties. Not upstream.
  #
  # slang-const-eval-static-init: LRM 13.4.3 says a constant function call's
  # variables "are initialized as they would be for normal simulation". slang
  # skipped a static variable's initializer with a warning, so
  # `localparam P = f(1)` folded from 0 instead of the initializer. Not upstream.
  #
  # slang-class-forward-ref: LRM 8.6 (class methods), 18.5 (constraint blocks),
  # and 19.4/19.5 (a covergroup's coverpoint/cross/iff/event expressions
  # embedded in a class) all give a class's own members unordered visibility to
  # those constructs -- unlike SV's general declare-before-use default (LRM
  # 3.13/6.21) -- but slang's scope-chain walk-up (Lookup.cpp's
  # unqualifiedImpl) unconditionally anchored the search to its own declaration
  # position, so a method, constraint block, or coverpoint that textually
  # preceded the class member it read was misdiagnosed as "used before its
  # declaration". See docs/design/classes.md.
  #
  # slang-input-port-net-kind: LRM 23.2.2.3 says an input or inout port that
  # omits the port kind "shall default to a net of default net type", and its own
  # mh1/mh2/mh15 examples spell that out for an explicit data type (`inout
  # integer x` is `inout wire integer x`). slang applied the OUTPUT rule to
  # inputs -- a data type means a variable -- deliberately, because LRM 6.7.1
  # admits only 4-state types for a net and `input int i` would otherwise be
  # rejected as a net of an illegal type. The patch keeps that escape hatch
  # and follows the LRM for the rest, in both the ANSI and non-ANSI builders: a
  # net only where the syntax alone proves one is legal, so `logic`/`reg`/
  # `integer`/`time` with no unpacked dimension and a usable `default_nettype.
  # Without it `input logic [7:0] d` read x undriven instead of z, and a non-ANSI
  # `inout logic [7:0] d;` was rejected outright as a variable port with an inout
  # direction. Carries its own slang unit test. See
  # docs/design/program-blocks.md.
  #
  # slang-randseq-rule-pairing: two randsequence elaboration defects, both of
  # which silently hand the frontend the wrong AST rather than diagnosing.
  # createCaseProd pushed one ProdItem per case LABEL but consumed one per case
  # ITEM, so every rs_case item after a multi-label one picked up the previous
  # item's production; and the rule block symbol created the weight clause's
  # code block once per prod, which bound its statements N times and
  # desynchronized createRule's positional pairing for a rule with two or more
  # code-block prods. See docs/design/randsequence.md.
  #
  # slang-enum-cast-context: LRM 6.19.4 says "Casting to an enum type shall cause
  # a conversion of the expression to its base type", and 6.24.1 that a static
  # cast returns "the value that a variable of the casting type would hold after
  # being assigned the expression". So the operand is sized by the cast's base
  # type, as in any assignment. slang only pushed the target's width into the
  # operand when the operand was assignment compatible with the target, which an
  # enum never is, so `e_t'('hx)` (40-bit base) was `00xxxxxxxx`, `e_t'('1)` was 1
  # and `e_t'(x + 2'd1)` lost its carry. This is upstream slang commit 15f633ba6
  # verbatim; it must apply before slang-unsized-xz-extend, which extends the
  # same operand, and it sorts first. Drop it on the first bump past that commit.
  #
  # slang-unsized-xz-extend: LRM 5.7.1 says an unsized unsigned literal whose
  # high-order bit is x or z "shall be extended to the size of the expression
  # containing the literal constant", with x or z. slang only zero-extended, so
  # `reg [63:0] r = 'bx` held 32 x bits under 32 zeros, in the AST Clotho lowers
  # and in every value slang folds (parameters, enum members, constant
  # functions, case labels). This is upstream slang commit 0f89ca18 verbatim
  # (IntegerLiteral::propagateType); drop it on the first bump past that commit.
  #
  # slang-floating-assignment-type: LRM 11.8.1 says an expression's type depends only on its
  # operands, and 11.4.11 that an integral arm beside a shortreal one is cast to shortreal.
  # slang pushed a real target's type, of an assignment or a cast, down into a shortreal
  # expression, so `r = i + sr` converted `i` straight to real. An explicit floating cast
  # inside another cast was also retyped to the outer type, which skipped its rounding:
  # `int'(shortreal'(h))` is now two conversions. Not upstream.
  #
  # slang-clog2-unknown: LRM 20.8.1 does not say what `$clog2` of an argument with an
  # x or z bit is. Clotho gives all x, at run time and in constants, as Icarus Verilog
  # does (docs/LRM_NOTES.md, note 53). slang's Clog2Function::eval flattened the
  # unknown bits to 0 and folded a number, so `logic [$clog2(8'bx)-1:0]` was a
  # two-bit vector. A built-in system function cannot be replaced from outside:
  # Compilation::addSystemSubroutine keeps the subroutine already registered under
  # a name. Not upstream.
  #
  # slang-literal-operator-result: a number is not a string without a cast (LRM 6.16,
  # Table 6-9). slang took an operator applied to a string literal, a tolerance range, and a
  # `?:`, concatenation or range with a literal in only one part, for a string literal, so
  # `s = -"a"` was accepted and some of these forms crashed. Not upstream.
  #
  # slang-foreach-extra-variables: LRM 12.7.3, "The number of loop variables shall not be
  # greater than the number of dimensions". slang stopped only at a scalar, so a variable past
  # the last dimension of an array of reals, structs, handles or 1-bit enums was accepted. Not
  # upstream.
  #
  # slang-implicit-event-no-statement: `@*` waits for what the statement it controls reads
  # (LRM 9.4.2.2). slang also accepted it inside an assignment or a `->>`, where there is no
  # such statement. Not upstream.
  #
  # slang-randseq-body-context: the code of a randsequence production is part of the body around
  # it, under the restrictions of a function, `final`, `always_comb`, `always_latch` and
  # `always_ff` (LRM 13.4, 9.2.3, 9.2.2). slang bound it as if no body held it. Not upstream.
  #
  # slang-modifiable-method-objects: a method that changes its object, and $random with a seed,
  # need one that may be changed (LRM 6.20, 10.4, 11.4.11, 20.14.1). slang did not ask, so a
  # constant was silently modified and a net or a `?:` accepted. A call's result is changeable
  # (13.4.1). Not upstream.
  #
  # slang-type-param-override: `-G T=<type>` on a top-level type parameter was dropped
  # silently: slang's cli overrides skipped `isTypeParam` and parsed every value as an
  # expression. The value now parses as a data type when it is no expression, and the
  # override reaches the type parameter's builder through the hierarchy override node,
  # keyed by its declarator like a value parameter's (LRM 6.20.3, 23.10.2). Not upstream.
  # slang-string-byte-concat: beside a string, a 2-state 8-bit value in a concatenation,
  # such as a `byte`, converts as `string'(c)` does, with its own warning,
  # `string-byte-concat`; slang reported it under `string-int-concat`, which Clotho makes
  # an error (LRM 6.16). A deliberate departure from the LRM (docs/lrm/1012.md). Not
  # upstream.
  #
  # slang-string-unbounded-range: `s inside {["m":$]}`, `case (s) inside ["m":$]`,
  # `r inside {[5.0:$]}` and `e inside {[B:$]}` over an enum (IEEE 1800-2023 11.4.13)
  # aborted in ConversionExpression::makeImplicit's assertion (a slang Debug build; a
  # Release one went on): ValueRangeExpression::propagateType converted the `$` bound to
  # the type of the set, which an unbounded literal is not assignable to where it is
  # `string`, `real` or an enum. A `$` over these now stays unconverted; the lowerer
  # reads the literal itself (is_unbounded_bound), and a string has no lowest or highest
  # value, so that side bounds nothing. Not upstream.
  #
  # slang-class-super-new-block: slang found a `super.new` only as the constructor's
  # first statement itself, so one inside `begin ... end` or after a label (LRM 8.15's
  # first statement executed) was not taken for the base constructor call, and a base
  # class with required arguments reported that nothing called it. Not upstream.
  #
  # slang-class-inherited-iface-impl: an inherited method that does not match the
  # interface class a subclass implements (LRM 8.26) was reported on the base class's
  # declaration, which is legal by itself. It is now reported at the `implements`
  # clause, with a note at the inherited method. Not upstream.
  #
  # slang-bits-class-handle: `$bits` of an expression that is, or holds, a class handle
  # (IEEE 1800-2023 20.6.2) folded to the size of the handle's declared class in every
  # constant context: a parameter, a packed dimension, a generate condition, and Clotho's
  # own fold of the call. 11.4.14.1 streams the object a handle refers to, and nothing for
  # a null one, so the value belongs to the object, not to the type: 0 for a null handle,
  # more for a derived object. Such an operand is now evaluated as a dynamically sized
  # one is, which a variable has no value for, so it is no constant: slang reports it where
  # one is required, and Clotho refuses the rest (Lowerer::bits_of_expr). The data-type
  # form keeps its size. Not upstream.
  #
  # slang-bits-dynamic-call: IEEE 1800-2023 20.6.2 says "It shall be an error to enclose a
  # function that returns a dynamically sized data type". slang accepted such a call as the
  # operand of `$bits`, folding one that returns a queue to the element's width and running
  # one that returns a string. Not upstream.
  #
  # slang-bits-operand-type: IEEE 1800-2023 20.6.2 takes the legal operands of `$bits` from
  # 6.24.3, the bit-stream types. slang also accepted a real, a shortreal and an unpacked
  # union. Not upstream.
  #
  # slang-string-ato-const: `atoi`, `atohex`, `atooct`, `atobin` and `atoreal` gave a
  # constant expression another value than the runtime does (src/runtime/Strings.cpp):
  # slang took a sign, which IEEE 1800-2023 6.16.9 says the conversion does not parse, gave
  # 0 for a value over 32 bits where the note says it is truncated, and read `inf`, `nan`
  # and hex floats as reals. What `atoreal` accepts is docs/LRM_NOTES.md, note 89. Not
  # upstream.
  #
  # slang-array-query-non-array: IEEE 1800-2023 20.7 makes `$dimensions` 0 "for any
  # other type" (a real, a class handle, ...) and the other query functions 'x on such
  # an argument, which slang rejected. A scalar is a simple bit vector [0:0], with one
  # dimension. Not upstream.
  #
  # slang-array-query-run-time-dimension: exports the dimension walk of the patch above, which
  # it must follow, as Type::getDimension, and what a type alone answers as
  # getArrayQuery. IEEE 1800-2023 20.7: a constant out-of-range dimension gives 'x,
  # which slang rejected; only dimension 1 of an associative array is restricted by the index
  # type, where any constant dimension was; `$right` of a signed index type is its highest
  # value, not all ones; a constant query of an operand whose outermost dimension is variable-sized needs its value (LRM_NOTES 981); a query
  # on an associative dimension returns `integer`, not the index type, unless the index is
  # wider than 32 bits, then a 4-state type that holds its values (LRM_NOTES 252). Not
  # upstream.
  #
  # slang-conditional-implication: Table 11-2 ranks `?:` above `->` and `<->`, so
  # `a ? b : c -> d` is `(a ? b : c) -> d`. slang parsed `c -> d` as the third operand.
  # Not upstream.
  #
  # slang-default-argument-scope: 13.5.3, a default argument "is evaluated in the scope
  # containing the subroutine declaration", so a formal, a local or a label of an enum type
  # that a formal declares inline never hides a name in it and it cannot name one. slang
  # looked in the subroutine first. The one exception is slang-default-argument-scope_formal:
  # a name that does not resolve there is taken as the earlier formal of that name, with a
  # warning, because stock UVM computes `verbosity` from `severity` so. Not upstream.
  #
  # slang-defparam-instance-array: LRM 23.10.1 allows a `defparam` anywhere in the
  # design. slang's search for defparams and binds skipped instance arrays, so one
  # inside an element was ignored. The same clause lets such a `defparam` change
  # nothing outside its element, which slang checked against the whole array. Not
  # upstream.
  #
  # slang-matching-type-hash: LRM 8.25 makes specializations over matching types
  # (6.22.1) one class. slang compared their hashes first, which told `int` from
  # `bit signed [31:0]` and one declaration of `virtual I` from another. It also checked
  # as one two instances whose type arguments `$typename` or a struct's fields tell
  # apart. `logic` and `logic [0:0]`, which slang also calls matching, stay separate
  # classes. Not upstream.
  #
  # slang-const-eval-struct-default: LRM 7.2.2 initializes variables of an unpacked
  # struct type with each member's default value. Constant evaluation used Table 7-1
  # defaults instead, ignoring member defaults for locals and implicit return variables.
  # Not upstream.
  #
  # slang-matching-type-struct-identity: LRM 6.22.1 d) and 25.9 keep structs and unions
  # from separate declarations distinct. `Type::isSameElaboration` compared them field by
  # field, which merged `virtual I#(a_t)` with `virtual I#(b_t)` and skipped elaboration
  # checks on a second module instance. Not upstream.
  #
  # slang-type-param-default-inline: LRM 8.25 makes `S#()` the one specialization using
  # default parameter values. Resolving an unoverridden inline struct, union, or enum
  # default inside each trial `ClassType` gave every `S#()` a distinct type and elaborated
  # enum defaults before `populate()` set the class syntax. Not upstream.
  #
  # slang-for-type-reference: Annex A footnote 18, a type reference in a variable
  # declaration needs `var`; slang did not ask for it in a `for` initializer. Not
  # upstream.
  #
  # slang-tolerance-truncation: 11.4.13 truncates a real tolerance converted to an
  # integral type. slang rounded it in a constant `+/-` range. Not upstream.
  #
  # slang-value-range-tolerance-width: 11.4.13 gives a tolerance range the type of A. slang
  # formed an integral one in the comparison type, so it did not wrap at A's width. Not
  # upstream.
  #
  # slang-unique-operands: 18.5.4 lists variables and slices of unpacked arrays in a
  # `unique` constraint, `rand` or not. slang required `rand` ones, took selects of
  # packed values and asserted on a value range. Not upstream.
  #
  # slang-set-member-of-array-comparisons: an array member of an `inside` in a constraint is
  # compared element by element (LRM 11.4.13), in the types of the value and the element
  # alone, as every other member. Not upstream.
  #
  # slang-void-function-name: 13.4.1 forbids an object with the function's name inside
  # its scope. A nonvoid function's return variable catches that; a void one has none.
  # Not upstream.
  #
  # slang-const-eval-if-violation: a constant function walked on through an if-else-if
  # series after a true condition, counted the final else as a second match, and took
  # an `if` nested in a branch for part of the series (LRM 12.4, 12.4.2). The two
  # diagnostics for a `unique` or `priority` if violation also had a `{}` for the
  # condition's value and were given none, so formatting them aborted the compiler.
  # Not upstream.
  #
  # slang-const-eval-repeat-count: a `repeat` in a constant function read its count as an
  # integer, which aborted on a real one (LRM 6.12.1 rounds it), and refused a negative
  # one, which LRM 12.7.2 treats as zero. Not upstream.
  #
  # slang-disable-upward-name: LRM 23.9 searches the modules above for a task or named
  # block that a module does not declare. slang did so for a `disable` of a hierarchical
  # name only, so a simple name was undeclared. A simple name found above is also
  # recorded as an upward reference, as a dotted one is, so that a later instance of the
  # same body is not taken for a copy of this one. Not upstream.
  #
  # slang-concat-item-type: 10.10 takes each item of an unpacked array concatenation
  # by its self-determined type and assigns it to an element. slang sized the item's
  # operands by the element type, as for an assignment, so `{a + b}` of bytes into an
  # `int` queue kept the carry and `{'1}` was -1. Not upstream.
  #
  # slang-nonblocking-targets: LRM 10.4.2 forbids a nonblocking assignment to an element
  # of a dynamically sized array. slang tested the type of the variable, so it missed one
  # held in a fixed array, and did not pass the kind of assignment to the elements of an
  # assignment pattern, so it missed those and automatic variables there. The `with` range
  # of a streaming target selects elements (11.4.14.4) and was not checked. Not upstream.
  #
  # slang-module-item-assertion: LRM Syntax 16-1 admits no simple immediate assertion as
  # a module item. slang refused one only without a label, and refused a legal one in the
  # action of an unlabeled module-item concurrent assertion (16.14.1). Not upstream.
  #
  # slang-instance-array-part-select: LRM 23.3.3.5 gives each instance of an array a
  # part-select of a packed connection, "iterating through the rightmost dimension
  # first". slang scaled the offset by the size of the dimension before instead, so
  # with unequal sizes two instances took one part and some bits reached none. It also
  # split only a packed array, so an `int` or a packed struct was truncated in each
  # instance (28.3.6 goes by bit length). Not upstream.
  #
  # slang-default-pattern-last-index: filling an array whose highest index is the largest
  # `int` from the type or `default` keys of an assignment pattern overflowed slang's
  # 32-bit loop variable, in the array itself and in one nested in it. Not upstream.
  #
  # slang-variable-force-mixed: LRM 10.6.2 forbids a force or release of a variable that a
  # mix of continuous and procedural assignments assigns, in different bits too, which 6.5
  # allows. slang did not check it. The targets follow the ports, calls and instances that
  # drivers follow. The rule is about the elaborated design, so code that never executes
  # counts, for both the targets and the assignments. Also stops `ValuePath::visitPaths` from asserting on a static property
  # reached through a handle. Not upstream.
  #
  PATCH_COMMAND  ${CMAKE_COMMAND} "-DPATCH_DIR=${CMAKE_CURRENT_SOURCE_DIR}/patches"
                 "-DPATCH_SET_HASH=${clotho_slang_patch_hash}"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ApplySlangPatch.cmake"
)
FetchContent_MakeAvailable(slang)
# slang builds with hidden visibility; clotho does not, and both instantiate
# type_info for slang types (clotho inspects slang's diagnostic arguments). On
# Apple arm64 the two visibilities compare type_info differently, so the
# std::any_cast in slang's own diagnostic formatter threw bad_any_cast there.
# Clotho links slang statically, so default visibility exports nothing extra.
set_target_properties(slang_slang PROPERTIES CXX_VISIBILITY_PRESET default VISIBILITY_INLINES_HIDDEN OFF)

if(WIN32)
  # slang pins its own build to C++20 while clotho is C++23. That is normally
  # harmless, but expected-lite (which backs slang's nonstd::expected) forwards
  # to std::expected exactly when <expected> is available — C++23 on the MSVC
  # STL. So slang compiles SyntaxTree::fromFile returning its own expected type
  # while clotho calls one returning std::expected, and the link fails on the
  # mangled mismatch. Build slang at clotho's standard so both agree.
  set_target_properties(slang_slang PROPERTIES CXX_STANDARD 23)
endif()

# Header-only: SOURCE_SUBDIR none skips doctest's own CMakeLists (its
# cmake_minimum_required predates CMake 4) and just populates the source.
FetchContent_Declare(
  doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git
  GIT_TAG        ae7a13539fb71f270b87eb2e874fbac80bc8dda2 # v2.4.11
  SOURCE_SUBDIR  none
)
FetchContent_MakeAvailable(doctest)
add_library(doctest INTERFACE)
add_library(doctest::doctest ALIAS doctest)
target_include_directories(doctest INTERFACE ${doctest_SOURCE_DIR})

FetchContent_Declare(
  unordered_dense
  GIT_REPOSITORY https://github.com/martinus/unordered_dense.git
  GIT_TAG        231e48c9426bd21c273669e5fdcd042c146975cf # v4.4.0
)
FetchContent_MakeAvailable(unordered_dense)

# JSON, for the language server's JSON-RPC. Header-only, C++23 compile-time
# reflection: an LSP structure is an ordinary aggregate and the wire format
# comes from its member names, so there is no schema to keep in sync by hand --
# which is the failure mode a hand-rolled or macro-driven parser has in a
# protocol this wide. Chosen over nlohmann for speed (a semantic-tokens response
# is a very large array) and over simdjson because its on-demand parser is slow
# exactly when object keys arrive out of order, which is normal for LSP clients.
if(CLOTHO_LSP OR CLOTHO_DAP)
  FetchContent_Declare(
    glaze
    GIT_REPOSITORY https://github.com/stephenberry/glaze.git
    GIT_TAG        be4481f4b106fc82f0b7bc85f6a92202f8c0dd59 # v8.0.0
  )
  FetchContent_MakeAvailable(glaze)
endif()

# libsva: the concurrent-assertion temporal engine — a Zig static library plus a
# C header (https://github.com/coderkalyan/libsva). It builds the SVA IR, lowers
# it to automata, and hands back tables; see docs/design/concurrent-assertions.md.
#
# This is the first dependency clotho builds with an external tool rather than
# fetching sources for CMake to compile, so it does not follow the FetchContent
# pattern above. It is also a FRONT-END-ONLY dependency: the IR is built,
# lowered, and discarded during lowering, and no libsva code runs in a simulated
# process, so only the `clotho` target links it.
option(CLOTHO_SVA "Concurrent-assertion support (requires Zig and libsva)" ON)
set(CLOTHO_LIBSVA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../libsva"
    CACHE PATH "libsva source tree, built in place with `zig build`")
# A Zig target triple for libsva, for when the zig that builds it does not run
# natively on the target. Empty builds for the host, which is the normal case.
set(CLOTHO_LIBSVA_ZIG_TARGET "" CACHE STRING
    "Zig -Dtarget for libsva (empty: the host)")

if(CLOTHO_SVA)
  find_program(ZIG_EXECUTABLE zig REQUIRED DOC "Zig 0.16+, used to build libsva")
  if(NOT EXISTS "${CLOTHO_LIBSVA_DIR}/build.zig")
    message(FATAL_ERROR
      "CLOTHO_SVA is ON but no libsva at ${CLOTHO_LIBSVA_DIR}.\n"
      "Point -DCLOTHO_LIBSVA_DIR=<path> at a checkout, or configure with "
      "-DCLOTHO_SVA=OFF to build without concurrent assertions.")
  endif()

  # Keep libsva's assertions live in every clotho build type. They enforce the IR
  # contract (operand layers, range well-formedness, dense atoms), and a violation
  # is a clotho bug that must abort rather than lower to a wrong monitor — so
  # ReleaseFast is deliberately never selected here.
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_libsva_optimize Debug)
  else()
    set(_libsva_optimize ReleaseSafe)
  endif()

  set(_libsva_prefix ${CMAKE_CURRENT_BINARY_DIR}/libsva)
  # Zig names a static library sva.lib on Windows, whatever the ABI.
  if(WIN32)
    set(_libsva_lib ${_libsva_prefix}/lib/sva.lib)
  else()
    set(_libsva_lib ${_libsva_prefix}/lib/libsva.a)
  endif()
  # Clotho includes the header as <libsva/sva.h>. A bare <sva.h> resolves to
  # src/Sva.h on a case-insensitive filesystem (macOS, Windows), because src/
  # precedes this directory on the include path.
  set(_libsva_include ${_libsva_prefix}/inc)
  file(GLOB _libsva_sources "${CLOTHO_LIBSVA_DIR}/src/*.zig")

  # -Dcpu=baseline: Zig otherwise targets the build machine's CPU, for libsva's
  # code and for the compiler_rt it bundles. That compiler_rt once supplied
  # clotho's memcpy and memset as well, so a binary built on a machine with newer
  # vector extensions died with SIGILL at startup on an older one. libsva keeps
  # those names to itself on ELF now (tests/runtime_test.cpp holds it to that);
  # the rest of its code still has to run wherever clotho does.
  set(_libsva_zig_args -Doptimize=${_libsva_optimize} -Dcpu=baseline)
  if(CLOTHO_LIBSVA_ZIG_TARGET)
    list(APPEND _libsva_zig_args -Dtarget=${CLOTHO_LIBSVA_ZIG_TARGET})
  elseif(APPLE AND CMAKE_OSX_DEPLOYMENT_TARGET)
    # Zig otherwise targets the build machine's macOS version, so libsva's objects
    # would require a newer macOS than the rest of clotho (ld warns "built for newer
    # 'macOS' version").
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
      set(_libsva_zig_arch aarch64)
    else()
      set(_libsva_zig_arch x86_64)
    endif()
    list(APPEND _libsva_zig_args -Dtarget=${_libsva_zig_arch}-macos.${CMAKE_OSX_DEPLOYMENT_TARGET})
  endif()
  add_custom_command(
    OUTPUT ${_libsva_lib} ${_libsva_include}/libsva/sva.h
    COMMAND ${ZIG_EXECUTABLE} build --prefix ${_libsva_prefix} ${_libsva_zig_args}
    COMMAND ${CMAKE_COMMAND} -E copy ${_libsva_prefix}/include/sva.h
            ${_libsva_include}/libsva/sva.h
    WORKING_DIRECTORY ${CLOTHO_LIBSVA_DIR}
    DEPENDS ${_libsva_sources} ${CLOTHO_LIBSVA_DIR}/build.zig
            ${CLOTHO_LIBSVA_DIR}/include/sva.h
    COMMENT "Building libsva (${_libsva_optimize}) with zig"
    VERBATIM
  )
  add_custom_target(libsva_build DEPENDS ${_libsva_lib})

  # The header is generated, so its directory must exist at configure time for
  # INTERFACE_INCLUDE_DIRECTORIES to validate.
  file(MAKE_DIRECTORY ${_libsva_include}/libsva)
  add_library(libsva INTERFACE)
  target_link_libraries(libsva INTERFACE ${_libsva_lib})
  if(WIN32)
    # Zig's standard library calls the native API directly (NtCreateFile,
    # RtlQueryPerformanceCounter, ...), which only ntdll exports.
    target_link_libraries(libsva INTERFACE ntdll)
  endif()
  target_include_directories(libsva SYSTEM INTERFACE ${_libsva_include})
endif()

include(cmake/Libcrv.cmake)

# Simulation runtime: native support routines the JIT'd design calls into. No
# LLVM and no slang — plain native code, so it stays linkable on its own. The
# timing wheel is part of this surface: the runtime exposes it behind a C ABI.
add_library(clotho_runtime STATIC
  src/runtime/AssocArray.cpp
  src/runtime/AssocKey.cpp
  src/runtime/Constraints.cpp
  src/runtime/Containers.cpp
  src/runtime/Format.cpp
  src/runtime/Io.cpp
  src/runtime/Pattern.cpp
  src/runtime/Queue.cpp
  src/runtime/Random.cpp
  src/runtime/Randomize.cpp
  src/runtime/Reports.cpp
  src/runtime/Scheduler.cpp
  src/runtime/Sort.cpp
  src/runtime/Stream.cpp
  src/runtime/Strings.cpp
  src/runtime/Values.cpp
  src/runtime/Vcd.cpp
  src/runtime/Gc.cpp
  src/runtime/Svdpi.cpp
  src/runtime/DpiCheck.cpp
  src/runtime/Coverage.cpp
  src/runtime/Wheel.cpp
  src/runtime/TraceCheck.cpp
)
target_include_directories(clotho_runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# unordered_dense is header-only (INTERFACE), so it adds only an include dir:
# the runtime uses ankerl's map for associative-array storage (LRM 7.8/7.9) and
# for sanitizer per-site bookkeeping. fmt is a real link edge, for diagnostic
# formatting (rt_bounds_report); it arrives with slang's FetchContent, so it is
# already in every clotho link.
target_link_libraries(clotho_runtime PRIVATE clotho_warnings unordered_dense::unordered_dense
                                             fmt::fmt)
# The solver that constraints are solved with, in clotho and, through the kit below, in
# executables.
target_link_libraries(clotho_runtime PUBLIC clotho_crv)
# DpiCheck.cpp's dlopen and dladdr, in libdl before glibc 2.34.
target_link_libraries(clotho_runtime PRIVATE ${CMAKE_DL_LIBS})
if(WIN32)
  # $finish(2)'s resource line has no getrusage here; it reads peak working set
  # through GetProcessMemoryInfo (psapi).
  target_link_libraries(clotho_runtime PRIVATE psapi)

  # The runtime's wide arithmetic is `unsigned __int128`, whose division lowers
  # to compiler-rt's __udivti3 / __umodti3. The MSVC CRT has no such routines
  # and clang-cl does not link compiler-rt's builtins by default, so name the
  # archive that ships alongside the compiler. A MinGW-w64 clang links its own
  # builtins and needs none of this.
  if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    get_filename_component(clotho_llvm_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    file(GLOB clotho_crt_builtins
         "${clotho_llvm_bin}/../lib/clang/*/lib/windows/clang_rt.builtins-*.lib")
    if(clotho_crt_builtins)
      list(GET clotho_crt_builtins 0 clotho_crt_builtin)
      message(STATUS "compiler-rt builtins: ${clotho_crt_builtin}")
      target_link_libraries(clotho_runtime PUBLIC "${clotho_crt_builtin}")
    else()
      message(WARNING "compiler-rt builtins not found under ${clotho_llvm_bin}/../lib/clang; "
                      "128-bit arithmetic will not link")
    endif()
  endif()
endif()
# A Debug build builds the runtime as RelWithDebInfo, not as Debug.
#
# Debug exists for fast iteration on the COMPILER. The runtime is not part of that
# loop: it is stable native code the JIT'd design calls into on every event, and at
# -O0 its trivial leaf functions (unwrap, WheelImpl accessors) stop inlining, so the
# timing wheel reads as pure call overhead -- every simulation slows and every
# `perf` profile lies about where the time went.
#
# So Debug gets -O2 -g here: optimized like RelWithDebInfo and still walkable in a
# debugger, with every check still live. Release and RelWithDebInfo already supply
# the right flags, so the genex leaves them alone.
target_compile_options(clotho_runtime PRIVATE
  $<$<AND:$<CONFIG:Debug>,$<NOT:$<BOOL:${MSVC}>>>:-O2>
  $<$<AND:$<CONFIG:Debug>,$<BOOL:${MSVC}>>:/O2>
)

# IR core: the frozen process IR, its builder, intern pool, printer and
# whole-design analyses. Free of LLVM, slang AND the runtime at source level —
# this is the layer a non-JIT consumer (a synthesis emitter, a language server)
# links against without dragging a code generator in. Keeping it a distinct
# target is load bearing, not cosmetic: it makes the build fail if an analysis
# ever reaches for LLVM.
add_library(clotho_ir_core STATIC
  src/ir/InternPool.cpp
  src/ir/Ir.cpp
  src/ir/Design.cpp
  src/ir/CopyAlias.cpp
  src/ir/UnreadProcesses.cpp
  src/ir/EagerAnalysis.cpp
  src/ir/EagerReport.cpp
  src/ir/BodyEditor.cpp
  src/ir/SinkEager.cpp
  src/ir/SelfWaits.cpp
  src/ir/ListWrites.cpp
  src/ir/Partition.cpp
  src/ir/plan/FeedbackPlan.cpp
  src/ir/plan/InstanceTree.cpp
  src/ir/plan/NbaPlan.cpp
  src/ir/plan/RecordLayout.cpp
  src/ir/plan/Signature.cpp
  src/ir/plan/StateLayout.cpp
  src/ir/plan/StorageLayout.cpp
  src/ir/plan/VcdPlan.cpp
  src/ir/Builder.cpp
  src/ir/Printer.cpp
  src/ir/NeverZ.cpp
  src/ir/ZLeaves.cpp
  src/ir/Typing.cpp
  src/ir/Verify.cpp
  src/ir/Analysis.cpp
  src/ir/DesignQueries.cpp
  src/ir/BackendCheck.cpp
  src/ir/CallGraph.cpp
  src/ir/Schedules.cpp
  src/ir/Eval.cpp
  src/ir/Feedback.cpp
  src/ir/Stability.cpp
)
target_include_directories(clotho_ir_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(clotho_ir_core PUBLIC unordered_dense::unordered_dense)
target_link_libraries(clotho_ir_core PRIVATE clotho_warnings)

# HIR: what lowering builds. Its Builder converts each body to the IR of clotho_ir_core,
# so nothing after lowering links this.
add_library(clotho_hir STATIC
  src/hir/Builder.cpp
)
target_link_libraries(clotho_hir PUBLIC clotho_ir_core)
target_link_libraries(clotho_hir PRIVATE clotho_warnings)

# Simulation code generator: process IR -> LLVM IR -> ORC JIT. The only part of
# the IR layer that needs LLVM, so the only part that links it — and the only
# part that needs the runtime's C ABI layouts (rt_string, rt_queue, ...).
# Process legalization: what hardware each always-block implies. A peer of
# clotho_ir, not a layer inside clotho_ir_core -- the simulator never consumes it,
# so `clotho run` should not link it. Same rule as ir_core: no LLVM, no slang.
add_library(clotho_legalize STATIC
  src/legalize/Legalize.cpp
  src/legalize/Materialize.cpp
)
target_include_directories(clotho_legalize PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(clotho_legalize PUBLIC clotho_ir_core)
target_link_libraries(clotho_legalize PRIVATE clotho_warnings)

add_library(clotho_ir STATIC
  src/ir/llvm/Aggregates.cpp
  src/ir/llvm/Analyses.cpp
  src/ir/llvm/AssocArrays.cpp
  src/ir/llvm/DesignEmitter.cpp
  src/ir/llvm/CodeText.cpp
  src/ir/llvm/Containers.cpp
  src/ir/llvm/Coroutine.cpp
  src/ir/llvm/Dedup.cpp
  src/ir/llvm/Dpi.cpp
  src/ir/llvm/Events.cpp
  src/ir/llvm/Families.cpp
  src/ir/llvm/Feedback.cpp
  src/ir/llvm/GcEmit.cpp
  src/ir/llvm/Inst.cpp
  src/ir/llvm/KeyTables.cpp
  src/ir/llvm/PrintTables.cpp
  src/ir/llvm/Ops.cpp
  src/ir/llvm/Peepholes.cpp
  src/ir/llvm/Places.cpp
  src/ir/llvm/ProcessBodies.cpp
  src/ir/llvm/Processes.cpp
  src/ir/llvm/RootTables.cpp
  src/ir/llvm/RuntimeAbi.cpp
  src/ir/llvm/RuntimeBitcode.cpp
  src/ir/llvm/Sanitizers.cpp
  src/ir/llvm/sched/CombFuseStat.cpp
  src/ir/llvm/sched/EventObjs.cpp
  src/ir/llvm/sched/Groups.cpp
  src/ir/llvm/sched/RunOnce.cpp
  src/ir/llvm/sched/SchedFlags.cpp
  src/ir/llvm/sched/Scheduler.cpp
  src/ir/llvm/sched/SubscriptionOrder.cpp
  src/ir/llvm/sched/EventNets.cpp
  src/ir/llvm/sched/ThunkGroup.cpp
  src/ir/llvm/sched/WaitQueues.cpp
  src/ir/llvm/StateLayout.cpp
  src/ir/llvm/Stores.cpp
  src/ir/llvm/Values.cpp
  src/ir/llvm/Subroutines.cpp
  src/ir/llvm/Swap.cpp
  src/ir/llvm/SystemTasks.cpp
  src/ir/llvm/Trace.cpp
  src/ir/llvm/Vcd.cpp
  src/ir/BuildId.cpp
  src/ir/Codegen.cpp
  src/ir/Jit.cpp
  src/ir/ObjectCache.cpp
  src/ir/TierUp.cpp
  src/ir/CoffArm64.cpp
)
target_include_directories(clotho_ir PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${LLVM_INCLUDE_DIRS})
# Every src/ir/llvm/ file opens with the internal BodyEmitter.h, which pulls in most of
# LLVM; precompiling it once spares each file parsing LLVM again.
target_precompile_headers(clotho_ir PRIVATE src/ir/llvm/BodyEmitter.h)
set_source_files_properties(src/ir/BuildId.cpp src/ir/Jit.cpp src/ir/ObjectCache.cpp src/ir/TierUp.cpp src/ir/CoffArm64.cpp TARGET_DIRECTORY clotho_ir PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# A machine with ROCm installed has a second LLVM under /opt/rocm, and
# find_package picks it over the system one. That copy is built without RTTI, so
# the backend emits references to `typeinfo for llvm::CallbackVH` that nothing
# provides -- and the only symptom is an inscrutable link failure two minutes into
# the build, long after configure said everything was fine.
#
# Fail here instead, naming the fix. Clotho needs RTTI: the backend derives from
# LLVM types whose typeinfo has to come from the LLVM libraries.
if(DEFINED LLVM_ENABLE_RTTI AND NOT LLVM_ENABLE_RTTI)
  message(FATAL_ERROR
    "the LLVM found at ${LLVM_DIR} was built without RTTI, which cannot link clotho_ir.\n"
    "  Point at an RTTI-enabled LLVM, e.g.:\n"
    "    cmake -S . -B build -DLLVM_DIR=/usr/lib/cmake/llvm")
endif()

target_compile_definitions(clotho_ir PUBLIC ${LLVM_DEFINITIONS})
target_link_libraries(clotho_ir PUBLIC clotho_ir_core clotho_runtime ${LLVM_LIBS})
target_link_libraries(clotho_ir PRIVATE clotho_warnings)
# The build ID that build_id() reads. On macOS every file has one.
if(NOT APPLE)
  target_link_options(clotho_ir INTERFACE "LINKER:--build-id")
endif()
# A library that a program with the JIT loads finds the runtime's C API
# (src/runtime/CApi.def) among the program's exports: an ELF shared library through the
# dynamic symbol table, a Windows DLL through libclotho_api.a (below). A Mach-O executable
# exports its global symbols as it is.
file(STRINGS src/runtime/CApi.def clotho_c_api REGEX "^CLOTHO_C_API\\(")
list(TRANSFORM clotho_c_api REPLACE "^CLOTHO_C_API\\((.+)\\)$" "\\1")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/runtime/CApi.def)
if(NOT APPLE)
  set(clotho_c_api_option "LINKER:--export-dynamic-symbol=")
  if(WIN32)
    set(clotho_c_api_option "LINKER:--Xlink=-export:")
  endif()
  list(TRANSFORM clotho_c_api PREPEND "${clotho_c_api_option}" OUTPUT_VARIABLE clotho_c_api_exports)
  target_link_options(clotho_ir INTERFACE ${clotho_c_api_exports})
endif()
# It reads LLVM's from one file, which does not identify an LLVM made of several.
if(CLOTHO_LLVM_SPLIT)
  set_source_files_properties(src/ir/BuildId.cpp PROPERTIES COMPILE_DEFINITIONS CLOTHO_LLVM_SPLIT)
endif()

# Front-end: the slang -> IR translation, plus source-location plumbing and
# structured diagnostics. Needs slang and the IR core but NOT the code
# generator, so it links clotho_ir_core rather than clotho_ir. A consumer that
# only wants "source text -> ir::Module + diagnostics" (check mode, a language
# server) links this and never pulls LLVM in.
add_library(clotho STATIC
  src/Diagnostic.cpp
  src/SourceContext.cpp
  src/SourceMap.cpp
  src/lower/Assertions.cpp
  src/lower/Assign.cpp
  src/lower/AssignTarget.cpp
  src/lower/BuiltinClasses.cpp
  src/lower/Classes.cpp
  src/lower/Constraints.cpp
  src/lower/Containers.cpp
  src/lower/Coverage.cpp
  src/lower/Expr.cpp
  src/lower/Hierarchy.cpp
  src/lower/Lower.cpp
  src/lower/Lowerer.cpp
  src/lower/Nets.cpp
  src/lower/RandNames.cpp
  src/lower/Random.cpp
  src/lower/Scans.cpp
  src/lower/Sort.cpp
  src/lower/Statements.cpp
  src/lower/Streams.cpp
  src/lower/StreamObjects.cpp
  src/lower/StreamReads.cpp
  src/lower/StreamUnpack.cpp
  src/lower/Subroutines.cpp
  src/lower/SvaMonitor.cpp
  src/lower/SystemTasks.cpp
  src/lower/Timing.cpp
  src/lower/Types.cpp
  src/Sva.cpp
)
target_include_directories(clotho PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# Every src/lower/ file opens with the internal Lowerer.h, which pulls in most of
# slang's AST; precompiling it once spares each file parsing slang again.
target_precompile_headers(clotho PRIVATE src/lower/Lowerer.h)
set_source_files_properties(src/Diagnostic.cpp src/SourceContext.cpp src/SourceMap.cpp src/Sva.cpp
  TARGET_DIRECTORY clotho PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# A precompiled header names the headers it was made from by absolute path. In another checkout
# the sources would include the same headers under other paths, and define every type twice.
function(clotho_cache_per_checkout target)
  if(clotho_shares_ccache)
    set_target_properties(${target} PROPERTIES
      CXX_COMPILER_LAUNCHER "${CMAKE_CXX_COMPILER_LAUNCHER};namespace=${CMAKE_BINARY_DIR}")
  endif()
endfunction()
clotho_cache_per_checkout(clotho_ir)
clotho_cache_per_checkout(clotho)
# ccache caches a file compiled against a Clang PCH only when the PCH carries no
# timestamp (https://ccache.dev/manual/4.7.4.html#_precompiled_headers); CI and
# the launcher set above pass the matching sloppiness.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(clotho_ir PRIVATE "SHELL:-Xclang -fno-pch-timestamp")
  target_compile_options(clotho PRIVATE "SHELL:-Xclang -fno-pch-timestamp")
endif()
target_link_libraries(clotho PUBLIC clotho_hir slang::slang)
target_link_libraries(clotho PRIVATE clotho_warnings)
# The model of the constraints of a class is built with libcrv as the class is lowered.
target_link_libraries(clotho PRIVATE clotho_crv)

# Concurrent assertions: the front-end builds an SVA IR through libsva's C API,
# lowers it to a monitor, and reads the tables back into ir::AssertionMonitor. The
# dependency stops here — clotho_ir consumes only that POD, and nothing links
# libsva into the runtime or the JIT.
if(CLOTHO_SVA)
  add_dependencies(clotho libsva_build)
  target_link_libraries(clotho PRIVATE libsva)
  target_compile_definitions(clotho PRIVATE CLOTHO_HAVE_SVA=1)
endif()

if(CLOTHO_LSP OR CLOTHO_DAP)
  # The base-protocol framing shared by the language server and the debug
  # adapter: `Content-Length` over raw descriptors, and nothing else. Its own
  # target rather than a file inside one of them, because both consume it and
  # neither should link through the other -- clotho_lsp must stay LLVM-free
  # (below) and clotho_dap cannot be.
  add_library(clotho_transport STATIC src/transport/Transport.cpp)
  target_include_directories(clotho_transport PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(clotho_transport PRIVATE clotho_warnings)
  find_package(Threads REQUIRED)
endif()

if(CLOTHO_LSP)
  # Language server: JSON-RPC over stdio, the transport threads and the request
  # dispatcher. Links the frontend and nothing below it, so like clotho_ir_core
  # this target's job is partly to make the build fail if the server ever reaches
  # for LLVM: the process an editor keeps open must stay cheap to start, and the
  # worker split depends on the router being able to outlive a simulation that
  # crashed.
  #
  # glaze is PRIVATE: no LSP header names a JSON type, so nothing that links this
  # pays for its templates.
  add_library(clotho_lsp STATIC
    src/lsp/LineIndex.cpp
    src/lsp/Tokens.cpp
    src/lsp/Server.cpp
  )
  target_include_directories(clotho_lsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(clotho_lsp PUBLIC clotho clotho_transport)
  target_link_libraries(clotho_lsp PRIVATE clotho_warnings glaze::glaze)
  target_link_libraries(clotho_lsp PUBLIC Threads::Threads)
endif()

if(CLOTHO_DAP)
  # Debug adapter: DAP over stdio, and the design's own process.
  #
  # Separate from clotho_lsp, and it has to be. A debugger executes the design,
  # so this target reaches the JIT and therefore LLVM -- which is exactly what
  # the invariant above exists to forbid for the server an editor keeps open. It
  # links clotho_ir today only for that dependency's sake; the adapter itself
  # runs the design out of process, so the code here calls nothing in it yet.
  # glaze stays PRIVATE for the same reason it is there: no DAP header names a
  # JSON type.
  add_library(clotho_dap STATIC
    src/dap/Server.cpp
    src/dap/Design.cpp
  )
  target_include_directories(clotho_dap PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(clotho_dap PUBLIC clotho clotho_transport Threads::Threads)
  target_link_libraries(clotho_dap PRIVATE clotho_warnings glaze::glaze)
endif()

# Thin build driver. Needs the code generator explicitly now that `clotho` no
# longer re-exports it.
add_executable(clotho_cli src/main.cpp)
set_target_properties(clotho_cli PROPERTIES OUTPUT_NAME clotho)
if(WIN32)
  # The `clotho` static library archives to clotho.lib, and this executable is
  # named clotho — so the import library the linker writes beside clotho.exe
  # takes the same path and clobbers the archive. The next link then resolves
  # nothing from it (clotho_test fails on exactly the frontend's symbols, while
  # clotho_ir's resolve). Give the archive its own name; nothing outside the
  # build refers to it.
  set_target_properties(clotho PROPERTIES ARCHIVE_OUTPUT_NAME clotho_frontend)
endif()
# `clotho` links clotho_ir_core, NOT the code generator, so the CLI names
# clotho_ir itself — it is the consumer that actually emits and JITs.
target_link_libraries(clotho_cli PRIVATE clotho clotho_ir clotho_warnings)
if(CLOTHO_SYNTH)
  target_link_libraries(clotho_cli PRIVATE clotho_legalize)
  target_compile_definitions(clotho_cli PRIVATE CLOTHO_SYNTH)
endif()
# libclotho_api.a, which a Windows DLL links to call the C API: one archive member per
# function (src/runtime/CApiImport.c.in).
if(WIN32)
  set(clotho_c_api_sources "")
  foreach(CLOTHO_C_NAME IN LISTS clotho_c_api)
    set(source "${CMAKE_CURRENT_BINARY_DIR}/c_api/${CLOTHO_C_NAME}.c")
    configure_file(src/runtime/CApiImport.c.in "${source}" @ONLY)
    list(APPEND clotho_c_api_sources "${source}")
  endforeach()
  add_library(clotho_api STATIC ${clotho_c_api_sources})
  add_dependencies(clotho_cli clotho_api)
endif()
# Without a command there is nothing to link: the shipped simulator contains no
# legalization code and no language server or debug adapter.
if(CLOTHO_LSP)
  target_link_libraries(clotho_cli PRIVATE clotho_lsp)
  target_compile_definitions(clotho_cli PRIVATE CLOTHO_LSP)
endif()
if(CLOTHO_DAP)
  target_link_libraries(clotho_cli PRIVATE clotho_dap)
  target_compile_definitions(clotho_cli PRIVATE CLOTHO_DAP)
endif()
if(CLOTHO_XSAN)
  target_compile_definitions(clotho_cli PRIVATE CLOTHO_XSAN)
endif()

# `clotho --version`. The release is the project version plus a pre-release
# suffix, which a final release leaves empty. The git hash is resolved at
# configure time; a source tree without git (a release tarball) reports
# "unknown" rather than failing.
set(CLOTHO_VERSION_SUFFIX "alpha.1")
set(CLOTHO_VERSION "${PROJECT_VERSION}")
if(CLOTHO_VERSION_SUFFIX)
  string(APPEND CLOTHO_VERSION "-${CLOTHO_VERSION_SUFFIX}")
endif()
execute_process(
  COMMAND git rev-parse --short HEAD
  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
  OUTPUT_VARIABLE CLOTHO_GIT_HASH
  OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_QUIET
)
if(NOT CLOTHO_GIT_HASH)
  set(CLOTHO_GIT_HASH "unknown")
endif()
target_compile_definitions(clotho_cli PRIVATE
  CLOTHO_VERSION="${CLOTHO_VERSION}"
  CLOTHO_GIT_HASH="${CLOTHO_GIT_HASH}"
  CLOTHO_LLVM_VERSION="${LLVM_PACKAGE_VERSION}"
)

# The runtime an executable links: the same sources
# as clotho_runtime plus the executable's main, compiled against libc++'s headers
# so that nothing is left for a C++ library to supply -- no exceptions, no RTTI,
# no extern templates, no hardening checks, {fmt} header-only without locales,
# and operator new/delete from ExeSupport.cpp. An executable links this, the C
# library and compiler-rt, and no C++ library: Clotho would have to carry one built
# for each platform, while the headers are the same for all.
find_path(CLOTHO_LIBCXX_INCLUDE_DIR __config
  PATHS ${LLVM_INCLUDE_DIRS} "${LLVM_LIBRARY_DIRS}/../include" /usr/include
  PATH_SUFFIXES c++/v1
  NO_DEFAULT_PATH)
if(NOT CLOTHO_LIBCXX_INCLUDE_DIR)
  message(FATAL_ERROR "libc++'s headers (c++/v1/__config) were not found beside LLVM or in "
                      "/usr/include; install them (Debian/Ubuntu: libc++-${LLVM_VERSION_MAJOR}-dev), or "
                      "pass -DCLOTHO_LIBCXX_INCLUDE_DIR=<dir>/c++/v1")
endif()
# __config_site is per target, beside __config or in a multiarch <triple>/c++/v1.
file(GLOB clotho_libcxx_config_sites "${CLOTHO_LIBCXX_INCLUDE_DIR}/__config_site"
     "${CLOTHO_LIBCXX_INCLUDE_DIR}/../../*/c++/v1/__config_site")
if(NOT clotho_libcxx_config_sites)
  message(FATAL_ERROR "libc++'s __config_site was not found near ${CLOTHO_LIBCXX_INCLUDE_DIR}")
endif()
list(GET clotho_libcxx_config_sites 0 clotho_libcxx_config_site)
get_filename_component(clotho_libcxx_config_dir "${clotho_libcxx_config_site}" DIRECTORY)
message(STATUS "libc++ headers for executables: ${CLOTHO_LIBCXX_INCLUDE_DIR} (${clotho_libcxx_config_dir})")

# The text `<executable> --licenses` prints, as a byte array. A Windows
# executable links the MinGW-w64 runtime statically, whose ZPL-2.1 parts require
# its notices in a binary; its notice file says so itself.
set(clotho_exe_notices
  src/runtime/exe-notices.txt src/runtime/LICENSE LICENSES/unordered_dense.txt LICENSES/fmt.txt
  LICENSES/libcrv.txt LICENSES/smallvec.txt LICENSES/rust-std.txt LICENSES/Unicode-3.0.txt)
if(WIN32)
  list(APPEND clotho_exe_notices LICENSES/MinGW-w64-runtime.txt)
endif()
set(clotho_licenses_text "")
foreach(notice IN LISTS clotho_exe_notices)
  file(READ "${notice}" text)
  string(APPEND clotho_licenses_text "${text}\n")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${notice}")
endforeach()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/exe-licenses.txt" "${clotho_licenses_text}")
file(READ "${CMAKE_CURRENT_BINARY_DIR}/exe-licenses.txt" clotho_licenses_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," clotho_licenses_hex "${clotho_licenses_hex}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ExeLicenses.inc"
     "static const unsigned char kLicenses[] = {${clotho_licenses_hex}};\n")

add_library(clotho_runtime_exe STATIC
  src/runtime/AssocArray.cpp
  src/runtime/AssocKey.cpp
  src/runtime/Constraints.cpp
  src/runtime/Containers.cpp
  src/runtime/Format.cpp
  src/runtime/Io.cpp
  src/runtime/Pattern.cpp
  src/runtime/Queue.cpp
  src/runtime/Random.cpp
  src/runtime/Randomize.cpp
  src/runtime/Reports.cpp
  src/runtime/Scheduler.cpp
  src/runtime/Sort.cpp
  src/runtime/Stream.cpp
  src/runtime/Strings.cpp
  src/runtime/Values.cpp
  src/runtime/Vcd.cpp
  src/runtime/Gc.cpp
  src/runtime/Svdpi.cpp
  src/runtime/DpiCheck.cpp
  src/runtime/Coverage.cpp
  src/runtime/Wheel.cpp
  src/runtime/TraceCheck.cpp
  src/runtime/ExeMain.cpp
  src/runtime/ExeSupport.cpp
)
target_include_directories(clotho_runtime_exe SYSTEM PRIVATE
  $<TARGET_PROPERTY:fmt::fmt,INTERFACE_INCLUDE_DIRECTORIES>
  $<TARGET_PROPERTY:unordered_dense::unordered_dense,INTERFACE_INCLUDE_DIRECTORIES>
  $<TARGET_PROPERTY:clotho_crv,INTERFACE_INCLUDE_DIRECTORIES>)
target_include_directories(clotho_runtime_exe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
# libc++'s directories as flags, not include directories: CMake drops an include
# directory that is one of the compiler's own, which libc++'s is for a clang that
# uses it by default, and -nostdinc++ has removed it from the search.
target_compile_options(clotho_runtime_exe PRIVATE -nostdinc++ "SHELL:-isystem \"${clotho_libcxx_config_dir}\""
                                                  "SHELL:-isystem \"${CLOTHO_LIBCXX_INCLUDE_DIR}\""
                                                  -fno-exceptions -fno-rtti -include
                                                  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/ExeConfig.h")
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  # GCC flags a size libc++'s allocator computes but never passes on.
  target_compile_options(clotho_runtime_exe PRIVATE -Wno-alloc-size-larger-than)
endif()
target_compile_definitions(clotho_runtime_exe PRIVATE
  CLOTHO_VERSION="${CLOTHO_VERSION}"
  CLOTHO_GIT_HASH="${CLOTHO_GIT_HASH}"
  CLOTHO_LICENSES_INC="${CMAKE_CURRENT_BINARY_DIR}/ExeLicenses.inc")
target_link_libraries(clotho_runtime_exe PRIVATE clotho_warnings)
# Never -O0. The executable links no C++ library, so it depends on libc++'s header-only
# parts being inlined; at -O0 the compiler instead emits calls to the extern-template
# members of std::string and to the aligned operator new, which only a libc++ library
# defines, and a Debug `clotho build` failed to link every executable. Optimized, as the
# JIT's runtime already is in Debug (above), with every check still live.
target_compile_options(clotho_runtime_exe PRIVATE
  $<$<AND:$<CONFIG:Debug>,$<NOT:$<BOOL:${MSVC}>>>:-O2>
  $<$<AND:$<CONFIG:Debug>,$<BOOL:${MSVC}>>:/O2>
)

# What `clotho build` links an executable with: lld,
# run in-process, and the files every executable needs, embedded in clotho so
# that building one needs no compiler, linker or C library development files.
# The files are this build's own: its executable runtime, compiler-rt's
# builtins, and the C library's startup objects and static parts, found where
# the C compiler driver would find them.
find_package(LLD REQUIRED CONFIG HINTS "${LLVM_DIR}/../lld" "${LLVM_LIBRARY_DIRS}/cmake/lld")
find_program(CLOTHO_CLANG NAMES clang-${LLVM_VERSION_MAJOR} clang HINTS "${LLVM_TOOLS_BINARY_DIR}" NO_DEFAULT_PATH)
if(NOT CLOTHO_CLANG)
  message(FATAL_ERROR "clang was not found in ${LLVM_TOOLS_BINARY_DIR}; it locates compiler-rt's builtins")
endif()
execute_process(COMMAND "${CLOTHO_CLANG}" --rtlib=compiler-rt -print-libgcc-file-name
                OUTPUT_VARIABLE clotho_builtins OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT EXISTS "${clotho_builtins}")
  message(FATAL_ERROR "compiler-rt's builtins were not found at '${clotho_builtins}'; install them "
                      "(Debian/Ubuntu: libclang-rt-${LLVM_VERSION_MAJOR}-dev)")
endif()

# The runtime's queue engine and associative-array key encoder as bitcode
# (src/runtime/BitcodeImage.cpp, built with CLOTHO_BITCODE_IMAGE): clang compiles them
# here, once, and the result is embedded in clotho, so the backend can link them into each
# design that calls them and the optimizer sees through the element descriptor or key table
# they are called with (ir/llvm/RuntimeBitcode.cpp). The compiler that builds the rest may
# be GCC, which writes no bitcode, so it is the clang that matches LLVM, as for the kit
# above, with the executable runtime's header setup: libc++'s headers, no exceptions, no
# RTTI.
#
# The flags are only what the file needs. What a distribution's clang adds on its own
# (stack protector, unwind tables, control-flow protection, a CPU) arrives as function
# attributes and module flags in the bitcode, which the link step removes
# (RuntimeBitcode.cpp), so none of it is switched off here: a flag one platform's clang
# rejects would cost that platform the whole step. tests/queue_test.cpp checks what the
# image leaves undefined, so a toolchain that adds a call of its own is found by a test
# on that platform rather than by a design that fails to link.
#
# AUTO (the default) builds the image when the toolchain can and says so when it
# cannot, and clotho then has no image: a design calls the runtime's own functions,
# which are the same code taking the same descriptors, so it computes the
# same thing, only slower. ON refuses to configure without the image, for a platform
# whose CI should notice; OFF never builds it.
#
# -Wno-pass-failed: the encoder's loop over a table is marked to be unrolled, which only a
# copy made for one table can be.
set(CLOTHO_RT_BITCODE "AUTO" CACHE STRING "Build the queue engine and key encoder as bitcode that designs link in: AUTO (when the toolchain can), ON (or fail), OFF")
set_property(CACHE CLOTHO_RT_BITCODE PROPERTY STRINGS AUTO ON OFF)
if(NOT CLOTHO_RT_BITCODE MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "CLOTHO_RT_BITCODE is '${CLOTHO_RT_BITCODE}'; expected AUTO, ON or OFF")
endif()
set(clotho_rt_bitcode "${CMAKE_CURRENT_BINARY_DIR}/rt_image.bc")
set(clotho_rt_bitcode_flags -std=c++23 -O2 -Wno-pass-failed -DNDEBUG -DCLOTHO_BITCODE_IMAGE -U_FORTIFY_SOURCE -fno-exceptions -fno-rtti
    -nostdinc++ -isystem "${clotho_libcxx_config_dir}" -isystem "${CLOTHO_LIBCXX_INCLUDE_DIR}")
if(CMAKE_OSX_SYSROOT)
  list(APPEND clotho_rt_bitcode_flags -isysroot "${CMAKE_OSX_SYSROOT}")
endif()
set(clotho_rt_bitcode_built OFF)
if(NOT CLOTHO_RT_BITCODE STREQUAL "OFF")
  execute_process(COMMAND "${CLOTHO_CLANG}" ${clotho_rt_bitcode_flags} -emit-llvm -c
                          "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/BitcodeImage.cpp"
                          -o "${CMAKE_CURRENT_BINARY_DIR}/rt_image_probe.bc"
                  RESULT_VARIABLE clotho_rt_bitcode_status ERROR_VARIABLE clotho_rt_bitcode_error OUTPUT_QUIET)
  if(clotho_rt_bitcode_status EQUAL 0)
    set(clotho_rt_bitcode_built ON)
  elseif(CLOTHO_RT_BITCODE STREQUAL "ON")
    message(FATAL_ERROR "${CLOTHO_CLANG} cannot compile src/runtime/Queue.cpp to bitcode, and "
                        "CLOTHO_RT_BITCODE=ON asks for it:\n${clotho_rt_bitcode_error}")
  else()
    message(WARNING "${CLOTHO_CLANG} cannot compile src/runtime/Queue.cpp to bitcode, so designs will call the "
                    "runtime's queue functions instead of linking them in (CLOTHO_RT_BITCODE=OFF says this is "
                    "intended):\n${clotho_rt_bitcode_error}")
  endif()
endif()
if(clotho_rt_bitcode_built)
  message(STATUS "runtime queue bitcode: built with ${CLOTHO_CLANG}")
  add_custom_command(
    OUTPUT "${clotho_rt_bitcode}"
    COMMAND "${CLOTHO_CLANG}" ${clotho_rt_bitcode_flags} -emit-llvm -c
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/BitcodeImage.cpp" -o "${clotho_rt_bitcode}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/BitcodeImage.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/Queue.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/AssocKey.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/Runtime.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/Scalar.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/Sequence.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/Element.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/Gc.h"
    VERBATIM)
  set(clotho_rt_bitcode_image "alignas(16) const unsigned char kImage[] = {\n#embed \"${clotho_rt_bitcode}\"\n};\n")
  set(clotho_rt_bitcode_image_return "kImage")
  set(clotho_rt_bitcode_image_deps "${clotho_rt_bitcode}")
else()
  message(STATUS "runtime queue bitcode: off, designs call the runtime's queue functions")
  set(clotho_rt_bitcode_image "")
  set(clotho_rt_bitcode_image_return "{}")
  set(clotho_rt_bitcode_image_deps "")
endif()
# Embedded the way the kit is: generated from a template, on every change to the embedded
# file, because #embed is not a dependency the build tool sees, and with a digest of the
# file's bytes, because ccache does not see it either (cmake/StampEmbeds.cmake).
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/RuntimeBitcodeImage.cpp.in" CONTENT
"#include \"ir/llvm/RuntimeBitcode.h\"\n\nnamespace clotho::ir {\nnamespace {\n\n${clotho_rt_bitcode_image}\n} // namespace\n\nstd::span<const unsigned char> runtime_bitcode_image() {\n    return ${clotho_rt_bitcode_image_return};\n}\n\n} // namespace clotho::ir\n")
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/RuntimeBitcodeImage.cpp"
  COMMAND ${CMAKE_COMMAND} "-DTEMPLATE=${CMAKE_CURRENT_BINARY_DIR}/RuntimeBitcodeImage.cpp.in"
          "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/RuntimeBitcodeImage.cpp"
          "-DEMBEDS=${clotho_rt_bitcode_image_deps}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StampEmbeds.cmake"
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/RuntimeBitcodeImage.cpp.in" ${clotho_rt_bitcode_image_deps}
          "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StampEmbeds.cmake"
  VERBATIM)
target_sources(clotho_ir PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/RuntimeBitcodeImage.cpp")
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/RuntimeBitcodeImage.cpp" TARGET_DIRECTORY clotho_ir PROPERTIES
  SKIP_PRECOMPILE_HEADERS ON
  COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-c23-extensions>")

# `name=path` for one embedded file, found where the C compiler driver finds it.
function(clotho_kit_file out file)
  execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-file-name=${file}
                  OUTPUT_VARIABLE path OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT IS_ABSOLUTE "${path}" OR NOT EXISTS "${path}")
    message(FATAL_ERROR "${file}, which every executable links, was not found by ${CMAKE_C_COMPILER}")
  endif()
  set(${out} "${file}=${path}" PARENT_SCOPE)
endfunction()

# libcrv, linked into an executable only where something refers to it. A panic inside it
# needs LLVM's unwinder: on Linux that is in the same archive member, as one object with
# libcrv's own symbols local (cmake/CombineCrv.cmake). On Windows it is a kit file of its
# own. On macOS it is in libSystem. Windows and macOS keep Rust's and the unwinder's
# global symbols in crv.a, so a DPI library that defines them too does not link there.
find_program(CLOTHO_LLVM_AR llvm-ar HINTS "${LLVM_TOOLS_BINARY_DIR}" NO_DEFAULT_PATH REQUIRED)
set(clotho_kit_crv "${CMAKE_CURRENT_BINARY_DIR}/kit/crv.a")
if(NOT APPLE AND NOT WIN32)
  set(clotho_crv_stripped "${CMAKE_CURRENT_BINARY_DIR}/kit/crv-stripped.a")
else()
  set(clotho_crv_stripped "${clotho_kit_crv}")
endif()
add_custom_command(
  OUTPUT "${clotho_crv_stripped}"
  COMMAND ${CMAKE_COMMAND} "-DAR=${CLOTHO_LLVM_AR}" "-DINPUT=${clotho_crv_library}" "-DOUTPUT=${clotho_crv_stripped}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StripCrv.cmake"
  DEPENDS "${clotho_crv_library}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StripCrv.cmake"
  VERBATIM)

set(clotho_kit "runtime.a=$<TARGET_FILE:clotho_runtime_exe>" "builtins.a=${clotho_builtins}"
               "crv.a=${clotho_kit_crv}")
if(NOT APPLE)
  execute_process(COMMAND "${CLOTHO_CLANG}" -print-file-name=libunwind.a
                  OUTPUT_VARIABLE clotho_unwind OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT IS_ABSOLUTE "${clotho_unwind}" OR NOT EXISTS "${clotho_unwind}")
    message(FATAL_ERROR "LLVM's libunwind.a, which executables with constraints link, was not found by "
                        "${CLOTHO_CLANG} (Debian/Ubuntu: libunwind-${LLVM_VERSION_MAJOR}-dev)")
  endif()
  if(WIN32)
    list(APPEND clotho_kit "libunwind.a=${clotho_unwind}")
  else()
    find_program(CLOTHO_LLD ld.lld HINTS "${LLVM_TOOLS_BINARY_DIR}" NO_DEFAULT_PATH REQUIRED)
    find_program(CLOTHO_LLVM_OBJCOPY llvm-objcopy HINTS "${LLVM_TOOLS_BINARY_DIR}" NO_DEFAULT_PATH REQUIRED)
    add_custom_command(
      OUTPUT "${clotho_kit_crv}"
      COMMAND ${CMAKE_COMMAND} "-DLD=${CLOTHO_LLD}" "-DOBJCOPY=${CLOTHO_LLVM_OBJCOPY}" "-DAR=${CLOTHO_LLVM_AR}"
              "-DINPUT=${clotho_crv_stripped}" "-DUNWIND=${clotho_unwind}" "-DOUTPUT=${clotho_kit_crv}"
              -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CombineCrv.cmake"
      DEPENDS "${clotho_crv_stripped}" "${clotho_unwind}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CombineCrv.cmake"
      VERBATIM)
  endif()
endif()
if(WIN32)
  foreach(file crt2.o crtbegin.o crtend.o libmingw32.a libmingwex.a libmoldname.a libmsvcrt.a libadvapi32.a
               libshell32.a libuser32.a libkernel32.a libpsapi.a libntdll.a libuserenv.a libws2_32.a
               libdbghelp.a libsynchronization.a)
    clotho_kit_file(entry ${file})
    list(APPEND clotho_kit "${entry}")
  endforeach()
elseif(NOT APPLE)
  # compiler-rt's crtbegin/crtend sit beside its builtins, with the same suffix.
  get_filename_component(clotho_builtins_dir "${clotho_builtins}" DIRECTORY)
  get_filename_component(clotho_builtins_name "${clotho_builtins}" NAME)
  string(REGEX REPLACE "^libclang_rt\\.builtins(.*)\\.a$" "\\1" clotho_rt_suffix "${clotho_builtins_name}")
  foreach(part crtbegin crtend)
    set(path "${clotho_builtins_dir}/clang_rt.${part}${clotho_rt_suffix}.o")
    if(NOT EXISTS "${path}")
      message(FATAL_ERROR "compiler-rt's ${part} was not found at ${path}")
    endif()
    list(APPEND clotho_kit "${part}.o=${path}")
  endforeach()
  foreach(file Scrt1.o crti.o crtn.o libc_nonshared.a)
    clotho_kit_file(entry ${file})
    list(APPEND clotho_kit "${entry}")
  endforeach()
endif()

set(clotho_kit_source "#include \"link/Link.h\"\n\nnamespace clotho::link {\nnamespace {\n")
set(clotho_kit_table "")
set(clotho_kit_paths "")
set(clotho_kit_embeds "")
set(index 0)
foreach(entry IN LISTS clotho_kit)
  string(FIND "${entry}" "=" eq)
  string(SUBSTRING "${entry}" 0 ${eq} name)
  math(EXPR start "${eq} + 1")
  string(SUBSTRING "${entry}" ${start} -1 path)
  string(APPEND clotho_kit_source "const unsigned char kFile${index}[] = {\n#embed \"${path}\"\n};\n")
  string(APPEND clotho_kit_table "    { \"${name}\", kFile${index}, sizeof(kFile${index}) },\n")
  list(APPEND clotho_kit_embeds "${path}")
  if(NOT name STREQUAL "runtime.a")
    list(APPEND clotho_kit_paths "${path}")
  endif()
  math(EXPR index "${index} + 1")
endforeach()
string(APPEND clotho_kit_source "} // namespace\n\nconst KitFile kKitFiles[] = {\n${clotho_kit_table}};\n"
       "const size_t kKitFileCount = ${index};\n\n} // namespace clotho::link\n")
# Generated from the template on every change to an embedded file, so the table recompiles
# with it, and with a digest of the files' bytes, so ccache does too: #embed is not a
# dependency the build tool or ccache sees (cmake/StampEmbeds.cmake).
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/LinkKit.cpp.in" CONTENT "${clotho_kit_source}")
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/LinkKit.cpp"
  COMMAND ${CMAKE_COMMAND} "-DTEMPLATE=${CMAKE_CURRENT_BINARY_DIR}/LinkKit.cpp.in"
          "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/LinkKit.cpp"
          "-DEMBEDS=${clotho_kit_embeds}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StampEmbeds.cmake"
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/LinkKit.cpp.in" clotho_runtime_exe ${clotho_kit_paths}
          "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StampEmbeds.cmake"
  VERBATIM)

add_library(clotho_link STATIC src/link/Link.cpp "${CMAKE_CURRENT_BINARY_DIR}/LinkKit.cpp")
target_include_directories(clotho_link PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(clotho_link SYSTEM PRIVATE ${LLD_INCLUDE_DIRS} ${LLVM_INCLUDE_DIRS})
# #embed is C23; GCC takes it in C++ silently, clang as an extension.
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/LinkKit.cpp" PROPERTIES
  COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-c23-extensions>")
if(APPLE)
  target_link_libraries(clotho_link PRIVATE lldMachO)
elseif(WIN32)
  target_link_libraries(clotho_link PRIVATE lldMinGW lldCOFF)
else()
  target_link_libraries(clotho_link PRIVATE lldELF)
endif()
target_link_libraries(clotho_link PRIVATE lldCommon ${LLVM_LIBS} clotho_warnings)
target_link_libraries(clotho_cli PRIVATE clotho_link)

# Single doctest executable aggregating every tests/*.cpp.
enable_testing()
set(CLOTHO_TEST_SOURCES
  tests/test_main.cpp
  tests/sva_test.cpp
  tests/coverage_test.cpp
  tests/crv_test.cpp
  tests/feedback_test.cpp
  tests/feedback_profile_test.cpp
  tests/tier_up_test.cpp
  tests/object_cache_test.cpp
  tests/stability_test.cpp
  tests/ir_test.cpp
  tests/verify_test.cpp
  tests/design_test.cpp
  tests/attempt_test.cpp
  tests/operands_test.cpp
  tests/sourcemap_test.cpp
  tests/lower_test.cpp
  tests/program_test.cpp
  tests/clocking_test.cpp
  tests/case_test.cpp
  tests/eager_report_test.cpp
  tests/sink_eager_test.cpp
  tests/function_test.cpp
  tests/task_test.cpp
  tests/intra_assign_test.cpp
  tests/continuous_assign_delay_test.cpp
  tests/copy_alias_test.cpp
  tests/port_alias_test.cpp
  tests/unread_logic_test.cpp
  tests/net_delay_test.cpp
  tests/string_test.cpp
  tests/dpi_test.cpp
  tests/display_test.cpp
  tests/strobe_test.cpp
  tests/loop_test.cpp
  tests/generate_test.cpp
  tests/instance_array_test.cpp
  tests/packed_range_test.cpp
  tests/const_table_test.cpp
  tests/z_elision_test.cpp
  tests/analysis_test.cpp
  tests/recovery_test.cpp
  tests/case_pragma_test.cpp
  tests/eval_test.cpp
  tests/legalize_test.cpp
  tests/perf_legalize_test.cpp
  tests/gate_test.cpp
  tests/net_resolution_test.cpp
  tests/llvm_backend_test.cpp
  tests/modular_gate_test.cpp
  tests/twin_test.cpp
  tests/config_matrix_test.cpp
  tests/code_text_test.cpp
  tests/two_state_test.cpp
  tests/real_test.cpp
  tests/wheel_test.cpp
  tests/runtime_test.cpp
  tests/runtime_types_test.cpp
  tests/coff_arm64_test.cpp
  tests/final_test.cpp
  tests/comb_fusion_test.cpp
  tests/self_waits_test.cpp
  tests/enum_test.cpp
  tests/sysfunc_test.cpp
  tests/randcase_test.cpp
  tests/randsequence_test.cpp
  tests/randomize_test.cpp
  tests/streaming_test.cpp
  tests/uwire_test.cpp
  tests/struct_test.cpp
  tests/assign_pattern_test.cpp
  tests/plusargs_test.cpp
  tests/vcd_test.cpp
  tests/package_test.cpp
  tests/inside_test.cpp
  tests/wait_test.cpp
  tests/xhier_test.cpp
  tests/fork_test.cpp
  tests/process_test.cpp
  tests/sync_test.cpp
  tests/severity_test.cpp
  tests/exit_status_test.cpp
  tests/stop_time_test.cpp
  tests/event_test.cpp
  tests/nonblocking_test.cpp
  tests/data_model_test.cpp
  tests/dynamic_array_test.cpp
  tests/memory_bounds_test.cpp
  tests/invalid_index_test.cpp
  tests/encoding_check_test.cpp
  tests/xz_audit_test.cpp
  tests/xz_fuzz_test.cpp
  tests/trace_check_test.cpp
  tests/queue_test.cpp
  tests/associative_array_test.cpp
  tests/array_ordering_test.cpp
  tests/array_locator_test.cpp
  tests/class_test.cpp
  tests/gc_test.cpp
  tests/gc_model_test.cpp
  tests/weak_reference_test.cpp
  tests/heap_wait_test.cpp
  tests/unbased_test.cpp
  tests/preprocess_test.cpp
  tests/interface_test.cpp
  tests/concat_select_test.cpp
  tests/wide_select_test.cpp
  tests/wide_arith_test.cpp
  tests/force_release_test.cpp
  tests/system_test.cpp
  tests/diagnostic_render_test.cpp
  tests/cli_test.cpp
  tests/exe_test.cpp
  tests/todo_test.cpp
  tests/corpus_test.cpp
  tests/lrm_test.cpp
  tests/vcd_compare_test.cpp
)
# The server tests exist only where the servers do.
if(CLOTHO_LSP)
  list(APPEND CLOTHO_TEST_SOURCES tests/lsp_test.cpp tests/lsp_tokens_test.cpp)
endif()
if(CLOTHO_DAP)
  list(APPEND CLOTHO_TEST_SOURCES tests/dap_test.cpp)
endif()
add_executable(clotho_test ${CLOTHO_TEST_SOURCES})
target_link_libraries(clotho_test PRIVATE clotho clotho_ir clotho_legalize clotho_crv doctest::doctest
                                          clotho_warnings)
if(CLOTHO_LSP)
  target_link_libraries(clotho_test PRIVATE clotho_lsp glaze::glaze)
endif()
if(CLOTHO_DAP)
  target_link_libraries(clotho_test PRIVATE clotho_dap glaze::glaze)
endif()
# The reset corpus is 28 readable .sv files rather than embedded strings: they are
# a reference to be read and extended, and they are the same files run against
# yosys.
target_compile_definitions(clotho_test PRIVATE CLOTHO_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")

# The language-server and debug-adapter tests drive the real `clotho lsp` and
# `clotho dap` processes over stdio, because framing, session choreography and
# exit status are only observable from outside them. That makes the CLI a build
# input of the test binary, not just a sibling.
target_compile_definitions(clotho_test PRIVATE CLOTHO_EXE="$<TARGET_FILE:clotho_cli>"
                                               CLOTHO_EXE_SUFFIX="${CMAKE_EXECUTABLE_SUFFIX}")
add_dependencies(clotho_test clotho_cli)

# The differential corpus (tests/corpus/README.md): tests/corpus and any directory of
# cases in the same format, such as ones kept outside this repository. case.toml is
# read with toml++, which slang already pins and fetches.
set(CLOTHO_CORPUS_DIRS "" CACHE STRING
    "More differential-corpus roots (directories of cases, tests/corpus/README.md)")
set(clotho_corpus_roots "${CMAKE_CURRENT_SOURCE_DIR}/tests/corpus" ${CLOTHO_CORPUS_DIRS})
string(REPLACE ";" "|" clotho_corpus_roots_define "${clotho_corpus_roots}")
target_compile_definitions(clotho_test PRIVATE CLOTHO_CORPUS_ROOTS="${clotho_corpus_roots_define}")
target_link_libraries(clotho_test PRIVATE tomlplusplus::tomlplusplus)

# Export the test executable's dynamic symbols so DPI-C imports defined in the
# test TUs (extern "C") resolve through the JIT's process-symbol generator
# (dlsym(RTLD_DEFAULT)), the same path libc/libm DPI imports already use.
set_target_properties(clotho_test PROPERTIES ENABLE_EXPORTS ON)
if(WIN32 AND NOT MSVC)
  # ENABLE_EXPORTS alone exports nothing from a PE executable -- there is no
  # equivalent of -rdynamic, and the linker only exports what is explicitly
  # marked. The MinGW linker will export the lot when asked, which is what the
  # JIT's process-symbol lookup needs to find the DPI-C imports the test TUs
  # define.
  target_link_options(clotho_test PRIVATE -Wl,--export-all-symbols)
endif()

# Register the suite with CTest as one entry per test file, for `ctest -j`. One
# entry per case (doctest_discover_tests) starts the test binary ~2700 times, and
# that startup outweighed the cases themselves. The data-model matrix is a third
# of the suite, so each of its columns is an entry of its own; its summary case
# re-walks every column and runs only in a plain `clotho_test` invocation. gc_test
# outlasts the rest of the suite, so it is split into ranges of cases that take
# about as long as each other.
#
# The file filter is anchored on the directory separator, in both spellings,
# because doctest wildcards cannot otherwise tell case_test.cpp from
# randcase_test.cpp. Commas separate alternatives in a doctest filter, which is
# why the matrix columns whose names contain one are matched by wildcard.
foreach(source IN LISTS CLOTHO_TEST_SOURCES)
  get_filename_component(stem "${source}" NAME_WE)
  # Registered per case below.
  if(stem STREQUAL "test_main" OR stem STREQUAL "corpus_test")
    continue()
  endif()
  set(file_filter "-sf=*/${stem}.cpp,*\\${stem}.cpp")
  if(stem STREQUAL "lrm_test")
    # Its suites are registered one by one below.
    add_test(NAME ${stem} COMMAND clotho_test --duration=true ${file_filter} "-tce=lrm: *")
  elseif(stem STREQUAL "data_model_test")
    add_test(NAME ${stem} COMMAND clotho_test --duration=true ${file_filter}
                                  "-tce=data model matrix*")
  elseif(stem STREQUAL "gc_test")
    # The first case of each part, counted from 1 in file order.
    set(part_starts 1 51 90 115)
    foreach(part RANGE 1 4)
      math(EXPR at "${part} - 1")
      list(GET part_starts ${at} first)
      set(range "--first=${first}")
      if(part LESS 4)
        list(GET part_starts ${part} next)
        math(EXPR last "${next} - 1")
        list(APPEND range "--last=${last}")
      endif()
      add_test(NAME ${stem}_${part} COMMAND clotho_test --duration=true ${file_filter} ${range})
    endforeach()
  else()
    add_test(NAME ${stem} COMMAND clotho_test --duration=true ${file_filter})
  endif()
endforeach()
foreach(column IN ITEMS "bare element" "fixed unpacked array" "unpacked struct member"
                        "dynamic array element" "queue element" "*int key" "*string key"
                        "class property")
  string(REGEX REPLACE "[^a-z]+" "_" name "${column}")
  string(REGEX REPLACE "^_" "" name "${name}")
  add_test(NAME data_model_matrix_${name}
           COMMAND clotho_test --duration=true "-tc=data model matrix: ${column}")
endforeach()

# One entry per corpus case, so they run in parallel and fail by name: corpus/<case>
# for tests/corpus, corpus/<root>/<case> for another root. A case added under an
# existing root is picked up at the next build (CONFIGURE_DEPENDS).
foreach(root IN LISTS clotho_corpus_roots)
  set(prefix corpus)
  if(NOT root STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/tests/corpus")
    get_filename_component(root_name "${root}" NAME)
    set(prefix corpus/${root_name})
  endif()
  file(GLOB clotho_corpus_cases CONFIGURE_DEPENDS "${root}/*/case.toml")
  list(SORT clotho_corpus_cases)
  foreach(case_file IN LISTS clotho_corpus_cases)
    get_filename_component(case_dir "${case_file}" DIRECTORY)
    get_filename_component(case_name "${case_dir}" NAME)
    add_test(NAME ${prefix}/${case_name} COMMAND clotho_test --duration=true "-tc=corpus: *")
    set_tests_properties(${prefix}/${case_name} PROPERTIES
                         ENVIRONMENT "CLOTHO_CORPUS_CASE=${case_dir}" TIMEOUT 900)
  endforeach()
endforeach()

# One entry per LRM suite, lrm/<feature> (tests/lrm/README.md), which reports every design
# that fails by its path. An entry per design would start the test binary once more for
# each of thousands of designs. The time limit leaves room for the config matrix, which
# runs a design about ten times, and for a design that never ends: its process stops after
# 600 s of CPU time (limit_child in tests/test_main.cpp) and the rest of the suite runs.
file(GLOB clotho_lrm_suites CONFIGURE_DEPENDS LIST_DIRECTORIES true "${CMAKE_CURRENT_SOURCE_DIR}/tests/lrm/*")
foreach(dir IN LISTS clotho_lrm_suites)
  if(IS_DIRECTORY "${dir}")
    get_filename_component(suite "${dir}" NAME)
    add_test(NAME lrm/${suite} COMMAND clotho_test --duration=true "-tc=lrm: *")
    set_tests_properties(lrm/${suite} PROPERTIES ENVIRONMENT "CLOTHO_LRM_DESIGN=${dir}" TIMEOUT 1800)
  endif()
endforeach()

# Executables written by `clotho build`, linked by its in-process lld, and run:
# what no in-process test can show is that every platform's link works and the
# result runs. Each design prints its line only when its own checks pass, so the
# output is the whole verdict.

# Build `design` into ${name}, with `--dpi-lib` for each DPI library (a path,
# which may be a generator expression), after the DEPENDS targets.
function(clotho_exe_test name design)
  cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "DPI;DEPENDS")
  set(exe "${CMAKE_CURRENT_BINARY_DIR}/${name}${CMAKE_EXECUTABLE_SUFFIX}")
  set(dpi "")
  foreach(lib IN LISTS arg_DPI)
    list(APPEND dpi --dpi-lib "${lib}")
  endforeach()
  add_custom_command(
    OUTPUT "${exe}"
    COMMAND clotho_cli build --no-cache ${dpi} -o "${exe}" "${CMAKE_CURRENT_SOURCE_DIR}/${design}"
    DEPENDS clotho_cli "${design}" ${arg_DEPENDS}
    VERBATIM)
  add_custom_target(${name}_build DEPENDS "${exe}")
  # Built with the suite, so building clotho_test is enough to run all of ctest.
  add_dependencies(clotho_test ${name}_build)
endfunction()

clotho_exe_test(exe tests/exe/design.sv)
add_test(NAME exe COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe${CMAKE_EXECUTABLE_SUFFIX}" +n=12345)
set_tests_properties(exe PROPERTIES PASS_REGULAR_EXPRESSION "exe: ok 12345 000006e3924924924924924924924924")
# What an executable says it contains: the MinGW-w64 runtime's notices too on
# Windows, which links it in.
add_test(NAME exe_licenses COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe${CMAKE_EXECUTABLE_SUFFIX}" --licenses)
# libcrv's notices come after the runtime's, and the MinGW-w64 runtime's last.
if(WIN32)
  set_tests_properties(exe_licenses PROPERTIES
    PASS_REGULAR_EXPRESSION "The Rust Standard Library.*MinGW-w64 runtime licensing")
else()
  set_tests_properties(exe_licenses PROPERTIES
    PASS_REGULAR_EXPRESSION "Mozilla Public License Version 2.0.*The Rust Standard Library")
endif()
# The runtime defines no svdpi.h function that its C API list leaves out.
find_program(CLOTHO_LLVM_NM llvm-nm HINTS "${LLVM_TOOLS_BINARY_DIR}" NO_DEFAULT_PATH REQUIRED)
add_test(NAME c_api_list
         COMMAND ${CMAKE_COMMAND} "-DNM=${CLOTHO_LLVM_NM}" "-DLIBRARY=$<TARGET_FILE:clotho_runtime>"
                 "-DLIST=${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/CApi.def"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckCApi.cmake")
# An executable that does not solve constraints carries none of libcrv, its Rust runtime
# or the unwinder: a DPI library that defines their symbols would clash with them.
add_test(NAME exe_no_crv_symbols
         COMMAND ${CMAKE_COMMAND} "-DNM=${CLOTHO_LLVM_NM}"
                 "-DEXE=${CMAKE_CURRENT_BINARY_DIR}/exe${CMAKE_EXECUTABLE_SUFFIX}"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckSymbols.cmake")

# One that does has the runtime's solver calls, and their libraries, in its link.
clotho_exe_test(exe_constraints tests/exe/constraints.sv)
add_test(NAME exe_constraints COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_constraints${CMAKE_EXECUTABLE_SUFFIX}")
set_tests_properties(exe_constraints PROPERTIES PASS_REGULAR_EXPRESSION "constraints: ok 3 '\\{3, 4, 5\\}")

add_library(clotho_exe_dpi_object OBJECT tests/exe/dpi.c)
set_target_properties(clotho_exe_dpi_object PROPERTIES POSITION_INDEPENDENT_CODE ON)
# libcrv in an executable, which the runtime does not refer to yet: C that does is
# linked in as a DPI object, solves, and gets the error status of a panic back, which
# needs the unwinder.
add_library(clotho_exe_crv_object OBJECT tests/exe/crv.c)
set_target_properties(clotho_exe_crv_object PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(clotho_exe_crv_object PRIVATE "${clotho_crv_source_dir}/c/include")
clotho_exe_test(exe_crv tests/exe/crv.sv DPI $<TARGET_OBJECTS:clotho_exe_crv_object>
                DEPENDS clotho_exe_crv_object)
add_test(NAME exe_crv COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_crv${CMAKE_EXECUTABLE_SUFFIX}")
set_tests_properties(exe_crv PROPERTIES PASS_REGULAR_EXPRESSION "crv: ok")

# Linux only, for now: the libraries that the C++ and Rust code need beside libcrv's unwinder
# are the system's libgcc_s and libstdc++, which the other platforms do not link this way.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-file-name=libgcc_s.so.1
                  OUTPUT_VARIABLE clotho_libgcc_s OUTPUT_STRIP_TRAILING_WHITESPACE)
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=libstdc++.so.6
                  OUTPUT_VARIABLE clotho_libstdcxx OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT IS_ABSOLUTE "${clotho_libgcc_s}" OR NOT EXISTS "${clotho_libgcc_s}"
     OR NOT IS_ABSOLUTE "${clotho_libstdcxx}" OR NOT EXISTS "${clotho_libstdcxx}")
    message(FATAL_ERROR "libgcc_s.so.1 and libstdc++.so.6, which the C++ and Rust DPI tests link, "
                        "were not found by ${CMAKE_C_COMPILER} and ${CMAKE_CXX_COMPILER}")
  endif()

  # A C++ object that unwinds through a destructor: it needs the system's unwinder, and
  # the link must not hand it LLVM's.
  add_library(clotho_exe_cxx_object OBJECT tests/exe/cxx_throw.cpp)
  set_target_properties(clotho_exe_cxx_object PROPERTIES POSITION_INDEPENDENT_CODE ON)
  clotho_exe_test(exe_crv_cxx tests/exe/crv_cxx.sv
                  DPI $<TARGET_OBJECTS:clotho_exe_crv_object> $<TARGET_OBJECTS:clotho_exe_cxx_object>
                      "${clotho_libgcc_s}" "${clotho_libstdcxx}"
                  DEPENDS clotho_exe_crv_object clotho_exe_cxx_object)
  add_test(NAME exe_crv_cxx COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_crv_cxx${CMAKE_EXECUTABLE_SUFFIX}")
  set_tests_properties(exe_crv_cxx PROPERTIES PASS_REGULAR_EXPRESSION "cxx: ok")

  # A Rust static library, built with the pinned rustc that libcrv uses, and its own
  # copy of Rust's runtime, which unwinds through libgcc_s.
  set(clotho_rust_dpi "${CMAKE_CURRENT_BINARY_DIR}/rust_dpi.a")
  add_custom_command(
    OUTPUT "${clotho_rust_dpi}"
    COMMAND "${RUSTC_EXECUTABLE}" --crate-type staticlib --edition 2021 -C panic=unwind -C opt-level=2
            --target ${clotho_rust_target} -o "${clotho_rust_dpi}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/exe/rust_dpi.rs"
    WORKING_DIRECTORY "${clotho_crv_source_dir}"
    DEPENDS tests/exe/rust_dpi.rs
    VERBATIM)
  clotho_exe_test(exe_crv_rust tests/exe/crv_rust.sv
                  DPI $<TARGET_OBJECTS:clotho_exe_crv_object> "${clotho_rust_dpi}" "${clotho_libgcc_s}"
                  DEPENDS clotho_exe_crv_object "${clotho_rust_dpi}")
  add_test(NAME exe_crv_rust COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_crv_rust${CMAKE_EXECUTABLE_SUFFIX}")
  set_tests_properties(exe_crv_rust PROPERTIES PASS_REGULAR_EXPRESSION "rust: ok")
endif()

clotho_exe_test(exe_dpi_object tests/exe/dpi.sv DPI $<TARGET_OBJECTS:clotho_exe_dpi_object>
                DEPENDS clotho_exe_dpi_object)
add_test(NAME exe_dpi_object COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_dpi_object${CMAKE_EXECUTABLE_SUFFIX}")
set_tests_properties(exe_dpi_object PROPERTIES PASS_REGULAR_EXPRESSION "dpi: ok")

# A DLL cannot call back into the executable, so Windows has no shared case.
if(NOT WIN32)
  add_library(clotho_exe_dpi_shared SHARED tests/exe/dpi.c)
  if(APPLE)
    # sv_twice is the executable's, found when the library is loaded.
    target_link_options(clotho_exe_dpi_shared PRIVATE "LINKER:-undefined,dynamic_lookup")
  endif()
  clotho_exe_test(exe_dpi_shared tests/exe/dpi.sv DPI $<TARGET_FILE:clotho_exe_dpi_shared>
                  DEPENDS clotho_exe_dpi_shared)
  add_test(NAME exe_dpi_shared COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_dpi_shared${CMAKE_EXECUTABLE_SUFFIX}")
  set_tests_properties(exe_dpi_shared PROPERTIES PASS_REGULAR_EXPRESSION "dpi: ok")
endif()

# A DPI library calls svdpi.h's functions, which the simulator and an executable export
# (src/runtime/CApi.def): a shared library given as --dpi-lib, and one that another --dpi-lib
# loads. On Windows each DLL that calls them links libclotho_api.a.
add_library(clotho_dpi_svdpi_dep SHARED tests/dpi_shared/dep.c)
add_library(clotho_dpi_svdpi SHARED tests/dpi_shared/lib.c tests/dpi_shared/imported.c)
# An object that loads the library. Windows takes it as a DLL, since `run` reads any file
# not named `.o` or `.a` as one, and MinGW names its objects `.obj`.
if(WIN32)
  add_library(clotho_dpi_svdpi_host SHARED tests/dpi_shared/host.c)
  set(clotho_dpi_svdpi_host_run $<TARGET_FILE:clotho_dpi_svdpi_host>)
  set(clotho_dpi_svdpi_host_build $<TARGET_LINKER_FILE:clotho_dpi_svdpi_host>)
  target_link_libraries(clotho_dpi_svdpi_dep PRIVATE clotho_api)
  target_link_libraries(clotho_dpi_svdpi PRIVATE clotho_api)
else()
  add_library(clotho_dpi_svdpi_host OBJECT tests/dpi_shared/host.c)
  set_target_properties(clotho_dpi_svdpi_host PROPERTIES POSITION_INDEPENDENT_CODE ON)
  set(clotho_dpi_svdpi_host_run $<TARGET_OBJECTS:clotho_dpi_svdpi_host>)
  set(clotho_dpi_svdpi_host_build $<TARGET_OBJECTS:clotho_dpi_svdpi_host>)
endif()
target_link_libraries(clotho_dpi_svdpi PRIVATE clotho_dpi_svdpi_dep)
target_compile_definitions(clotho_dpi_svdpi_host PRIVATE "CLOTHO_DPI_LIB=\"$<TARGET_FILE:clotho_dpi_svdpi>\"")
add_dependencies(clotho_dpi_svdpi_host clotho_dpi_svdpi)
foreach(lib IN ITEMS clotho_dpi_svdpi_dep clotho_dpi_svdpi clotho_dpi_svdpi_host)
  target_include_directories(${lib} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime")
endforeach()
if(APPLE)
  foreach(lib IN ITEMS clotho_dpi_svdpi_dep clotho_dpi_svdpi)
    target_link_options(${lib} PRIVATE "LINKER:-undefined,dynamic_lookup")
  endforeach()
endif()
add_dependencies(clotho_test clotho_dpi_svdpi_host)
add_test(NAME dpi_shared_run
         COMMAND clotho_cli run --no-cache --dpi-lib $<TARGET_FILE:clotho_dpi_svdpi>
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/dpi_shared/design.sv")
add_test(NAME dpi_shared_loaded_run
         COMMAND clotho_cli run --no-cache --dpi-lib ${clotho_dpi_svdpi_host_run}
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/dpi_shared/design.sv")
clotho_exe_test(exe_dpi_svdpi tests/dpi_shared/design.sv DPI $<TARGET_LINKER_FILE:clotho_dpi_svdpi>
                DEPENDS clotho_dpi_svdpi)
clotho_exe_test(exe_dpi_svdpi_loaded tests/dpi_shared/design.sv DPI ${clotho_dpi_svdpi_host_build}
                DEPENDS clotho_dpi_svdpi_host)
foreach(name IN ITEMS exe_dpi_svdpi exe_dpi_svdpi_loaded)
  add_test(NAME ${name} COMMAND "${CMAKE_CURRENT_BINARY_DIR}/${name}${CMAKE_EXECUTABLE_SUFFIX}")
endforeach()
set_tests_properties(dpi_shared_run dpi_shared_loaded_run exe_dpi_svdpi exe_dpi_svdpi_loaded
                     PROPERTIES PASS_REGULAR_EXPRESSION "dpi shared: 4 3 t")

# A library that defines a function of the C API itself is warned about, and the design runs.
# A library that only calls them, as those of dpi_shared_* do, is not.
add_library(clotho_dpi_own SHARED tests/dpi_shared/own.c)
add_dependencies(clotho_test clotho_dpi_own)
add_test(NAME dpi_own_name_run
         COMMAND clotho_cli run --no-cache --dpi-lib $<TARGET_FILE:clotho_dpi_own>
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/dpi_shared/own.sv")
clotho_exe_test(exe_dpi_own_name tests/dpi_shared/own.sv DPI $<TARGET_LINKER_FILE:clotho_dpi_own>
                DEPENDS clotho_dpi_own)
add_test(NAME exe_dpi_own_name COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_dpi_own_name${CMAKE_EXECUTABLE_SUFFIX}")
set_tests_properties(dpi_own_name_run exe_dpi_own_name
                     PROPERTIES PASS_REGULAR_EXPRESSION "warning: DPI library '[^\n]*own[^\n]*' defines 'svLow'.*own: 6")
set_tests_properties(dpi_shared_run dpi_shared_loaded_run exe_dpi_svdpi exe_dpi_svdpi_loaded
                     PROPERTIES FAIL_REGULAR_EXPRESSION "defines 'sv")

# An executable takes the members of a DPI archive that the design needs: one that nothing
# calls may define a name of the C API, as a copy of another simulator's
# svdpi functions does.
add_library(clotho_dpi_unused_member STATIC tests/dpi_shared/used.c tests/dpi_shared/unused.c)
set_target_properties(clotho_dpi_unused_member PROPERTIES POSITION_INDEPENDENT_CODE ON)
clotho_exe_test(exe_dpi_unused_member tests/dpi_shared/archive.sv DPI $<TARGET_FILE:clotho_dpi_unused_member>
                DEPENDS clotho_dpi_unused_member)
add_test(NAME exe_dpi_unused_member
         COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_dpi_unused_member${CMAKE_EXECUTABLE_SUFFIX}")
set_tests_properties(exe_dpi_unused_member PROPERTIES PASS_REGULAR_EXPRESSION "used: 5")
# clotho warns for the archive, though nothing takes the member that defines the name.
add_test(NAME dpi_unused_member_run
         COMMAND clotho_cli run --no-cache --dpi-lib $<TARGET_FILE:clotho_dpi_unused_member>
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/dpi_shared/archive.sv")
set_tests_properties(dpi_unused_member_run
                     PROPERTIES PASS_REGULAR_EXPRESSION "warning: DPI library '[^\n]*unused[^\n]*' defines 'svSize'.*used: 5")

# A class handle held by an SV frame across a DPI import that calls an exported subroutine
# which allocates: collections run from inside the allocation, under the JIT (an export
# needs a relocatable object linked into it), in the three collection cadences. Class
# handles cannot cross DPI, so the frames on either side of the C frame are what is tested.
if(NOT WIN32)
  add_library(clotho_gc_dpi_object OBJECT tests/gc_dpi/gc_dpi.c)
  set_target_properties(clotho_gc_dpi_object PROPERTIES POSITION_INDEPENDENT_CODE ON)
  add_dependencies(clotho_test clotho_gc_dpi_object)
  foreach(cadence IN ITEMS "default;-G;N=1000000" "nursery;--gc-nursery=32768;-G;N=20000"
                           "stress;--gc-stress;-G;N=300")
    list(POP_FRONT cadence name)
    add_test(NAME gc_dpi_${name}
             COMMAND clotho_cli run --no-cache --dpi-lib $<TARGET_OBJECTS:clotho_gc_dpi_object> ${cadence}
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests/gc_dpi/gc_dpi.sv")
    set_tests_properties(gc_dpi_${name} PROPERTIES PASS_REGULAR_EXPRESSION "gc dpi: 7 8 9 10")
  endforeach()
endif()

# The C sides of the tests in tests/dpi_test.cpp whose native code calls an export, after
# selecting an instance with svSetScope or in the calling thread. Only a relocatable
# object can reach an export, so those tests link one into the JIT; dpi_test.cpp learns
# its path from the definitions below, which are set on that file alone so that the
# rest of the suite does not rebuild with them.
if(NOT WIN32)
  foreach(name IN ITEMS dpi_scope dpi_scope_task dpi_stop)
    add_library(clotho_${name}_object OBJECT tests/dpi_scope/${name}.c)
    set_target_properties(clotho_${name}_object PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_include_directories(clotho_${name}_object PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime")
    add_dependencies(clotho_test clotho_${name}_object)
  endforeach()
  # The same C side as a static library, for `--dpi-lib x.a`.
  add_library(clotho_dpi_scope_archive STATIC tests/dpi_scope/dpi_scope.c)
  set_target_properties(clotho_dpi_scope_archive PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_include_directories(clotho_dpi_scope_archive PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime")
  add_dependencies(clotho_test clotho_dpi_scope_archive)
  set_source_files_properties(tests/dpi_test.cpp PROPERTIES COMPILE_DEFINITIONS
    "CLOTHO_DPI_SCOPE_OBJECT=\"$<TARGET_OBJECTS:clotho_dpi_scope_object>\";CLOTHO_DPI_SCOPE_TASK_OBJECT=\"$<TARGET_OBJECTS:clotho_dpi_scope_task_object>\";CLOTHO_DPI_SCOPE_ARCHIVE=\"$<TARGET_FILE:clotho_dpi_scope_archive>\";CLOTHO_DPI_STOP_OBJECT=\"$<TARGET_OBJECTS:clotho_dpi_stop_object>\"")
endif()

# A --dpi-lib definition wins over a same-named libc symbol, under the JIT and
# in a linked executable alike. getpid is the probe: libc defines it, LLVM never
# synthesizes it, and the real value cannot be 31337.
if(NOT WIN32)
  add_library(clotho_dpi_shadow SHARED tests/dpi_shadow/shadow.c)
  add_test(NAME dpi_shadows_libc
           COMMAND clotho_cli run --no-cache --dpi-lib $<TARGET_FILE:clotho_dpi_shadow>
                   "${CMAKE_CURRENT_SOURCE_DIR}/tests/dpi_shadow/shadow.sv")
  set_tests_properties(dpi_shadows_libc PROPERTIES PASS_REGULAR_EXPRESSION "pid=31337")
  # The same, from a `.a`: its generator is searched before the process table.
  add_library(clotho_dpi_shadow_archive STATIC tests/dpi_shadow/shadow.c)
  set_target_properties(clotho_dpi_shadow_archive PROPERTIES POSITION_INDEPENDENT_CODE ON)
  add_dependencies(clotho_test clotho_dpi_shadow_archive)
  add_test(NAME dpi_archive_shadows_libc
           COMMAND clotho_cli run --no-cache --dpi-lib $<TARGET_FILE:clotho_dpi_shadow_archive>
                   "${CMAKE_CURRENT_SOURCE_DIR}/tests/dpi_shadow/shadow.sv")
  set_tests_properties(dpi_archive_shadows_libc PROPERTIES PASS_REGULAR_EXPRESSION "pid=31337")
  clotho_exe_test(exe_dpi_shadow tests/dpi_shadow/shadow.sv DPI $<TARGET_FILE:clotho_dpi_shadow>
                  DEPENDS clotho_dpi_shadow)
  add_test(NAME exe_dpi_shadow COMMAND "${CMAKE_CURRENT_BINARY_DIR}/exe_dpi_shadow${CMAKE_EXECUTABLE_SUFFIX}")
  set_tests_properties(exe_dpi_shadow PROPERTIES PASS_REGULAR_EXPRESSION "pid=31337")
endif()

# What `clotho build` links into an executable is not sanitized: the executable
# carries no sanitizer runtime, so instrumented code
# there could neither link nor load. The compiler that builds it is sanitized.
if(CLOTHO_SANITIZE)
  foreach(target clotho_runtime_exe clotho_exe_crv_object clotho_exe_cxx_object clotho_exe_dpi_object clotho_exe_dpi_shared clotho_dpi_shadow
                 clotho_gc_dpi_object clotho_dpi_scope_object clotho_dpi_scope_task_object
                 clotho_dpi_scope_archive clotho_dpi_shadow_archive clotho_dpi_svdpi clotho_dpi_svdpi_dep
                 clotho_dpi_svdpi_host clotho_dpi_unused_member
                 clotho_dpi_own)
    if(TARGET ${target})
      target_compile_options(${target} PRIVATE -fno-sanitize=all)
      target_link_options(${target} PRIVATE -fno-sanitize=all)
    endif()
  endforeach()
endif()

# `cmake --build <dir> --target format` formats the lines changed against HEAD
# (cmake/Format.cmake). Defined only where git-clang-format is installed.
find_program(GIT_CLANG_FORMAT git-clang-format)
if(GIT_CLANG_FORMAT)
  add_custom_target(format
    COMMAND "${CMAKE_COMMAND}" -DGIT_CLANG_FORMAT=${GIT_CLANG_FORMAT}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Format.cmake"
    USES_TERMINAL
    VERBATIM)
endif()
