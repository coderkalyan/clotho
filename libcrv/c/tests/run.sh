#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Builds the static library, checks that crv.h is C11, and compiles, links and runs
# example.cpp with each C++ compiler, once as it is and once under AddressSanitizer.
# The compilers are the arguments, or g++ and clang++ as far as they are installed.
# CARGO names another way to run cargo.

set -eu
cd "$(dirname "$0")/../.."

${CARGO:-cargo} build --release --locked -p libcrv-c
target=${CARGO_TARGET_DIR:-target}
library=$target/release/libcrv_c.a
out=$target/c-test
mkdir -p "$out"

cc -std=c11 -Wall -Wextra -Wpedantic -Werror -fsyntax-only -x c c/include/crv.h

if [ $# -eq 0 ]; then
    for compiler in g++ clang++; do
        if command -v "$compiler" >/dev/null; then set -- "$@" "$compiler"; fi
    done
fi
[ $# -gt 0 ] || { echo "no C++ compiler" >&2; exit 1; }

for compiler; do
    for sanitizer in '' -fsanitize=address; do
        echo "$compiler $sanitizer"
        "$compiler" -std=c++20 -Wall -Wextra -Werror -fno-exceptions -fno-rtti -g \
            $sanitizer -Ic/include c/tests/example.cpp "$library" -lpthread -ldl -lm \
            -o "$out/example"
        # The library prints nothing, and neither does a run that passes.
        output=$("$out/example" 2>&1) || { echo "$output" >&2; exit 1; }
        [ -z "$output" ] || { echo "unexpected output: $output" >&2; exit 1; }
    done
done
