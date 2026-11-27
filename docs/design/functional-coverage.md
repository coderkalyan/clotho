# Functional coverage — `covergroup` (LRM 19)

Tier-3 design doc. Normative: the maintainer's decisions for covergroups; code
that disagrees is a bug unless the decision here changes first. **Not yet**
marks a decision the code does not follow today; delete the marker when it
does.

Status: P0 and P1 landed. A covergroup is a type you can instantiate, sample
procedurally or from a clocking event, and query; value bins (sets, ranges,
`$`, `[]`, `[N]`, `default`), automatic bins, `ignore_bins`/`illegal_bins`,
the 19.11 arithmetic (including the zero-denominator table and type-level
aggregation) and a deterministic text report under `--coverage <file>` work.
Everything else in Clause 19 is refused loudly by name.

## Scope

- All of LRM 19.3–19.11. Code coverage (line/toggle/branch/FSM) is out of the
  language (19.2 names it the *other* kind); Verilator's `--coverage`
  conflates the two, clotho does not.
- Four near-independent sub-projects with almost no shared code: bin algebra
  (pure set arithmetic over integer ranges; landed); transition automaton (a
  per-bin NFA over the sampled-value stream with pending cross-sample state;
  **Not yet**); cross select algebra (operates on bin *tuples*, a level above
  bin algebra; **Not yet**); accounting/report (19.11, needs a type-wide state
  tier; landed).
- **Not yet** (each refused loud, clause-cited): `cross` and `binsof`;
  transition bins and `default sequence`; `wildcard` bins; covergroup formals
  and therefore non-constant bin bounds; `iff` at any level; `with function
  sample`; real coverpoints; `covergroup extends`; `type_option.strobe`,
  `distribute_first`, `real_interval`, `merge_instances`; set-expression bins;
  `@@(begin/end blk)` block events; the coverage database tasks.
- Delegated: `cover property`/`cover sequence` reporting needs
  `ir::AssertionMonitor::label`, a field declared "for a report" and never
  assigned (blocked on slang modelling a statement label as the enclosing
  block's name); there is also no attempt denominator, so it reports hits but
  not a ratio.

## What slang gives, and its sharp edges

- Free: `CovergroupType` as a nullable handle (`getDefaultValueImpl()` is
  `NullConstant`), the bin-symbol tree, the six built-in methods as real
  bodyless `BuiltIn` subroutines, `option`/`type_option` as synthesized structs
  with LRM-correct names/types/lifetimes, the 2023 real-coverpoint gate.
  Nothing in Clause 19's *semantics* is evaluated.
- Nothing is constant-folded: bin bounds, `[N]`, `iff`, repetition counts and
  option RHSs are live expressions that may read covergroup formals, so the bin
  set is a run-time, per-instance quantity in general. This decides the
  representation below (and is why a non-constant bound is a refusal today).
- A class-embedded `CovergroupType` is anonymous (`name == ""`; the
  user-visible name is on the `ClassPropertySymbol`), so any mangling keyed on
  the type name collides across every embedded covergroup — exactly the UVM
  shape.
- `membersOfType<T>()` does not unwrap `TransparentMemberSymbol`: a derived
  covergroup silently looks empty to a naive walk, so `extends` must be a
  deliberate refusal, never an empty covergroup.
- `bins b` / `b[]` / `b[N]` differ by the pair `(isArray, numberOfBins !=
  null)`, not one flag. A coverpoint `with` binds one iterator named `item`; a
  cross filter binds one per target. `ValueRangeExpression::type` is `void` and
  `$` stays an unbounded literal: classify by kind and map `$` to the
  coverpoint type's extremes yourself.
- A covergroup in a package or `$unit` with no instance is inert wherever it
  sits: a declaration is a type, lowered on demand at the first `new`, which is
  what LRM 19.4 says of an unconstructed embedded covergroup.
- Real UVM code needs slang's class-forward-reference exception for methods,
  constraints and covergroup expressions (LRM 8.6/8.11/19.4–19.5): carried as
  `patches/slang-class-forward-ref.patch`.

## Where the sample happens

- **A clocked covergroup samples from an `Activation::Observed` process**, using
  the same edge-detector arithmetic the SVA monitor and clocking block
  duplicate between them, but reading the clock **live** and latching it **per
  Observed pass**. LRM 19.3 ("as if the process triggering the event were to
  call `sample()`"; multiple events in one slot give multiple samples) rules out
  SVA's Preponed-sampled model: a covergroup is the monitor case, not the
  clocking-block case (no sticky per-slot `fired` latch), and a double step must
  be a double count. `sampled_shadow_of` is deliberately not reused; the
  detector is copied rather than shared because the operand and invariant
  differ.
- The `iff` guard reads live too, for consistency with the coverpoint it
  guards. LRM 19.5 does not say so as loudly as 16.15 does for `disable iff`
  and clotho's own precedents split (`always @(ev iff C)` reads live, every SVA
  root but reset reads a shadow); recorded as a decision.
- Preponed is wrong (before the step; stores are silent), Re-NBA is too late and
  would have to be idempotent, Postponed is not an activation at all (a
  hard-coded straight line). Observed is the only activation that runs once per
  settled point, after NBA commits, with no subscription.
- Costs accepted: an Observed body may not suspend or fork, so an `option.*`
  setter or user `sample()` override reaching timing control must refuse;
  Observed stores are ordinary design writes, so bin counters must be state
  nothing waits on (`get_coverage()` reads via call, not subscription);
  **one Observed process per covergroup *type*, not per instance**, walking
  the type's instance registry — an Observed resume is paid at every settled
  point regardless of clock movement, so 200 instances of 8 types must cost 8
  resumes, not 200.
- Procedural `sample()` is an ordinary method call from the caller's region,
  updating counters against live values immediately (what UVM's
  `cg.sample(a, x)` from `write()` uses). No cross-region hand-off.

## Type, instance, bins

- **A covergroup type is a 64-bit handle (the chandle shape), not a synthetic
  `Kind::Class`.** A class shape would buy nominal identity, GC tracing and the
  LRM 8.4 null-handle fatal, and a covergroup wants none: it must not be
  collected (19.11.3 aggregates over instances the design dropped), it has no
  `$cast`/inheritance/vtable to carry, and registering a descriptor is
  mandatory for any `Kind::Class` the backend reaches. It also avoids widening
  the seven Lowerer maps keyed on `const ClassType*`. Cost: a null covergroup
  handle gets no automatic LRM 8.4 fatal; the runtime asserts, so `sample()` on
  null is undefined rather than diagnosed. **Not yet:** a located fatal.
- `new` lowers to one runtime call (`rt_cover_new`) carrying the constructing
  instance's path, the generate-block text and a `ctx` pointer; there is no
  synthesized constructor because the bin table is static model data. `ctx` is
  what makes an embedded covergroup cover the object that *built* it (19.4),
  whichever object later calls `sample()`. The path is data, not a field of the
  type, so instances of one module share a unit.
- **Bins are static model data folded at lowering time; the matcher is in the
  runtime.** Per coverpoint: fold each bin's payload into closed ranges (`$`
  resolves to the type's extreme; bounds truncated to the coverpoint width per
  19.5.7; a reversed range contributes nothing); distribute `bins b[]`/`b[N]`
  per 19.5.1's worked example (`B = max(1, floor(total/N))`, remainder in the
  last); synthesize automatic bins when none exist (19.5.3: enum cardinality
  named `auto[red]`, else `min(2^M, auto_bin_max)`); record `auto_total`
  separately since 19.11.1 makes *that* an automatic coverpoint's denominator.
  Names are rendered once, here, because 19.11.3 merges bins across instances by
  name — a second naming implementation is a silent mis-merge. The model is
  emitted as read-only constants; `rt_cover_init` deep-copies it into
  runtime-owned storage because the JIT's data dies with the JIT while instances
  do not.
