#!/usr/bin/env bash
# Build the LLVM Clotho is built with (toolchain/llvm.cmake) from the pinned release
# source, and install it under <prefix>.
#
#   toolchain/build-llvm.sh [--sanitizers] [--jobs N] <work-dir> <prefix> [cmake args...]
#
# <work-dir> holds the source and the build tree; a second run reuses both. Extra
# arguments go to CMake after the cache file (a platform's compilers, a deployment
# target).
set -euo pipefail

version=23.1.8
sha256=3c29e3e3f31b01df916fabbbf3590bb1901e6e88f96daa1891f9722a33916433

sanitizers=OFF
jobs=
while [ $# -gt 0 ]; do
    case $1 in
    --sanitizers) sanitizers=ON; shift ;;
    --jobs) jobs=$2; shift 2 ;;
    *) break ;;
    esac
done
if [ $# -lt 2 ]; then
    echo "usage: $0 [--sanitizers] [--jobs N] <work-dir> <prefix> [cmake args...]" >&2
    exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
work=$1
prefix=$2
shift 2

mkdir -p "$work"
archive="$work/llvm-project-$version.src.tar.xz"
src="$work/llvm-project-$version.src"
if [ ! -d "$src" ]; then
    curl -fL --retry 3 -o "$archive" \
        "https://github.com/llvm/llvm-project/releases/download/llvmorg-$version/llvm-project-$version.src.tar.xz"
    if command -v sha256sum >/dev/null; then
        echo "$sha256  $archive" | sha256sum -c -
    else
        echo "$sha256  $archive" | shasum -a 256 -c -
    fi
    # GNU tar reads `D:/...` as a remote host, and Git for Windows' tar is GNU tar.
    # Windows also refuses the source's symlinks: test inputs, and three mlgo
    # scripts, none of which this build uses.
    flags=()
    case $(uname -s) in
    MINGW* | MSYS*)
        mlgo="llvm-project-$version.src/llvm/utils/mlgo-utils"
        flags=(--force-local '--exclude=*/test/*' "--exclude=$mlgo/make_corpus.py"
            "--exclude=$mlgo/extract_ir.py" "--exclude=$mlgo/combine_training_corpus.py")
        ;;
    esac
    tar ${flags[@]+"${flags[@]}"} -xf "$archive" -C "$work"
fi

cmake -S "$src/llvm" -B "$work/build" -G Ninja -C "$here/llvm.cmake" \
    -DCMAKE_INSTALL_PREFIX="$prefix" -DCOMPILER_RT_BUILD_SANITIZERS="$sanitizers" "$@"
cmake --build "$work/build" --target install ${jobs:+-j "$jobs"}
