# Concurrent assertions (tier 3; LRM 16)

The maintainer's decisions for ingesting SystemVerilog concurrent assertions,
lowering them through `libsva` to automata, and emitting those automata as
native code: scheduling regions, sampling, boolean and X/Z handling, monitor
state, and code generation. Normative; code that disagrees is
drift unless the decision here changes first. Property-layer operator status
(`until`, `always`, `eventually`, `implies`, `nexttime`, abort, followed-by) is
owned by `docs/design/sva-property-layer.md`; this document does not track
it.

Status: `assert`/`assume`/`cover property` work end to end over an explicit
clock, a clock written in the property body, or one inferred from the enclosing
procedure (LRM 16.14.6); the reactive region set is complete; fixtures live in
`tests/sva/`.

## The split with libsva

- Clotho owns the SystemVerilog: parsing, clocking, sampling, 4-state collapse,
  diagnostics, code generation. `libsva` owns the temporal algebra: sequence and
  property operators, automaton construction, the per-cycle protocol. libsva is
  SystemVerilog-agnostic and never sees a width, a clock edge or an X.
- libsva is a build-time dependency of the frontend only (links into `clotho`,
  never `clotho_ir` or `clotho_ir_core`; `src/Sva.{h,cpp}` is the sole
  boundary). No libsva code runs in a simulated process: its output is baked
  into the module as constants. Honors the architectural invariant "no IR
  rewriting": the libsva IR is ephemeral,
  built, consumed by `sva_lower` and discarded in the frontend.
- An atom is an opaque dense `uint32_t` clotho assigns: an already-sampled
  boolean presented once per tick. A monitor is one obligation automaton plus,
  for an implication, a trigger automaton over a shared alphabet; guards are
  interned cubes of `(root << 1 | negated)` literals; the automaton is
  homogeneous (a guard belongs to a state).
- Failures split two ways: legal input libsva cannot lower returns a status
  naming a node (`SVA_ERROR_UNBOUNDED_OBLIGATION`, `_UNSUPPORTED_CONSEQUENT`,
  `_STATE_LIMIT`, `_DEPTH_LIMIT`) and clotho reports it at that node's source
  span; a malformed tree aborts the compiler, so every such shape is rejected in
  the frontend before the builder is called: `[*0:n]`, `[=0:n]`, `[->0]`; goto/nonconsecutive
  over a non-boolean; any empty-admitting sequence (slang's
  `NondegeneracyStatus::AdmitsEmpty` diagnoses it); reversed `##[3:1]`; and
  libsva's `bnot` is never emitted (see NNF).
- Why libsva's boolean layer does not grow `eq`/`lt`/`xor`: a tag is earned by
  changing the automaton construction, not by being an operator. A cube absorbs
  only positive conjunction and its De Morgan dual; any other boolean is one
  opaque root compared by identity, which is exactly what an atom already
  gives, so a hypothetical `eq` tag buys nothing in cube quality, interning or
  emitted code, while duplicating clotho's 211-opcode expression IR, re-leaking
  width (the review that deleted `Signal.ty` and `bxor` ruled on this), and
  pushing decision-procedure work (`count == 3 && count == 4`) into the
  automaton builder. An opaque atom is also the only leaf PSL/VHDL/trace-monitor
  front-ends could share. The same criterion extends libsva one layer up:
  `throughout` and `and` are tags (new products), `within` is sugar (a padded
  `intersect`), `first_match` determinizes its operand.
- `throughout`'s left operand is a BOOLEAN node (libsva conjoins it into every
  state; `exp[*1:$] intersect seq` is the same language since libsva sequences
  match at least one cycle). The frontend unwraps slang's
  `SimpleAssertionExpr` and lowers it through `boolean()`, checking the shape
  first because anything else aborts.
- `first_match` is observable only in an ANTECEDENT or composed inside a
  sequence; in a consequent or bare sequence property it is a no-op on the
  verdict, so a fixture there proves nothing. `diff_firstmatch.sv` uses the
  antecedent form and drives both matches of `a ##[1:2] b` from one start (4
  failures with the operator, 7 without), plus a window driving only the second
  match so it must survive. It is the one sequence operator whose state count
  can be exponential, so `SVA_ERROR_STATE_LIMIT` is reachable from the builder
  and has its own message.

## Scheduling regions