- Sampling: an x/z-containing value matches nothing (19.5.3; explicit 2-state
  bins compare with `===`); illegal and ignore bins are scanned **first**
  without short-circuit (19.5.6: illegal takes precedence over every bin; a hit
  is a located run-time fatal); **every** matching normal bin increments (19.5.1
  lets a value sit in several bins, so this is not first-match); `default`
  catches the rest. A linear scan over a table capped at 65536 bins per
  coverpoint, not a sorted-table search, because of the every-match rule.
- Slang's enum coverpoint carries the integral *base* type with the coverage
  expression bound as an rvalue, so the enumeration must be read off the
  expression with conversions peeled.

## The type-wide tier

- 19.11.3 needs coverage aggregated across every instance of a type, surviving
  instance death; clotho had no such tier (static class properties are per
  instance scope; `ClassIds` is compile-time only). **A runtime coverage
  registry** (`src/runtime/Coverage.{h,cpp}`) holds the published model and,
  per type, a creation-ordered list of `malloc`'d instances: what the Observed
  trigger walks, what `get_coverage()` aggregates, what the report iterates.
- A deliberate departure from clotho's pattern (every other per-construct state
  is design state): type coverage must be shared across instance scopes and
  across two Lowerers that intern one type twice. Instances are immortal within
  a run (required by 19.11.3, not a leak), freed at `sim_teardown`. A design
  with no covergroup emits nothing.
- The 19.11 arithmetic lives in the runtime beside the counters, implemented
  once and reused at coverpoint, group and type level so they cannot drift:
  bins at/above `at_least`, skipping ignore/illegal/default/empty bins; weighted
  averages; the zero-denominator table (weight nonzero → 0.0, weight zero →
  100.0). A non-contributing item is absent from numerator and weight sum, not
  scored zero. `merge_instances` is refused, so union-by-bin-name and
  `max(at_least)` across instances are not implemented. **Not yet:** type-level
  `get_coverage` for `merge_instances`.

## Methods and options

- The six methods arrive as ordinary user calls (slang models them as bodyless
  `BuiltIn` subroutines, not system calls), discriminated by the **owner's
  `SymbolKind`** (`CovergroupBody`/`Coverpoint`/`CoverCross`), not by name.
  `start`/`stop` store `$started` and gate every increment; `get_coverage` is
  `Static` and walks the registry.
