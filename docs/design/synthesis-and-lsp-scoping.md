# Synthesis and language-server scope (tier 3)

The maintainer's decisions for extending Clotho from "SystemVerilog simulator" to one frontend and IR serving three consumers: simulation, target-independent synthesis (normalize SV, syntax-level optimization, verification, emit for downstream tools; no timing, no tech mapping) and a language server informed by both engines. They are normative: code that disagrees is drift unless the decision here changes first. Where `process-legalization.md`, `sv-writer.md`, `lsp.md` or `x-semantics.md` covers a topic, that document decides and this one only records the scope.

**Not yet** marks a decision the code does not follow today (including stages not started); delete the marker when it does.

## Invariant: no IR rewriting

- Two lowering passes only, AST to IR and IR to backend. Every other transformation lands in exactly one of three places.
- Build time, in `Builder`: constant folding, identity/absorption laws, CSE by hash-consing on (tag, payload, operands), `Select`/`Cond` collapse, redundant-conversion elision, load-after-store forwarding. An operand is canonical before its user is emitted, so local rules are at fixpoint in one pass. CSE of a state read must not cross a `Store`, an effectful `Call` or a suspension: key hash-consing on a memory-generation counter, pure computations only (`is_speculation_safe` is stronger than pure and is not the right test). Fold rules live in a `Builder`-independent helper so the emitter can reuse them. Differential-test against `--no-fold` from the start. **Not yet:** `Builder::emit` does no folding or hash-consing.
- Read-only analysis into a side table, the `compute_may_z` pattern: DCE (one reverse scan, operands precede users), global constant nets, unreachable-region elision, may_x/may_z, undriven, purity, read sets, sensitivity verification, register/latch/cone classification, clock domains, dedup keys. Fixpoint iteration happens in the analysis lattice, never in the IR.
- Emit time, in the backend, which may combine and expand but never writes back: loop unrolling, cone fusion (`comb-fusion.md`), register-inference materialization, mux-tree emission.
- A needed Boolean optimization is an ephemeral AIG built from the IR, rewritten, emitted and discarded, never a second persistent IR with a pass pipeline.
- Cut by this: technology-independent Boolean optimization, structural sequential transforms (retiming, sharing, duplication, FSM state minimization), bit-blasting. All are downstream's job.
- Degraded: algebraic simplification spanning two processes (`t = a & b; y = t | a`); folding exposed by emit-time unrolling beyond what the shared helper reapplies.
- Not cut: iterated global constant propagation, DCE, reachability, unrolling, cone flattening, CSE, FSM re-encoding.
- One IR. A second persistent IR doubles frontend maintenance, breaks cache sharing and loses pre/post co-simulation. Do not build a netlist IR.

## Starting point and what has landed

