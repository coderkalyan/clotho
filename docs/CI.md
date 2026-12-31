# Continuous integration

What someone maintaining CI has to do or know. How each job works is described in
its workflow, under `.github/workflows/`.

## What has to pass

A pull request runs every job of `ci.yml`, but builds only linux-x64, and skips the
`libcrv` job if it goes into `main` and does not change libcrv. Once those pass, it can
be added to the merge queue, which auto-merge does by itself. The queue runs the jobs
again, `libcrv` included, on the pull request merged with `main` and with the pull
requests ahead of it, and merges it if they pass. A ruleset on `main` requires the queue,
and those jobs by name. When you rename, add or
remove one, change the ruleset too: GitHub waits forever for a required job that no longer
exists, and does not require a new one. It counts a skipped job as passed.

Every platform is built on `main` every night. The ruleset also requires a status
named `platforms`, which `platforms.yml` sets, from the last of those runs, on every open
pull request and on what the merge queue tests. While a platform is broken, nothing can be
added to the queue. A commit already in the queue keeps the status it got when its CI
started.

To fix a broken platform:

1. Push the fix to a branch named `ci/*`, which builds every platform.
2. Merge its pull request with an administrator's bypass, which also skips the merge
   queue (`gh pr merge --admin`), since its `platforms` status also fails.
3. Start `ci.yml` by hand on `main`. When it passes, every pull request is unblocked.

The config matrix (`tests/ConfigMatrix.h`) is not run in CI, because it starts a
process per variant of every design in the suite. Run it locally, with
`CLOTHO_CONFIG_MATRIX=1`, before changing a condition in the backend that selects a code
path, or how the scheduler wakes processes.

## When the nightly sv-tests run fails

The job's summary lists what failed, and the `sv-tests-report` artifact has the full
logs. `.github/scripts/sv-tests-summary.py` explains each outcome.

- A crash, a timeout or an x/z audit failure is always a Clotho bug.
- Any other failure is new, and needs a look. If it is understood and nothing is to
  be fixed now, list it in `.github/scripts/sv-tests-known.txt` with the reason. A
  reason that blames the test cites the LRM.
- An entry reported as out of date no longer has the outcome it explains. Delete or
  correct it.

## Updating the toolchain

CI and releases build with an LLVM of our own, published as a release of this
repository. To change it:

1. Change `toolchain/` or `toolchain.yml` on a `ci/toolchain*` branch, which builds
   it for every platform. This takes several hours.
2. Push a `toolchain-llvm-<version>-<revision>` tag, which publishes the archives.
3. Put the new name and hashes in `.github/scripts/setup-toolchain.sh`.

The archives leave out what `toolchain/pack.sh` says is not needed. If a build needs
another file of LLVM 23.1.8, there is no need to build LLVM again: unpack the archives of
`toolchain-llvm-23.1.8-3`, which have everything, pack them again with the script, and
publish them as a new revision. Cancel the build that the new tag starts.

## Making a release

Push a `v*` tag that names the version `CMakeLists.txt` declares, such as
`v0.1.0-alpha.1`. `release.yml` builds and tests the archives, installs each one on a
machine without a compiler, and publishes them. To try it without publishing, run the
workflow by hand or push a `ci/release*` branch.

Do not mark a release as a pre-release, even an alpha: the install scripts would not
find it. The binaries are unsigned, so macOS and Windows block one downloaded with a
browser. The install scripts avoid that.

## Compilers and platforms that do not work

- **GCC 14** rejects a lambda in `src/ir/llvm/sched/SubscriptionOrder.cpp` that
  captures a member of the enclosing class and takes an explicit `this`. GCC 15
  accepts it, but the Linux build image has no newer GCC than 14.
- **MSVC** has no `unsigned __int128`, which the runtime needs. LLVM's own Windows
  libraries are built for MSVC and brought a series of linking problems, so Windows
  uses llvm-mingw.
- **The macOS system libc++** has floating-point `std::from_chars` only from macOS 26,
  so the toolchain's libc++ is linked in.
- **Intel Macs** have no build. Homebrew no longer ships packages for them, and GitHub
  is retiring the runners.
- **Windows on Arm** has no native build and runs the x64 one emulated. The code for a
  native build (`src/ir/CoffArm64.cpp`, `CLOTHO_LIBSVA_ZIG_TARGET`) is still there,
  but no job builds it.

## `#embed` and ccache

ccache does not notice when a file read by `#embed` changes, so it can return an object
with old contents. A source file that embeds something the build produces must be
generated through `cmake/StampEmbeds.cmake`.
