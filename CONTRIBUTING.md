# Contributing to Clotho

Issues and pull requests are welcome. Clotho is alpha software; expect rough
edges, and expect review to be strict about correctness.

A few things worth knowing before you start: the IEEE 1800-2023 LRM is the
source of truth for every semantic question, and `docs/PRINCIPLES.md`
describes what the codebase holds itself to. `docs/TODO.md` lists the mechanisms
not built yet and the issue tracker the smaller gaps; a change closes a whole
entry or issue, never the easy part of one.

## Tests

Tests are SystemVerilog designs checked by what they print. The expected output
comes from the LRM, worked out before the implementation, and never from
Clotho's own output. A test is worth adding if it fails for a plausible mistake
that no other test catches.

A bug fix starts with the test that should have caught the bug: repair it, or add
one if the rule had none, and check that it fails without the fix.

## Adding a command-line option

Decide first which kind of knob it is:

- A switch that leaves results unchanged, used to compare two code paths, is a
  `SimulationConfig` field, not a flag.
- A counter or report is a `--stat` value, never its own flag or an environment
  variable.
- A runtime check is a `--sanitize` value and must leave results identical.
- A mode that changes results is an option with a value, never a `--no-` flag.

An option that only affects a run belongs to `run`; one compiled into the
executable belongs to both `build` and `run`. Every option is registered in
`register_options` (`src/main.cpp`), and an option slang already has is
slang's.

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
