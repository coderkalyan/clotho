# SystemVerilog writer (S7) decisions

Decisions for `legalize::materialize` / `sidecar` (`src/legalize/Materialize.{h,cpp}`,
`SynthConfig.h`), the `synth` command's writer. Normative; code that disagrees is
drift unless the decision here changes first. **Not yet** marks a decision the code
does not follow today. The writer is a *rewriter* of the lowered IR into normalized,
semantically equivalent SystemVerilog; `clotho fmt` (formatter.md) is a respacer of
source text and shares nothing with it but possibly the output buffer.

## Contract

- One entry, `materialize(Module, const Result* = nullptr, SynthConfig = {})`, two
  paths over one printer and expression emitter:
  - without a `Result`: 1:1 structural translation — the region tree *is* the
    statement tree (`cond`→`if/else`, `switch`→`case`, `loop`→`for`), no analysis,
    no reordering;
  - with a `Result` (built with `Options::keep_guards`): each written signal's
    guarded list is rebuilt as a mux tree with implicit arms filled in. A comb
    signal's base renders as `'x`; a latch/flop's base is the previous value and is
    rendered as *nothing* (SV's omission), never `q = q`.
- A process the analysis rejected, or an expression the renderer does not cover, is
  emitted as a comment naming the reason, never as source that means something else.
- Acceptance is the round trip: render, re-lower, re-legalize, require identical
  classification (`tests/legalize_test.cpp`; 530/530 picorv32, 1676/1676 hazard3).
- The sidecar (JSON) carries what the text cannot: the `original path -> emitted
  path` name map and per-signal classification. Names come from the same
  computation the writer uses (`EmittedNames`), so the map is true by construction.
  Name fidelity is a hard requirement: downstream SDC, physical scripts and UPF key
  on hierarchical paths.
- `reg`/`wire` in 2005 is decided by store kind: a procedural store → `reg`, only
  continuous drivers → `wire`. `==?` from a lowered `casez` expands to a masked
  `===` (the pattern's z bits *are* the mask). Unsized literals are sized.
- Verilog-2005 compliance is checked in process: re-parse the output under slang's
  `LanguageVersion::v1364_2005` and require zero errors, over the corpus and both
  CPUs.

## Printer

- Precedence-aware, one output buffer, hand-rolled number formatting. The earlier
  fully-parenthesized `optional<string>`-per-node + `ostringstream`-per-constant
  printer ran at 128 MB/s (27 ms for 3.46 MB on hazard3, mostly brackets); target
  ≥500 MB/s and smaller output. **Not yet:** a memoized `can_render` pre-pass in
  place of `optional` threaded through nodes (`emit_fn` still returns `optional`);
  output to a caller-supplied sink (`std::string`, `FILE*`, span) so a large design
  is never fully resident.

## Structure retention

- Survive lowering: instance hierarchy (`InstanceScope`), process→instance, signal
  order, port direction, source locations, statement structure. Port connectivity
  survives *indirectly*: each connection is a one-store copy process, so the port
  map is reconstructed by recognizing single-store unguarded processes whose RHS is
  one signal load crossing a scope boundary, then eliding them.
- Do not survive: parameters (folded at elaboration; widths become literals — a
  deliberate normalization, so output is not re-parameterizable), generate blocks
  (folded into the parent; they survive only as `name[3]` substrings, so v1 emits
  unrolled instances with exact original names), definition identity (a module
  instantiated twice is lowered twice). Retaining generate scopes is frontend work,
  not emitter work.

## Hierarchy and config

- `Hierarchy::Flat`: one module, mangled paths; the fallback and test oracle, not
  the product. `Hierarchy::Instances` (default): one module per instance, port maps
  reconstructed, names exact. Every definition is per-instance.
- **Not yet:** `Hierarchy::Deduped` (instances whose process set and signal types
  hash identically share one definition); full fidelity needs definition-level
  lowering.
- `SynthConfig` is a plain defaulted struct, one field per contested decision.
  Today: `target` (`V2005`/`SV2017`, default SV2017) and `hierarchy`. **Not yet:**
  `materialize_mux_trees`, `emit_sidecar`, `emit_source_locs`, `indent_width`,
  `wrap_column` (the CLI's `--no-legalize`, `--sidecar` stand in), and
  `honour_full_case`/`honour_parallel_case` live on `legalize::Options`, not
  `SynthConfig`.

## Milestones

- Landed: precedence-aware printer, 1:1 structural path, `SynthConfig` + 2005
  target with the slang re-parse check, `Instances` with port-map reconstruction,
  sidecar.
- **Not yet:** `Deduped` by content hash (hazard3 emits one `hazard3_alu`, not one
  per instance).
