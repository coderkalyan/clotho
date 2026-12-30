# Contributing to Clotho

Issues and pull requests are welcome. The
[issue tracker](https://github.com/coderkalyan/clotho/issues) and
[`docs/TODO.md`](docs/TODO.md) list what is wrong or missing.

Clotho strictly follows the IEEE 1800-2023 LRM, even when it may contradict precedent
set by other simulators. See [`docs/PRINCIPLES.md`](docs/PRINCIPLES.md) for general design methodology.

## Building and testing

[The README](README.md#building-from-source) lists what you need. To build
Clotho in debug mode and run its tests:

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

To format the lines you changed, before committing them:

```sh
cmake --build --preset dev --target format
```

## Tests

Tests are primarily behavioral: SystemVerilog designs checked by what they
print. The expected output comes from the LRM, worked out before the
implementation. A test is worth adding if it fails for a plausible mistake that
no other test catches. [`tests/lrm/README.md`](tests/lrm/README.md) describes
the files that make up a test.

A bug fix starts with the test that should have caught the bug: repair it, or add
one if the rule had none, and check that it fails without the fix.

## Pull requests

A pull request should make one logical change. Please include:

- what was wrong or missing, with a small example;
- what Clotho does now, and why that is correct, citing the LRM clause and what it
  requires;
- how you verified it, beyond the test suite passing.

## Contributor License Agreement

Before a contribution can be merged, its author must agree to the Clotho
Contributor License Agreement. You keep the copyright in your work; the
agreement grants a license to use it in Clotho, including the right to offer
Clotho under other licenses in the future.

- Contributing as an individual: [docs/cla/individual.md](docs/cla/individual.md).
- Contributing on behalf of a company or other organization:
  [docs/cla/entity.md](docs/cla/entity.md).

To sign, follow the CLA Assistant prompt that appears on your first pull
request. If you cannot use it, or are signing the entity agreement, email a
signed copy to coder.kalyan@gmail.com.

If you are employed, check whether your employer has rights in your work
before you sign; the individual agreement asks you to confirm that it does
not, or that your employer has approved.

## Code you did not write

Do not submit code you do not hold the copyright to as if it were your own.
If a contribution includes third-party code, say so in the pull request, keep
the original copyright and license notices in the files, add an entry to
`THIRD_PARTY_NOTICES.md`, and put the license text in `LICENSES/`. The
third-party license must be compatible with Clotho's (GPL-3.0-only, or
MPL-2.0 for `src/runtime/`). If in doubt, ask in an issue or email
coder.kalyan@gmail.com before submitting.
