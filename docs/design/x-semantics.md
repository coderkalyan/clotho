# X semantics: simulation vs synthesis

The maintainer's decisions for stage S3 of `synthesis-and-lsp-scoping.md`: execute
both the LRM's X semantics and synthesis's, and make the divergence a measurable
product. Normative quotes are IEEE 1800-2023; `[INFERENCE]` marks a conclusion not
sourced. The baseline (section 1) is implemented; **everything under "Modes" and
after is Not yet: no `--x`/`--x-init` flag, no merge/bind machinery exists in `src/`.**
Code that disagrees with section 1 is a bug; the modes are a deliberate, gated
deviation (every mode except `lrm` sits behind a non-default flag, as PRINCIPLES.md
requires). Write the X-resolution table for every X-producing construct (div/mod by
zero, OOB select, uninitialized, contention, x/z literals) and record the deviation
before any of it lands.

## Baseline (`--x=lrm`, measured, matches Icarus 13.0)

- `if (x)` takes the else branch (`lower_predicate` = `RedOr`; `lower_cond` tests
  `must != 0`). `case (x)` matches no 2-state arm (falls to default, or holds), but
  matches an `x` item (case equality; `casez`/`casex` wildcards per LRM).
- `x ? a : b` is the bitwise **merge**: agreeing bits pass, others x
  (`lower_select`; 11.4.11, Table 11-20). Aggregates fall to Table 7-1.
- `posedge` fires on 0->x and x->1, not x->x or 1->x (`emit_edge_facts`).
  Arithmetic with any x is all x; controlling values hold (`0 & x` = 0, `1 | x` = 1).