- The IR core has no LLVM, slang or runtime includes. `clotho_ir_core` is split from `clotho_ir`; the frontend links only the core. Landed.
- Control flow is structured with lexical terminators only (`Cond`, `Switch`, `Loop`, `SelectLazy`, `NamedBlock`; `Disable` binds lexically, LRM 9.6.2). Synthesis never recovers if/case structure from a CFG.
- Of 219 `Inst::Tag`s, about a third are synthesizable dataflow/control; the rest are simulation-only (strings, file I/O, containers, reals, display, VCD, time/random, sim control, timing, class, plusargs).
- Diagnostics are structured (`src/Diagnostic.h`: `Severity`, `DiagnosticOrigin`, stable codes, spans). `SourceContext` owns the `SourceManager` past lowering and resolves `SourceLoc`. Instructions keep one 8-byte `SourceLoc` (the column is too hot to widen); `Process`, `Function` and `SignalInfo` carry spans. Member declaration order in `SourceContext` fixes destruction order. Landed.
- Lowering recovers at behavioural-member granularity (continuous assign, procedural block, initializer, gate): N failing members give N diagnostics. Structural members (instance, generate, instance array) are excluded because recovering mid-recursion misattributes every later member; they abort. `Builder::mark`/`rollback` guard the shared pre-init builder, since an abandoned region silently folds into the body. A poisoned module is returned with `ok` false, and `ok` is the only gate before codegen. Landed.
- `clotho lint` is the diagnostics-only path: the `build` pipeline with no artifact and its own exit rule. Landed.
- `(* full_case *)`/`(* parallel_case *)` are judged against the synthesis fullness rule (x/z labels contribute nothing under plain `case`, selector capped at 16 bits), reporting only what is provable. Landed. **Not yet:** attribute pass-through and verbatim re-emission, which needs four key spaces (signal, process, instruction, `InstanceScope`).
- **Not yet:** the severity policy axis. It is semantics, not activity (`clotho lint --policy=synth` asks whether a synthesiser would object). `Sim` is the only policy. `Synth` (latch/comb as errors, X-dependence) waits for a consumer. Slang promotions that Clotho's signal model cannot represent (`MixedVarAssigns`, `MultipleContAssigns`, `Redefinition*`, `MemberImplNotFound`) and the LRM 9.2.2.1 downgrade of `AlwaysWithoutTimingControl` form a floor no policy moves. `CheckUnused`/`CheckShadow` are on everywhere and are not policy. Unused-parameter is silenced (718 of 722 unused findings on hazard3 were parameters); `-Wunused-parameter` re-enables it.
- `src/ir/Analysis.{h,cpp}`: one traversal of the frozen `Module` gives `DesignFacts`, replacing the three `ZElision` walks and the backend-private analyses (may_z, undriven, partial-undriven, ptr-arg, body writes, simple-always, `comb_fuse_verdict`, deferred-severity, `design_uses_*`). Adds coarse sound `may_x`. Landed. Consolidation did not change compile time (picorv32, hazard3, coremark_cv32e40p within noise); the win is one place per opcode.
- `tag_info()` is one exhaustive switch, no default arm, holding the comb-fusion purity whitelist and the thunk-elision blacklist. Purity fails closed (new opcode unfusable); elision fails open. The asymmetry is pinned by tests.
- `Ir::operands()` covers only span-expressible operands; `Ir::for_each_operand` is the total visitor every def-use, liveness and DCE walk must use. `extra_operand_shape()` is `static_assert`ed over the tag space (decoding a `MonitorSet` extra as a span segfaulted).
- **Not yet:** the `observable` backward closure, liveness/DCE, const nets, and the backend-owned index-space analyses (`nba_classify_ir`, subscription order, fusion grouping, dedup hashing) as `DesignFacts`.
- Process legalization and storage inference (`src/legalize/`) and `clotho synth` (`Materialize`, `SynthConfig`) exist; designs in `process-legalization.md` and `sv-writer.md`. The unit is (process x written signal), never the process, and classification comes from sensitivity shape and assignment completeness, not `StoreNb` vs `Store`. Legalization means diagnose, not rewrite.
- The frontend's simulation-shaped structures (multi-driver slot signals plus resolver process, port-copy processes, force/release gating in every writer, `PreInit`, `synth_event_net`, folded gates) should become side tables the backends materialize, not IR a synthesis backend must pattern-match and reverse. Highest-value frontend refactor; incremental, force/release first. **Not yet:** all of them are still lowered into the IR.
- **Not yet:** definition-level lowering (each definition x parameterization once, with a port-binding table). Deferred indefinitely behind emit-time hierarchy reconstruction (group by `InstanceScope`, dedup by content hash).
- **Not yet:** `--x=<lrm|merge|bind|force>` and `--x-init=<x|0|1|rand>` (`x-semantics.md`; no CLI flag exists). `bind` ships first. The earlier single `--x-opt` (X to 0) is superseded: X to 0 is one biased completion, not synthesis-faithful, and gave no speedup.
- `clotho lsp` exists; design in `lsp.md`.

## Output format

- Normalized SV is the only v1 writer. The differentiated value is the report, not a netlist, and SV is the only format whose correctness Clotho can check itself (emit, re-read, differentially simulate).
- One internal emission model; writers only re-encode, never re-decide, so writer debt stays linear.
- Emit the intersection subset, not the language: no interfaces, generates, packages or classes, parameters resolved, widths explicit, one `always_ff` per register group.
- Inference results go in a private versioned JSON sidecar (register/reset/enable classification, cones, X provenance, mismatch report). The interop-exposed artifact stays dumb; the valuable one stays private.
- Preserve instance and signal names exactly where the construct survives (SDC, UPF and physical scripts key on hierarchical paths). Re-emit generates and instance arrays as such, which needs `InstanceScope` to retain generate-block identity, now only a substring of the flattened name. Emit a bidirectional name-mapping sidecar for unavoidable renames. **Not yet:** generate-block identity is not retained.
- A second writer, only on a specific user's need, is RTLIL (yosys re-exports to Verilog-95, BLIF, EDIF, JSON, SMT-LIB, firrtl). FIRRTL (CIRCT-centric, breaking versions) and a custom netlist (no consumer) are rejected.

## Mismatch tool

**Not yet:** no static report, sanitizer or coverage report exists.