- LRM 4.4.2 fixes the mapping: sample in Preponed (4.4.2.1: "equivalent to
  sampling in the previous Postponed region"), evaluate the property in
  Observed (4.4.2.5), run action blocks in Reactive (4.4.2.6); Re-Inactive and
  Re-NBA are the reactive-set duals for `#0` and `<=` in reactive code.
- Clotho has no region type: regions are blocks in the emitted `sim_drain`
  (`emit_active_run`). Preponed is `Activation::Preponed`, run once per time
  step from `clotho.run_once`; Observed is `Activation::Observed`, same
  mechanism; Reactive and Re-Inactive are rings structurally a second copy of
  the Active/Inactive drain; Re-NBA shares the NBA commit through
  `emit_nba_commit` (straight-line, position-independent). The reactive set is
  emitted only when a design uses it (`design_uses_reactive_`); a design with no
  assertions and no reactive code emits none of it (byte-identical IR against
  the pre-change compiler).
- Deliberate deviation (LRM 4.4.2.1, 4.4.2.9): sampling happens in the existing
  Postponed region, not a new Preponed one. The LRM declares them equivalent
  and Postponed already exists at the settled point (VCD samples there). Time
  zero has no previous Postponed, so `emit_main` takes one initial sample after
  `init_state()`, which also supplies the LRM 16.5.1 default sampled value.
  4.4.2.9 forbids value changes in Postponed; the shadows are compiler-internal
  hidden signals that generate no events (`PreInit` store discipline), so no
  design net changes.
- A monitor is an `Observed` process that is NOT subscribed to its clock: it
  runs once per settled point and detects its own clocking event by comparing
  the sampled clock against a one-slot history. A static subscription fires from
  a live store in Active, so it would trigger on the live clock edge, while LRM
  16.5 requires the clocking event be evaluated on sampled values. Automaton
  state, attempt slots and clock history are per-instance design signals, so a
  fresh coroutine each time loses nothing. Observed bodies write ordinary
  signals and can wake Active processes, so the drain re-settles Active before
  Reactive whenever Observed leaves the active queue non-empty (the LRM
  time-slot loop).
- The default failure report is the implicit fail action (LRM 16.14.1) and
  takes the same route as a written action block: a synthesized zero-formal
  task pended by `Inst::Tag::ReactivePend` onto `@clotho.reactive`, run by the
  reactive drain, never inline. (Earlier it flushed through the deferred queue
  in Observed, one region early.)
- Re-NBA (LRM 4.4.2.8) shares one set of staging structures with the NBA region
  safely because the commit consumes them (chain head nulled, `rt_nba_commit`,
  pools returned, `->> e` flags cleared), so the Re-NBA commit sees only what
  reactive code staged afterward. It services wait queues onto the ACTIVE ring
  and the reactive drain re-settles Active before Postponed (the LRM outer loop);
  without it a process woken by a reactive NBA runs a full time step late.
  `tests/sva/diff_renba_double.sv` pins that an NBA in Active and one in Reactive
  each advance exactly once per instant.
- Immediate assertions (LRM 16.3) are procedural and run their action inline in
  whatever region the process is in; deferred immediate (16.4) report mature in
  Observed (`#0`) or Postponed (`final`).

## Sampling

- What is sampled is a variable, not an expression (LRM 16.6 separates the two:
  container elements sampled for evaluation may be removed or resized before the
  expression is evaluated). A shadow of the same type, full width, full 4-state,
  is written in Postponed by a plain copy with no expression evaluation, shared
  by every assertion mentioning the variable; the monitor evaluates every
  operator from shadows in Observed. Evaluating whole boolean expressions at the
  sampling region and storing a bit per expression was rejected (puts Observed
  work in the sampling region, needs a purity argument clotho cannot make,
  stores per-assertion state where per-variable state is shared).
- One shadow per (sampling instance, live signal), shared by that instance's
  assertions and clocking blocks, copied exactly once per time step
  (`finalize_preponed`: one `Preponed` process per scope holding a shadow, one
  unscoped process for package/`$unit` shadows). The shadow is registered in
  the SAMPLING scope, not the declaring scope of `live`: placing it in the
  declaring scope made one unit's assertions part of another unit's state, and
  a bound port's shadow would name a different parent signal per instance,
  splitting the asserting definition into one unit per instance. A shadow of
  another instance's signal is `sva.shadow.$<n>` by ordinal in the sampling
  scope. Hierarchical references (`dif.sig`, any depth) and package/`$unit`
  variables work because signal handles are flat and globally unique and a
  load addresses a signal through its own declaring scope's anchor.
- Sampled-value functions `$past`/`$sampled`/`$rose`/`$fell`/`$stable`/
  `$changed` (LRM 16.9.3) keep history per clock TICK, not per time step ("the
  most recent strictly prior time step in which the clocking event occurred"),
  in per-monitor rings (one shared per variable could answer only one of
  `@(posedge a)` and `@(posedge b)`). History is of variables, not of
  expressions: a past value is the operand lowered again with its static
  variables read from rings, one per (variable or ring entry, `$past` gate), so
  an automatic variable or a const cast in it reads its current value (16.5.1;
  not in a procedural assertion, which would save it when queued),
  and `$past($past(v))` is a ring of a ring entry. Depth is the compile-time max
  `n`; non-constant `n` is refused. `$stable` compares the operand with the
  operand one tick back; `$rose`/`$fell` ask whether the LSB changed to 1 (resp.
  0), so unlike an event control a change to x or z is neither. The shift is emitted at the END of the
  monitor body, descending (`ring[k] = ring[k-1]` down, then `ring[0] = source`):
  before evaluation puts every function one tick off, ascending smears `ring[0]`
  because process-body stores are blocking. Every source is read before any ring
  is stored. It is gated on the clocking edge alone, not `disable iff` (a disable
  does not stop ticks).
- Default sampled value (LRM 16.5.1): a tick with no predecessor at the
  requested depth reads a variable's TIME-ZERO value, not its type default
  (they differ for `logic [3:0] v = 4'd7`), and a net's type default: neither
  its entries nor its sampled copy takes the net's value at time 0. The ring is pre-filled at every
  depth with the initial Preponed sample, seeded by appending a copy to the
  top's last `PreInit` process (after every declaration initializer, before
  `emit_main`'s initial sample).
- In `disable iff` or an abort condition only `$sampled` lowers (LRM 16.9.3,
  16.12.14 require an explicit clock for the others there).
- `disable iff` is the one place the LRM does not sample (16.15): its reset root
  is evaluated from LIVE signals (why `sva_monitor_reset` is a root index, not
  folded into the guards); `$sampled` there resolves to the shadow only.

## Booleans, X/Z and atoms

- An SVA boolean is evaluated at full width by `lower_expr` over shadows, then
  reduced to one bit with `RedOr` through `lower_predicate`; nothing is
  bit-blasted. LRM 16.6: x, z or 0 is false, same as a procedural `if`.
- X/Z makes booleans non-complementary: under `a = 1'bx` both `a` and `!a` are
  false and `a || !a` is false (verified with iverilog, which models X;
  Verilator is 2-state and reads `1'bx` as `0`). `&&` and `||` commute with the
  collapse to boolean; `!` does not.
- Hence negation normal form, with no operator special-casing: negation is
  pushed to leaves by De Morgan and double negation (sound in 3-valued logic;
  verified exhaustively over `{0,1,x,z}^2` against iverilog), `&&`/`||` map to
  `band`/`bor`, and a negated leaf is the atom of the SV-negated expression,
  lowered by the same `RedOr` path. Only `&&`, `||`, `!` are structure; bitwise
  operators and every comparison are leaves. Clotho never emits `bnot` (libsva
  documents that its `bNot` assumes two-valued atoms). Cost: two polarities of
  one term are unrelated atoms, so one extra root per negated term and lost
  contradiction pruning (`(a && !a) ##1 b` keeps its states); size and
  throughput only, never a verdict.
- Atom identity affects size, never correctness. An atom is keyed by
  (canonical expression, polarity): a plain `ValueSymbol` keys on
  `canonical_value_symbol`; anything else on `Expression*` pointer identity, so
  two textually identical distinct nodes are two atoms (a wider valuation and
  coarser cube).

## Monitor in the IR

- Plain POD tables cross into `ir::Module` (`ir::AssertionMonitor`: id, kind,
  depth, strength, trigger/overlap flags, reset root, roots as clotho IR
  expressions via `sva_bool_read`, literals, guards, trigger and obligation
  automata, span), with no libsva, LLVM or slang dependency.
- Monitor runtime state is hidden compiler-internal signals per assertion
  instance (the `force_site` idiom: inherits layout, per-instance addressing,
  zero-init): `sva.<n>.trig`, `.pend<k>`, `.occ`, `.tid<s>`/`.oid<k>`/`.fid`/
  `.idn`/`.pass` (one-hot attempt ids, bounded only where the antecedent's
  longest match is), `.fired`, `.cnt` (cover), the shadows, and
  `sva.<n>.past.<sig>.<k>` ring entries.
- An attempt whose antecedent matches more than once has ONE verdict: it fails at
  the first failing obligation and passes only once all have and it can match no
  more (`cover` counts under the same rule), ruling out report coalescing and
  abandon-at-first-failure.

## Code generation

- Clotho has no word-array bitsets: every value is one arbitrary-width LLVM
  integer, so an N-state mask is one `iN`, and every `follow` row, `first`/`last`
  mask and `guard_states` row is an immediate constant.
- libsva advances by iterating set bits; generated code cannot, so it
  TRANSPOSES: fold over every state and select that state's constant follow row
  by its liveness bit (`next |= sext(current >> s) & FOLLOW_s`, empty rows fold
  away), and `satisfy` folds over guards via `sva_automaton_guard_states`
  (assembling a bitfield from root bits in the common case). The attempt ring
  with compile-time `depth` unrolls; `freeSlot` is `cttz(~occ)`. No branch
  except the reset test and the report calls. The scheme is differential-tested
  in `../libsva/test/backend.c` against `Monitor.State` (400 random traces x 24
  cycles for each of eight shapes, all four optimize modes).
- `occ` is not redundant with `pend != 0`: an attempt whose first letter fails has
  an empty state vector immediately, which is exactly what a failure is. Deriving
  occupancy from emptiness lost every failure on every shape (pinned in
  `backend.c`).
- Unrolled stays the default over counted loops; the supporting A/B evidence is
  NBA block-commit bodies, not mask folding, and contradicts itself across
  re-measurements. No SVA benchmark exists. Clotho does not emit
  branch-free 4-state code generally (x-detect fast/slow splits); the monitor
  sidesteps it by collapsing to 2-state at the sampling boundary.
- Diagnostics keep a side table from `sva_node` to `slang::SourceRange`, so
  unbounded-obligation errors point at the sub-expression; failure reports reuse
  `rt_severity` and `banner_at`, scheduled into Reactive.
- libsva builds from a Zig static library through an `add_custom_command` (the
  first external build tool in clotho's CMake); `.pic = true` is required (a
  non-PIC archive cannot link into a PIE executable; fixed upstream, not worked
  around with `-no-pie`). Generated code refers to no libsva symbol.

## Clocking and instances

- Clock resolution order: explicit clock at the top, then a clock written in the
  property/sequence body (`Lowerer::body_clock`, LRM 16.13.1), then LRM 16.14.6
  inference, then the loud failure. Hoisting is sound because slang has already
  validated clock flow (`AssertionNoClock`); with exactly one distinct event in
  the tree every position is under it (events are compared by
  `TimingControl::isEquivalentTo`). The walk
  descends only where `sva::lower` descends.
- Inferred clocks (LRM 16.14.6) come from an `AnalyzedAssertion` listener filling
  an `InferredClockMap` keyed and valued in SYNTAX, not AST: slang analyses one
  instance body and skips exact duplicates (`getCanonicalBody`) while clotho
  lowers each instance's own body, so an AST-keyed table misses duplicates and
  names the analysed instance's `clk`. Syntax is shared, so the verdict
  transfers and `lower_concurrent_assertion` re-resolves it against
  `proc_timing_` (one level into an event list, so `always @(posedge clk or
  negedge rst_n)` works). Nothing outlives the `AnalysisManager`.
- Named `sequence`/`property` instances recurse into slang's already-expanded
  `AssertionInstanceExpression::body` at the layer the instance's TYPE names
  (backwards trips libsva's operand-layer assertion); never-instantiated
  declarations compile to nothing. `let` arrives as an ordinary expression.

## Action blocks

- What an action block may contain is a whitelist (`ReactiveSafetyChecker`),
  checked once per COPY: `require_reactive_safe` for the pended copy (its own
  Reactive coroutine; MAY suspend, and a parked coroutine comes back in
  Reactive, LRM 4.4.2.3), and `require_finish_inlinable` for the end-of-trace
  FAIL copy a strong property has (LRM 16.12.2; Final runs past the last
  Reactive drain and resumes once, so that copy may not suspend at all, not even
  `#0`, which used to be accepted and silently truncated).
- Allowed in the pended copy: nonblocking assignment (Re-NBA), event controls,
  `wait`, any `#delay`, both event triggers, `fork ... join`. A user function is
  fine (LRM 13.4.4).

## Verification

- iverilog has no SVA; Verilator 5.050 gets the failure cycle right but is
  2-state, so it cannot validate any X/Z behaviour (structural incapacity, not
  just lower trust). Verification therefore splits four ways: (1) temporal
  semantics are verified inside libsva (differential against direct recursion
  over the IR, plus mutation testing) and not re-tested; (2) codegen fidelity
  against `sva_run_step` over one root-bit trace per cycle, the highest-value
  test, in the style of `../libsva/test/backend.c`; (3) X/Z collapse and
  sampling against iverilog, since both are plain expression semantics (an
  explicit `always @(posedge clk) prev <= x;` model reproduces `$rose`/`$past`);
  (4) region ordering, partly via `program` blocks and `$strobe` ordering; the
  genuinely SVA-specific orderings have no external reference and the gap is
  recorded, not hidden.
- Rejection tests use `LowerResult::diagnostic_text()` and `CHECK_FALSE(r.ok)`
  with a substring match; SV is embedded as C++ raw strings in the doctest
  executable, with `tests/sva/` differential fixtures alongside.
