# Principles

These principles guide design decisions in Clotho. They change as the project
does.

- The IEEE 1800 LRM defines correct behavior. When Clotho's behavior is in
  question, the LRM text decides.
- Compliance is not traded for performance. A faster, non-compliant mode must
  be opt-in.
- A construct Clotho cannot simulate correctly is rejected with an error at its
  location. Clotho does not accept code it cannot simulate correctly.
- Every input is simulated or rejected with a diagnostic. A crash is a bug even
  when the input is invalid, but a crash is still better than a wrong result.
- Every known gap is listed until it is closed: a missing mechanism in
  `docs/TODO.md`, anything smaller as a GitHub issue.
- Where the LRM allows more than one behavior, Clotho picks the fastest, then
  the simplest.
- Ambiguous clauses and deliberate interpretations are documented at the code
  that implements them, citing the LRM text.
- Open-source simulators such as Icarus Verilog and Verilator are a
  cross-check. Event-driven simulators are useful oracles; cycle-based
  simulators are not oracles for event semantics. A disagreement with the LRM
  is resolved in favor of the LRM.
- Designs are compiled to native code. Performance is planned during design and
  measured after implementation.
- A feature costs nothing for a design that does not use it.
- Priorities, in order: correctness, safety, performance, ease of change.
- Invariants are checked with assertions. A violated invariant stops the
  program and reports where.
- Loops, queues and worklists have explicit bounds, and exceeding one is an
  error. Deep data structures are traversed with worklists, not recursion.
- Tests check observable behavior at the highest practical level. Every fixed
  bug gets a regression test.
- New dependencies need a strong justification.

## Design

Clotho is an event-driven simulator that follows the LRM's scheduling
semantics. A SystemVerilog frontend elaborates the design, Clotho lowers it to
its own intermediate representation and compiles it to native code, and a
runtime provides the scheduler and other simulation services. `docs/design/`
describes each part.
