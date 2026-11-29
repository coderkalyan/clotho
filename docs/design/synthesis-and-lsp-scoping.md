# Subsuming synthesis and language-server capability

Decisions for extending Clotho from a SystemVerilog simulator to one frontend and
IR serving three consumers: simulation, target-independent synthesis (normalize SV,
optimize, verify, emit for downstream tools; no timing, no tech mapping), and a
language server informed by both engines. Normative for the invariant and the
placement rules; the stage list says what is built. "Synthesis" elsewhere in the repo
means Clotho synthesizing IR (a temp net, a `$strobe` task), never logic synthesis.

**Not yet** marks a decision the code does not follow today; delete the marker when
it does.

## Invariant

- **No IR rewriting.** Two lowering passes, AST→IR and IR→backend; everything else is
  a read-only analysis producing side tables, a build-time peephole in `Builder`, or an
  emit-time decision. If rewriting is ever genuinely needed it is an ephemeral
  purpose-built IR (an AIG) built, consumed and discarded, never a second persistent IR.
- One IR, not a netlist IR: a second persistent IR doubles frontend maintenance, breaks
  cache sharing and destroys the pre/post co-simulation win.
- Control flow is fully structured with lexically binding terminators, so if/case
  structure is never recovered from a CFG; non-lexical `disable` forms stay rejected.
- A writer may only re-encode, never re-decide: semantic choices belong in the shared
  emission model, keeping writers small and debt linear in writers.

## Where work may happen

- **Build time, in `Builder`:** bottom-up construction plus hash-consing means an operand
  is canonical before its user is emitted, so local rewrites are already at fixpoint
  (constant folding, identity laws, strength reduction, CSE/GVN, `Select`/`Cond`
  collapse, conversion elision, load-after-store forwarding in a straight-line region).
  CSE of anything reading state keys on a **memory generation counter** bumped by a
  `Store`, effectful `Call` or suspension, over pure computations only
  (`is_speculation_safe` means "safe to evaluate eagerly", stronger than "pure"); guard
  with a `--no-fold` differential from day one. Fold rules live in a
  `Builder`-independent helper so the emitter can apply them locally. **Not yet:** none
  of this exists.
- **A read-only analysis producing a side table:** iteration to fixpoint happens in the
  analysis lattice, never the IR. DCE is one reverse scan over the SoA arrays; global
  constant nets and unreachable-region elision follow; also may_z, may_x, undriven,
  purity, read sets, sensitivity verification, register/latch/cone classification, clock
  domains, dedup keys.
- **Emit time, in the backend:** combine and expand freely, never write back (loop
  unrolling, cone fusion as in `comb-fusion.md`, register-inference materialization,
  mux-tree emission).
