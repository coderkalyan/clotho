# Functional coverage — `covergroup` (LRM 19)

Target: LRM Clause 19 — `covergroup` as a type, instances via `new`, coverage
events, `coverpoint`, value and transition bins, `wildcard`,
`ignore_bins`/`illegal_bins`, `cross` with the `binsof` select algebra,
`option`/`type_option`, the six predefined methods, the 19.11 coverage
arithmetic and the 19.9 system tasks. The decisions here are normative;
**Not yet** marks one the code does not follow today.

This document owns the covergroup type representation, the bin model, the
sampling trigger and its region, the coverage arithmetic and the report. It
consumes `classes.md` (handle plane, GC), `mailbox-and-semaphore.md` (built-in
methods intercepted at the call), `concurrent-assertions.md` (regions, Observed
processes) and `cli.md` (option conventions), and changes none of them.

## Status

- P0 and P1 landed: a covergroup is a type you can instantiate, sample
  procedurally or from a clocking event, and query; value bins (explicit sets,
  ranges, `$`, `[]`, `[N]`, `default`), automatic bins, `ignore_bins` and
  `illegal_bins` work; the 19.11 arithmetic is exact, including the
  zero-denominator table and type-level aggregation; `--coverage <file>`
  writes a deterministic text report.
- Everything else in Clause 19 is refused loudly and by name, with the clause
  cited (below): cross coverage, transition and `wildcard` bins, covergroup
  formals and non-constant bin bounds, `with function sample`, `iff` guards at
  any level, real coverpoints, tolerance ranges, `covergroup extends`, a
  coverage event on a class-embedded covergroup, `@@` block events, set-expression
  bins, `merge_instances`, `strobe`, and the coverage database.
