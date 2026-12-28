#!/usr/bin/env bash
# Sets up what building clotho needs on a CI runner, for ci.yml and release.yml:
# Ninja, the toolchain release (toolchain/, toolchain.yml), Rust (libcrv's pinned
# toolchain), Zig and, with `ccache`, ccache; all but Ninja and Rust itself, which
# rustup verifies, checked against the hashes pinned here.
#
#   setup-toolchain.sh <linux-x64|linux-arm64|macos-arm64|windows-x64> [ccache]
#
# Linux runs in the manylinux_2_28 container the toolchain was built in, Windows in
# Git for Windows' bash. Appends to $GITHUB_ENV: LLVM_PREFIX (the toolchain, with
# bin/clang and lib/cmake/llvm), ZIG_EXECUTABLE and EXE (".exe" on Windows); and
# ccache's directory to $GITHUB_PATH.
#
# With $ZIG_ARCHIVE_DIR set, Zig's archive is kept there and not downloaded again:
# ziglang.org has taken a quarter of an hour to serve it.
set -euo pipefail

toolchain=toolchain-llvm-23.1.8-3
toolchain_url="https://github.com/coderkalyan/clotho/releases/download/$toolchain"
zig_version=0.16.0
rustup_version=1.29.1
ccache_version=4.14.4

platform=$1
case $platform in
linux-x64)
    toolchain_sha256=6568b2828b6c0fad348face1785e63e0e6fdd43f1d7e9362befe5fb89f913059
    zig=x86_64-linux zig_sha256=70e49664a74374b48b51e6f3fdfbf437f6395d42509050588bd49abe52ba3d00
    rustup=x86_64-unknown-linux-gnu rustup_sha256=dda7234360b7f578ca8b0ddcb80145646fa61a67c1720a5abc7051b35c9fcb71
    ccache=linux-x86_64-musl-static.tar.xz
    ccache_sha256=fd8e69ccb112308b60e4d2af96dab4f862f92118d115a10510bd6bfd8f52285b ;;
linux-arm64)
    toolchain_sha256=7600aee1d01fc0b1785a5206511394158cb2eabb012141b2d0e3db89c18b7992
    zig=aarch64-linux zig_sha256=ea4b09bfb22ec6f6c6ceac57ab63efb6b46e17ab08d21f69f3a48b38e1534f17
    rustup=aarch64-unknown-linux-gnu rustup_sha256=15f6e4ce9f583b929c996c91562bad6d4454f3281de858b02cdfdef615fac433
    ccache=linux-aarch64-musl-static.tar.xz
    ccache_sha256=d8b20d0a43eba8c22b83c6a22ab5f752493f9daf510fc5c1439231ec622b36fb ;;
macos-arm64)
    toolchain_sha256=8e47bf1873648acf2c6a4251b4892c2cf964d400ab268a8faffe72f0b11d677e
    zig=aarch64-macos zig_sha256=b23d70deaa879b5c2d486ed3316f7eaa53e84acf6fc9cc747de152450d401489
    ccache=darwin.tar.gz
    ccache_sha256=de1429cbcd37d761c5b01153aa99f6f7df7b9a6796d0bd6661bea72782954c72 ;;
windows-x64)
    toolchain_sha256=5164d7e8cf396497673264d7207ee7ed815069e3a628891c9781a3462f2bf4f1
    zig=x86_64-windows zig_sha256=68659eb5f1e4eb1437a722f1dd889c5a322c9954607f5edcf337bc3684a75a7e
    ccache=windows-x86_64.zip
    ccache_sha256=e3084bd3660319dd27d561edb95e33a926b11ca1617985ea50ed8a2ec24fe80e ;;
*)
    echo "setup-toolchain.sh: unknown platform $platform" >&2
    exit 2 ;;
esac

tmp=$RUNNER_TEMP
native() { printf '%s' "$1"; }
if [ "$RUNNER_OS" = Windows ]; then
    tmp=$(cygpath -u "$RUNNER_TEMP")
    native() { cygpath -m "$1"; }
fi

check() { # <sha256> <file>
    if command -v sha256sum > /dev/null; then
        echo "$1  $2" | sha256sum -c -
    else
        echo "$1  $2" | shasum -a 256 -c -
    fi
}