- Cut (target-dependent or timing-driven, the downstream tool's job): Boolean
  optimization (AIG/ABC-class), retiming, resource sharing, FSM state *minimization*,
  bit-blasting. Degraded: cross-process algebraic folding, and folds exposed only by
  emit-time decisions.

## One consolidated analysis (S1)

- `src/ir/Analysis.{h,cpp}` (in `clotho_ir_core`): `analyze(const Module&) →
  DesignFacts`, one traversal absorbing the former `ZElision` walks and backend-private
  analyses. `tag_info()` is one exhaustive switch with no `default:` arm, the single
  place a new opcode is classified. It holds the comb-fusion purity **whitelist** (fails
  closed: a new opcode is unfusable) and the thunk-elision **blacklist** (fails open);
  keep the polarities apart.
- Facts needing no iteration settle in the first sweep; monotone lattice bits (`may_x`,
  `may_z`, const-net) iterate to fixpoint. `may_x` is coarse and sound.
- No IR verifier beyond typing is needed for this: the exhaustive switch is a
  compile-time verifier and nothing rewrites.
- `Ir::operands()` returns only span-expressible operands; `Ir::for_each_operand` is the
  total visitor every def-use/liveness/DCE walk must use (`extra_operand_tail()` classifies
  the six tags whose operands can't ride one span).
- Consolidation changed compile time by nothing measurable: the win is maintenance and
  reuse. **Not yet:** the `observable` backward closure, liveness/DCE, const-nets and the
  backend-owned index-space analyses (`nba_classify_ir`, subscription order, fusion
  grouping, dedup hashing) are not in `DesignFacts`.

## Diagnostics and the headless path (S0, S4)

- `clotho_ir_core` is split from the code generator so source → `ir::Module` +
  diagnostics links without LLVM (build-enforced). `SourceContext` owns the
  SourceManager/Driver/Compilation (member order fixes destruction order); `ir::SourceSpan`
  is on `Process` and `Function`, while instructions keep one 8-byte `SourceLoc` (the
  column is too hot to double). `SourceLoc` values go stale on a cache hit, so runtime
  diagnostics that render locations must remap them.
- `Diagnostic`/`Severity`/`DiagnosticOrigin` replace the flat string, preserving slang's
  rendering per item.
- Recovery is at **behavioural-member granularity** (`Lowerer::recover`: continuous
  assign, procedural block, variable/net initializer, gate). Structural members
  (instance, generate block, instance array) are excluded: recovering mid-recursion
  misattributes every later member, which is silently wrong analysis; they still abort.
  `Builder::mark()`/`rollback()` protect the shared pre-init builder (`finish()` would
  otherwise absorb an abandoned region into the body). A poisoned module is returned with
  `ok` false, the only gate before codegen; a design containing poison can be analyzed
  but not simulated or synthesized, and `build --emit=ir` runs before the gate.
- `clotho lint` is the headless backend (elaborate, lower, analyse, report, no codegen);
  `clotho build` runs the same pipeline first.
- Severity policy is **semantics, not activity**: `lint --policy=synth` asks whether a
  synthesiser would object. A floor no policy may move (`MixedVarAssigns`,
  `MultipleContAssigns`, `Redefinition*`, `MemberImplNotFound`: Clotho's model can't
  represent the alternative; `AlwaysWithoutTimingControl`: Clotho's reading of 9.2.2.1)
  stays textually separate in `apply_severity_policy`. `Sim` is landed with one entry
  (inferred latch / comb as warnings). **Not yet:** `Synth` (those as errors, plus
  X-dependence), which waits for a consumer.
- `CheckUnused`/`CheckShadow` are on for every command as warnings. Unused-*parameter* is
  silenced (hazard3: 718 of 722 unused findings were parameters; 767 warnings became 49),
  re-enabled by `-Wunused-parameter`: a check with 0.4% true positives trains users to
  ignore it.
- `check_case_pragmas` tests `(* full_case *)`/`(* parallel_case *)` against item coverage
  expanded over the selector's value space (capped at 16 bits; casez frees `z`/`?`, casex
  `x` too, plain `case` neither), judged by the **synthesis** fullness rule
  (`x-semantics.md`): `case (s) 2'bxx: ...` with `full_case` reports all four values
  uncovered. It reports only what it proves (non-constant label, wide selector or
  `case ... inside` give silence), as `DiagnosticOrigin::Analysis` at `Warning`.
- **Not yet:** total attribute pass-through with verbatim re-emission, a hard prerequisite
  for S7 (dropping `(* dont_touch *)` or `(* ram_style *)` silently changes downstream
  behaviour). It needs four key spaces: signal, process, instruction (statement pragmas)
  and `InstanceScope` (instance attributes flattening would strand); S3's
  `(* clotho_x_off *)` scoping depends on the same capture.

## Legalization, storage inference and the frontend (S6)

- "Legalization" means diagnose, not rewrite. Per process: reject or flag
  non-synthesizable opcodes, mid-body suspension outside a recognized clock wait,
  `TaskCall`, `Fork`, mixed blocking/nonblocking writes to one signal, more than one clock
  per block, mixed edge and level sensitivity, read set ⊄ sensitivity.
- Storage inference's unit is **(process × written signal)**: one `always` routinely
  yields a flop, a latch and a wire. Classes: combinational, edge flop (clock, edge,
  async/sync reset, enable, next-state cone), latch (hold condition), memory (write ports,
  read style). Classification comes from sensitivity shape and assignment completeness,
  not `Store` vs `StoreNb`. `process-legalization.md` scopes it (one guard-carrying
  traversal; reset matched conditionally; the mux-tree mode is a renderer shipping before
  S7). Unblocks clock-wave Direction B.
- **De-simulationizing the frontend** (independent, incremental, highest-value frontend
  refactor): the frontend bakes simulation-shaped structure into IR a synthesis consumer
  would have to reverse (multi-driver nets as N slot signals plus a resolver, port copies
  as processes, force/release gating every write to a forceable variable via
  `gated_store`, `PreInit`, `synth_event_net`, gates folded with strengths dropped).
  Decision: move each into a side table the backends materialize (mark a signal
  forceable, record a net's drivers and resolution policy, record port bindings), not
  pattern-matched reversal in the synthesis backend. One structure at a time, force/release
  first. **Not yet:** all still baked in.
- Definition-level lowering is deferred indefinitely (riskiest; hierarchical references,
  interface/modport sharing and inout aliasing rest on today's flattening). Interim:
  reconstruct hierarchy at emit time by `InstanceScope` and content-hash dedup, which must
  be name-faithful and generate-aware (below).

## FSM re-encoding (S9)

- Fits because re-encoding changes no logic structure (same `Switch`, different selector
  width and key constants) and is emit-only, so simulation never sees it. Minimization,
  Mealy↔Moore and counter-style implicit machines stay cut.
- A signal is re-encodable iff it is an edge-triggered register, its value set is a closed
  set of constants (or its own value), and every use is encoding-opaque (equality against a
  set member, `Switch` selector with all keys in the set, assignment of a member); any other
  use (ordering, arithmetic, `Concat`, part-select, width change, output port, `$display`,
  VCD, DPI, outside hierarchical read) poisons it. One poison bit per signal rides the
  `may_x`/`may_z` sweep.
- Reachable-state enumeration needs a small **abstract interpreter over the IR** (4-valued
  partial evaluation, read-only), built once in `Analysis` and shared by const-net
  propagation, unreachable elision, state enumeration, absorption-aware `may_x` and
  `$clog2`-class folding. Design its lattice for the precise case and coarsen for storage
  narrowing.
- Clotho does not choose the encoding (a target cost-model decision; `domain-spec.md`
  deleted a profitability gate on the same grounds): it proves re-encodability, reports
  state set, encoding and reachability graph, applies an encoding on explicit request
  (`(* fsm_encoding = "one_hot" *)`, CLI or config), and verifies by emit → re-read →
  differential simulation. The analysis alone yields unreachable and deadlock-state
  diagnostics and state-exclusivity facts.
- Enum identity is lost (`InternPool` has no enum kind; member names survive only in an
  `EnumName` payload). Not strictly needed, but the report and emitted SV lose symbolic
  names without a `signal → enum type → (name, value)` side table. **Not yet.**

## Mismatch tool (S5)

- Post-synthesis simulation conflates (i) did the tool break the design (formal
  equivalence's job) and (ii) does my RTL mean what I think under synthesis semantics
  (semantic, RTL-visible). Clotho addresses (ii) only, and replaces the reason most
  post-synth simulation is run, with a causal explanation; never post-synth simulation.
- Flag-only, never a verdict: synthesis pragmas (tool-specific), reset coverage (needs a
  reset-before-read proof, 2-4 weeks and high risk per `never-x-inference.md`; expect
  UNPROVEN), inference divergence between tools, blackboxes and encrypted IP, CDC, skew
  and multi-cycle paths (the tool must not claim to cover them).
- Three evidence kinds, one report shared by CLI/CI and LSP: a **static report** (X/Z
  sources with provenance and reach, `observable` closure, incomplete sensitivity, latches,
  non-full/parallel `case`, multiply-driven nets, partially undriven ranges, registers with
  no reset path; per item PROVEN-CLEAN / MISMATCH / UNPROVEN with why); an **X-divergence
  sanitizer** (the detector: one instrumented run reporting at the divergence point with
  the static provenance, instrumenting only what the static report couldn't prove clean,
  using the 4-state cleanliness test `domain-spec` already emitted); and a **coverage
  report** (N of M X-sources analyzed, K registers unproven, P blackboxes: the failure mode
  of a checker is false confidence).
- Two kinds of X, separate verdicts: **granted don't-care** (`default: y = 'x;`, incomplete
  `case`: report, don't condemn) and **modeling artifact** (uninitialized register, div by
  zero, out-of-bounds select, contention: fix the RTL or testbench).
- The formal question is whether observable behaviour is invariant across every completion
  of the incompletely-specified function, which makes the check tool-independent.
  `may_x && observable` (forward and backward sweeps, the latter closed through sequential
  edges) is necessary and wildly insufficient (`x & 1'b0` is absorbed), so detection needs
  the per-bit lattice `{definitely-0, definitely-1, defined-but-unknown, may-be-X}` so
  `Band`/`Bor`/`Cond`/`Select` propagate X only where not absorbed. Static explains,
  dynamic detects.
- Sanitizer checks, in value order: X-valued control decision (flag at the branch whether
  or not the result is X); case-equality consumption (`CaseEq`/`CasezEq`/`CasexEq`/`WildEq`
  swallow X, invisible to X-at-output); vacuous checks (a comparison or assertion that is
  X; the only sub-check with no environment dependence, so lead with it); latent capture;
  X at an output. Z rides along (`compute_may_z` is already precise).
- A two-mode differential tests one completion: a difference proves a mismatch, none proves
  nothing. Randomize don't-care resolution once per run, never per evaluation (per
  evaluation is stronger than any real circuit and manufactures false positives).
- An X at an output is a bug only if the environment cares, which Clotho can't know:
  suppression must exist and be cheap, and granted-don't-care items are reported separately.

## X semantics (S3)

- `--x-opt` (X→0) is **superseded by `x-semantics.md`** (not synthesis-faithful; speed
  claim doesn't hold): two axes `--x=<lrm|merge|bind|force>` and `--x-init=<x|0|1|rand>`.
  Ship `bind` first (frontend-only, reuses the landed 2-state lowering, the reference
  semantics S5 needs); `merge` waits for S6. Write the X-resolution table and recorded
  deviation first. Simulation still propagates X as a value (PRINCIPLES.md). **Not yet:**
  the flags are spelling only (`cli.md`).

## Output format (S7)

- Normalized SV is the only v1 writer; the differentiated value is the report, not a
  netlist. Emit the *intersection* subset (no interfaces, generates, packages, classes;
  parameters resolved; widths explicit; one `always_ff` per register group; no implicit
  conversions). SV is the only format whose correctness is checkable with owned machinery:
  emit → re-read → simulate → must match.
- Inference results go in a versioned JSON **sidecar**, explicitly advisory: the
  interop-exposed artifact stays dumb, the valuable one private.
- Normalization must not destroy names downstream depends on (SDC, UPF, physical, formal):
  preserve instance and signal names exactly where the construct survives; re-emit
  generates and instance arrays rolled, which needs generate-block identity the emit-time
  reconstruction currently lacks (a substring of the flattened name); emit a bidirectional
  original → emitted name-mapping sidecar for every unavoidable rename.
- A second writer only on a specific user's need: RTLIL (yosys then writes Verilog-95,
  BLIF, EDIF, JSON, SMT-LIB, firrtl). Rejected: FIRRTL (CIRCT-centric, version churn), a
  custom netlist (nobody consumes it).

## Language server

- Two tiers, never sharing a lock, separately cancellable; a tier-2 recompute must never
  block a tier-1 hover. **Tier 1:** synchronous, sub-100 ms, slang-only, never needs
  `ir::Module`. **Tier 2:** asynchronous, debounced, stale-tolerant with a staleness
  indicator, needs `(Ir, DesignFacts)`: synthesizability annotation, inferred-hardware
  inlay hints, X-provenance, mismatch diagnostics, live values from a background
  simulation, semantic dead code.
- `lsp.md` supersedes the tier plan: tier 1 is not differentiating (hudson-trading
  `slang-server` ships it on the same frontend), so the plan is complementary-first; tiers
  are separated by process, not locks (neither slang nor Clotho can cancel); slang's
  `SourceManager` can't re-assign a path; lowering walks only `root.topInstances`, so leaf
  files get no diagnostics; `Unsupported` guards must not surface as editor errors.

## Limitations

- Elaboration is slang's: no black-boxing a definition, standalone module synthesis with
  unbound ports, `config` maps, or one leaf across parameterizations; uninstantiated code
  is invisible.
- Non-synthesizable constructs can't be refused at parse (never-silently-accept): they are
  lowered and rejected at the synthesis boundary, and every new sim-only opcode needs a
  synthesis arm (the exhaustive switch handles the maintenance).
- Synthesis is throughput-tolerant, simulation compile latency-sensitive; with no pass
  pipeline the only axis is which analyses run. Expect the `domain-spec.md` bar (no
  benchmark-tuned heuristic gating two code paths).
- UDPs and `bind` are unimplemented (`TODO.md`); `bind` is needed for pre/post
  co-simulation in one process.
- L1 (text → IR) is shared by all three consumers; L2 (IR → object) is simulation-only;
  synthesis output is a third artifact on the L1 key plus an option fingerprint. **Not yet:**
  no object cache exists.

## Stages

Each ships standalone value; `S<n>` labels are referenced from other documents.

- **S0** plumbing (`ir_core` split, retained SourceManager, `SourceLoc` ranges, structured
  diagnostics): landed. **S1** consolidated analysis: landed (Phase A).
- **S2** `Builder` folding + hash-consing: **Not yet** (measure against LLVM compile time).
- **S3** X modes: **Not yet** (`x-semantics.md`).
- **S4** error recovery and `lint`: landed, with the case-pragma checks; **Not yet:** the
  `Synth` policy and attribute pass-through.
- **S5** mismatch tool: **Not yet** (needs S1, S3, S4; the differentiated product, cheaper
  than S6: needs `may_x` and output reachability, not register inference).
- **S6** legalization + storage inference: **Not yet** (`process-legalization.md`).
- **S7** normalized SV writer + JSON sidecar: **Not yet.**
- **S8** LSP: scoped in `lsp.md`; tier 1 any time after S4, tier 2 needs S5 and S6.
- **S9** FSM re-encoding: **Not yet**; ship the unreachable/deadlock diagnostics first.
- S1 first, unconditionally (every stage depends on it; it deletes code); S5 before S6.
