# Principles

These principles guide design decisions in Clotho.

- The IEEE 1800 LRM defines correct behavior, even where other simulators disagree
  with it. Open-source simulators such as Icarus Verilog and Verilator are only a
  cross-check, and a cycle-based simulator says nothing about event semantics.
- Compliance is not traded for performance. A faster, non-compliant mode is discouraged,
  and if implemented must be opt-in.
- Where the LRM allows more than one behavior, Clotho picks the fastest, then
  the simplest.
- Ambiguous clauses and deliberate interpretations are documented in our registry.
- A crash is a bug even when the input is invalid, but a crash is still
  better than a wrong result.
- Everything Clotho does not support is listed as a GitHub issue.
- Code pays for a feature only where it needs it. A design that does not use the
  feature pays nothing, and in a design that does, the cost stays with the signals,
  arguments, processes and accesses that need it, so that one use does not switch on an
  overhead for the whole design. Some costs cannot be narrowed that far. A design-wide
  switch is right for those, with the reason stated where it is decided. Where the
  analysis cannot tell whether something needs the feature, it takes the general path.
- Priorities, in order: correctness, safety, performance, ease of change.
- Invariants are checked with assertions. A violated invariant stops the
  program and reports where.
- Loops, queues and worklists have explicit bounds, and exceeding one is an error.
  The bounds catch runaway loops and are not limits on legal designs.
- Deep data structures are traversed with worklists, not recursion.
- Tests check observable behavior at the highest practical level. Every fixed
  bug has a test that fails without the fix.
- New dependencies need a strong justification.

## Design

Clotho is an event-driven simulator that follows the LRM's scheduling
semantics. A SystemVerilog frontend elaborates the design, Clotho lowers it to
its own intermediate representation and compiles it to native code, and a
runtime provides the scheduler and other simulation services. `docs/design/`
describes each part.
