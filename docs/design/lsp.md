# Language server (`clotho lsp`) decisions

Decisions for a stdio JSON-RPC language server over the existing frontend
(`src/lsp/`, target `clotho_lsp`; expands `synthesis-and-lsp-scoping.md`).
Normative; code that disagrees is drift unless the decision here changes first.
**Not yet** marks decisions the code does not follow.

**Status:** L0 landed: framing, lifecycle, sorted dispatch, `$/cancelRequest`,
position-encoding negotiation (UTF-8/16), parent-process watchdog, a document store,
and `publishDiagnostics` on a 300 ms debounce from one analysis worker with stale
versions discarded (`tests/lsp_test.cpp`: transcript + live-pipe). Semantic tokens
landed from L1 (`full`, `full/delta`, `range`, `workspace/semanticTokens/refresh`;
`Tokens.{h,cpp}`, identifiers only). Measured on `hazard3_core.v` (1595 lines), Debug:
103 ms from `didOpen` to diagnostics. Nothing else in "Sequencing" exists.

## Product posture

- Tier-1 (navigation) is already solved by `hudson-trading/slang-server` (MIT; same
  slang frontend; indexes OpenTitan, 3955 files, in 0.41 s; fork of slang adding
  `SourceManager::replaceBuffer`/`reloadBuffer`/`isLatestData`/`computeLineOffsets`,
  none in Clotho's slang pin or upstream). So "best" does not mean "has
  goto-definition": rebuilding parity is months of work equal to a free tool. The
  differentiated value requires an IR and a simulator, which no frontend-only server
  has. Posture: complementary first (several SV servers per client is normal), ship
  what only Clotho computes, and take navigation only where the answer is better
  (per-instance disambiguation; driver/load navigation from `DesignFacts`; hover that
  states the lowered fact). Plain textual goto-definition is not on that list. Taking
  the reverse index (L4) *is* decided — the intent is to subsume slang-server
  eventually — only its timing is open.
- The wedge: slang-server answers from a deliberately shallow compilation because
  whole-design elaboration cannot keep up with typing; Clotho's whole frontend
  (parse + elaborate + lower + `DesignFacts`) is 51 ms on hazard3 (11.5 ms of it
  analysis). [INFERENCE] scaling to 1k–50k-line designs; measure picorv32 and
  coremark_cv32e40p frontend-only before quoting a range.
- Formatting is not built into the server: `clotho fmt` (formatter.md) is the answer;
  Verible is the incumbent's. Recovery on broken buffers is not a differentiator
  (slang's parser recovery carries it; the incumbent has no editing-specific
  machinery). The real failure axis is "was the symbol elaborated at all", which is a
  compilation-model question and where a whole-design frontend wins.

## Frontend facts the server relies on

- `Diagnostic` carries `{severity, origin, code, message, span, notes, rendered}`; slang
  elaboration, slang dataflow, Clotho's ~290 lowering guards and Clotho analysis
  findings arrive in one ordered vector. `notes` → `relatedInformation`; `origin` is
  the policy key; `rendered` is ignored by editors. `Lowerer::recover` reports every
  failing behavioural member and returns a poisoned module with `ok = false`; `lint`
  runs ahead of the `ok` gate, which is the broken-buffer case.
- Lowering is reentrant (no `thread_local`, mutable statics or mutexes in the lowering
  path); `lower_buffer(path, text)` assigns the text to a `SourceManager` it owns, so
  nothing leaks into slang's process-wide state.
- `lower_buffer` sets `CompilationFlags::IgnoreUnknownModules` and **never** `LintMode`
  (it makes `isUninstantiated()` true for every scope, silently deleting the entire
  unused-diagnostics family: `wire [2:0] foo = 4'b0000;` published nothing). Under
  `IgnoreUnknownModules` the member walk treats `SymbolKind::UninstantiatedDef` as
  inert (it still fails loudly without the flag), and `undriven-net`, `undriven-port`
  and `unassigned-variable` are ignored for partial compilations (an absent
  submodule's port connections read as *used* — sound — but never *driven* — unsound).
  Measured on `hazard3_core.v` alone: 8 fabricated unknown-module errors and 108
  undriven-net artifacts removed; 17 findings remain, 16 matching `clotho lint`. slang
  promotes an uninstantiated module to a top, so a self-contained open file is already
  analysed; an out-of-tree module under an explicit `--top` degrades to `unused-def`.
- Positions: slang's `getColumnNumber` is byte-based, so the server transcodes (UTF-8 =
  byte count; UTF-16 counts code units, a 4-byte lead costs two; tested with an
  astral-plane character in both). `SourceContext::full_path` exists because the
  printed `SourcePosition::file` is cwd-relative and cannot become a `file://` URI.
- JSON is glaze (`v8.0.0`, FetchContent, pinned), PRIVATE to `clotho_lsp`, no header
  names a JSON type; LSP structures are plain aggregates. slang's `JsonWriter` is
  write-only and `llvm::json` is unreachable from an LLVM-free target.
- Tests are transcript-driven subprocess (a dispatcher-direct test would pass with
  broken framing); a transcript from a file makes `read(2)` batching deterministic,
  which is what makes the cancellation case testable. Windows has no live coverage.
- `clotho lsp` is one binary taking **no arguments** (cli.md): the server library
  links the frontend and nothing below it so the build fails if it reaches for LLVM, a
  slim router stays three CMake lines away, and a worker split spawns itself through
  `argv[0]`. Workspace configuration (filelist, `clotho.toml`, reading `-f`) is
  **deferred to L2**: L0 compiles the open buffer alone, so findings needing the
  instantiating context (port-width mismatches across a boundary, overridden
  parameters) are absent and parameters take defaults; once tier-2 answers exist the
  distinction must be *labelled*.

## What slang gives and does not

- Have: in-memory parse (`SyntaxTree::fromFileInMemory`), editor-grade recovery,
  diagnostics with ranges/notes, zero-elaboration per-file metadata
  (`ParserMetadata`: global instances, class decls, imports, interface ports; plus
  `getIncludeDirectives`/`getDefinedMacros`/`getMacroRefs`), use→def
  (`ValueExpressionBase::symbol`), hover types and doc comments, completion primitives
  (`Scope::members()` — but it calls `ensureElaborated()`, so neither O(1) nor
  concurrency-safe on a hot path), `LexerFacts::isKeyword`.
- Must build: offset→token→syntax (tokens have no parent pointer), syntax→`Scope`
  cache, def→uses (`AnalysisManager::getDrivers` covers writes only; walk with
  `ASTVisitor<…, AllGood>` and `Canonical` to avoid double-counting cached instances).
- None: fix-its (code actions are synthesized from `(DiagCode, location, ranges)`),
  formatter, incremental reparse (drop the tree per change). `SemanticModel` is not in
  slang's public API (docs citing it target slang ≤ v4). Concurrent AST reads are safe only after one exhaustive
  visitation (`BumpAllocator::freeze()` is a debug-only assert flag).
  `Compilation::addSyntaxTree` throws unless every tree shares one `SourceManager`.
- Gaps in Clotho: no reverse index in either direction. `SourceContext::compilation()`
  now exposes the `Compilation` and the analysis worker serves diagnostics and semantic
  tokens off one `lower_buffer` elaboration, but `lower_compilation` still cannot take a
  caller-supplied `Compilation` (**Not yet:** slang-only features sharing the lowering
  AST beyond tokens); no `Diagnostic` fix-its or tags;
  `Severity` is `{Note, Warning, Error}` with no Information/Hint tier;
  `DiagnosticPolicy` has one enumerator and `apply_severity_policy` hardcodes `Sim`.

## Structural decisions

- `SourceManager` buffers are append-only (`assignBuffer` throws on a seen path; no
  remove/clear). Decision: a fresh `SourceManager` per revision now (correct, no patch,
  loses the file cache for unchanged dependencies, invalidates outstanding `SourceLoc`s
  — `SourceContext::resolve` degrades safely via `isFileLoc`) and upstream the fork's
  four methods in parallel. Rejected: synthetic per-revision paths (unbounded growth),
  carrying a patch on the FetchContent pin. Open: whether to carry the patch
  immediately instead.
- Three compilation modes coexist and every answer is labelled by the one that
  produced it: ad-hoc top (the open file's own module, default parameters), dependency
  closure (slang-server's "shallow compilation": add only directly referenced modules'
  trees, edge set from `ParserMetadata::globalInstances`), and whole design when the
  user names a top. A hint from an ad-hoc top is a guess, from a named top a fact.
  **Not yet:** only the ad-hoc mode exists.
- Cancellation is a process, not a token: neither slang nor Clotho can abort work in
  flight, and retrofitting tokens through ~14k lines of lowering and slang's lazy
  elaboration is not realistic. The router stays LLVM-free and spawns/kills an
  analysis worker (`clotho lint --lsp-facts`, no LLVM) and a sim worker (`clotho run`),
  so cancellation is `kill(pid)`, a lowering crash kills a worker not the session, and
  "a tier-2 recompute never blocks a tier-1 hover" holds by address space. Cost: an IPC
  format for facts. **Not yet:** L0 analyses in-process on one worker thread; ~290
  `fail()` sites throw `LowerError` and structural members still abort, so this split
  is what makes per-keystroke lowering safe.
- Backing the outline with the syntax tree rather than the AST is deliberate (it
  survives elaboration failure). Steal slang-server's `getSyntaxAt` technique (cursor
  inside a token → its parent; between tokens → first common ancestor of the neighbours)
  and consider rust-analyzer's synthetic-identifier trick for completion; do not copy its
  `loc-2`/`loc-3` byte arithmetic or package-only `::` completion. Never reintroduce
  synchronous elaboration on the JSON-RPC loop without a catch.

## Diagnostics policy

- `Frontend` (slang) and `Analysis` (Clotho proved something) publish at natural
  severity. `Unsupported` and `Rejected` describe Clotho, not the user's code: they
  publish at `Hint` (or not at all by default) with a distinct `source` and one
  status-line summary, never `Error`, because legal SystemVerilog lighting up red is the
  trap that gets the server uninstalled. **Not yet:** `to_lsp` maps `Diagnostic::severity`
  directly (`Note`→Information, ignores `origin`, `source` is always `"clotho"`); this
  needs the Information/Hint tier `Severity` lacks and the second `DiagnosticPolicy`
  enumerator.
- A finding is trustworthy or absent (the case-pragma checks stay silent on a
  non-constant label). Clotho-specific findings shipped in L0: `full-case-not-full`,
  `parallel-case-overlap` (synthesis fullness rule), inferred latch/comb, unused/shadow
  with unused-parameter silenced.
- Channel rules (the filter for every proposed feature): anchored to a source range?
  actionable *there* → diagnostic, merely true there → hover or hint, never a squiggle;
  diagnostics cost attention, hints cost layout, colour costs nothing; anything derived
  from a run is stale when the buffer changes, so hover/lens only, stamped with the run,
  never a diagnostic; design-level checks are gated on file role (meaningless in a
  testbench); a wrong answer is worse than none. Prefer `relatedInformation` for
  multi-location findings, `tags: [Unnecessary]` for facts worth seeing but not
  interrupting (unreachable FSM states, dead generate branches), `Hint/Information` for
  advisory design findings, `codeDescription.href` per rule, `data` carrying the
  precomputed fix into `codeAction`.

## Differentiators

Each needs `(Ir, DesignFacts)`, the synthesis view or a simulation; all **Not yet**.

- Hover is the primary surface (type, storage kind and clock/reset/enable, drivers,
  may-X/Z, area, synthesizable; run-derived lines carry their own run stamp). Inlay
  hints in three categories only: storage kind on the declaration (clock/reset as
  `InlayHintLabelPart.location` links), implicit width change at the operator/port with
  `textEdits` that write the explicit cast, resolved parameters at instantiation.
  Rejected: per-subexpression widths, coverage/execution counts, values everywhere.
- Code actions (`quickfix`, `refactor.rewrite`; `isPreferred`, `disabled.reason`,
  `source.fixAll`): complete the case, add missing assignments to remove a latch (from
  S6's guarded lists), add signals to the sensitivity list (`comb_fuse_verdict`
  read-set), insert the explicit cast, `always @*`→`always_comb`, expand macro.
- The logic cone is `callHierarchy` (incoming = fan-in, outgoing = fan-out, domain
  crossings in `detail`) — no custom client UI. `documentHighlight` Read/Write from
  read/write sets; `foldingRange.collapsedText` as process summary; `documentSymbol.detail`
  as design summary; one code lens per top-level declaration (simulate / run test /
  counts) which is also where long jobs are launched; `signatureHelp` for port
  connections; design-aware completion (instance ports with snippet, enum values in
  `labelDetails`, `additionalTextEdits` for package imports); `typeHierarchy` +
  `implementation` for UVM; `workspace/diagnostic` pull for unopened files with
  `$/progress`; rename through hierarchical refs, `.*`, modports and macro bodies.
- Others by prerequisite: inferred storage/latch quickfixes need S6
  (`process-legalization.md`); may-X/mismatch need S5 (needs S3, `x-semantics.md`);
  instance context needs `InstanceScope` enrichment (it carries no parameter values,
  port structure or `SourceLoc`; serves synthesis, caching and LSP at once);
  run-stamped hover and assertion/test lenses need the sim worker (L3); constraint
  conflicts (an unsat core → `relatedInformation`), SVA vacuity (`Hint` +
  `Unnecessary`, stamped; never a squiggle), static SVA checks, UVM wiring hover
  (`config_db get` matching nothing is the one diagnostic) need M4; synthesizability
  annotation uses the contiguous synthesizable opcode split; unreachable FSM states
  need S9's analysis half. Multi-parameterization is answered by one server-side
  instance context set via `workspace/executeCommand` that every feature resolves in,
  with the three `refresh` requests re-rendering.
- Not LSP features (CLI/DAP/client-extension territory; the server may surface only a
  source-anchored, run-stamped projection): interactive debugging (DAP, same binary,
  `inlineValue` once it exists), sanitizers, refactor verification by differential
  simulation, coverage (no LSP primitive; only unreachable-code `Hint`+`Unnecessary`),
  CDC/reset/X reports, area/flop counts, simulation profiling, test-impact analysis,
  waveform viewing, mux-tree schematics, hierarchy browsing, a query language over
  `DesignFacts`. Rule: run-derived and trace-shaped results belong to the CLI; a custom
  notification stops being portable and must earn its place.

## Semantic tokens

- Rule: **`tokenType` carries what a thing is (syntactic identity); `tokenModifier`
  carries what Clotho discovered.** A theme ignorant of a modifier still renders a normal
  variable (graceful degradation); a custom type per design property would leave a signal
  uncoloured. Types map to standard names (package→`namespace`, typedef→`type`/`struct`/
  `enum`, enum member→`enumMember`, `parameter`/`localparam`→`variable`+`readonly`,
  `$display`→`function`+`defaultLibrary`, class member→`property`/`method`, `` `define ``→
  `macro`); custom types only where nothing fits (`module`, `modport`, `clocking`, SVA
  `sequence` — LSP `property` means member field), each with `semanticTokenScopes`.
- Legend allocation (32-modifier ceiling, append-only order = wire format): standard 5
  (`declaration`, `definition`, `readonly`, `defaultLibrary`, `deprecated`), storage 5,
  X/Z 3, clock domain 8 (`domain1..6`, `domainAmbiguous`, `crossing`), `unresolved`,
  `unsynthesizable`, `random`/`sampled`, 11 reserved. **Not yet:** only the four
  `declaration|definition|readonly|defaultLibrary` modifiers and thirteen types exist
  (`Tokens.cpp`).
- Baseline (on): resolution-accurate identifiers from the elaborated AST, walking
  symbol→token (no reverse index, so it does not wait for L4); identifiers that resolve
  to nothing stay plain (instant typo feedback). Only identifiers are sent when the
  client sets `augmentsSyntaxTokens`; otherwise the server is the sole colour source and
  must send a complete stream (implement the complete stream regardless and gate what
  is sent). **Not yet:** the `augmentsSyntaxTokens` branch and `DisabledText` greying;
  macro-expanded tokens are dropped rather than emitted as the invocation from
  `getMacroRefs()` (a `` `define ``-heavy file loses them). Never emit keywords,
  comments, strings, operators or literals as replacements; a keyword may carry an opt-in
  accent modifier only while keeping `tokenType: keyword`.
- Design modes (storage / clock domain / X risk) are opt-in, mutually exclusive except an
  underline overlay, auto-disabled in testbenches, switched by `workspace/executeCommand`
  + `refresh`. Principle: decorate the token that names a property, not every token that
  has it. Storage marks go on the *declaration* (the one place not obvious from the
  enclosing block); `latch` also marks the process header. Domain identity is the
  **clock**: clock/reset identifiers carry an absolute palette wherever they occur, the
  process header gets it for free, and ordinary signals are marked only by a relative
  `crossing` at the foreign-domain read use site. Region tinting is not expressible in
  LSP (`multilineTokenSupport`/`overlappingTokenSupport` optional): client extension, or
  `foldingRange.collapsedText` and inlay hints where the clock is not textually present.
- Stability beats colour: never emit a design modifier from an analysis not current for
  the buffer version (emit baseline only), land modifiers atomically per analysis then
  one `refresh`, use `full/delta` (relative encoding → keystrokes are single-integer
  edits), serve `range` for first paint. Colour is never a home for coverage, values,
  execution counts, stale-run data or approximate analyses.
- L1 implementation: classification runs on the existing analysis worker, cached per
  `(uri, version)`, a newer set triggers `refresh`; colours lag the buffer by at most one
  debounce. Position math dominates cost (hazard3: 10,592 tokens, parse 13.9 ms, walk
  11.6 ms, position math 10.25 ms via slang vs 0.26 ms via a line table): use one
  `LineIndex` (landed, `LineIndex.{h,cpp}`) rather than `getColumnNumber`. Traps: macro
  tokens carry a different buffer id (zero in hazard3, 38/50 in a macro-heavy file —
  skip `isMacroLoc`); multiline block comments are the common case; trivia has no
  location (recover comment offsets by walking back through trivia raw-text lengths).

## Sequencing

- L0 **done** (JSON-RPC, stdio, doc store, encoding, diagnostics). L1: documentSymbol,
  foldingRange, documentLink (syntax-only; **Not yet**) + semanticTokens (landed). L2:
  workspace indexer (`ParserMetadata`, parallel crawl with one `SourceManager` per thread,
  interned paths, `unordered_map<name, SmallVector<file>>`, directory crawl not glob) +
  `workspace/symbol` + dependency-closure compilation; **not optional** (without it the
  server is silent on exactly the files users open); workspace configuration is L2's
  problem. L3: worker-process split (cancellation, crash isolation, sim channel) —
  before L4, because it is cheap while the server is small and brutal to retrofit once
  features hold state. L4: reverse index + hover/goto/references scoped per the posture
  above (largest item; load-bearing — it gates every cursor-anchored feature). L5a
  storage hints + latch/sensitivity/case quickfixes (S6, L3, L4); L5b may-X + mismatch
  (S5, L3, L4); L5c cone hierarchy, domain colouring, instance context (L4 + `InstanceScope`
  enrichment); L5d run-stamped hover, assertion/test lenses (L3). L6 completion,
  rename, signature help (L4). L5a/b before L6: the reasons the project exists and the only
  stages whose value does not depend on beating an incumbent. DAP is a separate protocol,
  same binary (dap.md). Sanitizers, coverage, CDC/area reports are CLI.
- "Best" is measured by: feature classes only a design-aware server can deliver;
  sv-tests and the perf corpus navigable and diagnostic-clean with zero `Unsupported`
  noise; `publishDiagnostics` < 200 ms p95 on hazard3 (Release is ~3.6× faster than
  Debug); OpenTitan-scale crawl within 2× of 0.41 s; every finding provably correct or
  absent. Not: feature-count parity with slang-server.
