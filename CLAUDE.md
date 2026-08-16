# CLAUDE.md

## Scope

Clotho is a SystemVerilog simulator. Targeting full IEEE-1800 2023 (LRM)
compliance, but not yet there. It is designed to achieve very high performance
through native code JIT compilation.

## Principles

Read @docs/AGENTS.md for general guiding principles for software engineering.

## Progress

Current LRM coverage is documented at high level in @docs/TODO.md. Read to
understand current state of art before implementing new features, and update
after each new feature lands.

Clotho must NEVER silently accept source code, including special cases of
partially implemented constructs, that it does not implement or correctly
lower/simulate. Unsupported (but legal) constructs MUST be guarded by a
frontend stub that fails loudly AND a TODO comment documenting the gap. The
exception is a user requested partial feature implementation, which MAY elide
the guard, but MUST retain the TODO.

## Architecture Overview

Clotho functions as a JIT. It reads SystemVerilog files, parses them, lowers
them to an internal IR, and then lowers that to LLVM IR. This is compiled using
the ORC JIT APIs and then executed.

Relevant libraries/tools:

- C++23
- CMake + Ninja + doctest
- slang (<https://sv-lang.com/>) parser
- LLVM 22
- ankerl::unordered_dense hashmap

Read @docs/SLANG.md to understand usage of the slang parser and any subtle
details before making changes that significantly interact with the AST, unless
copying an existing pattern in the codebase.

## Semantics

Clotho is a fully LRM compliant, event driven simulator. The IEEE-1800
specification (IEEE 1800-2023) is always the definitive source of truth for
semantics. LRM compliance is NEVER sacrificed for
performance or other metrics, unless gated behind a non-default flag. When
multiple semantics are LRM compliant, pick the one that is (1) most performant
and (2) simplest logic. Unless explicitly stated, strict equivalence with other
simulators on non-deterministic behavior is NOT required.

Always read the LRM specification when implementing a new feature, or when
modifying any delicate semantics that risk regressing.

Ambiguous LRM semantics and deliberate deviations are decided against the LRM
text itself, and the decision is recorded in the comment at the site that
implements it, plus the relevant document under @docs/design/ when the
construct has one.

Verilator, which is cycle accurate, is not considered a sufficient source of
truth for semantic correctness. Other event driven simulators (such as Icarus
Verilog) can be considered "oracles" when testing correctness of new code,
EXCEPT when:

- The behavior contradicts your best interpretation of the LRM, in which case
you MUST stop and prompt the user with an explanation.
- The behavior is non-deterministic and the LRM strictly allows both
interpretations, in which case you should prioritize performance and simplicity
(in that order), not equivalence to other simulators.
- The behavior is not covered by iverilog, in which case propose another
verification strategy — a custom harness, an sv-tests case, or a derivation
from the LRM text — and prompt the user.

Clotho NEVER deviates from LRM compliant behavior (unless gated behind a
non-default flag or build mode). If strange semantics or edges cases are
discovered during development, including of unrelated changes, immediately
check them against the LRM and iverilog (if possible, as the oracle). Stop and
alert with any discrepancies.

## Development

Always implement new feature requests in worktrees, except for very trivial
changes or when explicitly requested to use the main worktree.

Commit your changes, if necessary using multiple commits for large changes.
Commits should be atomic but have no strict maximum size. Use
<https://www.conventionalcommits.org/en/v1.0.0/> as the commit message spec,
with terse, scoped titles and short bodies. Do not add yourself as a commit
co-author. Do not use the `<type>` prefix of conventional commits, only `<scope>`:

## Performance

When deciding how to implement new features, follow the design documents under
@docs/design/ for how clotho achieves high performance.
