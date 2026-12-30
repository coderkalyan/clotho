#!/usr/bin/env bash
# Packs the parts of an installed LLVM (build-llvm.sh) that building Clotho needs.
#
#   toolchain/pack.sh <prefix> <new directory> <archive.tar.zst>
#
# LLVM installs over a hundred tools, each with a copy of LLVM linked in. They are most of its
# size, and every CI job downloads and unpacks it. <prefix> does not change. The new directory
# gets a copy of what is packed, as clotho-llvm.
set -euo pipefail

prefix=$1
stage=$2/clotho-llvm
archive=$3
mkdir "$2" "$stage"

# Whether to pack a file or link, by its path in the prefix. An `.exe` is left out of the path.
# When a build needs another tool, add it here.
needed() {
    case $1 in
    # The compiler, and the tools that CMakeLists.txt and release.yml run.
    bin/clang | bin/clang++ | bin/clang-[0-9]* | bin/*.cfg) ;;
    bin/ld.lld | bin/llvm-ar | bin/llvm-ranlib | bin/llvm-nm | bin/llvm-objcopy | bin/llvm-strip) ;;
    bin/llvm-readobj | bin/llvm-readelf | bin/clang-format | bin/git-clang-format) ;;
    # What `ld.lld` links to, except on Windows.
    bin/lld) ;;
    # llvm-mingw, on Windows: its compiler is in DLLs and is run through wrappers.
    bin/x86_64-w64-mingw32-* | bin/clang-target-wrapper* | bin/llvm-dlltool | bin/llvm-rc | bin/llvm-windres) ;;
    bin/liblldb.dll | bin/libLTO.dll | bin/libpython* | bin/libomp.dll | bin/libRemarks.dll) return 1 ;;
    bin/*.dll) ;;
    bin/*) return 1 ;;
    aarch64-w64-* | armv7-w64-* | arm64ec-w64-* | i686-w64-* | python/* | busybox*) return 1 ;;
    # Clang's own libraries. lib/clang has compiler-rt and the compiler's headers.
    lib/clang/*) ;;
    lib/libclang* | lib/libLTO* | lib/libRemarks* | lib/cmake/clang/*) return 1 ;;
    lib/libear/* | lib/libscanbuild/*) return 1 ;;
    include/clang/* | include/clang-c/*) return 1 ;;
    esac
}

(cd "$prefix" && find . ! -type d) | sed 's|^\./||' | while IFS= read -r path; do
    if needed "${path%.exe}"; then printf '%s\n' "$path"; fi
done > "$2/files"
tar -C "$prefix" -cf - -T "$2/files" | tar -C "$stage" -xf -

# find_package fails if a file of an exported target is missing, whether or not the target is
# used. Without these checks, a build that uses a missing file fails when it runs or links it.
for exports in "$stage"/lib/cmake/*/*-release.cmake; do
    sed '/_cmake_import_check_/d' "$exports" > "$2/exports"
    cat "$2/exports" > "$exports"
done

# The largest window that `zstd -d` accepts by default. The tools and libraries contain much of
# the same code, far apart.
tar -C "$2" -cf - clotho-llvm | zstd -T0 -19 --long=27 > "$archive"
du -sh "$prefix" "$stage" "$archive"
