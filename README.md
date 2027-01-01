# Clotho

**A fast, open SystemVerilog simulator.**

Clotho is an event-driven, four-state SystemVerilog simulator that JIT-compiles
your design to native code with LLVM. It pairs an interpreter's quick turnaround
with native-code execution: there is no generated C++ and no build step, so one
command takes you from source to a running simulation.

```sh
clotho run tb.sv rtl.sv
```

When the design settles, `clotho build` turns it into a standalone executable
for long regressions and CI.

> [!WARNING]
> Clotho is **alpha** software. It already covers much of SystemVerilog and runs
> real-world designs such as picorv32, Ibex, VeeR EL2 and Rocket Chip, but not
> the full language yet. [`docs/TODO.md`](docs/TODO.md) and the
> [issue tracker](https://github.com/clotho-sim/clotho/issues) list what is missing.

## Features

- **IEEE 1800-2023 SystemVerilog**, plus Verilog-2005: RTL, interfaces,
  packages, generate, classes, queues, dynamic and associative arrays, strings,
  `fork`/`join`, mailboxes and semaphores.
- **Verification constructs**: immediate and concurrent assertions (SVA),
  functional coverage, DPI-C import and export.
- **Waveforms**: VCD output through `$dumpfile` and `$dumpvars`.
- **Standalone executables**: `clotho build` produces a binary that needs only
  the C library. Build it once in CI and run it as many times as you like.
- **Runs on** Linux (x64, arm64), macOS (arm64) and Windows (x64).

## Install

Linux (x64, arm64, glibc 2.28 or newer) and macOS (arm64, 13 or newer):

```console
$ curl -fsSL https://raw.githubusercontent.com/clotho-sim/clotho/main/install.sh | sh
```

Windows (x64; Windows on Arm runs the x64 build emulated), in PowerShell:

```console
> irm https://raw.githubusercontent.com/clotho-sim/clotho/main/install.ps1 | iex
```

Either installs the latest release into `~/.clotho` (`%USERPROFILE%\.clotho`) after
checking it against the release's checksums. A release is one self-contained
`clotho`: `clotho run` and `clotho build` need no compiler, LLVM or other toolchain
on the machine. Set `CLOTHO_VERSION` (for example `v0.1.0-alpha.1`) to install a
particular release.

## Quick start

Save this as `counter.sv`:

```systemverilog
`timescale 1ns/1ps

module counter (
  input  logic       clk, rst,
  output logic [7:0] count
);
  always_ff @(posedge clk)
    if (rst) count <= '0;
    else     count <= count + 1;
endmodule

module tb;
  logic clk = 0, rst = 1;
  logic [7:0] count;

  counter dut (.*);

  always #5 clk = ~clk;

  initial begin
    $dumpfile("counter.vcd");
    $dumpvars(0, tb);
    @(negedge clk) rst = 0;
    repeat (20) @(negedge clk);
    $display("count = %0d", count);
    $finish;
  end
endmodule
```

Then simulate it:

```console
$ clotho run counter.sv
count = 20
counter.sv:26: $finish called at 210 ns
```

Open `counter.vcd` in any waveform viewer, such as
[Riptide](https://riptide.ksriram.dev/) (from the same author, early alpha),
[Surfer](https://surfer-project.org/) or [GTKWave](https://gtkwave.github.io/gtkwave/).

## Usage

```
clotho run   [options] <files>... [+plusargs]   compile and simulate
clotho build [options] <files>... -o <exe>      compile to a standalone simulator
clotho lint  [options] <files>...               check the design without running it
```

All files given share one compilation unit. The usual simulator options work:

```sh
clotho run -I include/ -D WIDTH=32 --top tb tb.sv rtl.sv +seed=7
clotho run -f files.f --stop-time 1ms
clotho run -O tb.sv rtl.sv          # optimize harder: slower startup, faster simulation
```

Build once, run many times:

```sh
clotho build -O tb.sv rtl.sv -o sim
./sim +seed=1
./sim +seed=2 --stop-time 500us
```

A few options worth knowing:

| Option | What it does |
|---|---|
| `--top <name>` | Choose the top-level module instead of detecting it |
| `-G <name>=<value>` | Override a top-level parameter |
| `--stop-time <time>` | End the run at a simulation time, e.g. `100ns`, `5us` |
| `--sanitize bounds,divzero` | Report out-of-range indexes and divides by zero as they happen |
| `--coverage <file>` | Write the functional coverage report |
| `--dpi-lib <path>` | Link C code the design imports through DPI-C |
| `--time` | Show how long parsing, compiling and simulating took |

C code calls the `svdpi.h` functions from an object, static library or shared library. On
Windows, link a DLL that calls them against `lib/libclotho_api.a` from the installation.

Clotho keeps the code it compiles in your cache directory (`~/.cache/clotho` on Linux), so
running an unchanged design again starts faster. `--no-cache` turns this off, and
the environment variable `CLOTHO_CACHE_DIR` moves the directory. Clotho runs the code it finds
there, so use a directory that only you can write to. On Windows, Clotho does not check this.

Run `clotho <command> --help` for the full list, or `clotho --help-all` for
everything.

## Building from source

To build Clotho yourself, you need:

- a C++23 compiler (Clang is tested), CMake 3.20+ and Ninja
- LLVM 23 with lld, compiler-rt builtins and libc++ headers
  (Debian/Ubuntu: `llvm-23-dev liblld-23-dev libclang-rt-23-dev libc++-23-dev`;
  or the one releases are built with, from a `toolchain-llvm-*` release or
  `toolchain/build-llvm.sh`, passed as `-DLLVM_DIR=<prefix>/lib/cmake/llvm`)
- Python 3
- Rust, for the constraint solver in `libcrv/`: install
  [rustup](https://rustup.rs), which installs the version
  `libcrv/rust-toolchain.toml` pins. The first configuration downloads the crates.
- LLVM's libunwind on Linux and Windows (Debian/Ubuntu: `libunwind-23-dev`)
- Zig 0.16+ and a [libsva](https://github.com/coderkalyan/libsva) checkout, for
  concurrent assertions
- optionally ccache 4.8+, which the build uses when it finds it

slang and the other C++ dependencies are fetched by CMake.

```sh
git clone https://github.com/clotho-sim/clotho
git clone https://github.com/coderkalyan/libsva    # next to clotho/
cd clotho
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target clotho_cli
./build/clotho run examples/initial.v
```

Build options:

| Option | Effect |
|---|---|
| `-DCLOTHO_SVA=OFF` | Build without libsva and Zig; everything except concurrent assertions still works |
| `-DCLOTHO_LIBSVA_DIR=<path>` | Use a libsva checkout somewhere other than `../libsva` |
| `-DCLOTHO_LSP=ON` | Include the experimental language server, `clotho lsp` |
| `-DCLOTHO_DAP=ON` | Include the experimental debug adapter, `clotho dap` |
| `-DCLOTHO_STATIC_RUNTIME=ON` | Link the C++ runtime into `clotho`, as a release does, so it runs without the toolchain that built it |

Use `Release` or `RelWithDebInfo` for real work. The default build type,
`Debug`, keeps every internal check on, which makes the compiler slow. It also
turns on the experimental commands.

## Contributing

Issues and pull requests are welcome. Start with
[`CONTRIBUTING.md`](CONTRIBUTING.md). Contributions require agreeing to the
Clotho Contributor License Agreement.

## License

Copyright (C) 2026 Kalyan Sriram.

Clotho is licensed under the GNU General Public License, version 3 only
(`GPL-3.0-only`, see [`LICENSE.txt`](LICENSE.txt)).

The runtime in `src/runtime/` is licensed under the Mozilla Public License 2.0
(`MPL-2.0`, see [`src/runtime/LICENSE`](src/runtime/LICENSE)).

The license covers Clotho itself. Designs and testbenches you run with Clotho,
and the output Clotho produces from them, are yours.

The patches to slang in `patches/` are licensed under the MIT License (see
[`patches/LICENSE`](patches/LICENSE)). Third-party components and their licenses
are listed in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

These terms apply to every revision in this repository's history, including
revisions that predate the license files, with two exceptions. Third-party files
listed in `THIRD_PARTY_NOTICES.md`, or whose own headers state other terms, keep
their own licenses. `src/runtime/` is MPL-2.0 from the commit "runtime: license
src/runtime under MPL-2.0" onward; in earlier revisions it is GPL-3.0-only like
the rest of Clotho.