- Scope is "does my RTL mean what I think under synthesis semantics". Whether the synthesis tool broke the design is formal equivalence's job. Classic mismatches are semantic and IR-visible: incomplete sensitivity, latches, blocking/nonblocking races, `casex`/`casez` don't-cares, X optimism and pessimism, dropped initial state, multiple drivers, truncation, side-effect ordering. It does not replace post-synth simulation for CDC, skew, multi-cycle paths, blackboxes or encrypted IP, and must not claim to.
- Pragmas (`full_case`, `translate_off`, `keep`) are tool-specific: flag only, never a verdict. Reset coverage needs the reset-before-read proof (`never-x-inference.md` section 6, 2-4 weeks, high risk): expect UNPROVEN verdicts and say so.
- The question is whether observable behaviour is invariant across every completion of the incompletely-specified function. Two kinds of X get separate seeds, reports and fixes. A granted don't-care (`default: y = 'x`, incomplete case) is reported, not condemned. A modeling artifact (uninitialized register, div/mod by zero, out-of-bounds select, contention) usually means a missing reset or guard.
- `may_x[sig] && observable[sig]` alone is useless: X is absorbed (`x & 1'b0`). Reporting needs a per-bit lattice {definitely-0, definitely-1, defined-unknown, may-X} with `Band`/`Bor` absorption and taken-arm-only `Cond`/`Select`. Design for it first and let the coarse narrowing `may_x` read a coarsening, not the reverse. `observable` is a backward closure through sequential edges (output ports, `$display`/VCD, assertions, DPI, hierarchical testbench reads).
- Roles: static proves clean (so instrumentation elides) and supplies provenance; a single-run X-divergence sanitizer is the detector. Never a two-mode diff, which is sound for detection and worthless for absence. Checks, in value order: vacuous comparisons/assertions (no environment dependence, lead with it); X-valued control decisions (LRM takes else/default, synthesis any arm); case-equality consumption (`CaseEq`/`CasezEq`/`CasexEq`/`WildEq` swallow X, invisible to output checks); latent capture; X at outputs. The test is the existing `(mm ^ (mm >> W)) != 0` from `domain-spec`'s cleanliness guard. Z follows the same structure via `compute_may_z`.
- If broader completion coverage is wanted, randomize the don't-care resolution once per run, never per evaluation (a fixed circuit is a fixed function).
- Fundamental limit: whether an X at an output is a bug depends on the environment. Suppression must be cheap, granted-don't-care and artifact items are reported separately, and the report carries a coverage line (X-sources covered of total, registers unproven for reset, blackboxes). False confidence is the failure mode.
- One shared abstract interpreter over the IR (partial evaluation over the 4-valued domain with unknown inputs) serves constant nets, unreachable-region elision, reachable-state enumeration, absorption-aware `may_x` and elaboration folding. It is read-only. **Not yet:** it does not exist.

## FSM re-encoding

- **Not yet:** not started. Emit-only, so simulation, VCD and NBA machinery never see a re-encoded design. It is analysis plus emit-time substitution, never a rewrite.
- A register is re-encodable iff it is edge-triggered (storage inference), its value set is a closed set of constants (or its own value, a hold), and every use is encoding-opaque: equality against a set member, a `Switch` selector whose keys are in the set, assignment of a member. `>`/`<`, arithmetic, `Concat`, part-select, width conversion, output ports, `$display`, VCD, DPI and outside hierarchical reads poison it. All three are monotone one-way bits in the same sweep as may_x/may_z.
- Clotho does not choose the encoding (a target-dependent cost model; `domain-spec.md` deleted a benchmark-tuned profitability gate on the same grounds). It proves re-encodability, reports states, encoding and reachability graph, applies an encoding on explicit request (`(* fsm_encoding = "one_hot" *)`, CLI flag or config) and verifies by emit, re-read and differential simulation.
- Reachable-state enumeration over-approximates safely (a wrongly reachable state costs a missed diagnostic, never a false one). The analysis alone gives unreachable-state and deadlock-state diagnostics, exclusivity facts for `unique`/`priority`, and the LSP state graph. Ship these before the transform.
- Still cut: FSM minimization, Mealy/Moore conversion, output re-encoding, counter-based implicit machines.
- Enum identity is lost: `InternPool` has no `Kind::Enum` and member names survive only in `EnumName` payloads. A `signal -> enum type -> (member, value)` side table is wanted for names in the report and emitted SV; opacity on `localparam`-encoded FSMs works without it. **Not yet:** the side table does not exist.

## Language server

- Two tiers that never share a lock or a process-level cancellation point. Tier 1 is synchronous, sub-100 ms and slang-only (diagnostics, hover, navigation, completion, rename, formatting); it never waits on lowering. Tier 2 is asynchronous, stale-tolerant, debounced and needs `(Ir, DesignFacts)` (synthesizability annotation, inferred-hardware inlay hints, X provenance, mismatch diagnostics, live values from a background simulation, semantic dead code). A tier-2 recompute blocking a tier-1 hover is the failure to design against. `lsp.md` decides the details.

## Limits

- Elaboration is slang's: no black-boxing a definition, no standalone leaf across several parameterizations, no `config` map, and uninstantiated code is invisible to lowering.
- Clotho lowers non-synthesizable constructs and rejects them at the synthesis boundary (never-silently-accept forbids dropping them), so synthesis carries a standing rejection obligation for every sim-only opcode, handled by the single exhaustive `tag_info()` switch.
- Unstarted prerequisites: UDPs (cell libraries), `bind` (pre/post co-simulation).

## Order

- Analysis consolidation first, unconditionally: every stage depends on it and it deletes code.
- The mismatch tool before register inference: it needs `may_x`, output reachability and X modes, not inference, and it is the differentiated product. Remaining stages in order: `Builder` folding, X modes, attribute pass-through and severity policies, mismatch tool, FSM diagnostics, then re-encoding.