case $RUNNER_OS in
Linux)
    command -v zstd > /dev/null || dnf install -y --repo=appstream zstd
    /opt/python/cp312-cp312/bin/pip install ninja
    echo /opt/python/cp312-cp312/bin >> "$GITHUB_PATH" ;;
macOS)
    pip3 install --break-system-packages ninja || pip3 install ninja ;;
Windows)
    pip install ninja
    command -v zstd > /dev/null || choco install -y --no-progress zstandard ;;
esac

archive="clotho-llvm-$platform.tar.zst"
curl -fsSL --retry 3 -o "$tmp/$archive" "$toolchain_url/$archive"
check "$toolchain_sha256" "$tmp/$archive"
zstd -dc "$tmp/$archive" | tar -C "$tmp" -xf -
rm "$tmp/$archive"

if [ "$RUNNER_OS" = Linux ]; then
    # Clang's own search finds only manylinux's system GCC 8, whose libstdc++ is
    # too old and not installed, not the gcc-toolset on PATH. A configuration file
    # beside each driver points every clang and clang++ run at the latter.
    gcc_dir=$(dirname "$(gcc -print-libgcc-file-name)")
    for driver in clang clang++; do
        echo "--gcc-install-dir=$gcc_dir" > "$tmp/clotho-llvm/bin/$driver.cfg"
    done
fi

# Rust, for libcrv. The macOS and Windows runners come with rustup; the manylinux
# container does not.
if [ "$RUNNER_OS" = Linux ]; then
    curl -fsSL --retry 3 -o "$tmp/rustup-init" \
        "https://static.rust-lang.org/rustup/archive/$rustup_version/$rustup/rustup-init"
    check "$rustup_sha256" "$tmp/rustup-init"
    chmod +x "$tmp/rustup-init"
    "$tmp/rustup-init" -y --no-modify-path --profile minimal --default-toolchain none
    export PATH="$HOME/.cargo/bin:$PATH"
    echo "$HOME/.cargo/bin" >> "$GITHUB_PATH"
fi
(
    cd libcrv
    rustup toolchain install
    # Windows' clotho is built with llvm-mingw's clang, not MSVC's compiler.
    if [ "$RUNNER_OS" = Windows ]; then rustup target add x86_64-pc-windows-gnullvm; fi
)

zig_name="zig-$zig-$zig_version"
zig_dir=${ZIG_ARCHIVE_DIR:-$tmp}
if [ "$RUNNER_OS" = Windows ]; then
    zig_dir=$(cygpath -u "$zig_dir")
    zig_archive="$zig_dir/$zig_name.zip"
    exe=.exe
else
    zig_archive="$zig_dir/$zig_name.tar.xz"
    exe=
fi
if [ ! -f "$zig_archive" ]; then
    mkdir -p "$zig_dir"
    curl -fsSL --retry 3 -o "$zig_archive" "https://ziglang.org/download/$zig_version/${zig_archive##*/}"
fi
check "$zig_sha256" "$zig_archive"
case $zig_archive in
*.zip) 7z x -y -bd "-o$(cygpath -w "$tmp")" "$zig_archive" > /dev/null ;;
*) tar -C "$tmp" -xJf "$zig_archive" ;;
esac
zig_exe="$tmp/$zig_name/zig$exe"
"$zig_exe" version

{
    echo "LLVM_PREFIX=$(native "$tmp/clotho-llvm")"
    echo "ZIG_EXECUTABLE=$(native "$zig_exe")"
    echo "EXE=$exe"
} >> "$GITHUB_ENV"

if [ "${2:-}" = ccache ]; then
    name="ccache-$ccache_version-$ccache"
    curl -fsSL --retry 3 -o "$tmp/$name" \
        "https://github.com/ccache/ccache/releases/download/v$ccache_version/$name"
    check "$ccache_sha256" "$tmp/$name"
    case $name in
    *.zip) 7z x -y -bd "-o$(cygpath -w "$tmp")" "$tmp/$name" > /dev/null ;;
    *) tar -C "$tmp" -xf "$tmp/$name" ;;
    esac
    dir="$tmp/${name%%.tar.*}"
    dir="${dir%.zip}"
    "$dir/ccache$exe" --version > /dev/null
    echo "$(native "$dir")" >> "$GITHUB_PATH"
fi
"$tmp/clotho-llvm/bin/clang$exe" --version
