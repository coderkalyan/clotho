# Process legalization

The maintainer's decisions for turning procedural always-blocks into the
hardware they imply (`src/legalize/`, library `clotho_legalize`, S6). They are
normative. Code that disagrees is a bug unless the decision here is changed
first. Priorities in order: be fast, be state of the art on coverage, provide a
mode that materialises the implicit mux structure. M1-M7 have landed; the SV
writer built on it is `docs/design/sv-writer.md`.

**Not yet** marks a decision the code does not follow today; delete the marker
when it does.

"Legalization" means diagnose and decompose, never rewrite (the opposite of
LLVM ISel's sense). Externally say *if-conversion* for the mux step and
*latch inference* for the hold question.

## Algorithm

- One recursive walk over the region tree with a guard stack produces, per
  written signal, an ordered list of guarded assignments. O(instructions) +
  O(assignments), each instruction visited once regardless of how many
  signals the process writes. The tree is already a tree (`cond` with regions,
  `switch` with arms plus default); no CFG→mux recovery.
- The unit is (process × written signal), not the process: a block that
  async-resets only some of its signals splits per signal (yosys splits it,
  Icarus refuses it).
- A guard is a conjunction of atoms (`CondTrue|CondFalse|Arm|Default`) held as
  a **persistent list in an arena**: push is O(1), snapshot is a `u32`,
  shared prefixes are shared, memory is O(branch edges). Guards are a path,
  never rebuilt symbolically.
- The mux tree *is* the list, folded right-to-left over the guards with a
  `base` slot for "no guard fired". Completeness is a property of the same
  list, mostly structural (`if` with `else`, `switch` with `default`, an
  unguarded entry at the head); only a defaultless `switch` needs coverage.
  `base` is: unreachable → combinational; previous value, level-sensitive →
  latch; previous value, edge-sensitive → flop enable; `full_case` → don't
  care.
- Hold is a per-path property (must-assign lattice: sequence unions, `cond`
  intersects, `switch` intersects arms with its default, a missing default
  contributes nothing), not a comparison of sibling arms. The walk descends
  into `Loop`, or a `forever` wrapper hides its `Delay` from the legality
  gate.
- Jumps: bare `break`/`continue` records nothing after it in that body;
  `if (p) break;` guards what follows with `!p`; both arms jumping records
  nothing after; anything subtler is `Finding::UnmodelledJump`, never an
  under-guarded store. (A jump formerly recorded an EMPTY guard — a live
  soundness bug that no measured design exercised.) sv2v's jump variable is
  not reproduced: the guard replaces it.
- Cost target: one extra walk, order ms, ~3 orders below yosys `proc` (hazard3:
  proc_mux is 98.7% of an 18.5 s `proc` because it re-walks the whole case
  tree per snippet and allocates a throwaway hash table per `replace`/
  `remove2`; Clotho indexes `Signal` as a `u32` and re-walks nothing). The
  comparison is analysis-to-analysis, not cells-to-facts; legalization
  emits no netlist. hazard3 legalization is 1.2-2.1 ms, picorv32 ~1.2 ms —
  budget measured in `tests/perf_legalize_test.cpp`. A per-signal
  recomputation of the sync residue regressed this twice; memoize on the
  clock, and always check against the real design, not a synthetic one.

## Storage inference and resets

- Storage is inferred from **conditions**, not syntactic position: yosys
  `proc_arst` only sees a reset that is the sole outermost switch and then
  hard-errors with a sensitivity-list message ("Multiple edge sensitive
  events"), rejecting six legal shapes (R04 nested under enable, R24 the same
  as `always_ff`, R13 `if (rst||rst2)`, R22 `rst && en`, R19, R25c) that
  Icarus and Verilator accept. Clotho takes the guard set as the
  drive-condition representation, so these classify for free.
- The rule is **pin and fold**: (1) the clock is the trigger appearing in no
  guard (zero or more than one is the ambiguous-clock rejection; position-free
  — a reset read as data in the else arm still classifies); (2) for each
  non-clock trigger pin it asserted and constant-fold the predicate cone with
  the three-valued `ir::Eval` (absorption `x&0`, `x|1` is load-bearing, not
  an optimisation — R13 cannot fold without it); (3) classify the residue: one
  constant on every path = async reset; one non-constant = async load
  (diagnose, never invent a cell); two or more constants while covering =
  conditional reset value; otherwise not a reset and the residue is the
  explanation; (4) the all-deasserted residue is the next-state cone, from
  which sync reset and enable fall out of the same folding. No SAT: coverage
  is structural, carried by the tree.
- The async entry is a **priority-ordered (condition, value) list**, not a
  (trigger, value) pair: `if (srst) q<=AA; else if (arst) q<=0;` fires the
  block on `arst` and loads `srst ? AA : 00` asynchronously, so the condition
  involves a non-trigger. Entries are grouped per trigger (`AsyncGroup`) so a
  design with two async resets says which edge carries which values;
  `Entry::value` is an `ir::Index` (a cone) so one shape covers reset,
  conditional reset and load. Realizability (`$adff` vs `$dffsr` vs nothing)
  is the target tool's problem.
- Trigger classification copies CIRCT's (past, present) bit-pair truth table
  over the clock/reset polarity assignments, but **not** its caps
  (`triggers.size() > 2`, `valueTable.size() > 3`), so two-reset and
  set+reset shapes classify.
- `@(posedge (g & e))` needs nothing: the frontend already materialises the
  expression into a hidden signal and a level-sensitive helper process. For
  an expression used as a *reset*, the guard recomputes from the leaves and
  never mentions the trigger, so pinning folds nothing. Decision: ship
  "reject, naming the fix (hoist to a named net)" (b); structural cone
  equivalence (a) only on demand; no general implication (the road that gave
  yosys `BitPatternPool` two open OOM bugs). **Not yet:** the hoist-naming
  rejection and the gated-clock finding (a trigger driven by a Comb process)
  do not exist in `Finding`; synthetic names like `__event0` must never
  reach a diagnostic.
- Rejections state the guard that defeated a match, not the sensitivity list
  (R22: "reset condition `rst && en` is not implied by the `posedge rst`
  trigger: with `en` low the block still fires and assigns `a`"). R22
  therefore *classifies* as `AsyncLoad` with a `Finding::AsyncLoad` naming
  the signal, rather than being rejected as originally planned. Unsynthesizable
  as written: no clock, more than one clock, both edges of one clock, mixed
  edge and level.
- **Not yet:** polarity-mismatch (`negedge rst_n` with `if (rst_n)`) as a
  likely-typo finding, async set+reset as a portability finding, and the
  attribute escape hatch for inference overrides (shared with the SV writer's
  attribute plumbing) — none appear in `Legalize.h`.
- Known limits, both conservative: `is_constant` sees through width/domain
  conversions and `Concat` but does not fold arithmetic (`8'h0F+1` as a reset
  value reads as async load); a reset routed through a function call still
  degrades to a rejection (`ir::Eval` stops at signal loads).

## Coverage and pragmas

- Fullness of a defaultless `switch` is **counting**: a `Switch` only ever
  carries fully-defined, deduplicated keys (`find_switch_run` rejects
  `hasUnknown()`; casez/casex/unknown keys take the cond-chain path), so fullness
  is `distinct keys == 2^sel_width`: O(arms), exact at any width. This
  replaced an enumerate-to-16-bits plan; neither yosys's wildcard-density
  explosion nor enumeration's width ceiling applies. `sel_width` is the
  selector VALUE width (not the `2W` four-state key encoding); width 0 means
  the frontend declined to state one (one-hot lowering) and coverage declines
  rather than guesses.
- `Finding::FullCaseXSelector`: a fully enumerated case over a four-state
  selector is complete for synthesis but not for simulation (`case` is `===`,
  an x/z selector matches no arm). Legalization takes the synthesis reading and
  names the divergence (fires 6× on picorv32, 2× on hazard3).
- `full_case` (and `unique`/`priority`) is `Options::honour_full_case`,
  **off by default**: the LRM says an uncovered selector holds, so the LRM
  reading is Clotho's default whatever the source claims. On, `base` becomes
  don't-care and the latch disappears. It only works because `base` is a slot
  of the analysis, not baked in at lowering (yosys must do it in its
  frontend). `Finding::FullCasePragmaUnsound` fires only when the pragma was
  what removed the hold (arms don't cover, default assigns nothing).
  `unique`/`priority`/`unique0` map onto the two bits as yosys and sv2v do;
  the `unique` violation report lands in the DEFAULT region, so a declared-
  full default is excluded from the intersection as *unreachable*.
  `Inst::Tag::CaseViol` is synthesizable (the language's own sim assertion,
  its synthesis meaning is the pragma pair already honoured).
- `parallel_case` is `Options::honour_parallel_case`: carried to guard atoms
  for one-hot consumers; a restatement for `switch` (disjoint by dedup),
  informative only on the cond-chain path where casez patterns overlap.
- **Not yet:** ROM inference from a case tree (yosys `proc_rom`: no nested
  switch, same signal set, all-constant fully-defined RHS, total or default,
  ≥8 values and density ≤4) is the single biggest QoR item and is not
  implemented; a naive legalizer builds an S-deep mux chain.

## Legality gate

- An exhaustive `switch` over `Inst::Tag`, fail-closed under `-Werror=switch`:
  `synthesizable` is a field of the existing `TagInfo` table beside purity and
  thunk-blocking, so a new opcode is classified once for all three. Silently
  treating an unclassified tag as synthesizable is the worst available
  failure (211 tags, ~136 simulation-only).
- Three tiers, never silent: **reject loudly** (multiple clocks, both edges,
  mixed edge/level, non-unrollable loop bound, suspension outside a clock
  wait, `Fork`, un-inlinable `TaskCall`, I/O/strings/containers/randomization/
  reals/VCD); **decline and say so** (selector wider than the counting
  ability, non-constant case label, `case … inside` coverage — never a guess);
  **diagnose and continue** (latch outside `always_latch`, partial reset,
  non-constant reset value, incomplete `case` under `full_case`).
- Types with no hardware form (`ir::layout()` width 0: string, queue,
  dynamic/associative array, unpacked struct; class handle) make any process
  touching such a signal `UnsynthesizableOp` (`unsynthesizable_type`), the
  writer does not declare it and drops a port of such a type with a comment.
  An unpacked array IS representable and keeps its declared dimensions.
  Yosys's classic frontend rejects `while`, `foreach`, `break`/`continue`,
  `case … inside`, unpacked struct targets (and SIGSEGVs on a recursive
  function); Clotho's coverage floor is slang's.
- Always-block `always_comb` with an inferred latch is a hard error in yosys
  and a warning here; the fill-in mode must still render the latch it *would*
  infer even where policy forbids it.

## Fill-in mode (Materialize)

- No surveyed tool emits SV with the implicit parts written in (sv2v leaves
  `always @*` untouched; CIRCT/yosys materialise into a netlist IR). The
  guarded list plus an explicit `base` slot already is the explicit form and
  never forms a loop, so this is a **renderer over the analysis**, no IR change.
- Rendering is asymmetric: an edge-triggered missing arm renders as
  `else q <= q` (a clock enable); a level-sensitive latch's hold is described
  (`// q holds: latch`) and never spelled, since `q = q` is a combinational
  loop. Spelling an unreachable base as `q <= 'x` was rejected: the unguarded
  store survives every pinned residue and ordinary flops classify as async
  loads. Flattening to one guarded `if` per store was also rejected — it
  destroys exhaustiveness; the guard arena is a prefix tree, so the renderer
  rebuilds the nesting exactly.
- **Not yet:** `Materialize.h`'s header comment says a Comb base renders as
  `'x` and a hold renders by omission, contradicting the behaviour above
  (`Materialize.cpp:534`, `:716`); the header is stale, not the decision.
- Acceptance is the round trip: render, re-lower, re-legalize, require an
  identical classification; plus the 28-case reset corpus
  (`tests/legalize/reset/`) as classification tests, differential against yosys
  where yosys agrees (divergences stated per case), a per-signal totality
  assertion, and the hazard3 budget in CI.

## Library shape

- `clotho_legalize` is a peer of `clotho_ir`, not a layer in `ir_core`: the
  simulator never links it. Invariant: zero LLVM and zero slang symbols.
  **Not yet:** the original plan enforces this with `nm` in CI; no such
  check was found in `CMakeLists.txt` or `.github`.
- `ir::Eval` (three-valued partial evaluator, multi-pin form — the sync body
  needs every async trigger deasserted at once) lives in `ir_core` because it
  has three consumers: pin-and-fold, `Builder` folding, coverage.
- API: `run(const ir::Module&, const DesignFacts* /*nullable: may_x
  findings skipped, not guessed*/, Options)` → `Result{processes, guards,
  notes}`. Layout is `Legalize.{h,cpp}` plus `Materialize.{h,cpp}` and
  `SynthConfig.h`; the planned `Guard.h`/`Storage`/`Coverage`/`Findings`
  split was not made (`Legalize.cpp` holds the walk, classification and
  coverage).
- Three rules: **never decides severity** (`Note` = `Finding` enum plus
  structured operands — signal, span, the defeating guard — and the frontend
  maps it to `Diagnostic`); **never renders** (a `describe(const Note&)`
  convenience at most); **never mutates** (input is `const ir::Module&`; the
  no-rewriting invariant as a signature). `enable` is `¬hold`; building the
  disjunction of entry conditions would create IR, so the caller forms it.
- Explicitly out: cells/netlists, technology mapping, timing, severity policy,
  mux minimisation.

## Not established

- CIRCT's condition-based matcher handling nested reset is reasoned from
  `Deseq.cpp`, not observed; sv2v's `Jump.hs` read, not run; IEEE 1364.1-2002
  (the withdrawn synthesis-subset standard) not obtained; no ASIC-side
  `initial` handling verified (FPGA side only).