- Out of scope: code coverage (line, toggle, branch, FSM): LRM 19.2 names it
  as the other kind, and conflating them (as Verilator's `--coverage` does) is
  wrong. `cover property`/`cover sequence` and immediate `cover` are counted
  separately (see Cover statements).
- Clause 19 is four separable algorithms: bin algebra, transition automaton
  (a per-bin NFA with pending state; shares shape with libsva, not code), cross
  select algebra (`with` filters are combinatorial, which LRM 19.6.1.4 itself
  steers users away from) and accounting (19.11, needing a type-wide state
  tier). The type, handle, methods, trigger and options are plumbing.

## What slang gives and refuses

- slang elaborates the whole Clause 19 structure and evaluates none of its
  semantics: types, symbols, the `BinsSelectExpr` tree, the six methods as
  body-less `MethodFlags::BuiltIn` subroutines (`get_coverage` `Static`),
  `option` (`Automatic`) and `type_option` (`Static`) structs, and
  `NewCovergroupExpression`. Its default value is `NullConstant`: a covergroup
  value is a nullable handle. Bin evaluation, matching, options and
  arithmetic are ours.
- Sharp edges: nothing is constant-folded (bin bounds, `[N]`, `iff`,
  repetition counts and option right-hand sides are live expressions that may
  read formals, so the bin set is nominally per-instance); a class-embedded
  `CovergroupType` is anonymous (`name == ""`), so mangling keyed on the type
  name collides; `membersOfType<T>()` does not unwrap `TransparentMemberSymbol`
  (a derived covergroup would silently look empty; the refusal must be
  deliberate); `ValueRangeExpression::type` is `void` and `$` stays an
  unbounded literal (map it to the type's extremes); `bins b`/`b[]`/`b[N]`
  differ by `(isArray, getNumberOfBinsExpr() != nullptr)`; a coverpoint `with`
  binds one iterator `item`, a cross filter one per target; `CoverCrossSymbol`
  has no accessor to its body and `targets` may hold duplicates.
- Prerequisites already paid: `patches/slang-class-forward-ref.patch` (LRM
  8.6/8.11/19.4-19.5: class methods, constraints and covergroup expressions
  are exempt from declare-before-use) and the explicit covergroup case in
  `lower_type`. `lower_class_type` interns a class before laying out its
  properties, so a covergroup path that can fail mid-layout owes `InternGuard`
  discipline, and a body whose field layout is unsupported is never eligible for
  the `stub_unsupported_bodies_` degrade.

## Where the sample happens

- LRM 19.3: "a coverage point is sampled the instant the clocking event takes
  place, as if the process triggering the event were to call the built-in
  `sample()` method"; multiple events in a time step mean multiple samples. So
  values are read live, not from a Preponed snapshot (`sampled_shadow_of` is
  not reused; `type_option.strobe`, whose purpose is to move sampling to
  Postponed and filter events per slot, confirms the default does neither),
  and the trigger is not idempotent per slot, the opposite of a clocking
  block's sticky `fired` latch: a double step is a double count. The `iff` guard
  reads live too, for consistency with the expression it guards (a decision;
  LRM 19.5 is quieter than 16.15 is for `disable iff`, and Clotho's precedents
  split).
- The edge detector compares the clock **live**, latched **per Observed pass**,
  so two settled points in one time step that each carry an edge give two
  samples. The SVA monitor's detector instead works from Preponed-sampled
  values (at most one edge per time step), so the eight-line detector is
  copied, not shared, and the reason belongs in a comment at the new site.
- **A clocked covergroup samples from an `Activation::Observed` process**: the
  only activation that runs once per settled point, after NBA has committed,
  with no subscription (its `wait_events` are documentation). `Preponed` is
  wrong (before the step; silent stores), `ReNba` too late and must be
  idempotent, Postponed is not an activation but a hard-coded straight line.
- **One Observed process per covergroup type, not per instance**, walking that
  type's instance registry: every Observed process is resumed at every settled
  point of every time step whether or not the clock moved (a subscription wake
  is 65 instructions, sched-cost.md), so 200 instances of 8 types pay 8
  resumes, not 200.
- An Observed body may not suspend or fork (`reject_resume_once`), so an
  `option.*` setter or user `sample()` override reaching timing control must
  refuse. Observed stores are ordinary design writes and the drain re-settles
  after Observed, so bin counters must be state nothing waits on (monitor
  state does the same); `get_coverage()` reads through a call, not a
  subscription.
- A coverage event that never reaches a settled point is not sampled:
  `clk = 1; clk = 0;` in one process with no suspension produces no Observed
  pass between the writes. The LRM's event semantics permit it and SVA behaves
  alike. If 19.3 ever has to catch it, the mechanism is a subscription
  (`Activation::Always` with real `wait_events`), not a change to the detector,
  at the cost of a wake per edge instead of a walk per settled point.
- Procedural `sample()` is an ordinary method call from the caller's region,
  updating counters immediately against live values (what UVM uses). No
  cross-region hand-off exists or is needed.

## The type, the instance, the bin table

- **The type is a plain 64-bit handle, not a synthetic `Kind::Class`**
  (`lower_type` returns `make_int_type(64, false, false)`, the chandle shape; a
  variable holds the address of an `rt_cover_inst` the coverage runtime owns).
  A class shape would buy nominal identity, GC tracing and the LRM 8.4
  null-handle fatal, and a covergroup wants none: it must not be collected
  (19.11.3 aggregates over dropped instances), it has no `$cast`, inheritance
  or dispatch (the descriptor, vtable and mandatory `class_desc_global`
  registration would be dead weight), and it avoids widening seven Lowerer maps
  and `ClassIds` keyed on `const ClassType*`. **Not yet:** a null covergroup
  handle gets no automatic LRM 8.4 fatal; the runtime asserts and `sample()` on
  null is undefined rather than diagnosed.
- **An instance is one runtime call**: `cg c = new;` lowers to a `CoverQuery`
  with `CoverOp::New` (`lower_new_covergroup`), becoming `rt_cover_new(type_idx,
  ctx, path, text, text_len)`; there is no synthesized constructor. The name
  prefix arrives as `path` (the constructing instance's `InstPath`, a borrowed
  string, null outside every instance) and `text` (what follows, `".g[0]."`,
  carried on the op); neither is a field of the type, which is what lets
  instances of a module share one unit (modular-compilation.md). `ctx` is
  stored so the generated sample body reads it back with `CoverOp::Ctx`: LRM
  19.4 requires an embedded covergroup to be constructed in its class's `new`,
  so it covers the object that BUILT it whichever object calls `sample()`.
- Covergroup formals are refused (`covergroup arguments are not supported`);
  carrying a `ref` formal's storage in the instance and refusing a
  non-static actual remains the right shape (P2), after which `input` formals
  parameterize bounds.
- **Bins are static frontend-evaluated model data; the matcher is in the
  runtime.** Per coverpoint at lowering (`cover_point_model`,
  `cover_expand_bin`, `cover_auto_bins`): fold each bin payload into closed
  ranges over the coverpoint's effective type (`$` to the type's extreme; every
  bound truncated to the coverpoint width, 19.5.7; a reversed range
  contributes nothing); distribute (`b` one bin; `b[]` one per value named
  `b[value]`; `b[N]` N bins `b[0]..b[N-1]` of `B = max(1, floor(total/N))`
  values with the remainder in the last, 19.5.1); with only ignore/illegal bins
  synthesize automatic bins (19.5.3: an enum's cardinality named `auto[red]`,
  else `min(2^M, auto_bin_max)` named `auto[v]` or `auto[low:high]`); record
  `auto_total` = `MIN(auto_bin_max, 2^M)` separately, since 19.11.1 makes that
  the denominator of an automatic coverpoint. Names are rendered here once
  because 19.11.3 merges bins across instances by name. The model is emitted as
  read-only LLVM constants (`cover_config_global`) mirroring
  `src/runtime/Coverage.h`, struct sizes cross-checked at `rt_cover_init`;
  `rt_cover_init` deep-copies it into runtime-owned storage since the JIT's
  data dies with it. A non-constant bin bound is refused (it would need the
  per-instance table that lifting formals needs); bin counts are capped at
  `kCoverMaxBins` (65536) with a loud refusal.
- At sample time the generated body (`build_cover_sample`) evaluates the
  coverpoint expression, widens it to a word, computes an unknown-bit mask and
  calls `rt_cover_hit`, which per 19.5: returns on a nonzero mask (x/z matches
  nothing); scans illegal and ignore bins FIRST (19.5.6 gives illegal
  precedence; an illegal hit is a located run-time fatal naming covergroup,
  coverpoint, bin and value); increments EVERY normal bin holding the value
  (19.5.1: a value may be in several bins, so it is a linear scan, not a sorted
  search); falls back to `default` when none matched.

## The type-wide tier

- LRM 19.11.3 requires coverage aggregated across every instance of a type,
  surviving instance death, reachable through `cg::get_coverage()` and
  `type_option.*`. Static class properties, `ClassIds` and `rt_gc_roots` do not
  provide a design-wide enumerable set of live instances, so **a runtime
  coverage registry** (`src/runtime/Coverage.h/.cpp`) holds the published model
  and, per type, a singly-linked list of `rt_cover_inst` in creation order
  (type index, captured `ctx`, instance name, `started` flag, one flat counter
  array over every bin). It is what the Observed process walks, what
  `get_coverage()` aggregates and what the report iterates. This is a
  deliberate departure: every other per-construct state is design state; type
  coverage must be shared across instance scopes and across Lowerers that
  intern a type twice.
- Instances are immortal within a run (rooted from the registry; required by
  19.11.3, not a leak), released at `sim_teardown` (`rt_cover_shutdown`) so a
  second design in one process (`clotho_test` runs thousands) inherits nothing.
  A design with no covergroup pays nothing: `mod_.cover_types.empty()` gates
  the model, config global and `rt_cover_init`.
- The 19.11 arithmetic lives in the runtime beside the counters: a coverpoint
  ratio counts bins at or above `at_least`, skipping ignore, illegal, default
  and value-less bins (19.11.1) with `auto_total` as the automatic
  denominator; a group is the weighted average of its coverpoints (19.11); a
  type the weighted average over instances (19.11.3); the zero-denominator
  table (19.11 a-d, 19.11.1 a-d, 19.11.2 a-d: weight nonzero returns 0.0,
  weight ZERO returns 100.0) is implemented once and reused at all three levels
  so they cannot drift. A non-contributing item is absent from both the
  numerator and the weight sum, not scored zero. `type_option.merge_instances`
  is refused, so 19.11.3's union-by-bin-name form is not implemented.

## Methods and options

- `cg.sample()` is not a system call: slang models all six methods as real
  body-less `SubroutineSymbol`s reaching `lower_user_call`. One predicate beside
  `is_process_method`/`is_sync_method` discriminates on the owner's
  `SymbolKind` (`CovergroupBody`, `Coverpoint`, `CoverCross`), not a name match:
  `sample()` calls the per-type sample function; `start()`/`stop()` store the
  `$started` field gating every increment; `set_inst_name` stores
  `option.name`; `get_inst_coverage` calls the per-type instance accounting;
  `get_coverage` (`Static`) calls the accounting that walks the registry.
- `option.*` is per instance (body fields written by the constructor);
  `type_option.*` per type (runtime type record, written once from constants).
  Honoured: `weight`, `goal`, `at_least`, `auto_bin_max`, `per_instance`,
  `name`, `comment` and `type_option.weight/goal/comment`; `get_inst_coverage`
  is validated and dropped. **Not yet:** `detect_overlap` is accepted and
  stored but its warning is not emitted, and `cross_num_print_missing` waits
  on cross. `strobe`, `distribute_first`, `real_interval` and
  `merge_instances` are refusals until their phases.

## The report

- LRM 19.9 names a coverage database without specifying its format (the
  nearest standard, Accellera UCIS, is a project of its own), so **Clotho writes
  a deterministic plain-text report and refuses the database tasks**
  (`$set_coverage_db_name`, `$load_coverage_db`, `$coverage_merge`,
  `$coverage_save`, `$coverage_control`, `$coverage_get`,
  `$coverage_get_max`).
- Written from `rt_cover_report()`, called by `rt_sim_run` after the `final`
  blocks, so it fires on natural drain and `$finish`; one call site, not a
  `Final` process per type, and it cannot observe a design a `final` block is
  still changing. `$finish` mid-instant leaves staged NBAs uncommitted, so it
  reflects the last committed state. Ordered by (type index, instance creation
  order), never hash or pointer order, so runs diff cleanly. A path that cannot
  be opened prints one diagnostic and writes nothing (as `rt_vcd_begin`).
- Per-instance lines appear only for `option.per_instance == 1` (LRM 19.7
  Table 19-1: true "shall be saved ... and included in the coverage report";
  false, not required); with the default 0 the report lists the type line
  alone (coverage, bins, instance count) and no bin hit counts, though
  `get_inst_coverage()` still answers. Per-instance content: the name
  (`<scope><type>`, or what `set_inst_name` replaced), percentage, per
  coverpoint percentage and covered/total, one line per bin with its LRM name
  and hit count (including never-hit bins, the point of a report), ignore,
  illegal, default and empty bins marked as excluded; then the type rollup and
  design total. Bin names follow 19.5.1/19.5.3 exactly (`b`, `b[value]`,
  `b[0]..b[N-1]`, `auto[value]`, `auto[low:high]`, `auto[red]`).
- CLI: `--coverage <file>`, scoped `[build|run]` (cli.md carves it out of the
  `--stat` rule: coverage is a design result, `--stat` is compiler diagnosis).
  The path is baked into the emitted model like `--gc-stats`, so a build and the
  run of what it built need the same file. Sampling and `get_coverage()` are
  never gated on the flag: a reporting option must not change design-visible
  semantics.

### Cover statements

- `cover (expr)`, `cover #0`/`cover final`, `cover property` and `cover
  sequence` are counted per site and per instance and listed in the same file
  after the covergroups under `cover statements`: one line per site in Final
  process order (declaration order within an instance, instances in design
  order), naming kind, hierarchical name (`%m`, assertion label included),
  `file:line` and counts.
- Immediate: `hits`, bumped in the true branch, held in a hidden 64-bit signal
  of the instance (so shared bodies count their own; no `cover` means none).
  Deferred (`#0`, `final`): `hits`, counted when the report matures
  (`rt_defer_report`'s queue, LRM 16.4.2), so a transient true a later
  activation supersedes is not a hit. `cover property`/`sequence`: `attempts`
  and `matches` (a match is what the monitor tallied: one per attempt for
  `property`, one per match for `sequence`, docs/LRM_NOTES.md 23; an attempt is
  a clocking edge on which the property was not disabled by `disable iff` or
  `$assertkill` or turned off by `$assertoff`). Each site files its counts at
  end of run with a Final process executing an `ir::Severity::Cover` report;
  the runtime keeps the record instead of printing (`cover_file`), and the model
  is published only when `--coverage` is given.

## Refusals

Each fails loudly by name, cites the clause, and lifts in the phase noted:

- P2: `cross` and the `binsof` algebra; covergroup formals and non-constant
  bin bounds; `iff` at group, coverpoint, bin and coverage-event level;
  `with function sample(args)`; `wildcard` bins.
- P3: transition bins and `default sequence`.
- P4: `type_option.merge_instances`.
- P5, each self-contained: real-typed coverpoints and `real_interval` (a second
  bin algebra over floats, with tolerances); `covergroup extends` (19.4.1:
  `TransparentMemberSymbol` unwrapping, override-by-name, base coverpoints that
  stop contributing while a base cross still does, derived and base separate
  for `get_coverage()`); `type_option.strobe` (Postponed sampling; Clotho has
  no Postponed activation but `rt_strobe_pend`/`rt_strobe_pop` is the right
  mechanism, as the LRM itself invokes `$strobe`); `distribute_first`;
  set-expression bins (19.5.1.2, 19.6.1.4; type plumbing, not evaluation);
  `@@(begin blk)`/`@@(end blk)` (19.3: no block entry/exit notification exists
  and `collect_wait_events_impl` has no `BlockEventList` case); a coverage event
  on a class-embedded covergroup (the event belongs to an object that does not
  exist at elaboration, so it needs a per-object subscription); the coverage
  database (cross-run merge implies a format with a compatibility contract:
  interchange, not simulation).
- Permanent: a `ref` actual whose storage does not outlive the instance (19.3
  gives `ref` tracking and no lifetime rule; the alternative is a silent
  use-after-free).
- **Not yet:** `cover property` reports hits but no ratio (no attempt
  denominator), and `ir::AssertionMonitor::label` is declared "for a report"
  and never assigned (blocked on slang modelling a statement label as the
  enclosing block symbol's name).

## Phases

- P0 and P1 are landed (see Status). Later phases lift the refusals above: P2
  guards, formals and cross (implicit coverpoints, auto cross bins, `binsof`,
  `intersect`, `with (expr) [matches N]`, `cross_retain_auto_bins`); P3
  transitions (`[* r]`, `[-> r]`, `[= r]`, per-bin pending state, at-most-once
  per sample, overlapping matches); P4 accounting completeness
  (`merge_instances`, `max(at_least)`, the `detect_overlap` warning); P5 the
  corners.

## Verification

- Neither usual oracle serves coverage numbers: Icarus does not parse
  covergroups; Verilator pools bins across the group (`2/5 = 40%` where LRM
  19.11 gives `(1/4 + 1/1)/2 = 62.5%`), misnames bins (`hi[0..2]` for
  `bins hi[] = {[3:5]}` where 19.5.1 requires `hi[3..5]`; `auto_0` where 19.5.3
  requires `auto[0:1]`) and returns 0.0 from `cg::get_coverage()`. It is
  usable for per-bin hit counts only. Percentages, names and type coverage are
  hand-derived from the clause text, stated in a comment beside each test; where
  Verilator and the LRM disagree the LRM wins and the divergence is recorded.
- The LRM's worked examples are the spine (19.5.1 `fixed[4]`, 19.5.2's
  18-sample trace, 19.6.1, 19.6.1.1, 19.8, 19.11.1, 19.11.3's `66.6667%`).
  Pinned: `get_inst_coverage`'s covered/total agree with the report's per-bin
  table, the group percentage equals the weighted average the report prints,
  and the 62.5%-not-40% case is a negative assertion. Bin names are pinned
  through the report, their only observable.
- An enum's auto bins are read off the coverage expression with conversions
  peeled (slang binds it against the integral base type); a real coverpoint is
  refused by slang first, since 19.5's floating coverpoints are gated on IEEE
  1800-2023.

## LRM decisions recorded

- Illegal bins fatal immediately at the sampling hit (19.5.6). The coverage
  database is refused rather than invented (19.9 specifies no format). Empty
  bins are retained as names and excluded from arithmetic (19.11.1), because
  19.11.3 matches bins across instances by name.
- `option.detect_overlap` warns only between `bins` bins (docs/LRM_NOTES.md 61;
  **Not yet** emitted); `start()`/`stop()` on a coverpoint are independent of
  the covergroup's (62); `option.get_inst_coverage` has no effect without
  `merge_instances` (Table 19-1) and is validated and dropped.

## Open questions

- Bin-count explosion: `bins b[] = {[0:$]}` on a 32-bit coverpoint is 2^32
  bins and the LRM sets no limit. The `kCoverMaxBins` cap exists; whether 65536
  is the right number wants measuring, and it interacts with the cross product
  in P2 (19.6's `Bc = ∏Bj`).
- `detect_overlap` needs the sorted range table the matcher would build, but is
  per-bin-pair and quadratic if done naively on a large `[]` array.
