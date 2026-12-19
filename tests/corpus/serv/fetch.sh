#!/bin/sh
# The SoC's RTL and firmware image come from the serv benchmark case, which pins the
# core's revision; this copies them into src/ (gitignored).
set -eu
cd "$(dirname "$0")"
P=../../perf/cases/serv
[ -f "$P/src/servant.v" ] || sh "$P/fetch.sh"
rm -rf src
cp -R "$P/src" src
