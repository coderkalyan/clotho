# `clotho fmt` (source formatter) decisions

Decisions for a clang-format-class SystemVerilog formatter: a CLI, a CI gate, and the
`textDocument/formatting` implementation (synthesis-and-lsp-scoping.md, tier 1).
Normative; code that disagrees is drift unless the decision here changes first.
**Not yet:** the whole document — no formatter code, `fmt` command, `clotho_fmt`
target or style config exists (verified: none in `CMakeLists.txt` or `src/`). Only
F0's round-trip measurement was done.

## Contract and placement

- `fmt` is a function on text; its correctness statement is about tokens: the
  significant token sequence and comment set of the output equal the input's; only
  whitespace changes. Everything in "Correctness" enforces this.
- It is not the SV writer (sv-writer.md): `fmt` takes the unelaborated CST and keeps
  every token and comment; the writer takes `ir::Module` and normalizes (no comments,
  parameters or generates). Nothing here is implemented by round-tripping through
  `ir::Module`.
- `clotho_fmt` is a new CMake target linking `slang::slang` and `tomlplusplus` (already
  in the tree via slang) and **not** `clotho`, `clotho_ir*`, `clotho_runtime` or LLVM.
  It must work on files Clotho cannot lower (unresolved include, unsupported
  construct, half-typed buffer — exactly when a formatter is wanted).
- No semantic analysis: slang's CST node kind already resolves ambiguities clang-format
  must guess (`a * b;`). Policy: if slang cannot parse it, fmt does not format it. Only
  syntactic local walks: comment re-attachment/blank-line runs, atomic-region marking
  (preprocessor), error-region marking, alignment-run detection.
- Needs the `SourceManager` to outlive the parse (macro locations) and structured
  `{severity, code, range}` diagnostics. `Diagnostic.h` lives in `clotho`, which
  `clotho_fmt` must not link: either move it to a small shared header-only target or
  report slang `Diagnostic`s plus a short own list. **Open — decide up front.**

## Layout engine (decision)

- Rejected: trivia patching (`Token::withTrivia`/`SyntaxRewriter`; slang #828) — a
  line break is a global decision needing enclosing indent and remaining budget, and
  the immutable CST makes patching more machinery than printing. Rejected: penalty
  search (clang-format/Verible; Dijkstra over token × indent state) — large, entangles
  policy in an annotator, superlinear on pathological expressions, hard to slice.
- Chosen: a document algebra (Oppen/Wadler) — `Text`, `Space`, `Break(penalty)`,
  `HardBreak`, `Group(Flat|Break|Fill)`, `Indent`, `Anchor(id, run)`,
  `Verbatim(byte-range)` — with the penalty on `Break` and each group resolved by a
  **bounded DP over the subset of its direct breaks that fire**, falling back to
  all-or-nothing past a node-count threshold. Policy (a per-`SyntaxKind` table: 533
  kinds, 352 tokens) is separated from layout (one small solved algorithm), and
  subtrees can be laid out at a given indent, which range/on-type formatting needs.
  Base-class handlers cut the arm count; an unhandled kind falls to `Verbatim`.
- Doc IR: flat SoA arena with index children, one output buffer, incremental column
  tracking (the sv-writer.md printer-allocation lesson). `Anchor` is zero-width and
  layout-inert, consumed only by the alignment pass, so it cannot corrupt a break
  decision. Risk [INFERENCE]: a class-B `Align(current column)` node would make fit
  position-dependent (memoization keys on start column); measure before memoizing.
- Stages: slang parse → trivia analysis → region marking → doc build → layout →
  alignment → emit text or minimal `TextEdit[]`.
- `Verbatim` is the single escape hatch for macro expansions, `ifdef`-disabled text,
  `fmt off` regions and unhandled/unparseable nodes: raw bytes, re-indent first line
  only, layout column marked unknown (forces a break).

## Round trip (F0, measured)

- Everything rests on slang's CST reproducing input byte-for-byte. Measured (pyslang
  11.0.0, 219 repo files): 148/148 include-free no-macro, 29/29 macro-used-but-undefined,
  0/3 where a macro expands to tokens, 1/39 with `` `include ``. Both failures are a
  printer-construction bug: a default `SyntaxPrinter()` has no `SourceManager`, so it
  prints both the macro-use directive trivia and the expanded tokens.
- Spec: `SyntaxPrinter p(tree.sourceManager())` with `setIncludeAllLocations(false)`,
  `setIncludeDirectives(true)`, `setIncludeSkipped(true)`, `setSquashNewlines(false)`,
  `setIncludeMissing(false)`, `setExpandMacros(false)`, `setExpandIncludes(false)`. Each
  non-default flag is a silent data-loss bug if missed; only oracle (a) catches it.
  An `` `include ``d file is formatted as its own input, never at its use site.
- Throughput (180 files, 2.01 MB): parse 19.7 MB/s, print 54.1 MB/s; the largest file
  (12 238 lines, 307 KB) prints in ~6 ms.

## The hard parts