- `option.*` is per-instance (body fields, set by the constructor);
  `type_option.*` is per-type (runtime type record, written once at
  elaboration). Honoured: `weight`, `goal`, `at_least`, `auto_bin_max`,
  `per_instance`, `name`, `comment`. `detect_overlap` warns only between `bins`
  bins (LRM_NOTES 61); `start()`/`stop()` on a coverpoint are independent of the
  covergroup's (LRM_NOTES 62); `option.get_inst_coverage` has no effect without
  `merge_instances` (Table 19-1) and is validated then dropped.

## Report

- 19.9 specifies no database format, so the database tasks are **refused**
  rather than invented (UCIS is a project of its own); the report is a
  deterministic text file written by `rt_cover_report()` from `rt_sim_run` after
  `final` blocks, on both the natural-drain and `$finish` paths. A runtime seam,
  not a synthesized `Activation::Final` process per type: one call site, no
  finish-inlinable restriction, and it cannot observe a design a `final` block is
  still changing. After `$finish` mid-instant, staged NBAs are uncommitted so
  the report reflects the last committed state.
- Ordered by (type index, creation order), never hash or pointer order, so runs
  diff cleanly. Per-instance lines appear only for `option.per_instance == 1`
  (19.7 Table 19-1: implementations need not save instance data otherwise);
  `get_inst_coverage()` always answers since counters are kept either way. Bins
  never hit are listed (the point of a report); ignore/illegal/default/empty bins
  are marked excluded. Bin names follow 19.5.1/19.5.3 exactly.
- `--coverage <file>` is `[build|run]`: a design-result option of its own
  (`--stat` is scoped to compiler diagnosis), baked into the emitted model like
  `--gc-stats`, so build and run need the same path. Sampling and
  `get_coverage()` are never gated on the flag.
- **Cover statements** (`cover (expr)`, `cover #0`/`final`, `cover property`/
  `sequence`) are counted per site and per instance and listed after the
  covergroups. Immediate: `hits` in the true branch (a hidden per-instance
  signal). Deferred: counted when the report matures (16.4.2's flush), so a
  transient true superseded by a later activation is not a hit. Property/
  sequence: `attempts` and `matches` (an attempt is a clocking edge on which the
  property was not disabled by `disable iff`/`$assertkill` or turned off by
  `$assertoff`).

## Verification and oracle

- iverilog does not parse covergroups. Verilator counts but deviates from the
  LRM: it pools bins across the group (40% = 2/5) where 19.11 specifies the
  weighted average of per-item coverage (62.5%); names `hi[0..2]` for
  `{[3:5]}` where 19.5.1 requires `hi[3]..hi[5]`; `auto_0` for `auto[0:1]`;
  returns 0.0 for `get_coverage()`.
- So: per-bin hit counts use Verilator as oracle (counts only); percentages,
  bin names and type coverage are hand-derived from the LRM in the test
  comment; the LRM's own worked examples (19.5.1 `fixed[4]`, 19.5.2's 18-sample
  trace, 19.6.1, 19.8, 19.11.1, 19.11.3) are the spine. Where Verilator and a
  hand-derived expectation disagree, the LRM wins and the divergence is recorded
  (the 62.5%-not-40% case is pinned as a negative assertion).
- Pinned invariant: covered/total from the two-argument `get_inst_coverage` must
  agree with the report's per-bin table, and the group percentage must equal the
  weighted average of the item percentages the report prints.

## LRM decisions recorded

- Coverpoint expressions and `iff` guards read live values, not SVA's Preponed
  ones (19.3).
- Multiple coverage events in one slot give multiple samples; the trigger is not
  per-slot idempotent.
- Instances are immortal, rooted from a per-type registry (19.11.3).
- Empty bins are retained as names and excluded from arithmetic (19.11.1).
- A `ref` covergroup formal is refused unless its actual outlives the instance
  (19.3 gives `ref` tracking and no lifetime rule; the alternative is a silent
  use-after-free). The only permanent refusal.
- Illegal bins fatal immediately at the hitting sample (19.5.6).

## Open questions

- **Not yet:** a cap on bin count. `bins b[] = {[0:$]}` on a 32-bit coverpoint
  is 2^32 bins and the LRM sets no limit; a cap plus a loud refusal is needed,
  and the number wants measuring. It interacts with the cross product (19.6
  `Bc = ∏Bj`).
- `detect_overlap` is nearly free (same sorted range table the matcher builds)
  but quadratic per bin pair if done naively on a large `[]` array.
- A coverage event that never reaches a settled point is not sampled:
  `clk = 1; clk = 0;` in one process with no suspension yields no Observed pass
  between the writes. The LRM's event semantics permit this and SVA has the same
  property, but 19.3's "sampled the instant the clocking event takes place"
  reads as though it should catch it. If it must, the mechanism is a
  subscription (`Activation::Always` with real `wait_events`, a wake per edge),
  not a change to the detector.
