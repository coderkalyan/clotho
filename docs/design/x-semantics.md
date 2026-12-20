# X semantics: simulation vs synthesis

Normative quotes are IEEE 1800-2023; `[INFERENCE]` marks a conclusion not
sourced. Code that disagrees with section 1 is a bug.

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
  the fullness check and latches.

## Synthesis semantics

- **Synthesis has no X.** It *consumes* don't-cares: each is bound once, during Boolean
  minimisation, to whichever constant minimises better, library-independent (Turpin,
  ARM 2003); one `default: y = 'x` can be several don't-cares, each bound
  differently, so the completion space is per-bit. Hence: X->0 is not synthesis-faithful
  (one biased completion; X->1 finds more bugs, active-high logic fires);
  per-evaluation randomisation models a circuit that cannot exist; bit-level X
  propagation is wrong as a synthesis model. **The faithful model: bind each X source
  once, at elaboration, to a constant, and behave as that constant.** This is Turpin's
  own proposal (sec. 6.1.2) and Verilator `--x-assign unique`.
- Three divergences: (a) RTL X-optimism, one branch where hardware could take either
  (hides real bugs); (b) minimisation binding; (c) gate-sim X-pessimism (`a & ~a` with
  `a=x` gives X though hardware gives 0): an artefact of lost correlation.
- Turpin's tiers: 4-state sim (Clotho today), don't-care (synthesis), 2-state netlist
  sim, equivalence checking, 2-state formal (X a free variable, all completions: the
  gold standard). Formal equivalence is not "all completions": an RTL X
  is a don't-care, so a netlist realising any completion is correct `[INFERENCE]`.
- Constructs that differ under synthesis: `default: y = 'x` (don't-care); `casex`
  selector x (don't-care); `sel ? a : 'x` (undef mux input deleted, becomes `a`);
  incomplete `case` with `full_case`/`unique` (unspecified inputs become don't-cares);
  incomplete `case` without a directive (latch/hold, agrees).
- **The trap:** once X is bound to a constant, `=== 1'bx` is always false and
  `$isunknown` always 0, so `bind` silently disables the RTL self-checks that would
  detect what it models (Verilator folds `$isunknown` to 0). 12.5.3's NOTE
  encourages dropping the X-trapping `default` with `unique`/`priority`: the standard
  itself works against RTL X detection.

## Performance

**No speed argument for 2-state or `bind` is made until measured** (this project has
predicted a win from first principles and been wrong twice: S1's walk consolidation
measured zero; domain specialization, since removed, was 4.7x on `xdomain` and +11% on picorv32). Storage
shrinks 3x (`{i2W, iW}` -> `{iW}`), relieving dTLB/page-walk pressure; compute savings
are single digits on realistic RTL.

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
  rate.

## Reducing report noise

Static cleanliness proofs (`may_x`) **do not reduce report counts**: a clean site has no
arriving X to report (the 38,490 are all `may_x`-true by construction), so elision buys
only instrumentation cost.

## Verification and differentiation

- iverilog ignores `unique`/`unique0` overlap, so it is not an oracle for the overlap half
  (12.5.3 plus own tests).
