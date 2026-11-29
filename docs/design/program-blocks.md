# Program blocks (IEEE 1800 Clause 24)

Clause 24 is implemented except one shape, refused loudly rather than
scheduled a slot late: a clocking block or concurrent assertion whose clock
is a *program* signal (last section). Normative for this tier. Verification
is the LRM text against clotho's own region order (`tests/program_test.cpp`):
iverilog 13 is not an oracle for Clause 24 (it runs a program `initial` ahead
of an Active `always` on the signal it waits on, and never performs 24.3's
implicit `$finish` or descendant termination), and Verilator is excluded by
policy.

## Ports

- A program port carries no clocking-block/skew semantics (24.3: "the same as
  those of modules"); skew belongs to a clocking *item* (14.4). What a port
  carries is a **region**: its copy process is a continuous process with a
  Reactive home in both directions (24.3.2 for output, 24.3.1's `assign tclk
  = clk;` for input), whose stores wake design readers into Active. 24.3.2's
  own example (`A`, `R`, `B` print order) is the acceptance test.
- Interface and modport ports need no copy process: they resolve by symbol
  canonicalization onto the shared interface signal, so the program's Reactive
  code reads and writes it as it would a hierarchical name.
- `inout`/`ref` ports collapse storage (`build_inout_aliases`): one shared
  signal, no copy process, so no region question — 24.3.2's wake-to-Active is
  the ordinary wake path. Event ports collapse the same way (LRM 15.5.5).
- A resolved (multiply-driven) net with at least one program-side driver gets
  a single **reactive-home resolver** for the whole net (24.3.2: "the driving
  and resolution … occurs in the reactive region set"). The clause legislates
  the net, not the driver, so this also moves the resolution timing of that
  net's design-side drivers; per-driver regions (two resolvers folding one
  net) have no LRM-defined combination and are not used. A net with no program
  driver is untouched. A `force` of such a net is recorded the same way
  (`register_net_force_site`), since its overlay is written from Reactive.
- A top-level program with ports is accepted with the ports unconnected: a top
  instance has no `PortConnection`s to copy.

## Reactive-home continuous processes

- The home region is a `bool reactive_home` on `ir::Process`, not a new
  `Activation`: `Activation` encodes *when* a body runs and is switched on in
  many places (subscription, `self_start` settle, comb fusion,
  `ProcessFacts`), all of which must keep applying unchanged. Set by
  `add_continuous_process` from `in_program_` (or `child_is_program` for port
  copies, asked of the child definition, since `in_program_` is the parent's
  answer by then).
- A static subscription is not tagged by `parked_handle`; the seed ORs
  `kReactiveContTag` into the recorded handle of a reactive-home group, the
  one place a continuous process states its home.
- A reactive-home group is never a thunk group: the thunk tag (bit 0) and the
  reactive-home tag (bit 1) are mutually exclusive, and the scheduler's
  reactive test is "bit 1 set and bit 0 clear", so a pointer carrying both
  reads as neither. A comb-fused reactive *coroutine* group is fine
  (`docs/design/comb-fusion.md`).
- A reactive-home continuous process always runs before any program
  procedural code in the Reactive region: its own ring (`clotho.reactive_cont`,
  bit 2 on the home tag) with strict pop priority, so a program `initial`
  never reads a port as `x` at time 0 or sees the pre-copy value in the slot
  where the design wrote the source. No clause orders the two (4.7 leaves
  simultaneous-event order free, `docs/LRM_NOTES.md` note 50); this is
  Clotho's choice, and moving the copy to Active would contradict 24.3.1.
  Net resolvers of program-driven nets use the same ring.
- A copy or `assign` with a constant source has no sensitivity and seeds on
  the Active ring, settled before Reactive begins.
- Cost: a design with no reactive-home process emits byte-identical IR; with
  one, a second ring and a few extra `select`s per wake and per reactive pop.

## Per-program termination and `$exit` (24.3, 24.7)

- Each program *instance* has a live-`initial` counter
  (`clotho.program_inst_live`) and a static control-block root
  (`clotho.program_root`, a tree node and never a thread), partitioned by
  `ir::Process::scope` (`build_program_instances`). Program instances are not
  deduplicated as modules are (a program `initial` names its instance by a
  constant), so the instance index is a compile-time constant in each body.
- Every program body leaves through `program.end` (`emit_program_end`),
  including one aborted by `disable`/`process::kill`: it hands live
  descendants to the instance root (`rt_proc_adopt`, since a statically
  created process has no parent to re-parent to), decrements the instance
  counter and, at zero, kills the root's subtree (`lower_proc_kill`,
  `with_self=false`); then decrements the design-wide `clotho.program_live`
  and, at zero, performs the implicit `$finish`. Rooting at the node keeps the
  kill walk off the ending `initial` (it would publish KILLED, not FINISHED)
  and keeps `wait fork`/`disable fork` inside an `initial` seeing only that
  thread's descendants. The design-wide counter counts `initial`s only, which
  is sound because every descendant has already been terminated by then.
  `$finish` is deliberately not counted.
- `$exit` is `Inst::Tag::ProgramExit` with no payload (appended at the enum's
  end). 24.7 scopes it by the originating thread, so the owner is a property of
  the body: a program `initial` owns its instance; a fork child, task or
  function takes `build_program_exit_owners`' per-`FunctionId` closure; any
  non-`initial` process owns none, and `$exit` there is ignored per 24.7,
  with a `program-exit-ignored` warning where a design process contains it
  lexically. It marks every `initial` of the instance (`with_self`) plus the
  root and aborts the caller; each marked `initial` reaches `program.end`
  through the ordinary abort path, so each procedure is counted once.
- Refused, both loud: `$exit` in a function (no abort exit; the poll is
  emitted only after a suspending op), and in a subroutine no single instance
  owns.
- **Not yet**: a thread marked before it has ever run still executes its head
  segment, because `pcb->acts` is linked in the body, not the ramp. Fixed for
  a fork child (an abort test on body entry in `lower_task`), where 24.3 can
  hit it; other never-started activations are untouched.

## Thread-carried home region (24.3.1, 24.5)

- Region belongs to the calling **thread**: "a section of sequential code
  anywhere in the design or testbench inherits the scheduling region of the
  thread that calls it" (24.3.1; 24.5 for tasks in a module called from a
  program). A task called from both a program and a module keeps each
  caller's own region.
- `build_shared_home_fns` (before `declare_function`, since it decides a
  signature) intersects two call-graph closures: R (reactive-home: program
  `initial`s, program continuous processes, assertion action blocks, and
  everything they call) and A (every other process). `shared = R ∩ A` has no
  lexical home and asks its caller; `R` alone folds Reactive. Both closures
  expand virtual dispatch to every body that can occupy the vtable slot, not
  the statically bound target: an override reached only through a handle
  would otherwise be in neither closure and silently fold Active.
- The home reaches a callee as an `i8 home` parameter immediately after
  `proc` in every `declare_function`/`declare_task` signature, whether or not
  any body in the design is shared (a unit's code must not depend on what
  calls it; `docs/design/modular-compilation.md`). It is not in the task
  record, whose single pointer slot is the caller's parked handle and stays
  null until the async path. `current_home()` folds to a constant when the
  home is not thread-carried, is a frame slot in a coroutine, and the
  incoming parameter in a plain function; `callee_home()` is
  `current_home()` at a call site, so inheritance is transitive.
- `expect` (LRM 16.17) is a plain store to the same slot (later store wins:
  "all *subsequent* blocking statements in that thread").
- `emit_zero_delay_push` (Re-Inactive vs Inactive) and `emit_region_push`
  (reactive vs active ring) branch on the home; `parked_handle` ORs
  `current_home()` onto the pointer branch-free.
- Three call sites do not inherit: `lower_reactive_pend` passes the constant
  `kReactiveHomeTag` (LRM 4.4.2.5), and the `$monitor` ramp and DPI export
  thunk pass `0` (no calling thread). A fork child of a shared task is itself
  shared and inherits at spawn.
- Cost: nil for a design with no shared body; for one, an `i8` parameter per
  call, one store at ramp entry, one `i8` load per park.

## Clause numbering

In 1800-2012 and 1800-2017 the implicit `$finish` and descendant termination
are 24.3 and `$exit` is 24.7; in-tree comments, tests and `docs/TODO.md` once
cited 24.5/24.6 for these and were corrected. Surviving 24.5 citations are
about blocking tasks.

## Clock on a program signal in an Observed-region body

- **Not yet**: a clocking block or concurrent assertion clocked by a program
  signal (a port, or anything the program's own code writes) needs the
  scheduler to iterate "from the reactive region set back around the outer
  loop … through the Observed region" (24.3.1). `reactive.done` closes only to
  the active drain, never back to `wheel.check`, so such a body would see its
  clock one slot late — and only when no Active reader of the same signal
  happens to leave the active ring non-empty. It pre-dates ports (a program
  `initial` writing the clock reaches it identically). Refused with a located
  diagnostic instead (a clocking block's message names the "Observed region"
  sampling; an assertion's, the evaluation region).
- Both candidate fixes are rejected: pointing `reactive.done`'s else-edge at
  `wheel.check` hangs (that edge pops no ring entry, so the oscillation guard
  never trips); conditionally re-entering Observed re-runs every Observed body,
  which a clocking block tolerates (its edge latch `clocking_clk` and sticky
  `clocking_fired`) but an SVA monitor does not (it detects its edge from the
  Preponed shadow, unchanged within a step, and would step its automaton twice
  per event). A real fix needs a per-monitor per-step latch cleared by
  `finalize_preponed` (clause 16 work) and a termination argument for the extra
  pass. 24.3.1 calls the construct "not recommended" and 24.4 gives the
  supported shape (clocking blocks clocked by design signals), which stays
  fully supported.
- Detection is one predicate, `program_clock_signal` (`src/lower/Timing.cpp`),
  over the whole event expression: any operand that canonicalizes
  (`canonical_value_symbol`) to a signal whose first enclosing
  `InstanceBodySymbol` is a `Program` (24.3's "program signal", ports
  included) refuses. Canonicalizing first keeps interface/modport-collapsed
  signals legal (design signals by 24.3's dual sentence). Checked in
  `collect_clocking_block` before `clocking_.emplace`, so existing "could not
  be lowered" paths cover outside references, and at the concurrent-assertion
  clock resolution.
- Deliberate over-refusal: an `inout`/`ref` program port collapses onto design
  storage, so clocking off it is safe when no program code writes it; deciding
  that needs a driver analysis this site does not run.

## slang defect: input port net-vs-variable kind

- 23.2.2.3: an `input`/`inout` port that omits its kind is a **net**; the
  "explicit data type means variable" default is the **output** rule. slang
  applied it to inputs, so `input logic [7:0] d` read `x` undriven instead of
  `z` and non-ANSI `inout logic [7:0] d;` was rejected.
  `patches/slang-input-port-net-kind.patch` makes an `input` that passes
  `canPortBeNet` a net in both port builders. The predicate says yes only to
  `logic`, `reg`, `integer`, `time` and decides from syntax alone (the port's
  kind is fixed before its type resolves), so it deliberately says no — keeping
  slang's variable default, a deviation from 23.2.2.3 — for any unpacked
  dimension (`[n]` is not distinguishable from an associative index in syntax),
  under `` `default_nettype none ``, and for a named type. `input int`/`bit`
  stay variables (6.7.1 forbids a 2-state net). The patch carries a slang unit
  test and is upstream-ready.
- A looser first predicate also exposed an independent clotho bug: a whole
  unpacked-array copy between a z-carrying net element slot and a z-elided
  variable one read the source with the destination's stride, because
  `emit_agg_copy` forced the slots equal whenever a `src_override` existed (an
  `ElemSelect` on a fixed unpacked array always mints one, for LRM 7.4.5's
  in-range gate). Fixed and pinned in `tests/instance_array_test.cpp`.
