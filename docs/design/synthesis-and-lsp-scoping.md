# Subsuming synthesis and language-server capability

Decisions for extending Clotho from a SystemVerilog simulator to one frontend and
IR serving three consumers: simulation, target-independent synthesis (normalize SV,
optimize, verify, emit for downstream tools; no timing, no tech mapping), and a
language server informed by both engines. Normative for the invariant and the
placement rules; the stage list says what is built. "Synthesis" elsewhere in the repo
means Clotho synthesizing IR (a temp net, a `$strobe` task), never logic synthesis.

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
  (`is_speculation_safe` means "safe to evaluate eagerly", stronger than "pure"). None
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
  closed: a new opcode is unfusable) and the thunk-elision **blacklist** (fails open).
- Facts needing no iteration settle in the first sweep; monotone lattice bits (`may_x`,
  `may_z`, const-net) iterate to fixpoint. `may_x` is coarse and sound.
- No IR verifier beyond typing is needed for this: the exhaustive switch is a
  compile-time verifier and nothing rewrites.
- `Ir::operands()` returns only span-expressible operands; `Ir::for_each_operand` is the
  total visitor every def-use/liveness/DCE walk must use (`extra_operand_tail()` classifies
  the six tags whose operands can't ride one span).
- Consolidation changed compile time by nothing measurable: the win is maintenance and
  reuse. The `observable` backward closure, liveness/DCE, const-nets and the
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
  (inferred latch / comb as warnings).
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
- Total attribute pass-through with verbatim re-emission is not built (dropping
  `(* dont_touch *)` or `(* ram_style *)` silently changes downstream behaviour).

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
  S7).
- The frontend bakes simulation-shaped structure into IR a synthesis consumer
  would have to reverse (multi-driver nets as N slot signals plus a resolver, port copies
  as processes, force/release gating every write to a forceable variable via
  `gated_store`, `PreInit`, `synth_event_net`, gates folded with strengths dropped).
- Definition-level lowering is deferred indefinitely (riskiest; hierarchical references,
  interface/modport sharing and inout aliasing rest on today's flattening). Interim:
  reconstruct hierarchy at emit time by `InstanceScope` and content-hash dedup, which must
  be name-faithful.

## FSM re-encoding (S9)

- Fits because re-encoding changes no logic structure (same `Switch`, different selector
  width and key constants) and is emit-only, so simulation never sees it. Minimization,
  Mealy↔Moore and counter-style implicit machines stay cut.
- Enum identity is lost (`InternPool` has no enum kind; member names survive only in an
  `EnumName` payload).

## X semantics (S3)

- `--x-opt` (X→0) is **superseded by `x-semantics.md`** (not synthesis-faithful; speed
  claim doesn't hold). Simulation still propagates X as a value (PRINCIPLES.md).

## Output format (S7)

- Normalized SV is the only v1 writer; the differentiated value is the report, not a
  netlist. Emit the *intersection* subset (no interfaces, generates, packages, classes;
  parameters resolved; widths explicit; one `always_ff` per register group; no implicit
  conversions). SV is the only format whose correctness is checkable with owned machinery:
  emit → re-read → simulate → must match.
- Inference results go in a versioned JSON **sidecar**, explicitly advisory: the
  interop-exposed artifact stays dumb, the valuable one private.
- Normalization must not destroy names downstream depends on (SDC, UPF, physical, formal):
  preserve instance and signal names exactly where the construct survives; emit a bidirectional
  original → emitted name-mapping sidecar for every unavoidable rename.
- Rejected: FIRRTL (CIRCT-centric, version churn), a
  custom netlist (nobody consumes it).

## Language server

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
  lowered and rejected at the synthesis boundary.
- Synthesis is throughput-tolerant, simulation compile latency-sensitive; with no pass
  pipeline the only axis is which analyses run.
- UDPs and `bind` are unimplemented (`TODO.md`); `bind` is needed for pre/post
  co-simulation in one process.

## Stages

Each ships standalone value; `S<n>` labels are referenced from other documents.

- **S0** plumbing (`ir_core` split, retained SourceManager, `SourceLoc` ranges, structured
  diagnostics): landed. **S1** consolidated analysis: landed (Phase A).
- **S4** error recovery and `lint`: landed, with the case-pragma checks.
- **S6** legalization + storage inference (`process-legalization.md`).
- **S7** normalized SV writer + JSON sidecar.
- **S8** LSP: scoped in `lsp.md`.
