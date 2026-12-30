#!/usr/bin/env bash
# Installs the tools of a linux-x64 CI build in /opt/clotho. Runs in the build container, from
# the root of a checkout, when the machine image is built. CI mounts the directory in its
# container, so nothing outside it is kept.
set -euo pipefail

export RUNNER_OS=Linux HOME=/opt/clotho RUNNER_TEMP=/opt/clotho
export GITHUB_ENV=/opt/clotho/env GITHUB_PATH=/opt/clotho/path
.github/scripts/setup-toolchain.sh linux-x64 ccache

mkdir -p /opt/clotho/bin
cp "$(command -v zstd)" /opt/python/cp312-cp312/bin/ninja /opt/clotho/bin/
# The names under which actions/cache runs it.
ln -s zstd /opt/clotho/bin/zstdmt
ln -s zstd /opt/clotho/bin/unzstd
echo /opt/clotho/bin >> "$GITHUB_PATH"
echo RUSTUP_HOME=/opt/clotho/.rustup >> "$GITHUB_ENV"

# CI uses the tools only if these files are the same in its checkout.
cat .github/scripts/setup-toolchain.sh .github/scripts/install-zstd.sh libcrv/rust-toolchain.toml |
    sha256sum > /opt/clotho/id
