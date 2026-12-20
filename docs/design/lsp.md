# Language server (`clotho lsp`) decisions

Decisions for a stdio JSON-RPC language server over the existing frontend
(`src/lsp/`, target `clotho_lsp`; expands `synthesis-and-lsp-scoping.md`).
Normative; code that disagrees is drift unless the decision here changes first.

**Status:** L0 landed: framing, lifecycle, sorted dispatch, `$/cancelRequest`,
position-encoding negotiation (UTF-8/16), parent-process watchdog, a document store,
and `publishDiagnostics` on a 300 ms debounce from one analysis worker with stale
versions discarded (`tests/lsp_test.cpp`: transcript + live-pipe). Semantic tokens
landed from L1 (`full`, `full/delta`, `range`, `workspace/semanticTokens/refresh`;
`Tokens.{h,cpp}`, identifiers only). Measured on `hazard3_core.v` (1595 lines), Debug:
103 ms from `didOpen` to diagnostics.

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
  states the lowered fact). Plain textual goto-definition is not on that list.
- The wedge: slang-server answers from a deliberately shallow compilation because
  whole-design elaboration cannot keep up with typing; Clotho's whole frontend
  (parse + elaborate + lower + `DesignFacts`) is 51 ms on hazard3 (11.5 ms of it
  analysis). [INFERENCE] scaling to 1k–50k-line designs.
- Formatting is not built into the server. Recovery on broken buffers is not a differentiator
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
  **absent**: L0 compiles the open buffer alone, so findings needing the
  instantiating context (port-width mismatches across a boundary, overridden
  parameters) are absent and parameters take defaults.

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
  caller-supplied `Compilation` (slang-only features sharing the lowering
  AST beyond tokens); no `Diagnostic` fix-its or tags;
  `Severity` is `{Note, Warning, Error}` with no Information/Hint tier;
  `DiagnosticPolicy` has one enumerator and `apply_severity_policy` hardcodes `Sim`.

## Structural decisions

- `SourceManager` buffers are append-only (`assignBuffer` throws on a seen path; no
  remove/clear). Decision: a fresh `SourceManager` per revision (correct, no patch,
  loses the file cache for unchanged dependencies, invalidates outstanding `SourceLoc`s
  — `SourceContext::resolve` degrades safely via `isFileLoc`). Rejected: synthetic
  per-revision paths (unbounded growth), carrying a patch on the FetchContent pin.
- Ad-hoc top (the open file's own module, default parameters) is the only compilation
  mode.
- Cancellation is a process, not a token: neither slang nor Clotho can abort work in
  flight, and retrofitting tokens through ~14k lines of lowering and slang's lazy
  elaboration is not realistic. L0 analyses in-process on one worker thread; ~290
  `fail()` sites throw `LowerError` and structural members still abort.

## Diagnostics policy

- `Frontend` (slang) and `Analysis` (Clotho proved something) publish at natural
  severity. `to_lsp` maps `Diagnostic::severity` directly (`Note`→Information, ignores
  `origin`, `source` is always `"clotho"`).
- A finding is trustworthy or absent (the case-pragma checks stay silent on a
  non-constant label). Clotho-specific findings shipped in L0: `full-case-not-full`,
  `parallel-case-overlap` (synthesis fullness rule), inferred latch/comb, unused/shadow
  with unused-parameter silenced.

## Differentiators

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
- Only the four `declaration|definition|readonly|defaultLibrary` modifiers and thirteen
  types exist (`Tokens.cpp`).
- Baseline (on): resolution-accurate identifiers from the elaborated AST, walking
  symbol→token (no reverse index, so it does not wait for L4); identifiers that resolve
  to nothing stay plain (instant typo feedback). Only identifiers are sent when the
  client sets `augmentsSyntaxTokens`. The `augmentsSyntaxTokens` branch and
  `DisabledText` greying are absent;
  macro-expanded tokens are dropped rather than emitted as the invocation from
  `getMacroRefs()` (a `` `define ``-heavy file loses them). Never emit keywords,
  comments, strings, operators or literals as replacements; a keyword may carry an opt-in
  accent modifier only while keeping `tokenType: keyword`.
- Stability beats colour: use `full/delta` (relative encoding → keystrokes are
  single-integer edits), serve `range` for first paint. Colour is never a home for
  coverage, values, execution counts, stale-run data or approximate analyses.
- L1 implementation: classification runs on the existing analysis worker, cached per
  `(uri, version)`, a newer set triggers `refresh`; colours lag the buffer by at most one
  debounce. Position math dominates cost (hazard3: 10,592 tokens, parse 13.9 ms, walk
  11.6 ms, position math 10.25 ms via slang vs 0.26 ms via a line table): use one
  `LineIndex` (landed, `LineIndex.{h,cpp}`) rather than `getColumnNumber`. Traps: macro
  tokens carry a different buffer id (zero in hazard3, 38/50 in a macro-heavy file —
  skip `isMacroLoc`); multiline block comments are the common case; trivia has no
  location (recover comment offsets by walking back through trivia raw-text lengths).