- **Truth rule.** A condition is true iff any bit is a definite 1, even if other
  bits are x/z (`4'b010x` true, `4'b000x` false, `4'b0000` false). Grounded in 11.4.7
  (three-way classification: true / false / ambiguous truth value 1'bx) and 11.4.9
  Table 11-17 (a definite 1 forces the reduction OR to 1). Corroborated by
  `4'b010x ? 1 : 0` returning 1 (an ambiguous predicate would merge 1 against 0 to
  x). Sutherland 2005 and the 2006 "Gotchas" state the opposite ("no bits X or Z")
  and are wrong; only the 2013 DVCon statement is right. **Secondary literature is
  motivation only, never a specification:** semantics are pinned to normative
  clauses plus executable oracles.
- LRM wart, recorded: 12.4 says `if (expression)` equals `if (expression != 0)`, but
  `!=` is X-pessimistic (11.4.5), so `4'b010x != 0` is x. Informative and
  misleading, not an ambiguity.
- The trigger for any X control is `may & ~must` on the reduced predicate: exactly
  11.4.7's ambiguous case (`must != 0` true, `may == 0` false). Real conditions
  route through `FNe` and strings through `StrLen`+`RedOr`, both definite.
- A multi-bit-vector test pins both directions (`case_test.cpp`: `4'b010x` true,
  `4'b000x` false); an "any bit unknown => X" reduction would pass every 1-bit test
  and silently make every partially-X vector condition X-controlled.
- `?:` merge applies to integral results only. `real` and `string` arms return the
  common value when equal, else the type default (`0.0`, `""`; `lower_real_mux`,
  `lower_string_mux`), matching slang's evaluator (`ConditionalExpression::evalImpl`)
  and iverilog on `real`; verilator takes the false arm for a string (a deviation).
- **The asymmetry is the design space:** the LRM merges for `?:` (11.4.11) and falls
  through for `if` (12.4) on the same predicate.
- **Fullness rule (2-state).** A decision is judged as synthesised logic sees it: only
  2-state selector values need covering (an x/z item under plain `case` matches only an
  identical x/z, 12.5, so it covers no 2-state value), and a default assigned before
  the decision counts as full coverage (every path leaves each assigned variable
  assigned). The second clause is the latch-prevention mechanism: one rule serves both
  the fullness check and latches (use it in S6, do not implement twice).

## Synthesis semantics

- **Synthesis has no X.** It *consumes* don't-cares: each is bound once, during Boolean
  minimisation, to whichever constant minimises better, library-independent (Turpin,
  ARM 2003); one `default: y = 'x` can be several don't-cares, each bound
  differently, so the completion space is per-bit. Hence: X->0 is not synthesis-faithful
  (one biased completion; X->1 finds more bugs, active-high logic fires);
  per-evaluation randomisation models a circuit that cannot exist; bit-level X
  propagation is wrong as a synthesis model. **The faithful model: bind each X source
  once, at elaboration, to a constant, and behave as that constant.** This is Turpin's
  own proposal (sec. 6.1.2) and Verilator `--x-assign unique`; the novelty is only
  that it is a mode of one engine (below).
- Three divergences: (a) RTL X-optimism, one branch where hardware could take either
  (hides real bugs; the target); (b) minimisation binding (`bind` with N seeds samples
  the completion space); (c) gate-sim X-pessimism (`a & ~a` with `a=x` gives X though
  hardware gives 0): an artefact of lost correlation, **measure but do not chase**;
  follow Yosys (`opt_expr` folds equal-bit `$xor` to 0, x/z `$and`->0, `$or`->1,
  disabled by `-keepdc`). (a) and (c) must never be reported as one number: (a) is a
  missed bug, (c) a wasted afternoon.
- Turpin's tiers: 4-state sim (Clotho today), don't-care (synthesis), 2-state netlist
  sim, equivalence checking, 2-state formal (X a free variable, all completions: the
  gold standard). `merge` approximates tier 5 along exercised paths; `bind` samples one
  completion. Neither is tier 5. Formal equivalence is not "all completions": an RTL X
  is a don't-care, so a netlist realising any completion is correct `[INFERENCE]`.
- Constructs that differ under synthesis: `default: y = 'x` (don't-care); `casex`
  selector x (don't-care); `sel ? a : 'x` (undef mux input deleted, becomes `a`);
  incomplete `case` with `full_case`/`unique` (unspecified inputs become don't-cares);
  incomplete `case` without a directive (latch/hold, agrees).
- **The trap:** once X is bound to a constant, `=== 1'bx` is always false and
  `$isunknown` always 0, so `bind` silently disables the RTL self-checks that would
  detect what it models (Verilator folds `$isunknown` to 0). Clotho **must diagnose**
  `=== x`, `!== x` and `$isunknown` under `bind`, not answer false. 12.5.3's NOTE
  encourages dropping the X-trapping `default` with `unique`/`priority`: the standard
  itself works against RTL X detection.

## Modes

Candidate semantics for an ambiguous condition: **merge** (agreeing bits pass,
differing bits x), **force** (every variable the arms may write goes to x), **LRM**
(else branch), **value substitution** (Verilator: one frozen constant per X site per
run, never per evaluation, per source, generated `__Vxrand*` and measured).

- `--x=<mode>`: `lrm` (default; today), `merge` (ternary merge extended to `if`/`case`/
  edge blocks; finds X-optimism), `bind` (each X source bound once per run;
  synthesis-faithful; sample completions across seeds), `force` (any X control makes X
  every variable the arms may write; GLS triage; **later**, `merge` with the merge
  function replaced by constant x, deferred because it models a gate-sim artifact).
- `--x-init=<mode>`: `x` (default) | `0` | `1` | `rand` (bound per flop per run from the
  seed). A **separate axis**, because what a flop powers up to depends on the target
  (declared-init target: its declared value; fixed-constant target: 0, a declared 1
  only faked by inverting D and Q; ASIC: arbitrary but definite `[INFERENCE]`), and a
  flag that silently picks one is indefensible for the others. Verilator reached the
  same split (`--x-assign` / `--x-initial`).
- Both axes take a **scope specification** (module / instance / subtree x on/off, plus
  `(* clotho_x_off *)` per process); a scope lists only exceptions. Mandatory, since
  non-synthesisable models (clock generators, behavioural memories, CDC jitter) are
  legitimately X-ridden. **Avoid Verilator's footgun:** `--x-initial unique` is its
  compile-time default but `+verilator+rand+reset` defaults to 0, so a default build
  randomises nothing, silently.
- **Merge instruments three constructs**, not operators (expressions already follow the
  4-state tables): `if`, `case`, and edge-triggered `always` bodies. On an ambiguous
  condition (`may & ~must`), report the site, execute every allowed arm on its own state
  copy, and give each variable any arm may write the merge of the arms' results (or x for
  `force`); an arm that does not write contributes the prior value. A partially-unknown
  `case` selector enumerates its 2-state completions (selector `2'b0X` vs `00`/`01`/
  `default` considers only `00` and `01`; **`default` is never executed**, no completion
  reaches it). Branch merging does not repair expression-level pessimism
  (`(sel&a)|(~sel&b)` with `sel=x, a=b=1` is x under 11.4.8 though both completions give
  1; likewise `arr[x]` over equal elements): a separate repair.
- **Edge semantics need flip-flop inference (S6) first.** The body runs on any listed
  event and nothing says which is the clock, so merging every ambiguous edge makes an
  async-reset X look like a possible clock edge. With S6's clock/edge/reset/enable
  decomposition: `0->x` is a *possible* posedge (merge hold-Q with captured D), `1->x` no
  edge, `x->1` definite. Do not build edge X-prop before S6.
- **`bind`** is cheapest and most valuable: a frontend change (each X literal and
  uninitialized 4-state signal becomes a per-run constant), reusing the landed 2-state
  lowering (`two-state.md`) and narrow slot path, no backend merge machinery, 3x storage
  reduction. **`merge`** is expensive: detection is free (`may & ~must`) but the effect
  needs both arms' writes combined, i.e. a write log or shadow state (speculative
  execution) that must be checked against comb-fusion, thunk elision and parallel
  scheduling, not bolted on.

## Performance

**No speed argument for 2-state or `bind` is made until measured** (this project has
predicted a win from first principles and been wrong twice: S1's walk consolidation
measured zero; `domain-spec.md` was 4.7x on `xdomain` and +11% on picorv32). Storage
shrinks 3x (`{i2W, iW}` -> `{iW}`), relieving dTLB/page-walk pressure; compute savings
are single digits on realistic RTL. `merge`/`force` are slower (speculative writes,
per-bit tracking, tension with fusion/thunks), and may need more simulated time to reach
a defined state where `lrm`'s else branch settles `[INFERENCE]`.

## Received practice (verdicts)

- Random 2-state init instead of X: situational (best reset-bug finder, blind to other
  X-optimism; speed premise false). `casex`: bad bare (a stray X silently matches);
  fix is `case ... inside` / `==?` (RHS-only masking, so an X in the case *expression* is
  not masked); Clotho implements `InsideSet`/`WildEq`. `full_case`/`parallel_case`:
  bad ("most dangerous when they work"); the surviving use is inverse-case
  (`case (1'b1)` with `state[i]` items) plus a default assignment before the case.
- `unique`/`priority` are **not** a latch fix (the cause is incomplete output
  assignment, not item coverage), and severity is tool-defined: 12.4.2/12.5.3 say
  "violation report", never "error" (SV-3.1a's "run-time error" was struck to
  "warning"); `unique0` is exempt from the no-match check; reports may be compile-time.
- Init all registers to 0: bad (hides bugs; SV's X->0 shares the defect). Gate-level
  X-pessimism as "artifact": bad framing (instances are artifacts, the aggregate is
  meaningful). X in the `case` default: situational (best pure-RTL trap, swallowed by
  X-optimistic `if`, needs an assertion). GLS: the only complete catcher of X-optimism
  but needs a netlist and covers a fraction of tests; RTL X-prop is the first line.
- **38,490 versus 16** (Piper/Vimjam, DVCon 2012): X-optimism hits on one bus against
  hits on the real bug signals; no reviewed source quantifies X-prop's false-positive
  rate. The differentiated work is suppressing the noise and publishing the number.

## Free wins (no new semantics; Not yet)

1. Surface `unique`/`priority` violations as divergence findings (partial oracle,
   implementation-chosen severity, blind to latches). This makes glitch immunity
   **spec-required**: 12.5.3.1 says checks "shall be immune to false violation reports
   due to zero-delay glitches"; 12.4.2.1 defines evaluation at execution, deferral to
   Observed, a per-process violation report queue cleared at flush points (resumption
   from an event control/`wait`, `always_comb`/`always_latch` dependent-signal
   transition) and maturation in Observed. **Not yet:** maturation; Observed deferral
   alone still admits false reports.
2. Report the `if`-vs-`?:` asymmetry (statically detectable). 3. Report `case`
   X-selector reachability (`default` reachable under `lrm`, never under `bind`).
4. Diagnose `=== x`/`$isunknown` under `bind`. 5. Recommend `case ... inside`/`==?`
   wherever `casex` appears. 6. Record the 12.4 `!= 0` wart.

## Reducing report noise

Static cleanliness proofs (`may_x`) **do not reduce report counts**: a clean site has no
arriving X to report (the 38,490 are all `may_x`-true by construction), so elision buys
only instrumentation cost. Reducers by leverage: (1) **root-cause attribution** (group by
originating X source, report once with fan-out as multiplicity; a reporting fix, not an
analysis); (2) scope exemption; (3) time gating (suppress during reset, S6 says when it
releases); (4) **`observable` backward closure** (would anything visible differ if the
branch went the other way: the opposite direction to forward `may_x`, kills findings it
cannot); (5) X-pessimism repair (`a & ~a`, all-agree `arr[x]`: fewer X exist); (6)
write-set precision (`body_writes` in `DesignFacts`); (7) control-vs-data weighting (an X
in a clock enable or FSM next-state vs a datum) `[INFERENCE]`. Overhead reduction (elide
instrumentation at `may_x`-clean sites) funds 5 and 6 but is not a noise reducer.
Publish an instrumented/instrumentable ratio: a checker silently covering 40% of a
design is worse than none because it is trusted.

## Verification and differentiation

- `merge` against **Yosys `xprop`** (an open, ternary-exact, SAT-queryable pass: `sel?a:b`
  with `sel=x, a=b=1` gives defined 1; `a&b` with `a=x, b=0` gives 0): an executable
  oracle. `bind` against itself across seeds (disagreement is the finding; N bounds
  cost). `lrm` against Icarus. iverilog ignores `unique`/`unique0` overlap, so it is not
  an oracle for the overlap half (12.5.3 plus own tests). Where `may_x` proves a signal
  never-X, all modes must be byte-identical (whole-corpus invariant, like
  `--no-z-elision`).
- Not novel: the `bind` semantics. Differentiated: the first open-source **simulator**
  with selectable synthesis-faithful X semantics (Verilator has no X representation,
  Icarus is strict LRM, CXXRTL has no X, Yosys `xprop` is a formal netlist transform);
  `lrm` and `bind` run from one elaboration in one process so the divergence is
  computable; a measured false-positive rate; correct edge X-prop by S6 synergy.
- Open: does `merge` need speculative writes or is detect-only enough (evaluate both
  arms, never commit)? Must `merge` compose with comb-fusion/thunk elision or refuse
  explicitly? Is `force` worth it?
- Sequencing: `--x-init` + `bind` (frontend); the free wins; divergence report + seed
  discipline + false-positive measurement; `merge` after S6, verified against Yosys
  `xprop`; `force` only on demand.
