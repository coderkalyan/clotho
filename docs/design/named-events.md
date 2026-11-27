# Named events (LRM 15.5)

Scope: `event e;`, `-> e`, `->> e`, `->> #d e`, `@(e)`, `always @(e)`,
`wait(e.triggered)`, `e.triggered`, and general `wait(<level-expr>)`. Normative.
Handle semantics (merge, `null`, aggregates, ports, `->> @(x) e`) and the
current representation are in `docs/design/event-handles.md`, which supersedes
this file's former bucket-based model; only the semantic decisions are kept
here. Status: landed.

## Decisions

- Wait/wake is entirely JIT-emitted; the C runtime owns only the timing wheel
  and the event object. Generated code is callable from the runtime (the wheel
  timer thunk), so no active-queue push is exposed to the runtime.
- `.triggered` is `last_trig == now` (LRM 15.5.3: true from the trigger through
  the end of the time step). Sim time is constant across delta cycles, so no
  timestep-boundary reset is needed; the sentinel `UINT64_MAX` means never
  triggered.
- The classic race is correct: `-> e` before a not-yet-suspended `@(e)` is
  missed by the bare `@` (it catches only the *next* trigger), while
  `wait(e.triggered)` falls through immediately.
- `-> e` is an Any-edge pulse with no value transition: it bypasses edge-fact
  classification and never emits a value store, so no phantom change reaches
  another pass. It is a *writer* of `e` in the blocking-write wake graph, and a
  process triggering an event in its own sensitivity is covered by the existing
  self-write exclusion from fusion/thunk predicates.
- Event-touching processes are excluded from thunk elision and comb fusion
  (`is_simple_always` false on `EventTrigger`/`EventTriggered`): a trigger's
  wake is a scheduling side effect and `.triggered` reads out-of-model state.
- `->> e` (LRM 15.5.1): marks the event pending; the NBA region, after
  committing nonblocking updates, stamps and fires it. A `-> e` waiter wakes in
  Active and reads the pre-commit value; a `->> e` waiter wakes in NBA and
  reads the post-commit value. `has_nba` and the NBA "anything staged" test
  include pending events, so the region runs in a design with no NBA
  assignments.
- `->> #d e`: a detached wheel timer, no hosting coroutine; the issuing process
  does not block. A zero (or runtime-zero) delay never reaches the wheel and is
  `->> e` (LRM 15.5.1: an NBA-region event in the slot where the delay
  expires); every design with a `->> #d` sets `design_uses_nb_events_`.
- General `wait(<level-expr>)` (LRM 9.4.3) lowers as `forever { if (expr)
  break; @(read-set of expr); }`; an x/z condition keeps waiting (`if` truth
  rule). It subsumes `wait(e.triggered)`.
- `iff` on a single event control is a body/`@`-loop guard; per-event `iff` in a
  multi-event list stays guarded loud.
- Rejected: a toggling 1-bit wire per event — leaks a phantom wire into VCD,
  z-elision and domain analysis, and `.triggered` still needs the timestamp.
- `wait fork` is deferred independently of events (it needs the live-child set a
  `fork` does not retain).

## Oracle

iverilog supports `event`, `->`, `@(e)`, `.triggered` (the oracle for those);
`->>` and `.triggered` aspects it does not implement are pinned to the LRM.
