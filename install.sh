#!/bin/sh
# Install a Clotho release for this machine, from GitHub, into ~/.clotho:
#
#   curl -fsSL https://raw.githubusercontent.com/coderkalyan/clotho/main/install.sh | sh
#
# CLOTHO_VERSION=v0.1.0 picks a release (default: the latest); CLOTHO_HOME picks the
# directory. The archive is checked against the release's SHA256SUMS before anything
# is unpacked. Downloaded by curl, the files carry no quarantine attribute, so macOS
# runs the unsigned binary without asking. CLOTHO_BASE_URL (with CLOTHO_VERSION)
# fetches from elsewhere, a file:// directory included: the release workflow checks
# an archive this way before it publishes it.
set -eu

repo=coderkalyan/clotho
home=${CLOTHO_HOME:-"$HOME/.clotho"}

die() {
    echo "clotho install: $*" >&2
    exit 1
}

case "$(uname -s)" in
Linux) os=linux ;;
Darwin) os=macos ;;
*) die "no release for $(uname -s); on Windows use install.ps1" ;;
esac
case "$(uname -m)" in
x86_64 | amd64) arch=x64 ;;
arm64 | aarch64) arch=arm64 ;;
*) die "no release for $(uname -m)" ;;
esac
platform="$os-$arch"
[ "$platform" != macos-x64 ] || die "no release for Intel macOS"

command -v curl >/dev/null || die "curl is required"
command -v tar >/dev/null || die "tar is required"

version=${CLOTHO_VERSION:-}
if [ -z "$version" ]; then
    version=$(curl -fsSL "https://api.github.com/repos/$repo/releases/latest" |
        sed -n 's/^ *"tag_name": *"\([^"]*\)".*/\1/p' | head -n 1)
    [ -n "$version" ] || die "could not find the latest release"
fi

asset="clotho-$version-$platform.tar.gz"
base=${CLOTHO_BASE_URL:-"https://github.com/$repo/releases/download/$version"}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

echo "clotho install: $version for $platform"
curl -fsSL -o "$tmp/$asset" "$base/$asset" || die "$base/$asset: download failed"
curl -fsSL -o "$tmp/SHA256SUMS" "$base/SHA256SUMS" || die "$base/SHA256SUMS: download failed"
want=$(awk -v f="$asset" '$2 == f || $2 == "*" f { print $1 }' "$tmp/SHA256SUMS")
[ -n "$want" ] || die "$asset is not listed in SHA256SUMS"
if command -v sha256sum >/dev/null; then
    got=$(sha256sum "$tmp/$asset" | cut -d' ' -f1)
else
    got=$(shasum -a 256 "$tmp/$asset" | cut -d' ' -f1)
fi
[ "$got" = "$want" ] || die "$asset: checksum mismatch (expected $want, got $got)"

mkdir -p "$home/releases" "$home/bin"
rm -rf "$home/releases/$version"
mkdir -p "$home/releases/$version"
tar -xzf "$tmp/$asset" -C "$home/releases/$version" --strip-components=1
ln -sf "$home/releases/$version/bin/clotho" "$home/bin/clotho"
"$home/bin/clotho" --version >/dev/null || die "the installed clotho does not run"

echo "clotho install: installed $("$home/bin/clotho" --version | head -n 1) in $home"
case ":$PATH:" in
*":$home/bin:"*) ;;
*) echo "clotho install: add $home/bin to PATH, e.g. echo 'export PATH=\"$home/bin:\$PATH\"' >> ~/.profile" ;;
esac