- Trivia: all trivia is leading trivia of the *next* token (slang #828). A comment is
  trailing on the previous token iff no `EndOfLine` precedes it in the trivia list,
  otherwise own-line and leading, with blank-line runs from `EndOfLine` counts clamped
  by `max_blank_lines`. An own-line comment leading `end`/`endmodule`/`endcase` goes at
  *body* indent. Region marking runs before doc build so a comment inside a verbatim
  region is not emitted twice. No comment reflowing in v1.
- Preprocessor: a token with `isMacroLoc` came from an expansion; the maximal run
  becomes one `Verbatim` over `getFullyOriginalRange` (format around uses, never
  inside). `` `define `` bodies are always verbatim (continuations are semantic).
  Conditionals: if a top-level member's span contains `DisabledText` or a conditional
  directive whose open/close are not in the same node, the whole member is `Verbatim`
  (sound, coarse; balanced-branch detection is v2). `` `include `` and unknown
  directives: verbatim line at column 0.
- Broken input: a node whose subtree contains a missing or skipped token is `Verbatim`.
  LSP always returns something; the CLI reports the regions as diagnostics and exits
  1 (declining must be visible).
- Hygiene: preserve dominant line ending (CRLF), strip trailing whitespace, exactly one
  final newline, column width by display width (or documented), `// clotho-fmt off`/
  `on` and `// clotho-fmt-ignore` for the next statement.

## Alignment

- Class A (inter-line column alignment of ports, `.name(sig)` maps, declaration and
  assignment blocks, case items, trailing comments): a padding post-pass over laid-out
  lines, **on by default**, structurally unable to lose a token or change a break.
  Class B (continuation aligned to an open bracket): `Align` node in the engine, off
  by default. Class C (intra-token padding like `[1:0 ]`): never — it is a bug.
- Builders emit `Anchor(id, run_key)` unconditionally (an absent construct is an
  empty cell, not a missing column); the pass groups consecutive lines by `run_key`
  and pads each `id` to the max column. Runs are structural (same CST node kind, same
  parent, consecutive, one line each), and break on a blank line and by default an
  own-line comment, bounding an edit's blast radius. Separators precede trailing
  comments (`.d(x),  // c`). An anchor with no following content gets no padding.
- `column_limit`: per anchor id, if aligning would push any run member over, drop that
  column for the whole run and keep earlier ones (per-column degradation, not run
  splitting). Class A is recomputed from the run's own content, never read from the
  input, so `fmt(perturb(x)) == fmt(x)`. Known cost: it is unstable under editing (a
  rename can reflow its whole run); tight run scoping is the mitigation.

## Correctness

- Oracles, all in CI over the corpus (`examples/`, tests, picorv32, hazard3, rocket):
  (a) token identity — identical `(kind, rawText)` sequences and comment multiset
  (built first, before any style work); (b) idempotence `fmt(fmt(x)) == fmt(x)`; (c)
  `fmt(perturb(x)) == fmt(x)` for intra-line whitespace perturbations (blank-line runs
  and fmt-off regions excluded); (d) Clotho-specific: `build --emit=ir` byte-identical
  on original and formatted source (only for lowerable files; (a) covers the rest, (d)
  catches preprocessor-state bugs that preserve tokens).
- Coverage is measurable: `clotho fmt --stat=coverage` counts `SyntaxKind`s that hit
  the verbatim path (a counter is a `--stat` value, cli.md). The doc-build switch has
  no `default:` arm, so a new slang kind fails to compile until classified.

## Surfaces

- CLI: `clotho fmt [-i|--in-place] [--check] [--range a:b]... [--style spec] [-o file]`.
  `--check` is the CI gate and prints a diff-shaped report, not just a status.
- Library: `format(const SyntaxTree&, const Style&, span<LineRange>) -> {text,
  edits, diags}` — caller-owned tree (no re-parse), minimal edits against the original
  buffer (needs the originating byte offset per emitted token from stage 5), ranges,
  reentrant with no global state (tier 1 must never share a lock with tier 2).
- Style: `.clotho-fmt` TOML discovered upward from each input. Every option is consumed
  in exactly one place in the doc builder and has an isolated one-input test. One base
  style (`clotho`) plus `column_limit`, `indent_width`, `tabs`, `max_blank_lines`,
  `align_{port_declarations,port_connections,declarations,assignments,case_items,
  trailing_comments}`, `align_across_comments`, `align_continuation = false`.
- Performance target: whole-file format of a 10k-line file under 10 ms excluding parse.

## Milestones

- F0 round trip: **done.** F1 harness (`clotho_fmt`, `fmt` command, identity transform,
  oracles a+b in CI; 219/219 byte-identical, `--check` clean/dirty) must land alone.
  F2 doc IR + layout + `Verbatim` (a, d green). F3 trivia pass (c green). F4 `Anchor` +
  class-A alignment, deliberately early. F5 preprocessor regions + `--stat=coverage`.
  F6 expression layout and `column_limit`. F7 `Style` + discovery. F8 ranges, minimal
  edits, reentrancy. F7–F8 are independently shippable.

## Limitations

- Macro-heavy code is barely formatted; `ifdef`-heavy worse (v1 granularity is the
  whole member). No comment reflowing. Alignment reflows a run on edit. A construct
  slang mis-parses is unformattable (fix upstream). Oracle (d) covers only what Clotho
  can lower (`TODO.md`).
