#!/usr/bin/env bash
# Installs zstd in the manylinux_2_28 container, if it is missing. Downloading its package directly takes a
# fraction of the time of dnf, which first loads the index of the package repository.
set -euo pipefail

if command -v zstd > /dev/null; then exit; fi

name=zstd-1.4.4-1.el8.$(uname -m).rpm
case $(uname -m) in
x86_64) sha256=1f20be68eae955c7bf5df8cee0a4a9e06b137548e5228949c603e258e6069f8d ;;
aarch64) sha256=961132d5531435d818a0f2b7b0e416be956539ce3377b475abceb55c2d2ed4a1 ;;
esac

rpm=$RUNNER_TEMP/$name
if curl -fsSL --retry 1 --max-time 10 -o "$rpm" \
    "https://repo.almalinux.org/almalinux/8/AppStream/$(uname -m)/os/Packages/$name"; then
    echo "$sha256  $rpm" | sha256sum -c -
    rpm -i "$rpm"
    rm "$rpm"
else
    # The repository deletes a package when it has a newer version. dnf must not use the
    # other repositories of this image, which fail often.
    echo "::warning::$name could not be downloaded. If it was replaced, update install-zstd.sh."
    dnf install -y --repo=appstream --setopt=minrate=100k --setopt=timeout=10 zstd
fi
