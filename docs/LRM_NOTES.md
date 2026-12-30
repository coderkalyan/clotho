# LRM notes

Where IEEE 1800-2023 is ambiguous, contradicts itself, or Clotho deliberately departs from it, the decision is listed here and recorded in full at the code that implements it. Each entry names the clause, states Clotho's reading, and points to where the reasoning lives.

Get a new note's number from `.github/scripts/reserve-lrm-note.py`, which needs write access to the
repository (without it, ask a maintainer to run it). Put the note next to the notes on the same
clause, not at the end, so that two pull requests do not edit the same lines.

## 1. Integer-to-string conversion of a negative value (6.16.11-6.16.14)

- `itoa(-5)` gives `-5`, while `hextoa`, `octtoa` and `bintoa` write the two's-complement bits:
  `hextoa(-256)` is `ffffff00`. 6.16 calls `hextoa` the "inverse of atohex", and `atohex` of
  `ffffff00` gives -256. Against it, `itoa` is then not the inverse of `atoi` for a negative value,
  since `atoi` reads no sign.
- x and z bits print as `$display` prints them, `1x0z` for `bintoa(4'b1x0z)`, and only leading
  zeros are dropped: the argument is a 4-state `integer`. Against it, 6.16 never mentions x.

Deviation: Clotho writes `-` and the magnitude, so `hextoa(-256)` is `-100`, and reads an x or z
bit as 0 (#741).

Ruled by the LRM judges (Inferred).

Code: `src/runtime/Strings.cpp` (`str_toa_base`). Tests: `tests/string_test.cpp` ("itoa family formats sign + magnitude per LRM 6.16.11-6.16.14").

## 2. `realtoa` precision (6.16.15)

The clause names no precision or format. Clotho prints at full round-trip
precision (`std::to_chars` with no precision argument) rather than at a fixed
number of significant digits.

Code: `src/runtime/Strings.cpp` (`rt_string_realtoa`). Tests: `tests/string_test.cpp` ("realtoa formats at full round-trip precision").

## 3. Unpacked union layout (7.3)

7.3 fixes a bit-level overlay only for packed unions. Clotho gives an unpacked
union one flat value as wide as its widest member, with every member overlaying
the least significant bits: a member select is a low part-select, and a write to
a narrower member leaves the bits above it untouched. Members must be integral.

Code: `src/lower/Types.cpp` (`lower_type`), `src/lower/SystemTasks.cpp` (`append_print_desc`). Tests: `tests/struct_test.cpp` ("unpacked union overlays members at the LSB (flat value, LRM 7.3)", "unpacked union: whole-union copy and nesting in an unpacked struct").

## 4. Reading an element that does not exist (7.4.5, 7.10.2, Table 7-1)

An out-of-range or x/z-indexed array read, and `pop_front` or `pop_back` on an
empty queue, yield the value Table 7-1 gives the element type: 0 for a 2-state
element and x for a 4-state one. A 2-state element never reads as x. In a constraint, an invalid
index is an evaluation error for every element type (note 268).

Code: `src/ir/llvm/StateLayout.cpp` (`store_slot_default`). Tests: `tests/lrm/packed_and_unpacked_arrays/invalid_constant_index`, `tests/lrm/packed_and_unpacked_arrays/invalid_write_out_of_bounds`, `tests/lrm/packed_and_unpacked_arrays/invalid_write_unknown_index`, `tests/lrm/queues/pop_empty_types`, `tests/lrm/queues/read_invalid_index`.

## 5. Out-of-range positions of an indexed array slice (7.4.5)

`a[i +: n]` and `a[i -: n]` expand position by position, and each position
follows the invalid-index rule on its own, as 11.5.1 does for a packed
part-select: a position outside the array reads the element default and drops
its write, while in-range positions are unaffected. An x or z bit in `i` makes
every position invalid, so the read is all default and the write does nothing.

Code: `src/lower/Expr.cpp` (`emit_indexed_slice_copy`, `materialize_indexed_slice`). Tests: `tests/lrm/packed_and_unpacked_arrays/invalid_slice_read`, `tests/lrm/packed_and_unpacked_arrays/invalid_slice_write`.

## 6. Overflowing a bounded queue (7.10.5)

7.10.5 says a write to a bounded queue behaves "exactly as if the queue were unbounded
except that if, after any operation that writes to a bounded queue variable, that
variable has any elements beyond its bound, then all such out-of-bounds elements shall be
discarded and a warning shall be issued", and 7.10.3 says `insert` or `push_front` on a
bounded queue deletes "the highest-numbered element" when the new size exceeds the bound.
Clotho keeps the first `bound + 1` elements, on every write: whole assignment (from a
queue, a dynamic or fixed array, a slice, a concatenation or pattern, a function result,
a task output copied back, a nonblocking assignment, an input formal's copy-in, an element
of a container of bounded queues), `push_back`, `push_front` and `insert`. So `push_front`
drops the old tail, `push_back` onto a full queue has no effect, and `insert` follows
the same rule. Every overflowing operation prints one run-time warning on stderr, never
suppressed, naming the queue (when it is a design variable) and giving the element count
it could not hold; Icarus Verilog also warns on each.

Code: `src/runtime/Sequence.h` (`apply_bound`), `src/runtime/Queue.cpp` (`rt_queue_drop_tail`), `src/runtime/Containers.cpp` (`rt_queue_append_range`, `rt_queue_assign`, `rt_queue_assign_dynarr`), `src/runtime/Reports.cpp` (`rt_queue_overflow_report`). Tests: `tests/queue_test.cpp` ("a bounded queue keeps its first N+1 elements on every write path"), `tests/lrm/queues/bounded_push_back_overflow`, `tests/lrm/queues/bounded_push_front_overflow`, `tests/lrm/array_locator_methods/find_all`.

## 7. Unknown elements in `min` and `max` (7.12.1)

7.12.1 does not say where an element with unknown bits ranks. The first element
seeds the result and a later one replaces it only when its comparison with the
result is a definite 1, so a later element with unknown bits never replaces the
result, and a tie keeps the earlier element.

Code: `src/lower/Containers.cpp` (`lower_array_iter_method`). Tests: `tests/array_locator_test.cpp` ("array min/max over 4-state elements skips unknowns").

## 8. Reduction of an empty array (7.12.3)

7.12.3 gives no result for an empty array. It is the operator's identity, in the type of the
result: `sum`, `or` and `xor` give 0, `product` gives 1 and `and` all ones. That is what the
standard gives elsewhere for combining nothing, as `x ** 0` is 1, and only these values let an
array be split anywhere and the two results combined. Against it, Table 7-1 is the standard's value
where there is nothing, though it is for reading a missing entry.

Deviation: every reduction of an empty array returns 0 (#737).

Ruled by the LRM judges (Inferred).

Code: `src/lower/Containers.cpp` (`lower_array_iter_method`). Tests: `tests/array_locator_test.cpp` ("array reduction of an empty array is zero").

## 9. Inertial delays of assignments, gates and nets (10.3.2, 10.3.3, 28.4, 28.16)

A delayed continuous assignment updates its net in the Active region, not in the
NBA region where a procedural `<= #d` commits. Clotho commits the delayed value
when the timing wheel reaches that time step, before any Active-region process
runs, so every process in that time step reads the new value of a whole signal. A
target that a process writes from the committed value (a resolved net, a select, a
concatenation, a stream, or a value that is not packed bits) takes it in the Active
region, in no order with the other processes of the time step.

- The "current left-hand side value" of 10.3.3 is what this assignment last drove, not the resolved
  net: with `assign #5 w = a;` beside a stronger driver, a change of `a` that the other driver hides
  still reaches this assignment's output and shows when that driver lets go. 10.3.2 says a new value
  "shall be assigned". Against it, "left-hand side value" names the net.
- Gates drop pulses shorter than their delay, as assignments do, comparing with the gate's own
  output. 30.7 makes "the inertial delay model" the default for module paths. Against it, the steps
  of 10.3.3 stand under continuous assignments, and 28.4 to 28.9 do not mention pulses.
- Net delays drop them too, bit by bit: with `wire #(10,2) w;`, a 5-unit pulse from its driver
  leaves `w` 0. Keeping every change would leave `w` at 1 while its driver is 0, against 6.6, and
  6.6.7 has each element of a logic vector net "resolved and updated independently"; 10.3.3 denies
  per-bit delays only to an assignment "included in the declaration". Against it, 10.3.3 has "any
  value change" on the net delayed.

Ruled by the LRM judges (Inferred).

Code: `src/ir/llvm/DesignEmitter.h` (`inertial_sigs_`), `src/ir/llvm/Scheduler.cpp` (`emit_active_run`), `src/lower/Nets.cpp` (`add_delayed_assign`). Tests: `tests/lrm/continuous_assignments` (`delay_after_cancel`, `delay_same_value`), `tests/continuous_assign_delay_test.cpp`.

## 10. Re-forcing a forced variable (10.6.2)

A second `force` on a variable supersedes the first, so a later change to the
first force's right-hand side does not reach the variable. Each textual force
site has its own id, and only the site whose id is current drives the variable.

Code: `src/lower/Lowerer.h` (`PcaSiteIds`). Tests: `tests/lrm/procedural_continuous_assignments/release_after_two_forces`. Design: `docs/design/force-release.md` (Model).

## 11. Keyed assignment pattern over a descending packed array (10.9, 7.4.1)

In `logic [3:0][7:0]` key 0 names the least significant byte, so `'{0:x, 3:y}`
puts `y` at the most significant end. An integer type with a predefined width is
selected from as a packed array with a `[n-1:0]` dimension (7.4.1), so `'{31:1}`
of an `integer` sets bit 31 (#748). slang orders a keyed pattern's elements by
ascending index and puts the lowest at the most significant end, which is wrong
for a descending array, so Clotho reverses the element order there, and slang's
constant evaluation reverses it the same way. Positional and replicated patterns
stay in source order.

Code: `src/lower/Assign.cpp` (`lower_packed_pattern`), `patches/slang-const-eval-keyed-pattern.patch`.
Tests: `tests/lrm/assignment_patterns/packed_array_elements`, `tests/assign_pattern_test.cpp`
("keyed pattern over an integer type fills bits from the MSB (LRM 7.4.1)").

## 12. Assignment-pattern lvalue member widths (10.9)

10.9 requires each member of an assignment-pattern lvalue to have the same number
of bits as its right-hand element. Deviation: Clotho does not enforce that, and a
mismatched member truncates or extends exactly as the plain assignment the
pattern stands for. Not gated.

Code: `src/lower/AssignTarget.cpp` (`write_pattern_from`). Tests: `tests/assign_pattern_test.cpp` ("assignment-pattern lvalue: per-element width truncates like an ordinary assignment").

## 13. Equality of unpacked aggregates with unknown members (11.2.2, 11.4.5)

`==` and `!=` on unpacked structs, unpacked arrays and queues fold the
per-member logical equality: a definite mismatch in any member gives 0,
otherwise an unknown member gives x, otherwise 1. Queues and dynamic arrays of
different sizes compare as a definite 0, as do nested arrays split differently: no
value of an x bit makes the sizes equal, and 11.4.5 gives x only when "the relation
is ambiguous". Against it, 11.4.5 also says the operators "compare operands bit for
bit". So do associative arrays with different sets of keys,
whatever their elements hold: `num` and `exists` can see a missing entry, and a
key is never unknown (7.8.4). A default value is not an entry. Not implemented
for associative arrays with 4-state elements, whose comparison is refused (#109).

Elements of two arrays pair by position from the left, not by index: with `int a[0:2]` and
`int b[2:0]`, `a == b` is 1 after `b = a`, and the element-by-element merge of 11.4.11 pairs the
same way. 6.22.2 makes arrays with other bounds equivalent, and 7.6 determines correspondence "by
the left-to-right order of elements". Against it, 7.6 says so of assignment, not of `==`.

Ruled by the LRM judges (Inferred).

Code: `src/ir/Ir.h` (`AggEq`), `src/ir/llvm/Ops.cpp` (`lower_agg_eq`). Tests: `tests/lrm/structures/compare_whole`, `tests/lrm/structures/compare_unknown`, `tests/lrm/packed_and_unpacked_arrays/equality_unknown`, `tests/lrm/packed_and_unpacked_arrays/equality_nested`, `tests/lrm/queues/equality_unknown`, `tests/lrm/queues/equality_value`, `tests/lrm/queues/equality_size`.

## 14. Short-circuit of `->` (11.3.5)

11.3.5 lists `->` with the short-circuit operators, so `a -> b` skips evaluating
`b` when `a` is a definite 0. `<->` is not on that list and 11.4.7 evaluates each
of its operands exactly once, so its right operand always runs.

Code: `src/lower/Expr.cpp` (`lower_short_circuit`). Tests: `tests/function_test.cpp` ("-> short-circuits but <-> always evaluates its right operand").

## 15. `0 ** <negative>` in a 2-state result (11.4.3, 6.3.1)

Table 11-4 gives x for `0 ** n` with a negative `n`. A 2-state result converts
that x to 0 as 6.3.1 does for any 4-state value, and a 4-state result keeps the
x.

Code: `src/ir/llvm/Ops.cpp` (`lower_pow`). Tests: `tests/lrm/arithmetic_operators/power_operand_kinds.sv`, `tests/lrm/arithmetic_operators/power_zero_base_negative_exponent.sv`.

## 17. Strings in conditions and logical operators (12.4, Table 11-1)

The LRM does not define the truth of a string. The condition of an `if`,
`while`, `for` or `?:` is true when the string is non-empty. `!` on a string is
rejected, because 6.16 and Table 6-9 give a string no Boolean test. Table 11-1 alone does not
settle it: strings have relational operators that it does not give them.

Code: `src/lower/Statements.cpp` (`lower_predicate`), `src/lower/Expr.cpp` (`lower_unary`). Tests: `tests/string_test.cpp` ("if on a string tests emptiness", "ternary with a string condition selects by emptiness"), `tests/lrm/logic_operators/illegal_string_negation`.

## 18. `unique` and `priority` violation reports (12.4.2, 12.5.3)

12.4.2 and 12.5.3 defer a violation report to the Observed region, and 12.4.2.1
(which 12.5.3.1 applies to `case`) discards a pending report when its process reaches
a violation report flush point first: a resume after suspending on an event control or
`wait`, or an `always_comb` / `always_latch` resumed by a dependent signal. These are
the first two flush points of 16.4.2; its third, disabling the process's outermost
scope, is not one for violation reports: a report whose process is disabled still
matures in the Observed region, though a deferred assertion's report is dropped there
(16.4.4). The two share one generation counter per process; a `disable` bumps its
high half, which a violation report ignores. Clotho queues the report and issues it in the Observed region, and drops it if its thread
reached a flush point meanwhile: an activation start, or a resume from an
event control or `wait`, including one inside a task or function-called task the
thread entered (the generation travels with the call). So a
zero-delay glitch of the condition reports nothing, as a deferred assertion's does.
A fork child is a thread of its own and flushes its own reports. Not gated. The
resumes from `wait fork` and `wait_order` are flush points too when the process was
suspended, as note 54 says.
Deviation: Clotho keeps a `unique` or `priority` report across them (#704). A `unique` or `priority` case that takes its
`default` matches, and has no no-match violation: 12.5.3 says of these checks that "it is
not necessary to code a default case to trap unexpected case values".

Code: `src/ir/llvm/SystemTasks.cpp` (`lower_case_viol`, `gen_global`), `src/runtime/Reports.cpp` (`rt_observed_case_violation`, `rt_observed_flush`, `rt_gen_cell_alloc`), `src/lower/Statements.cpp` (`DeferredAssertionScan`), `src/lower/Timing.cpp` (`flush_deferred_on_resume`). Tests: `tests/case_test.cpp` ("priority case: Observed-region report is stamped with the settled instant", "unique / priority report: ..."). Oracle: LRM-derived; iverilog ignores `unique` and cannot parse `unique if`.

## 19. `case` with a real selector (12.5)

12.5 words case matching as a bit-for-bit `===`, which Table 11-1 does not allow
on a real operand. A real has no x or z bit to tell `===` from `==`, so Clotho
matches a real selector with each label by IEEE-754 equality: `-0.0` matches
`0.0` and a NaN matches no label. slang rejects `casez` and `casex` over a real
selector, and Clotho keeps that rejection.

Code: `src/lower/Statements.cpp` (`real_case_label_pred`). Tests: `tests/case_test.cpp` ("case with a real selector compares by value"), `tests/real_test.cpp` ("casez / casex over a real is rejected").

## 20. Dynamic arrays, queues and associative arrays as inputs (13.5)

These containers are values, so an `input` formal of one of their types gets a
deep copy at the call, and the callee's writes, resizes and deletes never reach
the caller's container.

Code: `src/ir/llvm/Subroutines.cpp` (`emit_copyin`), `src/ir/llvm/Values.cpp` (`assign_value`). Tests: `tests/lrm/array_assignment_and_arguments/arg_value_callee`, `tests/lrm/array_assignment_and_arguments/arg_value_callee`, `tests/lrm/associative_arrays/arg_by_value`.

## 21. Immediate `cover` (16.3)

An immediate `cover` runs its pass action when its expression is true and does
nothing when it is false. The LRM gives it no statistics format, so Clotho counts the
hits (the expression found true) of each site, per instance, and lists them in the
`--coverage` report; a deferred `cover #0` / `cover final` counts at maturation, so a
hit a later activation of its process supersedes is not one. `cover property` and
`cover sequence` list attempts and matches. 16.3 also requires an immediate cover's "Number of times
evaluated", and 16.14.3 a property cover's "Number of times succeeded because of vacuity".
Deviation: Clotho lists neither (#706). The report layout is Clotho's. Without
`--coverage` nothing is printed.

Code: `src/lower/Assertions.cpp` (`lower_immediate_assertion`, `lower_deferred_assertion`, `add_cover_report`), `src/lower/SvaMonitor.cpp` (`emit_cover_attempt`), `src/runtime/Reports.cpp` (`cover_file`, `cover_sites_write`). Tests: `tests/lrm/immediate_assertions/cover_action`, `tests/coverage_test.cpp` ("coverage: an immediate cover counts its hits ..."). Design: `docs/design/functional-coverage.md` (Cover statements).

## 22. `disable` of a procedure's outermost block (16.4.4)

Disabling the outermost scope of a procedure drops its pending deferred
assertion reports, and they are never reported. The `disable` bumps the
procedure's report generation exactly as an activation start does, which makes
every queued report stale.

Code: `src/ir/Ir.h` (`DeferFlush`). Tests: `tests/loop_test.cpp` ("a fork child's disable of the outermost block drops its deferred reports"), `tests/lrm/disable/deferred_outermost`.

## 23. One verdict per assertion attempt (16.12.1)

The LRM does not say whether an attempt whose antecedent matches more than once
owes one verdict or one per obligation. Clotho gives the attempt one: it fails at
its first failing obligation and passes when all of its obligations have passed,
and `cover property` counts attempts, not obligations. A vacuously true attempt has one verdict too and runs the pass statement once. Deviation: a
monitor on the counted discipline reports per obligation, because a counted obligation has no
bounded lifetime to carry an attempt id through.

Code: `src/lower/Lowerer.cpp` (`attempt_ring_size`). Tests: `tests/lrm/concurrent_statements/implication_one_result`, `tests/sva/diff_attemptverdict.sv`, `tests/sva/diff_multimatch.sv`. Design: `docs/design/concurrent-assertions.md` (What this document does not establish).

## 24. Attempts that share an obligation (16.14.1)

16.14.1 evaluates the consequent once per antecedent match, so attempts whose
matches end in the same cycle share one obligation and are each still owed a
verdict. Clotho tells them apart with attempt ids, or with per-state counts on
the counted discipline, and reports each. An antecedent with no bounded longest
match is refused rather than under-reported, and an abort over a multi-cycle
antecedent resolves every attempt in flight.

Code: `src/lower/Lowerer.cpp` (`attempt_ring_size`), `src/lower/SvaMonitor.cpp` (`emit_counted_step`), `src/Sva.cpp` (`abort_on`). Tests: `tests/sva_test.cpp` ("many attempts resolving in one cycle are reported once each", "goto and non-consecutive repetition in an antecedent are refused", "an abort over a multi-cycle antecedent resolves every attempt in flight"). Design: `docs/design/sva-property-layer.md` (Why Tier B needs a different discipline, and what it is).

## 25. `$urandom` generator (18.13)

18.13 requires a deterministic, per-thread stable generator but leaves the
algorithm open. Each process and spawned child owns a xoshiro256++ state, seeded
through splitmix64 from its process index, a draw of its parent's stream, or the
`$urandom(seed)` argument. A function or task draws from its caller's state, and
`shuffle` draws from the process's stream.

Code: `src/runtime/Random.cpp` (`rt_urandom_seed`). Tests: `tests/sysfunc_test.cpp` ("$urandom is a deterministic per-process stream (pinned)", "two processes each get an independent $urandom stream"), `tests/array_ordering_test.cpp` ("dynamic array + queue shuffle is a stable permutation").

## 26. `randcase` weight sum (18.16)

18.16 forms the weight sum with unsigned addition at the widest weight's
precision. Clotho applies that literally, so a sum that does not fit wraps
(`8'd200 + 8'd100` is 44 in 8 bits, and the first branch always wins). "If all randcase_items
specify zero weights, then no branch is taken" (18.16), so a sum that wraps to zero takes the first
branch with a nonzero weight. Deviation: Clotho takes no branch for such a sum. The same holds past 32 bits: `64'hFFFF_FFFF_FFFF_FFFF
+ 64'd2` is 1, and a negative `longint` weight is its unsigned value.

The draw over a sum of at most 32 bits is one `$urandom_range(sum - 1, 0)`. A wider
sum takes the multi-draw scheme 18.16 names ("multiple calls to `$urandom_range()`
to handle numbers greater than 32 bits") without fixing it: `ceil(width / 32)`
`$urandom` words are stitched, masked to the bit length of `sum - 1` and redrawn
while the result is not below the sum, which keeps the split exactly uniform. The
draw count is then data-dependent (under two attempts on average) but a function of
the process stream alone, so it stays thread-stable. `randsequence` rule weights share the draw, but
18.17.1 makes a probability "proportional to its specified weight" with no precision rule, so their
sum does not wrap. Deviation: Clotho forms that sum as for `randcase`, so it wraps.

Code: `src/lower/Random.cpp` (`lower_randcase`, `emit_weight_draw`). Tests: `tests/lrm/randcase_and_randsequence` (`rc_sum_precision`, `rc_weight_unsigned`, `rc_wide_weights`), `tests/randsequence_test.cpp` ("randsequence rule weights wider than 32 bits (LRM 18.17.1)").

## 27. `$bits` of a string (20.6.2)

`$bits` of a `string` is evaluated at run time as 8 bits per current character,
so the empty string gives 0.

Code: `src/lower/SystemTasks.cpp` (`lower_bit_query`). Tests: `tests/lrm/query_functions/bits_string.sv`.

## 28. Severity report layout (20.10)

The LRM requires a severity report to name the file and line of the call, the
hierarchical name of the scope the call is made in, and the simulation time, but
fixes neither their order nor the words around them. `$info`, `$warning`,
`$error`, `$fatal` and the default failure report of an assertion (16.3, 16.14,
16.17) each write a single line,
`<LABEL>: <file>:<line>: <scope> at <time>[: <message>]`, to stderr after
flushing stdout. `<scope>` is what `%m` prints at the same place: the instance
path, then the enclosing task, function, named block or assertion label (23.6).
`<time>` is written as the `$finish` banner writes it, and `: <message>` is left
out when the call has none. The default failure of an assertion is a `$error`
made in the assertion's own scope, so a labelled `ap: assert ...` reports
`top.ap`; iverilog reports `top` for it. The instance's path is read from the
instance and joined to the text around it only when the line is issued, so a
call site that does not report builds no banner.

`$fatal` "terminates the simulation with an error code" (20.10): the run ends
with exit status 1, after its `final` blocks, whatever its finish number.
`$finish` of any level, `$error`, `$warning` and a failed assertion leave the
status 0.

Code: `src/runtime/Reports.cpp` (`severity_line`, `rt_severity`), `src/lower/Lowerer.cpp` (`emit_report`). Tests: `tests/severity_test.cpp` ("severity tasks render label + formatted message to stderr", "a labelled immediate assertion's report names the label"), `tests/exit_status_test.cpp` ("exit status: $fatal ends the run with status 1, whatever its finish number").

## 29. `$system` (20.17.1)

Deviation: `$system` runs a shell command, so Clotho refuses it at compile time by
default. `--allow-system const` admits a command that folds to a constant at
elaboration and `--allow-system full` admits any command. The function form
returns the `system()` value unchanged, so its encoding is the C library's.

Code: `src/lower/SystemTasks.cpp` (`lower_system_call`). Tests: `tests/system_test.cpp` ("$system is refused at compile time without --allow-system", "$system const tier requires a constant command string", "$system function form returns the raw system() status").

## 30. `-` flag and leading `0` in a format specification (21.2.1.2)

Specifiers parse as `% [-] [width] [. precision] conv`. Deviation: `-`
left-justifies the field with trailing spaces, although the LRM defines no such
flag. Not gated. A leading `0` belongs to the width (`%0d` is the minimal form),
so the integer conversions have no zero-pad flag, while the real conversions read
it as C's zero-pad flag.

Code: `src/runtime/Format.h` (`parse_format_spec`, `FormatSpec`), `src/runtime/Format.cpp` (`render_arg`). Tests: `tests/display_test.cpp` ("left justification").

## 31. Explicit field width on `%h`, `%o` and `%b` (21.2.1.2)

In the clause's examples, `%3h` of `32'h5` prints `005`. A width given in the
format overrides the automatic sizing: Clotho reduces the value to its minimal digits, zero-pads it
to the width, and never truncates.

Code: `src/runtime/Format.cpp` (`render_arg`). Tests: `tests/lrm/display_formatting/field_width_numeric.sv`, `tests/lrm/display_formatting/field_width_string.sv`, `tests/lrm/display_formatting/wide_vectors.sv`.

## 32. `%p` output (21.2.1.6)

An integral leaf prints as unformatted decimal, and the members of an unpacked
struct print by name, as in `'{a:171, b:42}`. White space between elements is
the implementation's, and Clotho separates them with `, `. A tagged union whose
tag is x, z or names no member has no valid member, so its whole value prints as
one decimal leaf.

Code: `src/lower/SystemTasks.cpp` (`append_print_desc`), `src/runtime/Pattern.cpp` (`rt_format_p`). Tests: `tests/display_test.cpp` ("%p renders unpacked aggregates as assignment patterns (LRM 21.2.1.6)"), `tests/struct_test.cpp` ("%p of a tagged union whose tag is x falls back to the flat value"), `tests/lrm/display_formatting/pattern_struct.sv`. Design: `docs/design/data-model.md` (tagged unions).

## 33. Leading NUL bytes under `%s` (21.2.1.7)

A packed `%s` operand drops its leading 0x00 bytes, as the clause's text and the
21.2.1.1 example require. A 0x00 byte after the first non-zero byte prints as a NUL: "leading
zeros are never printed", and these are not leading, so each 8 bits print as their character.
Against it, a NUL is no character of a SystemVerilog string; `$sformatf` and assignment to a
`string` variable drop it per 6.16 (`store_string_value`, `SFormatFunction::eval`).

Ruled by the LRM judges (Inferred).

Code: `src/runtime/Format.cpp` (`render_arg`, `append_s_text`), `patches/slang-sformat-interior-nul.patch`. Tests: `tests/lrm/display_formatting/string_integral.sv`, `tests/lrm/display_formatting/field_width_string.sv`, `tests/display_test.cpp`.

## 34. `$fread` reaching end of file inside an element (21.3.4)

The clause does not say what the unread bytes of a partly read element hold.
Clotho packs the bytes it read into the high end of the element and zero-fills
the rest; the return value counts the bytes read. Zero-fill follows the clause's
"The data loaded from the file are taken as 2-value data ... It is not possible
to read a value of x or z using $fread": an element `$fread` writes holds only 0
and 1. iverilog 13 keeps the unread bits' old value, so a 9-bit `9'bx` with one
byte left reads `1xxxxxxxx` there and `100000000` here.

Code: `src/runtime/Io.cpp` (`rt_fread`). Tests: `tests/llvm_backend_test.cpp` ("$fread into a memory with elements wider than 64 bits").

## 35. Program implicit `$finish` with woken work pending (24.3)

The LRM does not say whether work that the last program `initial` woke, such as
an `always` block sensitive to a variable it stored, runs before the implicit
`$finish`. Clotho stops at once and empties the run queues exactly as an explicit
`$finish` does, so that work does not run.

Code: `src/ir/llvm/Scheduler.cpp` (`emit_program_end`), `src/ir/llvm/SystemTasks.cpp` (`lower_finish`). Tests: `tests/lrm/programs/finish_drops_slot`.

## 36. Re-export through `export p::*` (26.6)

A package's own imports are not visible through a further import of that package
unless it exports them. `export p::*` exports "all declarations that were actually imported from"
`p` at package level: by an explicit import, referenced or not, or by a wildcard import that a
reference used. What only a function of the package imported is not exported (26.6, 26.3). Clotho takes this resolution from
slang as it is, and the fully general case has no independent confirmation.

Tests: `tests/lrm/packages` (`not_exported_wildcard`, `export_package_star`).

## 37. Weak L and H results of three-state gates and MOS switches (28.6, 28.7)

Tables 28-5 and 28-6 give L (0 or z) or H (1 or z) for an x or z control.
Deviation: Clotho has no strength model, so these results are x. Not gated. A MOS
switch still passes a z data bit through as z.

Code: `src/lower/Nets.cpp` (`gate_tristate_value`). Tests: `tests/lrm/gates_and_switches` (`enable_gate_values`, `mos_values`).

## 38. MOS switch strength (28.13, 28.14)

Deviation: Clotho has no strength on a net's value, so a MOS switch drives strong
whatever its data input carries (28.13), and `rnmos`, `rpmos` and `rcmos` do not
reduce it (28.14, Table 28-8). That is exact when nothing the strength could be
compared with is there, so it is gated: `check_mos_switch_strength` propagates the
strength levels a switch can output (a net's levels are any level when a driver of
it has an explicit weak or pull strength, it is a pullup / pulldown target or a
tri0 / tri1 net, otherwise strong plus what the switches driving it output) and
refuses a switch whose output net is resolved against another driver or a weak pull
unless the strengths order as strong does: every switch on the net outputs exactly
strong, or the switches are the net's only drivers and output one single level, or
the switch is its net's only driver. A data input that is not a net, or a net
reached through an input or output port, is strong: Clotho models those port
connections as continuous assignments (4.9.6, 23.3.3), which reset the strength;
a simulator that collapses the nets (23.3.3.7) keeps it, and so can differ. An
inout port aliases the net, so its strength is kept.

Code: `src/lower/Nets.cpp` (`mos_switch_of`, `lower_cmos_switch`). Tests: `tests/lrm/gates_and_switches` (`mos_values`, `cmos_known_controls`).

## 39. Delay with an unknown bit (9.4.1)

9.4.1 reads a delay that "evaluates to an unknown or high-impedance value" as a
zero delay, and does not say whether a value with only some bits x or z is
unknown. Clotho reads any x or z bit as making it so, as 11.4.4 does for an
operand that "contains an unknown (x) or high-impedance (z) value", so
`#(4'b1x01)` waits 0 and not the 9 its known bits spell. The rule covers every
delay form, though only the procedural delay control states it: the
intra-assignment delay (9.4.5) and the `->>` delay (15.5.1) are that control,
and the continuous-assignment, gate and net delays (10.3.3, 28.16) take the same
`delay_value` without restating it. A compile-time unknown nonblocking
intra-assignment delay is a plain `<=`, as a compile-time `#0` is.

Code: `src/lower/SystemTasks.cpp` (`scaled_delay`), `src/lower/Assign.cpp` (`intra_nb_delay_is_const_zero`). Tests: `tests/lrm/delays_and_wait/delay_unknown_value.sv`, `tests/lrm/intra_assignment_timing/unknown_delay.sv`, `tests/lrm/delays_and_wait/delay_unknown_value`, `tests/continuous_assign_delay_test.cpp`, `tests/gate_test.cpp` and `tests/net_delay_test.cpp` (one case each). Oracle: iverilog 13 for the procedural, intra-assignment, `assign` and gate forms; it implements no net delay and no `->>`.

## 40. Sign and range of a `%t` operand (21.2.1.1, 20.4.3)

Table 21-1 describes `%t` only as "Display in current time format", and 20.4.3
says what `$timeformat` sets (units, precision, suffix, minimum width); neither
says what a negative operand prints, or a time too large to count. Clotho reads
the argument as the value it is: a negative signed or real operand is a negative
time, written with a `-` that counts toward the field width, as for `%d`. The
sign is the operand's signedness, not its top bit, so an unsigned all-ones
operand stays positive. A constant and a runtime format string print the same
text, and so does iverilog.

A real operand is rounded once, from its exact value, to the digits shown, ties away from zero:
3.14.1 rounds delays only, and "The time precision does not cause rounding of these values"
(20.3.1). Against it, 3.14.1 says "time values" are accurate to within the precision. Ruled by the
LRM judges (Inferred).

A time whose tick count (the operand times the module's ticks per unit) does not
fit 63 bits is shown as the largest count of its sign, +-(2**63 - 1) ticks, for an
integral operand of any width and for a real alike, as a real delay beyond that
count saturates (`saturating_ticks`), instead of keeping the low 64 bits of the
product. iverilog prints the exact count. An operand with an x or z bit has no
count at all: note 41.

Code: `src/lower/Assign.cpp` (`scale_to_ticks`), `src/lower/SystemTasks.cpp` (`saturating_ticks`), `src/runtime/Format.cpp` (`render_time`, `render_time_real`, `coerce_dyn_arg`, `integral_time_ticks`). Tests: `tests/llvm_backend_test.cpp` ("%t of a negative operand prints its sign in a constant and in a runtime format", "%t of a time beyond 2**63 ticks saturates in a constant and in a runtime format"), `tests/real_test.cpp` ("a real delay beyond 2**63 ticks saturates instead of wrapping into an early event").

## 41. `%t` of an operand with an x or z bit (21.2.1.3, 20.4.3)

21.2.1.3 gives the rules for displaying an unknown or high-impedance value only
for `%d`, `%h`/`%x`/`%o` and `%b`; Table 21-1 and 20.4.3 say nothing for `%t`.
`%t` writes a decimal number, so Clotho applies the `%d` rule to it: the whole
number is replaced by one character, `x` when every bit of the operand is x, `z`
when every bit is z, `X` when some bit is x but not every one is, `Z` when some
bit is z and none is x. The `$timeformat` suffix and minimum field width (or an
explicit width) still apply, so under `$timeformat(-9, 2, " ns", 12)` an unknown
operand prints `        x ns`. No known number is ever printed for an unknown
value, and the precision and the unit conversion have nothing to act on. A
constant and a runtime format string print the same text.

iverilog is not followed: it prints the character as the last digit of the
number, scaled by the unit conversion and padded to the precision (`x000`,
`x.00 ns`, `0.00x`), and for a finer unit than the display unit it prints a known
`0 ns` for an unknown value.

Code: `src/runtime/Format.cpp` (`unknown_decimal_char`, `render_arg`, `coerce_dyn_arg`), `src/lower/Assign.cpp` (`scale_to_ticks`). Tests: `tests/llvm_backend_test.cpp` ("%t of an operand with an x or z bit prints one character, in a constant and in a runtime format").

## 42. Implicit return variable of a static function (13.4.1, 13.4.2, 6.21)

13.4.1: "The function definition shall implicitly declare a variable, internal to
the function, with the same name as the function." 13.4.2: "Functions defined
within a module, interface, program, or package default to being static, with all
declared items being statically allocated. These items shall be shared across all
uses of the function executing concurrently." 6.21 gives a static variable the
whole simulation as its lifetime and initializes only an automatic one "on each
entry to the call"; 6.8: "A variable shall store a value from one assignment to
the next". No clause resets the variable when a static function is entered, and
13.3.2 says in so many words that a static task's variables "shall retain their
values between invocations". So Clotho gives the implicit variable of a static
function its type's default value once and keeps it from call to call:
`function int g(int x); g = g + x; endfunction` returns 5 and then 10 for two calls
with 5, a recursive call finds what the call below it left, and each instance of a
module has its own. An `automatic` function, a function of an `automatic` module and
every class method (8.6; 8.10: a `static` method's lifetime is that of the method
within the class, not of its variables) start the variable afresh on every call.

`return expr;` hands the caller `expr` and does not write the variable. 13.4.1 only
says the `return` statement "shall override any value assigned to the function
name", and never says it assigns it, so `function int h(int x); if (x < 0) return
100; h = h + x; endfunction` returns 5, 100, 10 for `h(5)`, `h(-1)`, `h(5)`.

A constant function call is evaluated by slang at elaboration with fresh variables
on every call (13.4.3), which leaves the simulation-time variable alone, as the
LRM says: `localparam P1 = g(5), P2 = g(5)` is 5 and 5, and the first run-time
`g(5)` still returns 5.

The variable only gets storage that outlives the call where the entry value can be
seen: a read of it, or the end of the body, on a path that has not overwritten the
whole variable first, or a function that can be re-entered through its own body.
Any other function behaves identically with a fresh cell per call and keeps it.

iverilog 13 and Verilator 5.050 reset the variable on every call (iverilog keeps a
queue return value and resets an `int`), so neither is followed.

Code: `src/lower/Subroutines.cpp` (`declare_static_return`, `implicit_return_ref`, `build_function`), `src/lower/Scans.cpp` (`static_return_needs_storage`). Tests: `tests/lrm/functions` (`static_return_retained`, `automatic_return_fresh`, `return_keeps_variable`, `constant_no_carryover`).

## 43. Port coercion to inout (23.3.3.1)

"A port that is declared as input (output) but used as an output (input) or inout may be coerced to inout. If not coerced to inout, a warning shall be issued." Clotho copies the value across an input or output port (23.3.3: "a continuous assignment from source to sink") and does not coerce by default. A coerced port makes its inner and outer net one net, so a copy and a coercion differ only where a value travels against the port's direction. A net port is therefore an error, not a warning, in exactly two cases:

- an **input** port whose net the module drives itself (an `assign`, a gate output, a child's output port): the outer net sees that driver when coerced and does not when copied;
- an **output** port whose outer net has other drivers (another assignment, gate or output port reaching the same bits, or the pull of a `tri0` / `tri1` / supply net), when the module **reads** its own net: it sees the resolved value when coerced and only its own drivers when copied. "The same bits" is decided as the driver tracking decides it: constant and genvar selects of a packed, multi-dimensional or unpacked-array net (an element, a part select, an indexed `+:` / `-:` select) are told apart per instance, so the instances of a generate loop that each drive their own slice of one net, as basejump_stl's `bsg_wormhole_concentrator_in` does with `.data_o(fifo_data_lo[i])`, do not count against each other. A net's continuous drivers cannot be indexed at run time (slang rejects it), so the whole-net fallback covers only a shape the tracking cannot place.

A module that only drives its output net cannot tell, and any number of output ports driving one net is the multiple-driver case 23.3.3.2 permits, so those are accepted. A variable port is never coerced (23.3.3.2), and an unconnected port has no outer net. The message says which case it is, and names `--allow-port-coercion` when the flag would coerce the port. A modport port is not copied: it names the interface's own item, "a local name for a hierarchical reference" (25.5). Of modport ports, only a net listed as `input` or `output` can meet these two cases.

`--allow-port-coercion` coerces exactly those ports: the inner net takes the outer net's storage, as for an `inout` port, so every driver of both resolves together. It needs a port connected to a whole net of its own width; a variable, a select, a concatenation, an expression or another width is an error with or without the flag. slang's own `port-coercion` warnings ("coerced to 'inout'") are not shown, since they flag every net with a port driver beside another driver and claim a coercion that did not happen. iverilog always coerces, so it matches the flag and not the default.

Code: `src/lower/Types.cpp` (`needs_port_coercion`, `build_inout_aliases`). Tests: `tests/xhier_test.cpp` ("an input port the module drives is refused unless coercion is allowed", "an output port read by its module while its net has other drivers is refused unless coercion is allowed", "ports whose coercion changes nothing are accepted by default").

## 44. The time-zero run of `always_comb` / `always_latch` (9.2.2.2, 9.2.2.3)

9.2.2.2: the procedure "is automatically triggered once at time zero, after all
initial and always procedures have been started so that the outputs of the procedure
are consistent with the inputs"; 9.2.2.3 applies it to `always_latch`. "Started"
does not say how far the other procedures have run, so Clotho takes the simple
reading its FIFO active ring gives: every `initial` and sensitivity-less `always`
runs up to its first suspension, then each `always_comb` / `always_latch` runs once,
whatever the source order. A comb written above an `initial` that reads its output
at time zero therefore reads the unsettled value (`x`), and a `disable` of a block
of a later `initial` finds the block started and parked, so it ends it (9.6.2).
iverilog does the same.

A continuous assignment also evaluates once at time zero but is not a procedure,
so alone it is not deferred; 4.9.1 leaves its order against the procedures open. One
that comb fusion puts in the same group as an `always_comb` starts with it, because a
group is one body: that is inside the same freedom (4.7 lets active events run in any
order), and splitting every `assign` / `always_comb` cone to avoid it cost 1.9x on a
mixed design.

Code: `src/ir/llvm/Scheduler.cpp` (`emit_active_run`, `deferred_comb`), `src/ir/Module.h` (`Process::starts_after_procedures`), `src/lower/Statements.cpp` (`lower_procedural_block`). Tests: `tests/comb_fusion_test.cpp` ("always_comb and always_latch run once at time zero after every initial has started").

## 45. Width of an untyped parameter set to an unbased unsized literal (6.20.2, 5.7.1)

`parameter P = '1;` meets two rules. 5.7.1 makes `'1` "an unsized unsigned
single-bit value" that "in a self-determined context ... shall have a width of 1
bit". 6.20.2 gives a parameter with no type or range "for which the final value
assigned to it is unsized" an implied range whose MSB is "an
implementation-dependent value of at least 31". Clotho applies 6.20.2, the rule
written for this declaration, so `P` is 32 bits of ones. slang folds the
parameter the same way. iverilog and Verilator make `P` one bit wide.

Code: slang's parameter elaboration (no Clotho code). Tests: `tests/unbased_test.cpp` ("an untyped parameter set to '1 is at least 32 bits of ones").

## 46. `disable` of a block a process has already left (9.6.2, 12.8)

A process that leaves a named block by `break`, `continue` or `return` is no
longer in it. A later `disable` of that block does not affect it: the process keeps
running where it is. Processes forked in the block that still run are ended (note 93). iverilog 13 still counts the process as inside the block,
aborts whatever it is waiting on, and resumes it after the block, so a loop left by
`break` runs again. Clotho follows the LRM.

Code: `src/ir/llvm/Inst.cpp` (`leave_blocks`). Tests: `tests/loop_test.cpp` ("an exit that skips a block's end takes the activation off its list", subcase "a `break` out of a block that a later disable names"). Oracle: iverilog 13 disagrees, as above.

## 47. `foreach` with every loop variable omitted (12.7.3)

12.7.3 lets any loop variable be omitted "to indicate no iteration over that
dimension", and its example skips one dimension without changing how often the
body runs. Taken to the case with no loop variables at all, that rule runs the body
once, even over an empty array. The LRM never states this case. iverilog and
Verilator both run the body zero times, and so does Clotho, with a
`W0001` warning that the loop is poorly formed.

Code: `src/lower/Statements.cpp` (`lower_foreach`). Tests: `tests/loop_test.cpp` ("foreach with no loop variables never runs its body and warns"). Oracle: iverilog 13 and Verilator 5.050 agree.

## 48. Sorting reals that contain NaN (7.12.2)

7.12.2 sorts "in ascending order" by the relational operators, and 6.12 only
says a real is an IEEE 754 double. A comparison with NaN is false in IEEE 754, so
`<` is not an ordering over a set that holds a NaN: a NaN is neither before nor
after any number, and a comparison sort over that relation has no defined result
(`std::sort` is undefined, and the numbers around the NaN come out misordered).
Clotho orders NaN after every number and treats all NaNs as equal, so `sort` puts
NaNs last and `rsort`, the mirror, puts them first. The numbers themselves always
come out in order. Equal elements and NaNs keep their input order.

Code: `src/runtime/Sort.cpp` (`sort_elements`). Tests: `tests/array_ordering_test.cpp` ("sorting reals with a NaN orders the numbers and puts NaN last", "sorting by a real key with a NaN"). Oracle: none; the LRM does not say, and iverilog does not implement these methods on reals.

## 49. Force and release of a net with a net delay (10.6.2, 10.3.3, 28.16, 4.9.2)

28.16 delays "the time it takes from any driver on the net changing value to the
time when the net value is updated", and 10.3.3 delays "any value change that is to
be applied to [the net] by some other statement". A force is not a driver, and
neither clause says the net delay applies to it: 10.6.2 has it override all drivers
until a release, and 4.9.2 makes it an active update event. Clotho puts the force on
the net value, past the net delay, so a force and a release take effect at once, a
driver change that is on its way lands under an active force, and a release shows
what the drivers have delivered. A force that the net delay itself delayed would
keep a release from taking effect "immediately", which 10.6.2 requires. 38.34 reads
the same way: `vpiForceFlag` forces the object "with no delay (same as the
SystemVerilog procedural force)".

A release while a driver change is on its way is the case the two clauses seem to pull
apart. 10.6.2: "When released, the net shall immediately be assigned the value
determined by the drivers of the net". 10.3.3: "any value change that is to be applied
to wireA by some other statement shall be delayed for ten time units before it takes
effect". Reading (decided by the project owner): the net takes the value its drivers
determine now, at once, as 10.6.2 says. 28.16 defines a net delay by "any driver on the
net changing value", and a release is not a driver changing value; 38.34's "with no
delay (same as the SystemVerilog procedural force)" is the same for force and release.
The delayed value is overwritten with the drivers' value for the freed bits, so a change
still in flight lands as a no-op when it matches, and a later driver change goes through
the net delay as usual. Only the bits of a force that is active move. iverilog 13
implements no net delay; for a driver's own delay (`assign #5 w = a`) it takes the
driver's delayed output at the release, which is a different thing.

A `force` or procedural `assign` gives its target the value when the statement executes: after
`v = 0; force v = 1;` the next statement reads 1, and only later changes of the expression arrive
as updates. 38.34 says a procedural force has "no delay". Against it, 10.6 treats the right-hand
side "just as a continuous assignment", whose update may come after the next statement (4.8).

Ruled by the LRM judges (Inferred).

Code: `src/lower/Nets.cpp` (`emit_wire_resolvers`, `release_net`). Tests: `tests/lrm/procedural_continuous_assignments/force_delayed_net_selects`, `tests/lrm/gate_and_net_delays/force_net_delay_delayed_driver`. Oracle: none for a net delay; iverilog 13 agrees on the driver-delay form of the first.

## 50. Program input ports are settled before program code reads them (24.3.1, 24.3.2, 4.7)

24.3.1: "Statements and constructs within a program block that are sensitive to changes (e.g., update events) on design signals are scheduled in the Reactive region. [...] The continuous assignment assign tclk = clk; would also be scheduled in the Reactive region. Likewise, initial procedures within program blocks are scheduled in the Reactive region." 24.3.2: "Program ports are program-scope objects", and "the driving and resolution of nets on the other side of a program port connection also occurs in the reactive region set". So a program's port copy and `assign` are Reactive-region events, in the region its own code runs in. 4.7: "active events can be taken off the Active or Reactive event region and processed in any order", so no clause says whether the copy that feeds an input port runs before the program thread that reads it.

Clotho keeps the copy and the `assign` in the Reactive region, where 24.3.1 and 24.3.2 put them, and picks the order 4.7 leaves open: every queued reactive continuous process (a program's port copy, its `assign`, and the resolver of a net it drives) runs before any program procedural code, at the start of the region and again each time program code wakes one. A program thread therefore never reads a port or continuous assign that has an update pending: `initial $display(a)` on an input port prints the design's value at time zero, not `x`, and a `#5` read in the slot where the design writes the port's source reads the new value. Settling the copy in the Active region would give the same reads but contradicts 24.3.1. The first-in-first-out order used before made both reads depend on seed order and wake order.

Deviation: a net that a program drives has one resolver, which Clotho runs in the Reactive region whichever driver changed. 24.3.2 puts resolution in the reactive region set "immediately after an event causes a change to a driver on a program net", and a design driver is not one, so its change resolves in the Active region (4.9.1). In Clotho a design driver's change reaches such a net only after the active region set has drained.

Code: `src/ir/llvm/Scheduler.cpp` (`emit_active_run`, `emit_wake_push`, `ensure_reactive_cont_queue`), `src/ir/llvm/BodyEmitter.h` (`kReactiveContTag`). Tests: `tests/program_test.cpp` ("a program initial reads an input port settled at time zero", "a program thread resuming in the slot of a design write reads the port settled", "a program waiter on an input port wakes on the design change, not the settle", "a program initial reads its own assign of an input port settled", "a port copy woken behind a queued program thread still settles before it reads"). Oracle: Verilator 5.050 agrees on every case; iverilog 13 agrees except where the program resumes in the slot of the design write, where it prints the old value because it runs program code in the Active region (`docs/design/program-blocks.md`). Design: `docs/design/program-blocks.md`.

## 51. Order of a timed nonblocking update against other nonblocking updates (4.6, 10.4.2, 15.5.1)

4.6 b) says "NBAs shall be performed in the order the statements were executed", and
10.4.2 that "if there is clear ordering of the execution of a set of nonblocking
assignments, then the order of the resulting updates of the destination of the
nonblocking assignments shall be the same as the ordering of the execution". Neither
says when the update of `x <= #d v` or `x <= @e v` is created, and so which of two
statements was "executed" first once one is timed. 15.5.1 says it for `->>`: it
"creates a nonblocking assign update event in the time in which the delay control
expires or the event control occurs". Clotho applies that reading to `<=` as one rule:
an update is created when its statement executes (a plain NBA, a zero delay), when its
delay elapses (at the start of that instant, before any process runs) or when its event
occurs, and updates are performed in the order they were created. Updates created at one
moment, which is one wheel tick, one occurrence of an event (for a signal, one value
change, however many of that signal's own edge controls it satisfies) or the leaves of one
statement, are performed in the order their statements were executed. The events that `->>`
triggers in the NBA region are such updates too, and trigger in the order the `->>`
statements ran.

A control on a select or an expression of a signal shares the moment of the signal's own
controls: `@(posedge c[0])`, a struct member, an array element or an operator expression
is evaluated at the change of its operand (`ir::Process::event_net`). So
`w <= @(posedge c[0]) 10; w <= @(posedge c) 20; c = 1;` ends with `w` 20, the order the
statements were executed, as `v <= @(posedge c) 10; v <= @(c) 20;` does. The clauses do
not say how soon an expression is noticed to have changed. iverilog 13 notices a step
later and prints 10 for the first design.

So a plain NBA executed after a timed update was created wins over it, and one executed
before commits before it. Both are decided by every reading. Two cases are not, and the
other reading, ordering by the execution of the statements, gives the other answer:

- A plain NBA executed after the timed statement and before its update is created:
  `x <= @e 1; #1; x <= 2; -> e;` ends with `x` 1. Ordering by execution gives 2.
- Two event-controlled updates whose events occur in the opposite order to their
  statements: `x <= @e1 1; x <= @e2 2; -> e2; -> e1;` ends with `x` 1, and so does the
  same with a write to another bit or element in between. Ordering by execution gives 2.
  A `<= #d` update and an event-controlled one released in its instant are the same case:
  the delayed update is created first and the event's wins, whichever statement was
  executed first.

iverilog 13 applies an event-controlled update at the occurrence, in the active region.
It agrees with Clotho for two event-controlled updates and wherever the plain NBA executes
after the occurrence, and prints the other answer wherever a plain NBA executes before the
occurrence or a `#d` update is involved. Verilator 5.050 orders by source position (swap
the `initial` blocks of the first case and its answer changes) and does not support
`repeat (n) @e`. Neither decides, so the choice is Clotho's, made once.

Code: `src/runtime/Scheduler.cpp` (`nba_release`, `perform_batch`, `rt_nba_moment`), `src/ir/llvm/Stores.cpp` (`wait_bits`, `emit_nba_commit`), `src/ir/llvm/sched/WaitQueues.cpp` (`emit_release_moment`), `src/ir/llvm/sched/EventNets.cpp`, `src/lower/Timing.cpp` (`event_signal`, `synth_event_net`). Tests: `tests/intra_assign_test.cpp` ("event-controlled updates commit in the order their events occurred", "an edge control on a select shares the moment of the signal's own", "nonblocking event triggers occur in the order they executed"), `tests/lrm/intra_assignment_timing` (`nba_order_*`). Oracle: none that decides; iverilog 13 and Verilator 5.050 differ as above, and iverilog 13 does not implement `->>`.

## 52. An ambiguous strength against an unambiguous one at an equal level (28.12.3, 28.12.2)

28.12.3 rule b drops the levels of an ambiguous signal that are "smaller than or equal to" the strength of the unambiguous signal it combines with. Read literally, a definite 1 at strong would beat an x driver whose strength0 is strong (the x range loses its strong0 level), though 28.12.2 makes two signals of equal strength and opposite value x. Clotho reads the rule as 28.12.3 introduces it, the unambiguous signal combining "with a component" of the ambiguous one: that component, a strong0, meets the strong 1 at equal strength and opposite value, so 28.12.2 applies and the result is x. iverilog 13 gives the same value for every pair of drivers (value 0, 1, x or z, each with any legal strength pair, 9216 cases). The pairwise rules are not associative: with three drivers some combinations (about 0.5%) give different values in different orders, and the LRM fixes no order. The N drivers of a net therefore resolve in one step, independent of order: 0 when the strongest definite 0 is stronger than every strength a 1 can have (a definite 1 or any x driver's strength1), 1 symmetrically, z when nothing drives, x otherwise. In every order-dependent triple checked that is one of the pairwise-order results. iverilog folds pairwise and differs from it on 10 of 6000 random triples: 5 are order-dependent triples, and in the other 5 every order of the rules as read here gives x where iverilog gives a definite value (one order of the literal rule b gives that value). A range that holds one value and high-Z (the L and H of 28.12.2) is x, as in note 37.

Code: `src/ir/llvm/Ops.cpp` (`lower_strength_res`). Tests: `tests/lrm/nets_and_resolution` (`two_driver_sweep`, `ambiguous_*`). Oracle: iverilog 13.

## 53. `$clog2` of an argument with an x or z bit (20.8.1)

20.8.1 defines `$clog2` as the ceiling of the log base 2 of its argument, "treated as
an unsigned value", and says nothing about an argument with an x or z bit. Clotho
gives all x (a 32-bit `integer` of x bits) wherever the call is evaluated: at run
time, in a localparam or other constant expression, and in a constant operand of a
procedural statement. Where the language needs a known number (a vector width, a
range bound, a replication count) the x has no value to use, so it is slang's error
"value must not have any unknown bits", located at the declaration or expression that
needs the number. A 2-state destination converts the x to 0 as 6.3.1 does for any
4-state value.

iverilog 13 gives all x for a constant and for a run-time operand. Verilator 5.050
gives all x for a constant but, at run time, a 2-state variable has already turned
the operand's x bits into 0: `n = 8'bx; $clog2(n)` is 0 and `8'b0000_1x01` reads as
`8'b0000_1001` (4). slang's constant evaluator also flattened the unknown bits to 0,
so a constant gave a number and `logic [$clog2(8'bx)-1:0]` was a two-bit vector.
`patches/slang-clog2-unknown.patch` makes it x, as the run-time lowering already was.

Code: `patches/slang-clog2-unknown.patch` (slang's `Clog2Function::eval`), `src/ir/llvm/Ops.cpp` (`lower_clog2`). Tests: `tests/llvm_backend_test.cpp` ("$clog2 of a constant with an x or z bit is x in a localparam", "$clog2 of a constant with an x or z bit is x in a procedural statement", "an x result of $clog2 where a known value is required is an error at the declaration"), `tests/lrm/math_and_bit_functions/clog2_result.sv`. Oracle: iverilog 13; Verilator 5.050 differs at run time.

## 54. What flushes a deferred assertion's reports (16.4.2, 16.4.4, 9.4.3, 9.6.1, 14.11)

16.4.2 lists three flush points, and for the first, a process "having been suspended earlier
due to reaching an event control or wait statement" that "resumes execution", says neither
which constructs those are nor when a wake is a resume. Clotho flushes when a process
resumes from an event control (including one on an assignment, and `@(e iff g)` once the
guard holds) and from a `wait (expr)` that suspended it. It does not flush for a `wait`
whose condition is already true (the process never suspended), for a wake that finds the
condition or the `iff` guard still false (the process stays suspended, and a report queued
before it matures in the instant it is in), for a delay (`#n`, `#0`), or for a cycle delay
`##n`: the clause names only event controls and wait statements, and its own a3 / a4
example relies on a delay not flushing.

`wait fork` and `wait_order` are wait statements too (9.4.3 gives "the wait statement" all the forms
of Syntax 9-5), so they flush when they suspended the process. Deviation: a process that holds a
deferred assertion is refused both. A task the
process calls that waits on an event control flushes the process's reports where it
resumes, as the process's own event control does: the generation of the calling thread is
published through the call, for a virtual task and a task reached through other tasks too.

16.4.4 says disabling "a non-outermost scope of a procedure does not cause flushing", so a
`disable` of a block nested in the process, from the process or from another one, leaves the
report to mature even though the process resumes from it. That holds whatever the process was
parked on: one parked on an event control inside the block is also leaving it because of the
disable and not because its event occurred, and 16.4.2's first bullet, read alone, would
flush it. Clotho takes 16.4.4's explicit sentence. Disabling "a specific deferred assertion"
by its label cancels its reports; that is refused (docs/TODO.md).

A fork child is a process, and a `disable` of its own outermost block flushes its reports, as does a
`disable` of a block or task that lies around the whole child (16.4.2, 9.6.2). `disable fork` and
`process::kill` are not flush points. Against it, 16.4.4 says disabling a task or an inner scope
does not flush "any pending reports". Deviation: Clotho lets the child's reports mature when a
block around the fork is disabled (#705).

Code: `src/lower/Timing.cpp` (`flush_deferred_on_resume`, `lower_event_wait`, `lower_wait_stmt`, `lower_wait_order`), `src/lower/Assertions.cpp` (`design_has_reports`, `task_flushes_reports`), `src/lower/Statements.cpp` (`lower_disable`, the `wait fork` case), `src/ir/llvm/Inst.cpp` (`DeferFlush` in a task). Tests: `tests/severity_test.cpp` ("deferred assertion: resuming from an event control or a wait statement flushes the report", "deferred assertion: what is not a resume from an event control keeps the pending report", "deferred assertion: wait fork and wait_order are refused", "deferred assertion: a wait inside a called task flushes the calling process's report"), `tests/loop_test.cpp` ("a disable flushes a deferred report only at the outermost scope, for every deferred statement", "a disabled block's process parked on an event keeps its pending report unless it is the outermost"). Oracle: none; iverilog rejects deferred assertions and Verilator reports at the point of execution.

## 55. `$fread` start address outside the memory (21.3.4.4)

21.3.4.4 says `start` "shall be used as the address of the first element in the memory
to be loaded" and its example (`up[10:20]`, start 12 loads `up[12]`) makes it an address
in the declared range, whichever way the range is written. It does not say what a
`start` outside that range means. Clotho reads it as naming no element: nothing is read,
the result is 0, the file position does not move, the memory is untouched, and a run-time
warning (`$fread start address -1 is outside the memory range [0:31]`) is issued. A
`start` of -1 on `mem[0:31]` used to load 32 bytes from address 0 up, losing the byte for
-1, and a `start` of 40 already read nothing. iverilog 13 gives the same result and warning.

The rest of the clause does decide the neighbouring cases, and Clotho follows it. `count`
is "the maximum number of locations in mem that shall be loaded", so a `count` that runs
past the highest address is cut off at the end of the range, silently (iverilog warns); a
`count` of 0 or below loads nothing. Loading counts up from `start` through the highest
address for an ascending and a descending range alike. The clause is silent on an x or z
bit in `start` or `count`. A `start` with one names no element, as one outside the memory:
nothing is read and the result is 0. A `count` with one reads as 0.

Ruled by the LRM judges (Inferred), for `start`.

`start` and `count` are unsigned when their expression is (11.8.3 widens by the operand's
own signedness). `reg [7:0] s = 200` is address 200, not -56; that was also wrong for the
`start` and `finish` of `$readmemh` / `$readmemb`, which share the operand lowering.

What a short final element holds is note 34, which the clause does not decide either.

Code: `src/runtime/Io.cpp` (`rt_fread`), `src/runtime/Reports.cpp` (`rt_fread_range_report`), `src/lower/SystemTasks.cpp` (`lower_address_arg`), `src/ir/llvm/SystemTasks.cpp` (`lower_fread_mem`). Tests: `tests/llvm_backend_test.cpp` ("$fread with a start address outside the memory reads nothing and warns", "$fread start and count follow the declared address range"), `tests/lrm/file_input/fread_start_unsigned.sv`, `tests/lrm/memory_files/load_from_task.sv`. Oracle: iverilog 13 (`ivltests/fread.v`).

## 56. Negative, NaN and infinite real delays (9.4.1, 6.12.1)

9.4.1 reads a negative delay as a two's-complement unsigned time, and 3.14.1 rounds a
delay to the time precision before use but does not say how a tie rounds, so Clotho
takes 6.12.1's rule for a real converted to an integer, away from zero. It rounds
first and then applies 9.4.1, so `#(-1.5)` under a 1ns precision rounds to -2 and
waits 2**64 - 2 ticks, which never fires, and `#(-0.4)` rounds to 0, a zero delay, which
resumes from the Inactive region. The LRM says nothing of NaN or infinity. Clotho reads NaN as 0, as LLVM's
saturating float-to-integer conversion gives, and saturates an infinity, like any
tick count beyond 63 bits, at the largest count of its sign, so `#(1.0/0.0)` and
`#(-1.0/0.0)` never fire. The rule covers the delay control, intra-assignment
delays and continuous-assignment, gate and net delays alike.

Code: `src/lower/SystemTasks.cpp` (`scaled_delay`, `saturating_ticks`), `src/ir/llvm/Ops.cpp` (`lower_ftoi`). Tests: `tests/real_test.cpp` ("a negative or NaN real delay reads as an unsigned time after rounding", "a real delay beyond 2**63 ticks saturates instead of wrapping into an early event"). Oracle: iverilog 13 for the negative and runtime NaN cases; its runtime and constant answers disagree for NaN and infinity.

## 57. Inferred sensitivity through a handle (9.4.2.2, 9.2.2.2.1, 25.9)

9.4.2.2 adds "all nets and variables that are read by the statement" to `@*`, so a
class property read through a handle (`obj.x`) and a virtual-interface member
(`vif.a`) wake an `@*` on a change of the member and on a change of the handle, which
is itself a variable read. 9.2.2.2.1 says "References to class objects and method calls
of class objects do not add anything to the sensitivity list of an always_comb, except
for any contributions from argument expressions", so `always_comb` over `obj.x` waits
on neither the member nor `obj`. A method call of a class object is the same: the
handle it is called on adds nothing, and neither does anything the method's body reads
(a module variable included), while its argument expressions do, and so does what only
selects the object (`objs[i].get()` waits on `i`). `@*`, `wait` and `@(expr)` read the
handle of such a call as they read any variable (9.4.2.2, 9.4.3). A virtual interface is
not a class object, so `always_comb` over `vif.a` waits on the member and on `vif`, and
a method called through one is a hierarchical call, analyzed as a normal function. A
static property is a variable of the class, not a reference through an object, and
keeps its own signal, and a static method called by its class scope is a normal
function too. A body that reads through a handle cannot be statically subscribed, so it
waits in its own loop and an `always_comb` of that kind is self-starting and queued late,
so its time-zero run is note 44's. iverilog 13 runs an always_comb that calls a method
again when the handle or a variable the method reads changes, against the clause; the
decision follows the clause.

Code: `src/lower/Scans.cpp` (`SensitivityCollector::handle(MemberAccessExpression)`, `handle(CallExpression)`), `src/lower/Timing.cpp` (`emit_inferred_park`, `lower_inferred_loop`). Tests: `tests/lrm/event_control` (`star_*`), `tests/class_test.cpp` (the two on a method call and an always_comb). No oracle parses the property and virtual-interface designs; iverilog 13 parses the method-call ones and disagrees, as said.

## 58. Event control over a handle's members, in a list (9.4.2, 9.4.2.1, 9.4.2.3, 8.4, 25.9)

9.4.2: "A non-edge implicit event shall be detected on any change in the value of the
expression. However, an edge event shall be detected only on the LSB of the expression."
9.4.2.1 makes a list the logical OR of its events, and 9.4.2.3 gates a term with `iff`:
"This type of expression is evaluated when a changes and not when enable changes." A term
that reaches a class property or a virtual-interface member names its storage only once its
handle is read, so the wait cannot be a static subscription or a net driven from time zero.
Clotho waits in one loop (`lower_sampled_event_wait`, the one a method call in an event
control uses too, docs/design/classes.md) that samples every term of a list made only of
such terms, a property or a member by itself included: it parks on
everything the terms read (a member's waiter list in the instance a handle names, a
property's any-change notifier in the object, a signal's bucket) and, on each wake, compares
every term with its sample: a change of value, or for `posedge`, `negedge` and `edge` the
Table 9-2 edge of bit 0, with the term's own `iff` evaluated at that point. The list resumes
when any term fires. Deviation: a wake does not say which source woke it, so a change that
reverts before the waiter runs is missed (docs/design/scheduler-rules.md R9), though 9.4.2 detects
"any change in the value of the expression". That is why a list
mixing such a term, one that reads a property or a member inside a larger expression, with
a signal or an event is refused for now: the signal's and the event's
own waits catch what the comparison loses (a pulse that reverts, a second trigger in the step
the wait began in), and keeping that needs a per-registration fired marker in the wait node.
A property or a member by itself in a list with signals and events keeps its own wait source
and the signal's pulse. `->> @(m) e` and `x <= @(m) y` over such a member are refused for the
same reason: they wait for an edge of a signal.

8.4 makes an access through a null object handle illegal, with an indeterminate result that
"implementations may issue an error", and 25.9 says "Attempting to use a null virtual
interface shall result in a fatal run-time error". An explicit control evaluates its
expression where the wait begins, so a null handle in any term of a list, or in a lone
compound term, is a located fatal at the wait, as for `@(obj.x)`. An inferred `@*` is
different (note 57): it reads nothing until its body runs, so it waits on the handle.

Only ordinary members follow a handle that is assigned during the wait. `@(v.e)` on a named event,
`@(v.cb)` and `@(v.cb.d)` stay with the instance found when the wait starts: `cb` is an event
(14.10), and 14.15 has dynamic indices "evaluated once when the @ expression executes". Against it,
9.4.2 has ordinary expressions follow the handle.

Code: `src/lower/Timing.cpp` (`classify_event_control`, `lower_sampled_event_wait`), `src/lower/Scans.cpp` (`event_expr_reads_heap`, `WaitPropScan::handle(EventListControl)`). Tests: `tests/lrm/event_control` (`list_*`, `own_member_list`), `tests/interface_test.cpp` ("virtual interface: an event list over member expressions" and the four after it). No oracle parses these designs; the plain-signal analogs of the edge and list traces agree with iverilog 13.

## 59. `$bits` of a class data type (20.6.2, 6.24.3)

20.6.2 defines `$bits ( data_type )` and sizes a data type only by example: for a struct of
`logic valid; bit [8:1] data;` it "shall return 9, the number of data bits needed by a
variable of type MyType", and "The $bits function can be used as an elaboration-time constant
when used on fixed-size data types". 6.24.3 lists "Unpacked arrays, structures, or classes of
the preceding types" among the bit-stream types. Neither gives a class type a size: a handle
of the type can refer to an object of any derived class. So a class name is a "dynamically sized
data type identifier", and `$bits(B)` is an error. Against it, 6.24.3 lists classes beside
fixed-size structures.

On a handle, `$bits` is the size of the declared class's members, as a source of a bit-stream
cast:

- A null handle gives 0: 11.4.14.1 skips it. Against it, the fixed properties are known without an
  object.
- A base handle to a derived object gives the size of the base class: 6.24.3 judges the "source
  type". Against it, 11.4.14.1 streams "each data member of the referenced object".
- A static property does not count. `local` or `protected` members make the call an error except
  through `this`, as in a cast.
- A member handle adds the size of its object, and a cycle of handles is a run-time error.

Deviation: a class name is accepted and gives the bits of its properties (#814), and `$bits` of a
handle is refused until class-handle streaming exists.

Ruled by the LRM judges (Inferred).

Code: `src/lower/SystemTasks.cpp` (the `$bits` fold in `lower_sysfunc`, `bits_of_expr`). Tests: `tests/sysfunc_test.cpp` ("$bits of a class data type is the bits of its properties, base class first", "$bits of an operand that holds a class handle is refused"). iverilog 13 rejects the class data type ("Invalid data type for $bits()"), so no oracle covers it; the reading keeps slang's value.

## 60. A runtime width on an indexed queue slice (7.4.5, 7.10.1)

Deliberate deviation. 7.4.5 says "The size of the part-select or slice shall be constant, but the
position can be variable", and 7.4.6 writes the slice `A[i+:c]` with a constant `c`. 7.10.1 exempts a
queue's `Q[a:b]` only: "the slice bounds may be arbitrary integral expressions and, in particular,
are not required to be constant expressions". It does not mention `Q[i +: n]`. Clotho also accepts a
runtime width `n` there (slang accepts it too). The slice is well defined for any `n`: it is the
`Q[a:b]` slice with `a = i`, `b = i + n - 1` for `+:` and `a = i - n + 1`, `b = i` for `-:`, so it clamps
against the queue's length and yields the empty queue for a width below 1 exactly as `Q[a:b]` does.
Rejecting it would break designs that run correctly.

Code: `src/lower/Containers.cpp` (`append_queue_pieces`, the indexed range-select case). Tests: `tests/queue_test.cpp` ("queue indexed part-select slice", whose `q[2 +: n]` case has a runtime width). Oracle: none; iverilog 13 crashes compiling any indexed part-select of a queue.

## 61. `option.detect_overlap` reports only `bins` bins (19.7, Table 19-1)

Table 19-1: "When true, a warning is issued if there is an overlap between the range list (or transition list) of two bins of a coverpoint." The clause does not say whether `ignore_bins` and `illegal_bins` are among "two bins". 19.5.5 removes an ignored value from every coverage bin and 19.5.6 flags an illegal one, so sharing values with them is what they are written to do. Clotho warns, once per pair, only between bins declared with `bins`.

Code: `src/lower/Coverage.cpp` (`cover_report_overlaps`). Tests: `tests/coverage_test.cpp` ("coverage: detect_overlap warns on overlapping bins").

## 62. `start()` and `stop()` on a coverpoint (19.8, Table 19-5)

Table 19-5 gives `start()` and `stop()` to covergroup, coverpoint and cross, as "Starts collecting coverage information" and "Stops collecting coverage information", and says no more. Clotho reads the covergroup's switch and each coverpoint's as independent: a coverpoint counts a sample only while both are on, and neither call undoes the other. At a sample taken while stopped an item sees nothing, as with a
false `iff`: a cross of a stopped coverpoint cannot count, and no transition spans the sample, its
values not being at "two successive sample points" (19.5.2). Against it, Table 19-5 gives a cross
its own switch.

Code: `src/runtime/Coverage.cpp` (`rt_cover_start_point`, `rt_cover_hit`). Tests: `tests/lrm/coverage_computation/stop_coverpoint`.

## 63. Which objects own an RNG (18.14.1, 18.14.2, 18.13.3-18.13.5)

18.14.1 gives every object "an independent RNG" seeded at `new` from the creating thread (or the initialization RNG for a static declaration initializer). A generator nothing can observe is not observable, so Clotho gives one only to a class that can be the receiver of `randomize`, `srandom`, `get_randstate` or `set_randstate`: a compile-time scan marks the static receiver type of every such call (an implicit receiver is the enclosing class), and a class owns the generator when any class in its base chain is marked, since a base-typed handle may hold a derived object. Other classes keep no RNG and draw nothing at `new`. This is indistinguishable from giving every object an RNG: the generator is read only through those four methods, and an unmarked class has none of them called on it, while the one draw at `new` comes from the creating thread's stream, which the observable `$urandom` values of an unmarked class's creator would otherwise shift. It differs from "every object draws" in exactly that shift, and only for a design that has no way to see the object's RNG: Clotho keeps the existing pinned streams of such designs.

Code: `src/lower/Scans.cpp` (`RngReceiverScan`), `src/lower/Classes.cpp` (`lower_class_type`), `src/lower/Lower.cpp`. Tests: `tests/randomize_test.cpp` ("object randstate and srandom on a class with no rand property", "only a class used for randomization draws from the creating thread at new").

## 64. Numeric conversion into a `string` destination (21.3.4.3, 21.6, 6.16, 5.7.1)

`$fscanf`, `$sscanf` and `$value$plusargs` store a `%d`, `%h`, `%o`, `%b` or `%c`
value into a `string` as an integral-to-string assignment (6.16): the value is cast
to string, each successive 8 bits a character, and every "\0" is dropped. No clause
gives the value's width, and the cast needs it. Decided reading: the value is sized
like an unsized literal (5.7.1), at least 32 bits, signed for `%d`, wider when its
digits need it, with x and z digits read as 0. So `"-5"` under `%d` is the four
characters FF FF FF FB, the same string as `string'(-5)`, and 16706 is "AB". iverilog
13 asserts on this case.

## 65. A real under `%c`, `%u` and `%z` (21.2.1.1)

21.2.1.1 lets the integer specifiers take integral data, and `%u` / `%z` transfer the
2-value / 4-value "binary representation of the specified data". For a real argument
Clotho takes `%c` of its rounded integer (6.12.1, ties away from zero), whose low 8
bits are the character, as iverilog does, and `%u` / `%z` of its IEEE 754 bit pattern,
64 bits for a real and 32 for a shortreal, with no unknown bits. slang rejects `%u` and
`%z` of a real in a literal format, so only a runtime format reaches it.

## 66. Addresses of a multidimensional memory in `$readmem*` and `$fread` (21.4, 21.4.3, 21.3.4.4)

21.4.3 fills a multidimensional unpacked array "in row-major order, with each dimension's
entries ranging from low to high address", whichever way its ranges are declared. 21.4 says
"The start_addr and finish_addr arguments apply to the addresses of the unpacked array
selected by memory_name. This address range represents the highest dimension of data in
the filename", and 21.4.3 that "Address entries in the file exclusively address the highest
dimension's words". 21.3.4.4 gives `$fread` the same memory: `start` is "the address of the
first element" and `count` "the maximum number of locations in mem".

Decided reading (with the user): `start` and `finish` of `$readmemh` / `$readmemb`, `@`
addresses in the data file, and `start` and `count` of `$fread` all address the highest
dimension. A word of it is a row of the lower dimensions, whole, filled row-major, so
`$fread`'s `count` is a number of rows and a finish below the start loads rows downward. A
row the data leaves unfinished keeps its other leaves ("the remaining subwords are left
unchanged"), and an `@` address abandons the row in progress. For one dimension this is the
old behaviour.

iverilog 13 agrees for a load that names no address, and differs when one is given: it
takes `start`, `finish`, `count` and `@` as flat leaf indices (`$readmemh(f, m, 1, 2)` on
`m[0:2][0:3]` loads leaves 1 and 2, where Clotho loads rows 1 and 2). The LRM is the source
of truth here, so the tests that name an address are derived from it.

Code: `src/runtime/Io.cpp` (`RowOrder`, `rt_readmem`, `rt_fread`), `src/ir/llvm/SystemTasks.cpp` (`mem_inner_dims`). Tests: `tests/llvm_backend_test.cpp` ("$fread start and count are words of the highest dimension"), `tests/lrm/memory_files/multi_three_dimensions.sv`, `tests/lrm/memory_files/multi_reversed.sv`, `tests/lrm/memory_files/element_kinds_2state.sv`. Oracle: iverilog 13 where it agrees.

## 67. Slices, elements and invalid targets of `$readmem*` and `$fread` (21.4, 7.4.5, 11.5.1)

21.4 lets `memory_name` be "an unpacked array or a partially indexed multidimensional
unpacked array that resolves to a lesser dimensioned unpacked array", with "Higher order
dimensions ... specified with an index" and the lowest "with slice syntax". The addresses
"apply to the addresses of the unpacked array selected by memory_name", and "When slice
syntax is used ... any start_addr and finish_addr arguments shall fall within the bounds
of the slice's range". Clotho takes the array the argument names as the memory to load,
with its own bounds as addresses: `a[2:5]` has addresses 2 to 5, `m[1]` those of its
dimension, and the default start is the lowest of them, whichever way they are declared
(note 66 gives the rows of an array of several dimensions). An indexed slice
`a[i +: n]` / `a[i -: n]` is the slice `a[i:i+n-1]` / `a[i-n+1:i]` (11.5.1) and has the
same addresses, the indices it selects: `a[2 +: 4]` and `a[2:5]` are addressed 2 to 5, whatever
range slang types the slice with. Decided reading (with the user).

7.4.5 makes writing an array through an invalid index a no-operation, and says nothing of
a slice that is partly outside its array, or of a load. Clotho applies the rule to each
word, as it does to a write of a slice, so the words of a slice outside the array are
dropped where they fall and the others keep their place: `a[1 -: 3]` of `a[0:7]` takes
its second word for `a[0]`. A file's word that falls outside is reported by `$readmem*`
and its bytes are read and dropped by `$fread`. A target that names no word at all, an
element index outside the array or with an x or z bit, a slice whose base has one, or a
slice wholly outside the array, loads nothing: no file is opened, no byte is read, and
`$fread` returns 0.

iverilog 13 accepts none of these target shapes ("Array cannot be indexed by a range"), so
the tests take as oracle its load of the whole memory that places the same words
(`a[2:5]` is `a` with start 2 and finish 5, `m[1]` leaves 4 to 7), and derive the rest
from the clauses above.

Code: `src/lower/SystemTasks.cpp` (`lower_mem_target`), `src/ir/llvm/SystemTasks.cpp` (`resolve_mem_target`), `src/runtime/Io.cpp` (`rt_readmem`, `rt_fread`). Tests: `tests/llvm_backend_test.cpp` ("$readmemh into a slice at a variable position", "$fread into a slice or an element of a memory"), `tests/lrm/memory_files/slice_read.sv`, `tests/lrm/memory_files/slice_start_finish.sv`, `tests/lrm/memory_files/slice_variable_position.sv`, `tests/runtime_test.cpp` ("rt_readmem loads the words that exist and drops the others").

## 68. Dynamic arrays and queues as the target of `$readmem*` and `$fread` (21.4.1, 21.3.4.4, 20.7)

21.4.1 says "When loading dynamic arrays and queues, the current size of the array is
fixed; the array shall not be resized", and nothing of their addresses. 20.7 gives them a
range, `$left` 0 and `$right` the size minus 1 "for a queue or dynamic array dimension",
so Clotho loads one as the memory `[0:size-1]` at the size it has when the task runs. The
default start is 0, and `start`, `finish`, `@` addresses and `$fread`'s `start` and
`count` are indices into it; a number addressed past the last element is dropped with the
warning a memory's last address gives, and no element is created. 21.3.4.4 names neither
container, and `$fread` takes the same reading. A dynamic array of fixed arrays is a
memory of several dimensions whose highest is the array (note 66), and a slice `d[a:b]`
or `d[i +: n]` of a dynamic array has the addresses and placement note 67 gives a slice of
a fixed array.

A slice of a queue, `q[a:b]`, `q[i +: n]` or `q[i -: n]`, is the elements 7.10.1 gives it:
from the first bound, but not below 0, to the last, but not past `$`, and none when that
range is empty or a bound has an x or z bit (`q[i +: n]` is `q[i:i+n-1]` and `q[i -: n]` is
`q[i-n+1:i]`, 11.5.1). As a value it is a new queue, but 21.4 lets the memory be written
"with slice syntax", and the load fills the elements of `q` that the slice selects, as it
fills those of a slice of a fixed array, never resizing `q` (21.4.1). Decided reading (with
the user): the addresses are the indices of `q`, so `q[2:$]` of six elements has the
addresses 2 to 5 and its default start is 2, and `start`, `finish` and the `@` addresses of
the file name indices of `q` that lie in what is left of the slice once the queue has
clipped it (`q[3:9]` of six is [3:5], note 69). Every slice has one rule (note 67): an
indexed slice of a fixed or dynamic array and of a queue is addressed by the indices it
selects, as `[a:b]` is. A slice that selects no
element names no word, as an empty queue does below: nothing is opened or read.

A dynamic array or queue with no element has `$right` -1, which is no address at all: the
load names no word, as a slice wholly outside its array does (note 67), so no file is
opened or read, and `$fread` returns 0 with the file where it was.

A load that changes an element wakes whoever waits on the array or queue, as a store to
one does (9.4.2, 9.4.3); a load that changes none wakes nobody, as for a memory.

iverilog 13 takes neither container as a memory argument ("$readmemh's second argument
must be a memory"), so the tests take as oracle its load of the fixed memory `[0:n-1]`
with the same file and arguments, and derive the rest from the clauses above.

Code: `src/lower/SystemTasks.cpp` (`is_mem_target_shape`, `lower_mem_target`, `lower_queue_slice_target`), `src/ir/llvm/SystemTasks.cpp` (`resolve_mem_target`, `finish_mem_load`), `src/runtime/Io.cpp` (`MemDest`, `rt_readmem`, `rt_fread`). Tests: `tests/llvm_backend_test.cpp` ("$fread into a dynamic array or a queue fills the words it holds", "$readmemh into a slice of a queue loads the elements it selects, by queue index", "$readmemh into a slice of a queue that selects no element does nothing", "$readmemh into a slice of a queue takes start, finish and file addresses inside the slice", "$fread into a slice of a queue fills the elements it selects", "$readmem and $fread into a slice of a queue held by a struct, a class, a ref argument or another container"), `tests/lrm/memory_files/container_addresses.sv`, `tests/lrm/memory_files/dynamic_no_resize.sv`, `tests/lrm/memory_files/queue_no_resize.sv`, `tests/runtime_test.cpp` ("rt_readmem walks the words of a queue's ring from its head slot").

## 69. File addresses and word counts against the range a `$readmem*` names (21.4)

21.4: "When addressing information is specified both in the system task and in the data file, the
addresses in the data file shall be within the address range specified by the system task
arguments; otherwise, an error message is issued, and the load operation is terminated." Clotho
takes the range the task names as `start` through `finish` (either order), `start` through the
highest address of the array when only `start` is given, and all of the array when it names
no address. An `@` address of the file outside it is an error, located at the call
(`$readmemh: address 1 in 'f.hex' is outside the address range [2:5] of the load`), and ends
the load. "Terminated" is not a rollback: the words loaded before the address stay, wake the
array's waiters, and the rest of the file is not read. iverilog 13 does the same, for a
descending range, a descending declaration and an array that starts above 0 too.

21.4 also says what the file "shall contain only": white space, comments and numbers, and, as
described after it, `@` addresses. Anything else ends the load the same way, as an error:
other text, a `/*` comment that does not end, and an address wider than 64 bits. The readings
behind that:

- The whole run of text is rejected, so nothing is loaded from `1g2`, not even the `1`.
- A number or an address does not start with `_`: the digits are written "as in a
  SystemVerilog source description", where 5.7.1 forbids it.
- "White space and/or comments shall be used to separate the numbers" is not taken to cover
  an address, so `12@4` is a number followed by an address, as iverilog reads it.
- A carriage return is part of a newline; a vertical tab and a byte order mark are not in the
  clause's list of white space.

An error that ends a load is printed every time; only warnings are limited per call.

"When slice syntax is used in the memory_name argument, any start_addr and finish_addr arguments
shall fall within the bounds of the slice's range". A `start` or `finish` outside the range of
a slice (`a[2:5]`, `a[i +: 3]`, a slice of a dynamic array) is an error, and nothing is loaded:
no file is opened. For a `start` or `finish` outside a whole memory or a row of a
multi-dimensional one the clause says nothing, and that load is unchanged: the words whose
address has no element are dropped, with a warning per address.

21.4 also asks for a warning when "the number of data words in the file differs from the number
of words in the range implied by the start through finish addresses and no address
specifications appear within the data file", the words the file holds being loaded from the
start address and the others left unmodified. Clotho warns of a file with fewer words once it
has read it (`$readmemh: 'f.hex' holds fewer words than the range [0:7]`), and of one with
more at the first extra word of a run, which is ignored. The second
is also issued when the file has addresses, where the clause asks for nothing and the extra
words have nowhere to go. A file with an `@` address, or a load that an error
ended, is not short of words.

A later `@` address starts a new run, including after a run that reached the end of the
memory: with `mem[0:3]`, `@2 22 33 44 @0 00 11` loads `mem[2]`, `mem[3]`, `mem[0]` and
`mem[1]`, and `44` is dropped with a warning. Each address "loads subsequent data starting at
that memory address". Against it, loading goes "toward the highest address". (Inferred.) For a
memory of several dimensions a word of the file is a number, so the range holds one for each
leaf of each of its rows (note 66); iverilog counts the flat leaves and warns differently there.

iverilog 13 has no slice, so the slice tests take the whole-memory load with the same
addresses as oracle for the words placed, and derive the errors from the clause.

Code: `src/runtime/Io.cpp` (`rt_readmem`), `src/runtime/Reports.cpp` (`mem_load_report`), `src/ir/llvm/SystemTasks.cpp` (`lower_readmem`). Tests: `tests/llvm_backend_test.cpp` ("$readmem into a slice with a start or finish outside its range loads nothing", "$readmem warns of a file with fewer or more words than its range unless it has addresses"), `tests/lrm/memory_files/file_address_outside_range.sv`, `tests/lrm/memory_files/file_address_below_start.sv`, `tests/lrm/memory_files/file_address_below_range.sv`. Oracle: iverilog 13 for the first and the third.

## 70. Associative arrays as the target of `$readmem*` and `$fread` (21.4.1, 21.3.4.4, 7.8, 21.4.3)

21.4.1: "When loading associative arrays, indices shall be of integral types. Loading an address
creates an element of that index, if it does not already exist. When an associative array's
index is of an enumerated type, address entries in the pattern file are in numeric format and
correspond to the numeric values associated with the elements of the enumerated type." So the
address of a word is the value of an index: `@h` names the element at index `h`, and the load
creates it. slang rejects a `$readmem*` of an array with a non-integral index; it does not
check a `$fread`, so Clotho does (an index with no integral value has no address, 21.3.4.4
gives it none).

The clause does not say where a load that names no address starts. 21.4 makes the default
start address "the lowest address in the memory", and an associative array has none: it is
sparse, and the lowest value of its index type is `-2147483648` for an `int`, where creating an
element would be absurd. Decided with the user: a load with no `start_addr` and no `@` before
its first number starts at **address 0** and counts up. With `start_addr` it starts there; with
`start_addr` and `finish_addr` it goes the way they order (down when `finish_addr` is below),
as for a memory. `$fread` has the same gap (21.3.4.4: "the lowest numbered location in the
memory shall be used") and takes the same reading. For an enumerated index an address that is
the value of no name, 0 included, is an error that ends the load: file addresses "correspond to
the numeric values" of the names.

The remaining choices are Clotho's, the clause being silent. The addresses are the values of
the index type: a signed index has the negative ones, and counting stops at its largest value
(2^W - 1 for an unsigned one), where a further number is the "more words than the range"
warning of note 69; an `@` address outside the index type is the error of that note. A
file's `@` address is read in the width of the index, two's complement for a signed one, so `@ff`
is -1 for a `byte` index and `@1ff` is outside it: what `$writememh` writes must read back. The
tasks take `start`, `finish` and `@` as 64-bit numbers, so the addresses of a wider index
are its 64-bit values.

Deviation: Clotho does not check that an address names a member (#797). A wildcard `[*]` index (7.8.1) is an unsigned one of 64 bits. As for
a memory, a file of fewer words than a bounded range (`start` and `finish` both given) is warned
of, and one of any length is not for an array whose range has no end.

An element is created by the first number loaded into it, so an empty file or an invalid target
creates none. One that is itself an unpacked array (`logic [7:0] aa [int][0:2]`) is a word of
21.4.3: the address names the element, whose leaves the numbers fill row-major, and a row the
data leaves unfinished keeps its other leaves (note 66). An entry that is itself an array or a
container (`aa[k]`, `aa[k][1:2]`, `nn[k]` of an `int nn[int][int]`) is loaded as the array
it is, and is created if it is not there (7.8.7: "the target of an assignment or actual to an
argument passed by reference"); an x or z key names no array, and nothing is loaded. An
associative array of associative arrays, dynamic arrays or queues as a whole is still refused
with the other arrays of containers (note 68).

A load that creates or changes an element wakes whoever waits on the array, as a store to it does
(9.4.2, 9.4.3), whatever the number of its elements; a load that changes none wakes nobody.

iverilog 13 cannot parse an associative array, so the tests take as oracle its load of the
fixed memory the same addresses name (the element at address `n` is word `n` of a memory
`[0:max]`, with the same file and the same start and finish), compared in the design, and derive
the rest from the clauses above.

Code: `src/runtime/Io.cpp` (`AssocWords`, `load_words`, `read_words`, `rt_readmem_assoc`, `rt_fread_assoc`), `src/ir/llvm/SystemTasks.cpp` (`resolve_mem_target`, `lower_readmem`, `lower_fread_mem`), `src/lower/SystemTasks.cpp` (`is_mem_target_shape`). Tests: `tests/llvm_backend_test.cpp` ("$readmemh into an associative array addresses the values of its index type", "$readmemh into an entry of an associative array of arrays or of associative arrays", "$fread into an associative array creates the elements the bytes fill", "a memory load into an associative array that names no element or no file creates none", "a $fread into an associative array without an integral index is refused"), `tests/lrm/memory_files/assoc_read.sv`, `tests/lrm/memory_files/assoc_no_address.sv`, `tests/lrm/memory_files/assoc_start_finish.sv`.

## 71. An x or z bit of an associative-array index that the cast to the index type drops (7.8.4, 7.8.6)

7.8.4: "The index expression shall be evaluated in terms of a cast to the index type" and "A
4-state index expression containing x or z is invalid". 7.8.6: a read through an invalid
index issues a warning and yields the value of a nonexistent entry (Table 7-1), and a write
through one "shall be ignored" with a warning. Clotho tests the index expression as written,
before the cast, so an x or z bit that the cast would drop still makes the index invalid:
`4'b1x01` indexing an `int` array is not entry 9, and a 64-bit `logic` with x in its high
half indexing an `int` array is not entry 0. The clause does not say whether a bit that only
the cast removes counts; this reading is the user's. A cast to a 4-state type at least as wide
as the expression keeps every bit, and the backend finds the key invalid as it always has.

The rule holds wherever an index names an entry: a read, a write, a read-modify-write
(`a[k]++`, `a[k] += 1`), an entry that is a queue, a struct or another associative array
(`aq[k].push_back(1)`, `as[k].x = 1`, `n[k][j]`), an actual of a `ref` argument (7.8.7
allocates the entry of an index that is valid), `exists` (0) and `delete` (nothing is
removed). The warning is the one every invalid index gets, under `--sanitize=bounds`
(docs/design/containers.md); `exists` and `delete` say nothing, as 7.9.2 has deleting a
missing entry issue no warning. `first`, `last`, `next` and `prev` take a variable of the
index type by `ref` (7.9.4-7.9.8) and are not changed.

iverilog 13 cannot parse an associative array, so the tests derive from the clauses above,
with a 4-state index of the type's own width, which was always invalid, as the control.

Code: `src/lower/Containers.cpp` (`lower_assoc_key`). Tests: `tests/associative_array_test.cpp` ("assoc invalid (x/z) index: the cast to a 2-state or narrower index type does not hide it", "assoc invalid (x/z) index: literals, queue and struct entries and nested arrays", "assoc invalid (x/z) index into a 2-state index type warns under --sanitize=bounds"), `tests/lrm/associative_arrays/int_cast_truncate`, `tests/lrm/associative_arrays/int_wide_index`.

## 72. Bounds of a queue slice read as a value (7.10.1, 11.8.3)

7.10.1: "If either a or b are 4-state expressions containing x or z values, it yields the empty
queue {}", `Q[a:b]` with `a < 0` is `Q[0:b]` and with `b > $` is `Q[a:$]`. Each bound is compared
by its own signedness and width (11.8.3): an unsigned `bit [7:0]` holding 200 is 200, a `byte`
holding -2 is below 0. The same holds for `q[i +: n]` and `q[i -: n]` (an x or z bit in `i` or `n`
makes the slice empty). iverilog 13 gets an x bound (all the elements up to the other bound) and an
unsigned narrow bound (read as negative) wrong, so the test is derived from the clauses.

Code: `src/lower/SystemTasks.cpp` (`lower_queue_bounds`), `src/ir/llvm/Containers.cpp` (`lower_queue_append_range`). Tests: `tests/queue_test.cpp` ("queue slice read: x/z bound is empty and a bound keeps its own signedness").

## 73. `$readmem*` start or finish outside a whole memory (21.4)

21.4 has start and finish "fall within the bounds of the slice's range" when the memory is a
slice and is silent for a whole memory. Decided reading (with the user): a whole memory takes the
same rule by analogy. A start or finish outside its bounds, in either direction (`mem[0:7]` with
2, 10 or -1, 3 or 10, 2), is a located error, nothing is loaded and the simulation goes on
(`start address 10 is outside the memory range [0:7]`). This holds for a dynamic array or queue
(`[0:size-1]`) too. iverilog 13 agrees ("Start|Finish address N is out of bounds"). `$fread`
keeps note 55 (a start outside reads nothing and warns). Reading before this: the load went
on from the clipped address and loaded the words that fell inside.

Code: `src/runtime/Io.cpp` (`rt_readmem`). Tests: `tests/llvm_backend_test.cpp` ("$readmem with a start or finish outside a whole memory loads nothing").

## 971. The words and files of `$writememh` / `$writememb` (21.5)

21.5 gives the syntax, has an existing file overwritten, and has the files "readable by $readmemb
and $readmemh". The task reads the array `memory_name` selects, and `start` and `finish` choose
addresses of it, in the order a load takes (21.4): `start` through `finish`, descending when
`finish` is below, upward from a `start` alone, else the whole array from its lowest address.

Ruled by the LRM judges (Inferred):

- A `start` or `finish` outside the selected array (too large for a 64-bit address included), or
  with an x or z bit, is a run-time error:
  nothing is written and an existing file is left as it was (notes 69 and 73 for a load).
- A slice partly outside its array has a word for each of its addresses, x (0 if 2-state) where
  there is no element, as a read gives it (7.4.5, note 5). No error.
- A row that does not exist (an invalid index, an absent entry) is written as a row of such words
  (Table 7-1), and creates no entry. A dynamic array, queue or associative array that does not
  exist or is empty leaves an empty file.

An associative index that no 64-bit `@` address holds is left out, with a warning. A negative one
is written in the width of the index (note 70). The addresses of an unsigned index order as
unsigned numbers, and a `start` or `finish` its type has no value for is outside the array.

Code: `src/runtime/Io.cpp` (`write_words`, `write_assoc_words`, `MemFile`). Tests:
`tests/lrm/memory_files/write_*.sv`, `tests/llvm_backend_test.cpp` ("$writemem writes what a read
of its array gives", "$writemem warns of an associative index that no address holds").

## 74. `next` and `prev` with an x or z index argument (7.9.6, 7.9.7, 7.8.4, 7.8.6)

7.9.6 / 7.9.7 define `next` / `prev` by "the given index argument" and are silent on one with an
x or z bit; 7.8.4 makes a 4-state index with x or z invalid. Decided reading (with the user): it
is an invalid index (7.8.6): the call returns 0, leaves the argument unchanged and issues the
warning other invalid associative indices get (under `--sanitize=bounds`). It used to be read
as 0 (`next` found the entry after 0). `first` and `last` do not read their argument and are
unchanged.

Code: `src/ir/llvm/AssocArrays.cpp` (`lower_assoc_traverse`). Tests: `tests/associative_array_test.cpp` ("assoc next/prev with an x or z index argument finds nothing and warns").

## 75. What counts as a change of a `real` (9.4.2, 6.12)

9.4.2 wakes an event control on a change of its operand's value, and 6.12 makes a
`real` an IEEE 754 double, but no clause says whether two values that compare equal
yet differ in bits (`0.0` and `-0.0`), or a NaN stored over the same NaN, are a
change. Clotho compares bit patterns, at a real variable's store (whose slot is the
bit pattern) and in a sampled wait alike: `0.0` to `-0.0` is a change, which `1.0/r`
can tell apart, and a NaN stored again over the same NaN is not. Comparing with `==`
would instead make `0.0` to `-0.0` no change, as iverilog 13 does for `@(r)`, and a
NaN a change at every comparison.

Provisional: the project owner chose the bit-pattern reading for now and may revisit
it.

Code: `src/ir/llvm/Plane.h` (real storage as its bit pattern), `src/lower/Timing.cpp` (`sampled_event_hit`). Tests: `tests/heap_wait_test.cpp` ("a real changes when its bit pattern does, for @(r) and a sampled wait"). Oracle: iverilog 13 differs on `0.0` to `-0.0` (no event).

## 76. `$cast` into a packed tagged union (6.24.2, 6.22.2, 7.3.2)

6.24.2: "If the assignment is invalid, a run-time error occurs, and the destination
variable is left unchanged" for the task form, and the function form "does not make
the assignment and returns 0"; the assignment is invalid if the arguments are "not
cast compatible". 6.22.2(c) makes a packed union equivalent to a vector of the same
width, signedness and domain, so a vector is cast compatible with a packed tagged
union. 7.3.2 says a tagged union's "tag and value can only be updated together
consistently" and that "it is impossible to store a value of one type and
(mis)interpret the bits as another type"; its packed layout puts the tag in the
high `ceil(log2 n)` bits.

Clotho's reading: a bit pattern is a value of a packed tagged union only if its tag
bits name a member (an x or z tag bit names none), so `$cast` succeeds, as a plain
store, only then. Otherwise the function form returns 0 and leaves the destination
unchanged, and the task form is the located run-time error of any failed `$cast`.
The check recurses: a packed tagged union inside a packed struct, a packed union
member or a packed array element is checked, and so is one nested in a member, but
only when the outer tag selects that member. The bits between the tag and a narrower
member are undefined (7.3.2) and are not checked. The static cast `T'(x)` is a
coercion that always succeeds (6.24.1) and is not checked. slang still warns "will
always succeed" (`-Wdynamic-cast-const`) for such a `$cast`.

Decided by the project owner. Code: `src/lower/SystemTasks.cpp` (`lower_cast`, `packed_tags_valid`). Tests: `tests/struct_test.cpp` ("$cast into a packed tagged union succeeds only for a tag that names a member (LRM 6.24.2, 7.3.2)"). Oracle: LRM-derived; iverilog 13 does not parse tagged unions.

## 77. Arguments of `$sformat` / `$sformatf` that the format does not consume (21.3.3, 21.2.1.1)

21.3.3 gives `$sformat` and `$sformatf` the format specifiers of `$display` but does
not say what becomes of an argument after the format string that no specification
consumes. For `$display`, 21.2.1.1 displays such an argument in the default format.
Clotho's reading: the same, so `$sformatf("%0d", a, b)` is `$sformatf("%0d%d", a, b)`.
slang's driver makes the case an error by default (`-Wformat-too-many-args`); Clotho
warns, and `-Werror=format-too-many-args` makes it an error.

Decided by the project owner. Code: `src/lower/Lower.cpp` (`style_of`). Tests: `tests/cli_test.cpp` ("cli: leftover arguments of $sformatf are a warning and print as $display prints them"). Oracle: LRM-derived (21.2.1.1's default format).

## 78. Attributes have no simulation meaning (5.12)

5.12 specifies the `(* ... *)` syntax "without standardizing on any particular attributes": the properties are ones "that can be used by various tools, including simulators, to control the operation or behavior of the tool", so what an attribute means is left to each tool. Clotho's reading: no attribute changes simulation. Attributes are parsed and otherwise ignored, until one exists that Clotho gives a simulation meaning, which is then listed here. `full_case` and `parallel_case` are read as designer claims, for the case-coverage warnings and the optional synthesis legalizer only; they do not change what a simulation computes.

Decided by the project owner. Code: `src/lower/Statements.cpp` (`case_pragma_bits`, `check_case_pragmas`).

## 79. Releasing a forced variable that a gate drives (10.6.2, 10.3.2, 6.5)

10.6.2 says what `release` does to a variable driven by a continuous assignment and
to one written by procedures, but not to one driven by a gate or switch output, which
10.3.2 allows. Clotho's reading: a force masks a continuous driver and does not remove
it, so the gate counts as one, as an instance output does (6.5). On release the
variable takes the gate's present output, through an update in the Active region of the
same time step. The release starts no new gate delay, and an output change already in
flight lands at its own time. The other reading, that the variable holds its forced value
until the next procedural assignment, would hold it forever, because 10.3.2 forbids
such an assignment.

Decided by the project owner. Not implemented: such a design is refused (#107).

## 80. A repeat count of a `->>` that is not positive (15.5.1, 9.4.5)

`->> repeat (n) @(clk) e` takes the event control of an intra-assignment delay, but
15.5.1 does not say what a zero, negative, x or z count does. 9.4.5 does for an
assignment: it "occurs as if there is no repeat construct", and
`repeat (-3) @(event_expression)` "will not execute @(event_expression)". Clotho's
reading: the same, so the statement waits for no event and is `->> e`, which triggers
in the NBA region of the current time step. The count is evaluated once, when the
statement executes, with its own signedness.

Decided by the project owner.

## 81. Element type of a `map` result, and the type of an integer literal (7.12.5, 7.6, 5.7.1)

7.12.5 gives the elements of a `map` result the self-determined type of the `with`
expression, and 7.6 lets one array be assigned to another only if their element types
are equivalent. The clause's first example breaks that rule: `item + 1'b1` is unsigned,
and it is assigned to an `int` array. Clotho follows the rule and rejects the example.
`int'(item + 1'b1)` is accepted.

An operator's result is 2-state when its operands are 2-state and it cannot produce x
from them, so `==` of two `int`s is `bit`, as the clause's third example needs, and `/`
is 4-state.

Deviation: 5.7.1 makes an integer literal a vector of type `logic`, which would also
reject `A.map() with (item + 1)` for an `int` array. Clotho keeps slang's types: a
literal without x or z bits is 2-state, so `1` is an `int`.

Decided by the project owner. The types are slang's; `map` itself is not lowered (#63).

## 82. A scheduling function in a `$strobe` or `$monitor` argument (13.4.4, 4.4.2.9)

The standard does not say when such an argument is evaluated. Clotho evaluates it in the Postponed
region, where no thread of an initial or always procedure makes the call and no side effect is
allowed, so reaching a statement there that forks or schedules an event is an error.

Ruled by the LRM judges (Inferred). Code: `src/ir/Schedules.cpp` (`check_schedules`). Tests:
`tests/fork_test.cpp`.

## 83. A forking function exported through DPI (13.4.4, 35.2.1, 35.7)

Declaring the export is legal (35.7). No clause says which thread a call back from C belongs to: a
subroutine call creates no thread (9.5), so it is the thread that called the import, and a fork there
is legal when an initial or always procedure made that call. Clotho refuses the export as
unsupported (#336).

Ruled by the LRM judges (Inferred). Code: `src/ir/Schedules.cpp` (`check_schedules`). Tests:
`tests/fork_test.cpp`.

## 84. `force` of an element of an unpacked array variable (10.6.2)

`mem[1]` is a reference to a singular variable (18.8 uses the term for an array element), not a
bit-select or part-select, so forcing it is legal. slang rejects it (#494).

Ruled by the LRM judges (Inferred). Tests: `tests/force_release_test.cpp`.

## 85. An assignment-pattern lvalue with a dynamically sized right-hand side (10.9, 7.6, 7.9.9)

`'{a, b} = q` is legal for a queue or dynamic array `q`, and a count other than two is a run-time
error that writes nothing, as for a fixed-size array target (7.6). With an associative array on the
right it is illegal: 7.9.9 has associative arrays assigned "only to another associative array of a
compatible type". slang rejects the untyped form (#349);
the typed form `T'{a, b} = q` runs without the count check (#380).

Ruled by the LRM judges (Inferred). Code: `src/lower/Lower.cpp` (`kGapErrors`). Tests:
`tests/lower_test.cpp`.

## 86. A compound assignment to an assignment pattern (11.4.1, 10.8, 10.9)

`'{a, b} += x` is illegal: by 11.4.1 the pattern is also an operand of `+`, where it has no type. A
type-prefixed pattern of an integral type, `T'{a, b} += x`, is legal; Clotho refuses it as
unsupported.

Ruled by the LRM judges (Inferred). Code: `src/lower/Assign.cpp`.

## 87. Coverage option values the standard gives no range (19.7, 19.10, 19.5.3)

A negative `goal` or `at_least` is legal, and a negative `at_least` covers every bin from the
start. `auto_bin_max = 0` is legal and creates no automatic bins for a coverpoint that is not of an
enum type; an enum has one bin per constant whatever the option says (19.5.3). In a covergroup
definition Clotho refuses a negative `goal` or `at_least` as unsupported.

A negative `auto_bin_max` has no meaning in 19.5.3 or 19.7, and neither forbids it. Clotho
reports an error that names the option and its value when a coverpoint needs automatic bins
whose number depends on it, which an enum coverpoint's does not (19.5.3). Where none does, the
value has no effect.

Ruled by the LRM judges (Inferred), except for the error. Code: `src/lower/Coverage.cpp`.

## 88. Characters of a number in `$fscanf`, `$sscanf` and `$value$plusargs` (21.3.4.3, 21.6, 5.7.1, 11.4.3)

Table 21-7 lists the characters of each conversion, but not every value they give, and
21.6 does not say which characters are "illegal for the specified conversion".
Clotho's reading:

- A lone `x` under `%d` makes every bit of the target x, and `z` or `?` every bit z. The
  next conversion starts at the character after it. A sign may come first, and the value
  is then x, because the sign is an operator (11.4.3).
- `_` has no value and may be the first character. It counts towards the field width, as
  a sign does. A field with no digit, such as `_` or `-`, is a matching failure, not the
  end of the input.
- `$value$plusargs` takes the same characters, and all of the remainder has to be the
  number: `zz` or `-` under `%d`, or any white space, gives `'bx`. An empty remainder gives
  0. A value shorter than the target is zero-extended, also
  one whose first digit is x or z.

Code: `src/runtime/NumberText.h`, `src/runtime/Io.cpp` (`read_number`, `rt_value_plusargs`). Tests: `tests/llvm_backend_test.cpp` ("$sscanf numeric fields take every character of their set"), `tests/plusargs_test.cpp` ("$value$plusargs: underscores and unknown digits").

## 89. What `atoreal` accepts beyond a real constant (6.16.10, 5.7.2)

`atoreal` "parses for real constants", which have no sign and need a digit on both sides
of the point, and stops at the first character that does not fit. By that text `"-1.5"`,
`" 1.5"` and `".5"` give 0, and `"4.E3"` gives 4.

Deviation: Clotho also accepts leading white space, one sign, and a number with digits on
only one side of the point, so these give -1.5, 1.5, 0.5 and 4000. Otherwise a negative
number would silently read as 0, also one that `realtoa` wrote. Icarus Verilog 13 and
Verilator 5.052 accept them too.

The rest follows the text: an underscore may follow a digit and is ignored, and a string
that begins with no digits is 0, which includes `"inf"` and `"nan"`. Those two simulators
stop at an underscore and accept both words.

Decided by the project owner. Code: `src/runtime/NumberText.h` (`RealReader`), `src/runtime/Strings.cpp` (`rt_string_atoreal`); for a constant expression, `patches/slang-string-ato-const.patch`. Tests: `tests/string_test.cpp` ("atoreal reads the real number a string begins with", "atoreal ignores underscores after a digit").

## 90. A condition with a 1 bit and x or z bits (12.4, 11.4.5)

A condition is true when any bit is 1, whatever the others are: `if (4'b1x00)` is true, `if (4'b0x00)`
is false. 12.4 says that `if (e)` and `if (e != 0)` "express the same logic", and by 11.4.5 a
comparison is x only when "the relation is ambiguous". The same holds for `while`, `do`...`while`, `for`,
`wait` and `iff`. Against it, 12.4 asks for "a nonzero known value".

Decided by the project owner. Tests: `tests/lrm/selection_statements/if_unknown`,
`tests/lrm/loops/while_condition_value`.

## 91. What a `case` evaluates after a match (12.5, 12.5.3, 12.5.4)

A plain case, a `priority` case and a `case ... inside` evaluate and compare one item expression at
a time and stop at the first match, so later expressions of the same comma list are not evaluated
either. 12.5 ends "the linear search" there, and 12.5.3 makes continuing a rule of `unique` and
`unique0` alone. Against it, "evaluated and then compared" can mean that everything is evaluated
first; and for `inside`, 11.3.5 does not list the operator among those that skip an operand.

Decided by the project owner. Code: `Lowerer::match_any` (`src/lower/Statements.cpp`). Tests:
`tests/lrm/selection_statements/case_stop_after_match`, `case_inside_stop_after_match`,
`case_stop_after_match_types`.

## 92. Real and partly unknown `repeat` counts (12.7.2, 6.12.1)

A real count is legal and is rounded to the nearest integer, halves away from zero, as 6.12.1
converts reals: `repeat (2.5)` runs three times. A count with any x or z bit is unknown and runs the
body zero times.

Decided by the project owner. Tests: `tests/lrm/loops/repeat_real_count`,
`repeat_no_iterations`.

## 93. What `disable` ends besides the process in the block (9.6.2, 9.6.3, 9.3.3, 6.21)

An activity belongs to every named block and task activation it was started in until it ends, and
`disable` ends all activity that belongs to what it names. So `fork : f ... join_any disable f;` ends
the branches that still run, and disabling a task that has returned ends the children it left. It
also ends a child forked by a task the block called, whether or not that task has returned. A
process that has left the block is not affected. Against it, 9.6.2 gives a `disable` no effect when
"the block is not currently executing", and 9.6.3 says it "uses the static, syntactical information
of the disabled block".

Clotho refuses to disable a block or task that calls a subroutine that forks (docs/TODO.md).

Decided by the project owner. Tests: `tests/lrm/disable` (`finished_fork_children`,
`finished_block_children`, `finished_task_children`, `block_returned_task_children`).

## 94. What a continuous assignment waits on (10.3, 10.3.2, 4.9.1, 11.5)

A continuous assignment is evaluated again when anything its right-hand side reads changes,
including a variable read only inside a function it calls, and in functions that one calls; a
function's own local variables do not count. 10.3 has the assignment occur "whenever the value of
the right-hand side changes", and by 10.3.2 and 11.5 a function call is an operand. Against it, 4.9.1
makes the process sensitive to "the source elements in the expression", and 9.2.2.2.2 gives
sensitivity to a function's body to `always_comb` alone. A procedural `assign` and a `force` do the
same, as 10.6 treats them "just as a continuous assignment". `always @*` waits only on the arguments
(9.2.2.2.2). iverilog 13 waits only on the names in the expression.

Decided by the project owner. Clotho does not follow it yet (#449). Tests:
`tests/lrm/functions/continuous_assign_reads`, `force_reads_function`.

## 95. Unknown bits under `**` and unary `+` (11.4.3)

- `x ** 0` is x: a power with an integral result and an x or z bit in either operand is all x, so
  `logic [3:0] a = 'x;` gives `a ** 0` = `xxxx`. 11.4.3 says of the arithmetic operators that for
  such an operand "the entire result value shall be x". Against it, Table 11-5 says "Anything to the
  zero exponent is 1".
- `+m` is all x when any bit of `m` is x or z: `+4'b1x0z` is `xxxx`, as `0 + m` is. 11.4.3 and
  Table 11-1 count unary `+` among the arithmetic operators, which have that rule. Against it,
  Table 11-6 gives `+m` as "Unary plus m (same as m)".

Ruled by the LRM judges (Inferred).

## 96. Real division by zero, and sign casts of a real (11.3.1, 11.4.3, 11.7)

- A real divided by zero gives the IEEE 754 result: `1.0 / 0.0` and `-1.0 / 0.0` are the two
  infinities and `0.0 / 0.0` is a NaN. The result has type real, which holds no x, and 6.12 makes a
  real an IEEE 754 value. Against it, 11.4.3 says of the division operators that "if the second
  operand is a zero, then the entire result value shall be x", in a paragraph that opens with
  integer division.
- `$signed(2.5)` and `$unsigned(2.5)` are errors. 11.7 returns a packed array "with the same number
  of bits and value of the input expression", and a real has no number of bits. Against it, no
  sentence forbids the call.

Ruled by the LRM judges (Inferred).

## 97. Width of a sum next to a real or in a condition (11.6.1, 11.8.2, 12.4)

With `logic [3:0] a4, b4;` a sum is as wide as its own operands in both places, so its carry is
lost.

- `real r = a4 + b4;` with 9 and 8 stores 1.0. A real has no bit length to give the sum; where a
  real operator has an integral operand, 11.8.2 has it "treated as if it were self-determined and
  then converted to real". Against it, 11.6.1 says "the bit size of the right-hand expression of an
  assignment depends on itself and the size of the left-hand side".
- `if (a4 + b4)` with 8 and 8 is false, and so for `while`, `for`, `do` and `wait`. 11.6.1 makes an
  expression context-determined when "it is part of another expression", which a condition is not.
  Against it, 12.4 says that `if (e)` and `if (e != 0)` "express the same logic", and the literal 0
  is 32 bits wide.

Ruled by the LRM judges (Inferred).

## 98. x and z bits in signed operands and against reals (11.4.4, 11.4.5, 11.8.4)

- An x bit in a signed operand spoils only what the operator's own clause says it does. With
  `logic signed [3:0] s = 4'sb1x00;`, `s & 4'sb1010` is `1000`, `|s` is 1, `s >>> 1` is `11x0`,
  `s == 4'sb0000` is 0 and `s + 4'sb0` is `xxxx`. 7.2.1 names "arithmetic and logical operators" as
  two families, so the "nonlogical operation" of 11.8.4 is an arithmetic one. The rule of 11.8.4
  that an x or z sign bit fills an extension stands. Against it, 11.8.4 says "any nonlogical
  operation", and `>>>` is called an arithmetic shift.
- A real compared with a value that has x bits: `<`, `<=`, `>` and `>=` give x, `==` and `!=` give
  x only if the x bits could change the answer, and arithmetic reads them as 0. So
  `1.5 < 4'bxxxx` is x, `1.0 == 4'b000x` is x, `1.5 == 4'b000x` is 0 and `1.5 + 4'bxxxx` is 1.5.
  11.4.4 gives x when "either operand" has an x, and 11.4.5 only when the relation is ambiguous
  "due to unknown or high-impedance bits in the operands". Against it, 11.4.4 also calls this "a
  comparison between real values", and a real has no x bits. In a constraint, an x result is an
  evaluation error, which only `&&`, `||`, `->` and an unselected `?:` arm can discard (note 268).

Ruled by the LRM judges (Inferred).

## 99. Enum values as the arms of `?:` (10.8, 6.19.3, 6.19.4)

`e = c ? RED : GREEN;` needs no cast, nested `?:` included. 10.8 makes the second and third operands
of `?:` in an assignment assignment-like contexts, so each arm is checked as if assigned to `e`. An
arm that is a number or a value of another enum type still needs a cast, and an x condition stores
the merged value even if it names no member. Against it, 6.19.4 has an enum variable used "as part
of an expression" cast to its base type.

Ruled by the LRM judges (Inferred).

## 100. One-bit and 2-state part-selects, and unsized operands in braces (11.4.12, 11.5.1)

- `v[3:3]` is a legal one-bit part-select. 11.4.12.1 uses `a[P-1:0]` and calls it "legal for all P
  from 1 to 32". Against it, 11.5.1 says the first index "shall address a more significant bit than
  the second expression".
- The out-of-range bits of a 2-state part-select read 0: for `bit [7:0] v = 8'hFF;`, `v[8 +: 4]` is
  0. 11.5.1 has an invalid bit-select return "0 for 2-state", and `v[8 +: 1]` must agree with
  `v[8]`. Against it, 11.5.1 says a part-select wholly out of range "shall yield the value x".
- Only an operand that is itself an unsized number is forbidden in braces: `{1}` is an error,
  `{a + 1}` and `{'1}` are legal. 11.4.12 gives the reason as "the size of each operand in the
  concatenation". Against it, the clause says "Unsized constant numbers shall not be allowed in
  concatenations", and an unsized number inside a sum leaves its size "At least 32 bits".

Ruled by the LRM judges (Inferred).

## 101. A zero replication of strings (11.4.12.1, 6.16)

`r = {0{"Hi"}};` with a string `r` is legal and stores the empty string. Table 6-9: "If the value
of multiplier is zero, then the result shall be of string type and shall be the empty string."
Against it, 11.4.12.1 allows a zero replication "only within a concatenation in which at least one
of the operands of the concatenation has a positive size", which is a rule about bits.

Ruled by the LRM judges (Inferred).

## 102. What `inside` evaluates and compares (11.4.13)

- `inside` evaluates every member, even after a match (`case ... inside` stops, note 91). 11.3.5
  says of the operators that do not short-circuit that "all of their operand expressions are always
  evaluated". Against it, 11.4.13 says the members "are scanned until a match is found".
- The left operand is sized for each comparison separately, so `x inside {A, B}` equals
  `x inside {A} || x inside {B}` (outside constraints; in one, only the `||` form hides an error, note 268);
  a function call in `x` runs once. With `logic [3:0] a4 = 8,
  b4 = 8;`, `(a4 + b4) inside {8'd16, 4'd1}` and `(a4 + b4) inside {8'd1, 4'd0}` are both 1. 11.4.13
  calls the result "the OR reduction of all the comparisons", each with `==` or `==?`, and
  `case ... inside` sizes the same way. Against it, the left operand is one expression that takes
  two values.
- A range is `(e >= lo) && (e <= hi) && !(lo > hi)`, each comparison sized and signed on its own,
  and a `$` bound drops its comparison. With `logic signed [7:0] s = -1;`, `s inside {[0:8'd255]}`
  is 0; `5 inside {[-5:8'd10]}` is 0 because `-5 > 8'd10` unsigned, so the range is empty. 11.4.13
  defines a range through `>=` and `<=`, which take two operands each. Against it, 11.4.13 says
  "inclusively within the range", which suggests one ordering for all three values.
- One false comparison makes a range false even if the other is x: `7 inside {[4'bxxxx:5]}` is 0,
  `3 inside {[4'bxxxx:5]}` is x (outside constraints; in one, an x bound is an error, note 268).
  A value is in a range when both comparisons hold, and `x && 0` is
  0. Against it, 11.4.13 returns x if "some of the comparisons result in x".

Ruled by the LRM judges (Inferred).

## 103. Streaming: unpack order, where a stream may stand, casts and handles (11.4.14, 6.24.1)

- `<<` unpack undoes `<<` pack: take the bits needed from the left of the source, cut blocks from
  the left so that the short block is last, then reverse the block order. `{<<4{a6}} = 6'b010111;`
  leaves `a6` 110101, and `{<<4{a6}}` reads 010111. 11.4.14 calls unpack "the reverse operation".
  Against it, the only slicing rule, "starting with the right-most bit", applied to the source gives
  011101.
- A stream may be used wherever a value is assigned to an object of known type: ports, by-value
  arguments, `return`, assignment-pattern members and typed parameters. It is an error as an arm of
  `?:`, as a `ref` argument, as the connection of a `ref` or `inout` port and where no type is
  stated, as in `$display`. 11.4.14
  makes it "an error to use a streaming_concatenation as an operand in an expression without first
  casting it". Against it, 11.4.14 speaks of an "assignment", not of the wider assignment-like
  context.
- A cast of a stream aligns left like an assignment: `int'({>>{8'hA5}})` is `a5000000`. A narrower
  fixed-size type is an error, and so is a size cast such as `32'(...)`. 6.24.1 says a cast returns
  what a variable of the type "would hold after being assigned the expression". Against it, 11.4.14
  calls this a "bit-stream cast", and 6.24.3 makes unequal fixed sizes an error when a type is
  unpacked.
- A stream may be the target of `force`, `release` and procedural `assign` and `deassign` where every
  operand is a whole singular variable, which could be a target by itself. A select, an array and a
  class handle are errors. The syntax of 10.6 takes any `variable_lvalue`, a stream included. Against
  it, 10.6.1 and 10.6.2 name "a concatenation" and no stream.
- `q <= {>>{x}}` and `{>>{q}} <= x` are legal for a queue that is not automatic. 10.4.2 bans
  "elements of dynamically sized array variables", and the whole queue is none. Against it, 7.6
  assigns an array "by assigning each element".
- Streaming a base-class handle streams the whole object, derived members included, and unpack
  writes them. 11.4.14.1 streams "each data member of the referenced object", and 8.12 uses that
  term for the whole derived object. Against it, the first branch of 11.4.14.1 casts anything "of
  any bit-stream type", which a class of such members is, sized by its declared type.

Ruled by the LRM judges (Inferred).

## 104. Assignments inside expressions, and `C::n` as a target (11.3.6, 8.23)

- `(h = new)` inside an expression is an error, as are `(d = new[3])` and `(h = D::new)`; `(h = g)`
  is legal. A.8.3 allows `( operator_assignment )`, whose right side is an expression, which `new`
  is not. Against it, 11.3.6 says an expression "can include a blocking assignment". (Inferred)
- An initializer at module level cannot assign: `int x = (y = 3);` is an error there, as in a
  package or a class property. 11.3.6 forbids it "in an expression that is not within a procedural
  statement". Against it, 10.5 calls a variable initializer "a special case of procedural
  assignment". (Text)
- In a block or subroutine the same initializer is legal, for a static variable too, and `++` and
  `--` likewise: the declaration stands inside a statement. 13.4 runs a function body "as if they
  were enclosed in a begin-end group". Against it, 9.3.5 counts only a "non-declaration statement"
  as a procedural statement. (Inferred)
- `C::n = 1`, `C::n += 1`, `C::n <= 1`, `C::n++` and `C::n` as an output argument are legal. 8.23
  says such expressions can be "written (in assignments or subroutines calls)". Against it, the
  `variable_lvalue` of A.8.5 lists no `class_scope`. (Inferred)

Ruled by the LRM judges (Inferred; the module-level initializer is Text).

## 105. What the restrictions on `always_comb` and `always_ff` cover (9.2.2.2, 9.2.2.4)

The limits apply to the procedure's own statements and stop at a task call.

- All three kinds of `fork` are errors written in an `always_comb`, `join_none` included; a called
  function may contain one. 9.2.2.2.2 bans "fork-join statements", and 9.3 delimits one parallel
  block by "fork and join, join_any, or join_none". Against it, 13.4 lists "fork-join,
  fork-join_any" apart from "fork-join_none constructs", so "fork-join" can mean one form.
- `y <= @(e) a;` is legal in `always_comb`, with `e` not in the sensitivity list, and an error in
  `always_ff`, where it is a second event control; `y <= #1 a;` is legal in both. 9.2.2.4 requires
  "one and only one event control". Against it, that sentence goes on "and no blocking timing
  controls", so it may mean only controls at which the procedure waits.
- A task call is legal in `always_comb` even if the task blocks, so `mbx.get(y)` is legal and the
  procedure waits there; `wait`, `#` and `@` written in the procedure are errors. 9.2.2.2.1 says
  "Task calls are allowed in an always_comb". Against it, 15.4.5 says of `get()` that "the current
  process blocks".
- An `always_ff` may call a task that has timing controls, and may contain a `fork` with no timing
  control of its own. 9.2.2.4 limits the procedure's own "event control" and "blocking timing
  controls" and does not repeat the `fork` ban. Against it, 13.4 counts fork-join among the
  "time-controlling statements".
- Two `always_comb` procedures may call the same static function: the one-writer rule covers
  variables declared outside the function. 12.4.2.2 and 16.4.5 show such calls with defined
  results. Against it, 9.2.2.2 says variables assigned there "shall not be assigned by any other
  process", with no exception for a function's static locals.

Ruled by the LRM judges (Inferred).

## 106. `always_comb` sensitivity to partly written variables and indexes (9.2.2.2.1)

- A variable both read and partly written leaves the list by the written elements only. With
  `logic [7:0] v, y;`, `always_comb begin v[0] <= a; y = v; end` wakes on `v[7:1]` and not on
  `v[0]`; a write to `v[i]` removes all of `v`. 9.2.2.2.1 works on "the expansions of the longest
  static prefix", and 6.5 calls each bit "an independent element". Against it, exception b) covers a
  whole "expression" that is also written, and `v` is not written as a whole.
- In `y = obj.arr[i];` the index `i` is in the list and `obj` and `arr` are not: `i` is a variable
  read in its own right. Against it, 9.2.2.2.1 says references to class objects "do not add anything
  to the sensitivity list" except "for any contributions from argument expressions", which an index
  is not.

Ruled by the LRM judges (Inferred).

## 107. What `@*` includes for unpacked arrays and compound assignments (9.4.2.2)

- `@*` over `y = m[i];` wakes when any element of `m` changes. 9.4.2.2 adds "All net and variable
  identifiers", and its example 6 lists `state` for `state[IDLE]`. Against it, no written event
  expression can say the same, since 9.4.2 allows an aggregate only if the expression "reduces to a
  singular value".
- `y += a;` and `y++;` read `y`, so `@*` includes it. 11.4.1 makes a compound assignment
  "semantically equivalent" to the plain one with `y` on the right. Against it, `y` appears in the
  statement only as its target.

Ruled by the LRM judges (Inferred).

## 108. Changes an event control must see, and edges of handles (9.4.2)

- A result that changes and changes back in one time step is still an event, whether it comes from a
  method, an operator, a select or a property: after `q.push_back(1); void'(q.pop_back());` a
  process at `@(q.size())` wakes. It may read either size, as it may run between the two calls.
  9.4.2 detects "any change in the value of the expression". A `wait` differs: 9.4 has it act as
  an event control in a `while` loop, so it tests again when it runs, and `wait (q.size() > 0)` may
  stay blocked. Against it, 4.5 only schedules an evaluation, which 4.7 lets run after the second
  change.
- `@(posedge s)` is an error for a string, class handle, chandle, event or virtual interface. 9.4.2
  detects an edge "only on the LSB of the expression", and these have none. Against it, only real
  operands are named as prohibited, by 6.12.

Ruled by the LRM judges (Inferred).

## 109. A delay whose value is zero (9.4.1, 4.4.2.3, 4.9.3)

The value decides, after rounding: with `int d = 0;`, `#d` suspends the process to the Inactive
region, or Re-Inactive in the reactive set, as `#0` does. So an `initial` that starts with `#d` runs
on after another `initial` that does not wait. 4.9.3 says "If the delay is 0, the process is
scheduled as an Inactive event". Against it, 4.4.2.3 speaks of "an explicit #0 delay control",
which may mean the literal.

Ruled by the LRM judges (Inferred).

## 110. Fork blocks and the order of initializers (9.3, 6.21, 10.5)

- A static variable declared in a `fork` is initialized once, before simulation starts:
  `repeat (2) fork static int s = 0; begin s++; $display(s); end join` prints 1, then 2. 6.21 says
  `static` shows the "intent of executing that initialization only once at the beginning of
  simulation". Against it, 9.3.2 initializes the variables declared in a fork "whenever execution
  enters their scope".
- `fork join_any` with no statement does not block. A join waits for processes the fork spawned, and
  9.3.2 is written for "One or more statements". Against it, Table 9-1 has the parent block "until
  any one of the processes" completes, which never happens.
- A `#0` after `join_none` lets the children run, up to their first blocking statement, before the
  parent goes on. 4.4.2.3 has the Inactive events wait until "all the Active events are processed".
  Against it, 9.3.2 says they do not start until the parent "is blocked or terminates", and names no
  region.
- The initializers of one block run in declaration order, so `automatic int a = 3;` followed by
  `automatic int b = a + 1;` gives 4. 10.5 calls an initializer "a special case of procedural
  assignment". Against it, 4.6 guarantees order for statements "within a begin-end block", not for
  declarations.

Ruled by the LRM judges (Inferred).

## 111. Suspended and self-disabled processes (9.7, 9.6.2, 9.6.3, 15.3.3)

- A suspended process in a semaphore or mailbox queue is passed over and keeps its place: the next
  waiter is served, and the suspended one is served at `resume()` if its request can be met. 9.7 has
  `suspend()` "desensitize" a blocked process until it is resumed, and 15.3.3 says "arrival order
  shall be preserved". Against it, strict "first-in first-out" would let nobody pass.
- A process that disables the block that is its whole statement ends KILLED, whoever executes the
  `disable`; if the block is nested inside, the process goes on and can end FINISHED, and an
  `always` procedure restarts. 9.7 defines KILLED as forcibly killed "via kill() or disable".
  Against it, 9.6.2 describes a jump to "the statement following the block", after which the process
  would reach its end.

Ruled by the LRM judges (Inferred).

## 112. Scheduled updates outlive their process and block (4.9.4, 9.6.2, 9.7)

An executed nonblocking assignment's update belongs to the scheduler, not to the process.

- `kill()` and `disable fork` do not cancel it: after `a <= #5 1;` and a kill at time 1, `a` is
  still 1 at time 5. 4.9.4 says the statement "schedules the update as an NBA update event". Against
  it, 9.6.2 leaves open whether a `disable` of a task stops the assignments it scheduled.
- Disabling a named block does not cancel the updates its statements scheduled:
  `begin : blk a <= 1; disable blk; end` still sets `a`. 9.6.2 leaves such results unspecified only
  "if the task is disabled". Against it, 9.6.2 says that "All activities enabled within the named
  block or task shall be terminated".

Ruled by the LRM judges (Inferred).

## 113. Who is served first at a semaphore or mailbox (15.3, 15.4)

- A small request is served even while a larger, earlier one waits, and among the waiters that can
  be served the earliest goes first: after `s.get(2)` and then `s.get(1)` wait, `s.put(1)` serves
  the `get(1)`. 15.3.3 returns keys whenever enough are available, and 15.3.2 says a waiting process
  "shall execute if enough keys have been returned". Against it, "The semaphore waiting queue is
  first-in first-out (FIFO)".
- `put()` gives the key or message to the waiter during the call: `try_get()` right after it fails,
  and `num()` does not count the message. A waiting `put()` places its message during the `get()`
  that makes room. 15.3.2 says the waiter "shall execute". Against it, 15.3.3 can be read as the
  waiter taking the keys itself when it runs.
- A mailbox has one waiting queue: processes blocked in `get` and `peek` are served in the order
  they arrived. A `peek` copies the message and leaves it for the next in line; a `get` removes it,
  and everyone behind waits for the next message. 15.4.5 says the queue preserves their "arrival
  order". Against it, 15.4.7 says that while a message remains, "any process blocked in either a
  peek() or get() operation shall become unblocked".

Ruled by the LRM judges (Inferred).

## 114. Message types of mailboxes (15.4.9, G.4)

- `put` and `try_put` of a `mailbox #(T)` take anything assignment compatible with `T` and convert
  it; `get`, `try_get`, `peek` and `try_peek` need an equivalent type. So a `mailbox #(byte)` takes
  `m.put(5)`, and `m.get(i)` with an `int i` is an error. G.4 declares `put(T message)` against
  `get(ref T message)`. Against it, 15.4.9 names `put` among the calls that "use argument types
  equivalent to the mailbox type".
- An unpacked structure or array is illegal as a message of a plain `mailbox` and legal in a
  `mailbox #(T)` of its type. 15.4.3 takes "any singular expression", which G.4's
  `dynamic_singular_type` matches, and a type parameter replaces that limit. Against it, 15.4.9
  calls the compile-time check "The only difference" between the two kinds.

Ruled by the LRM judges (Inferred).

## 115. Which event object an operation uses (15.5)

An operation on an event uses the object the variable named when it began.

- A process blocked at `@e1` wakes when its object is triggered through another variable, after
  `old = e1; e1 = e2; -> old;`. 15.5.1 unblocks "all processes currently waiting on that event".
  Against it, 15.5.5.1 says such a process "shall never unblock", in an example where nothing else
  names the old object.
- Assigning `e` does not release or redirect a process blocked in `wait (e.triggered)`. 15.5.5.1
  says the assignment "only affects the execution of subsequent event control or wait operations".
  Against it, 15.5.3 reevaluates on a change to "the event prefix", which an assignment is.
- `->> #5 ev[i];` triggers the object `ev[i]` named when the statement ran, even if `i` changes
  before time 5. 10.4.2 evaluates an index in a nonblocking target together with the right-hand
  side. Against it, 15.5.1 creates the update event only "in the time in which the delay control
  expires".

Ruled by the LRM judges (Inferred).

## 116. `wait_order`, `@(e.triggered)` and events as Booleans (15.5.3, 15.5.4, 15.5.5.3)

- `wait_order` ignores triggers of its later events from before it started, for success and for
  failure: after `-> b;`, a new `wait_order (a, b)` succeeds on `-> a; -> b;`. 15.5.4 says "Only the
  first event in the list can wait for the persistent triggered event". Against it, the same clause
  says preceding events "shall all be untriggered at this point", which can mean the triggered
  state.
- `@(e.triggered)` that starts while the state is already true wakes at the next trigger in a later
  time step, not at a second trigger in the same one. 15.5.3 has the method return false just before
  that trigger. Against it, 15.5.3 says the state becoming false at the end of a step "will not
  affect an event control".
- `!e`, `a && b`, `||`, `->`, `<->` and conditions are legal on events and test for non-null; `~e`
  and `e & 1` are errors. 15.5.5.3 allows a "Test for a Boolean value" that is 0 for `null`. Against
  it, 15.5.5.3 begins "Only the following operators are allowed" and Table 11-1 gives events no
  logical operator.

Ruled by the LRM judges (Inferred).

## 117. A batch of nonblocking updates, and repeated events at one time (10.4.2, 9.4.5)

- All updates of one NBA batch land before any process they wake runs, one that only reads
  included: with `always @(a) $display(b);`, `a <= 1; b <= 1;` prints 1. 10.4.2 has the blocking
  events "processed after the scheduled nonblocking events". Against it, 10.4.2 names only blocking
  assignments, and the reference algorithm of 4.5 takes "any event from region".
- `a = repeat (2) @(posedge p or negedge q) 7;` counts two events that happen with no suspension
  between them, as with `p = 1; q = 0;` in one process. 9.4.5 has each of two such events "detected
  and counted separately". Against it, Table 9-3 writes the blocking form as two successive `@`
  statements, which would miss the second.

Ruled by the LRM judges (Inferred).

## 118. Which delay a continuous assignment uses, and when it is read (10.3.3, 28.16)

- On a vector the falling delay applies whenever the whole new value is zero, whatever it was, the
  turn-off delay only when every bit becomes z, and the rising delay otherwise. With
  `assign #(10,20,30) w = a;` the values `2'b1x`, `00`, `z0` and `zz` take 10, 20, 10 and 30. 10.3.3
  lists the cases by the value the right side makes its transition to, and "For all other cases, the
  rising delay shall be used". Against it, a condition is true for any "nonzero known value"
  (12.4), so "nonzero" alone can mean having a 1 bit.
- With two delays, a vector going to z takes the smaller one: `#(10,4)` gives `zz` after 4. 28.16
  says the delay to high impedance "shall be the lesser of the two delay values". Against it, 10.3.3
  cites 28.16 only for a scalar net.
- A one-bit target follows the gate rule, even a bit of a vector net (`assign #(10,4) w[0] = a;`
  goes to x after 4). A wider target, a concatenation included, takes one delay for the whole value.
  10.3.3 gives the vector rules for "a vector net" and handles one value and one pending event.
  Against it, `w[0]` references a vector net, and 28.8 lists "scalar nets or bit-selects of vector
  nets" separately.
- A delay expression is evaluated each time an update is scheduled; a change of it alone moves
  nothing. With `assign #d w = a;`, a change of `d` affects the next change of `a`. 10.3.3 step d
  calculates the delay when it schedules the event. Against it, 10.3.3 speaks of "the delays
  indicated on the statement", which could mean fixed numbers.
- Gate and net delays read x, z and negative values as a procedural delay does (notes 39 and 56),
  each value before a minimum is taken, so an x delay makes the minimum 0: `buf #(-1) g (o, i);`
  never delivers. 28.16 gives gates and nets one delay mechanism, and 9.4.1 has the only conversion
  rule. Against it, 9.4.1 speaks of the "delay control" of a procedural statement.

Ruled by the LRM judges (Inferred).

## 119. Drive strength on vector, supply and variable targets (10.3.4, 6.7.1)

- A drive strength on a continuous assignment to a vector net is legal and applies to each bit:
  `assign (pull1,pull0) w = 2'b11;` loses to `assign w = 2'b00;`. 6.7.1 says "each bit of a net
  shall have additional strength information". Against it, 10.3.4 says "This applies only to
  assignments to scalar nets".
- On a supply net the strength is legal and has no effect: a `supply0` net stays 0. 10.3.4 excepts
  "nets of types supply0 and supply1" from strength. Against it, the same sentence reads as
  excluding the strength itself, not only its effect.
- A drive strength on a continuous assignment to a variable is an error. In Syntax 10-1 only the net
  form has a `drive_strength`. Against it, 6.5 speaks of a continuous assignment to a variable where
  "the strength is lost", with only a warning.

Ruled by the LRM judges (Inferred).

## 120. Targets of continuous and procedural continuous assignments (10.3, 10.6, A.8.5)

- The index in the target of a continuous assignment is constant: `assign m[i] = a;` is an error,
  `assign m[1] = a;` legal. For a net, `net_lvalue` takes only a `constant_select` (Text). For a
  variable, Table 10-1 asks for a "Constant bit-select of a vector net or packed variable", and
  10.3.2 evaluates again only on a right-hand change (Inferred). Against it, 4.9.1 has a continuous
  assignment use "current values to determine the target".
- One concatenation cannot mix nets and variables as targets, in `assign` or `force`. A.8.5 gives
  `net_lvalue` and `variable_lvalue` separate forms, each holding only its own kind. Against it,
  Table 10-1 allows a concatenation "of any of the above", which includes both. (Inferred)
- A variable index in `force` or procedural `assign` is read once, when the statement executes:
  after `force m[i] = a; i = 1;` the force stays on `m[0]`; `release m[i]` and `deassign m[i]` read
  `i` when they execute. A net's index must be constant (Text). For a variable, 10.6.2 keeps a force
  "until a release procedural statement is executed on the variable", so it belongs to one variable
  (Inferred). Against it, 4.9.2 too speaks of "current values to determine the target".

Ruled by the LRM judges (Inferred; the net cases of the first and last rules are Text).

## 121. Releasing and forcing part of a vector or structure (10.6.2, 7.2.1, 7.4.1)

- `release v[0];` and `deassign v[0];` of a variable are errors, since `force` and `assign` act on
  whole variables there. 10.6.2 says a force "shall not be a bit-select or a part-select of a
  variable". Against it, the syntax of `release` takes any `variable_lvalue`, and the ban speaks of
  "The left-hand side of the assignment".
- Releasing one bit of a forced net frees only that bit; after `force w = 2'b11; release w[0];` bit
  1 still follows the force. 10.6.2 lets a force be a "constant bit-select" of a vector net, and
  `release w` frees every forced bit. Against it, 4.9.2 says a release "deactivates any
  corresponding assign or force statement(s)", which could mean the whole statement.
- A packed member or element is a part: forcing `s.f` of a packed struct variable is an error, and
  forcing `n[1]` of a `wire [1:0][7:0] n` is legal, as is a member of an unpacked struct, a whole
  variable. 7.4.1 calls packing "a mechanism for subdividing a vector into subfields". Against it,
  7.4.5 defines "part-select" for single-dimension arrays.

Ruled by the LRM judges (Inferred).

## 122. Forcing an input port or an `always_comb` variable (10.6.2, 6.5, 9.2.2.2)

`force p = 1;` on an input-port variable and `force y = 1;` on a variable that an `always_comb`
writes are legal; a procedural `assign` to either is an error. After the releases `p` returns to its
port value, and `y` keeps 1 until the `always_comb` next runs. The bans are on assignments, and 6.5
says a force "is neither a continuous nor a procedural assignment". Against it, 6.5 says so about
its own rule, not 9.2.2.2's, and 4.9.2 calls a force "a process".

Ruled by the LRM judges (Inferred).

## 123. A variable as a gate output (6.5, 10.3.2)

`buf g (v, a);` with a variable `v` is legal when the gate is its only driver; a second gate, an
`assign` or a procedural write to `v` is an error. The output is one bit, strength is lost, H and L
become x, and a 2-state variable turns x and z into 0. Terminals that are bidirectional still need
nets. 10.3.2 says a variable may be written by "one primitive output". Against it, 4.9.6 says output
terminals "shall be connected directly to 1-bit nets or 1-bit structural net expressions".

Ruled by the LRM judges (Inferred).

## 124. Gates with one input or an odd number of inputs (28.4)

- `xnor` is the inverse of `xor` over all its inputs: `xnor g (o, 1'b1, 1'b1, 1'b1);` gives 0.
  11.4.9 computes reduction XNOR as the inverse of reduction XOR. Against it, 28.4 says versions
  with more inputs "shall have a natural extension", which could mean applying the two-input table
  again.
- With one input `and`, `or` and `xor` act as `buf`, and `nand`, `nor` and `xnor` as `not`:
  `and (o, 1'bz)` gives x. This is the same extension downwards. Against it, 28.4 shows no table for
  one input.

Ruled by the LRM judges (Inferred).

## 125. Gate instance arrays and terminal widths (28.3.5, 28.3.6, 4.9.6, 10.7)

- A gate array may have any number of dimensions, and `[4]` is allowed: `and g [2][1:0] (o, a, b);`
  is four gates, `g[1][0]` to `g[0][1]` taking `o[0]` to `o[3]` as 23.3.3.5 orders them. Syntax 28-1
  allows any number of `unpacked_dimension`. Against it, 28.3.5 says the range "shall be specified
  by two constant expressions".
- A single gate uses the least significant bit of a wide input, so `buf g (o, 2'b10);` gives 0, and
  a wide output or inout is an error. 4.9.6 assigns an input expression to an implicit one-bit net,
  and 10.7 discards the upper bits. In an array the widths must fit exactly, `g [0:0]` included.
  Against it, 28.3.6 says for arrays that "Too many or too few bits to connect to all the instances
  shall be considered an error".

Ruled by the LRM judges (Inferred).

## 126. A gate that drives a 2-state member of a net (4.9.6, 6.7.1, 7.2.1, 6.11.2, 10.8)

A net of a packed struct with `logic` and `bit` members is 4-state throughout, and the member's type
matters only where its value is read or assigned.

```
typedef struct packed { logic a; bit b; } s_t;
wire s_t w;
bufif1 g (w.b, d, en);             // en = 0: w is zz, w.b reads 0
assign w.b = en ? d : 1'bz;        // en = 0, in place of g: w is z0
```

- A primitive output is connected to the net's bit without conversion, so a gate that is off leaves
  z there, and a second driver of 1 makes the bit 1. 4.9.6 connects the terminal directly, "with no
  intervening process that could alter the strength". Against it, 7.2.1 converts "from 2-state to
  4-state when writing them", and a gate output does write the member. (Inferred)
- A continuous assignment to the member converts to `bit` first, so `1'bz` drives a strong 0, and a
  second driver of 1 gives x. 10.8 makes it an assignment to a `bit` target, and by 6.11.2 "any
  unknown or high-impedance bits shall be converted to zeros". Against it, 6.7.1 says a net "is
  composed entirely of 4-state bits and is treated accordingly". (Inferred)
- Reading the member converts: `w.b` of a z or x bit is 0, while `w` and `w[0]` show the bit. 7.2.1
  has "an implicit conversion from 4-state to 2-state when reading those members". Against it, the
  same bit then reads differently by name and by index. (Text)

Ruled by the LRM judges (Inferred; reading the member is Text).

## 127. Non-ANSI port declarations (23.2.1, 23.2.2.1-23.2.2.3)

- `module m(q); output logic q; ... endmodule` declares a variable, completely, so a later
  `logic q;` is an error. 23.2.2.3 makes an output with an explicit data type a variable, and
  23.2.2.2 gives the two styles "the same syntax". Against it, 23.2.2.3 states its rules for ANSI
  lists.
- A body may not declare a port that the list lacks: `module m(a); input a; input b; endmodule` is
  an error on `b`. 23.2.2.1 has the body give "declarations of the port characteristics", and there
  is no port to give them for. Against it, no sentence forbids it, and Example 1 of 23.2.3 omits a
  listed port.
- The two declarations of a port must agree in range: `output [7:0] q; logic q;` is an error, and so
  is `output q; logic [7:0] q;`. 23.2.2.1 requires the two ranges to "be identical". Against it,
  that sentence opens "If the net or variable is declared as a vector", and here one side is scalar.
- `output [31:0] q; integer q;` is legal, and so is a typedef with the same bit range for `[7:0]`.
  7.4.1 calls `integer` the "same as logic signed [31:0]". `output q; integer q;` and a `[0:7]` type
  against `[7:0]` are errors. Against it, the variable's declaration writes no range.
- Unpacked dimensions must appear in both declarations and agree: `output q [0:1]; logic q [2];` is
  legal, `output q [0:1]; logic q;` is not. 23.2.2.3 likewise has unpacked dimensions "repeated".
  Against it, 23.2.2.1 states its matching rule for vector ranges.
- The net or variable may be declared first: `logic q; output q;`. 23.2.2.1 says the name "shall
  also be declared in the body of the module" and gives no order. Against it, it says a port not
  completely declared "can be again declared", which suggests that the port comes first.
- A port reference may select a structure member or an array element, as in
  `module m(.p(s.a), .r(s.b));`: `port_reference` takes a `constant_select` (A.8.4). Against it,
  23.2.2.1 says a port reference "can be one of" a list without members or elements.

Ruled by the LRM judges (Inferred).

## 128. ANSI port lists: inheritance, patterns, defaults and queues (23.2.2.2-23.2.2.4)

- After an interface port, a bare name is another port of that interface: `module m(bus a, b)`. In
  `module n(bus a, logic b)`, `b` is an `inout` wire. 23.2.2.3 inherits from the previous port only
  when direction, kind and type "are all omitted"; an interface port has no direction to give, so
  the first-port rule applies, "it shall default to inout". Against it, a silent `inout` hides a
  forgotten direction.
- An assignment pattern may not be a port expression: `input .p(T'{a, b})` is an error. 10.9 says
  such an expression "shall not be used in a port expression in a module, interface, or program
  declaration". Against it, 23.2.2.2 lists patterns as allowed.
- An unpacked array input cannot have a default. 23.2.2.4 gives defaults to "each singular input
  port", and an unpacked array is not singular (6.4). Against it, the syntax allows one.
- A top-level module's inputs take their defaults: `module top(input logic a = 1'b1);` sees 1.
  23.3.1 has a top-level module "implicitly instantiated", with every port omitted. Against it,
  23.2.2.4 speaks of omission "from the instantiation", and none is written.
- A whole queue or dynamic array may be an input or output port if the port is a variable:
  `input var int p[$]`. 7.6 defines whole-array assignment, and 6.21 restricts only "elements". A
  net port, or one element as a connection, is illegal. Against it, assigning the array writes its
  elements.

Ruled by the LRM judges (Inferred).

## 129. Two ports with one name (23.2.2.1, 23.2.2.2)

- `module m(a, a); input a;` is legal, and each connection drives `a`: `m u(1'b1, 1'b0);` leaves it
  x. Example 6 of 23.2.2.1 says "This is legal". The ban in the same subclause on a second port
  "with this same name" covers names given explicitly, so `(.a(i), .a(j))` is an error. Against it,
  a "shall not" outranks an example if the two conflict.
- A named connection `.a(x)` to such a module connects `x` once, to both ports, which "are tied
  together". Neither port counts as unconnected, so `` `unconnected_drive `` pulls neither.
  `.a(x), .a(y)` is an error. Against it, a name that fits two ports could be called ambiguous.

Ruled by the LRM judges (Inferred).

## 130. Named, `.name` and `.*` port connections (23.3.2, 23.3.3.5)

- Naming a port twice is an error even when both connections are empty: `m u(.q(), .q());`. 23.3.2
  says "Multiple module instance port connections are not allowed", and `.p()` is an "empty named
  port connection" (23.3.2.2). Against it, two empty entries do not conflict in effect.
- A packed connection as wide as the port goes whole to every instance of an instance array, even if
  its type differs: `logic signed [7:0] x; m u[1:0](x);` with an `[7:0]` port. 28.3.6 compares only
  the port expression's width with "the bit length of each single-instance port or terminal".
  Against it, 23.3.3.5 compares the "size and type" of port and connection.
- `.name` connects to any name visible by ordinary lookup, in an enclosing scope too. 23.3.2.3
  connects it when "the instance port name matches the connecting port name", with equivalent types,
  and names no scope. Against it, the same clause errs on a signal that "does not exist in the
  instantiating module".
- `.*` on a port with a default connects a visible name, takes the default when there is no such
  name, and is an error when the module declares the name later. 23.3.2.4 uses the default "if the
  name does not exist in the instantiating scope"; a later declaration exists, and 23.3.2.3 wants it
  declared "prior". A `$unit` declaration after the module is not searched, so the default is used.
  Against it, "instantiating scope" could mean only the generate block that holds the instance.

Ruled by the LRM judges (Inferred).

## 131. What an `extern` module declaration decides (23.5, 23.10.2.1)

- Where the `extern` and the module give a parameter different defaults, the module's applies:
  23.10.2.1 means the value assigned "within the module definition". With `module m(.*);` the
  `extern` list becomes the module's own, default included. Against it, a separate compilation may
  see only the `extern`.
- An `extern` written inside a module may describe an outermost module, and must then match it. 23.5
  says such declarations "can appear at any level". A nested module of that name is matched first,
  and such an `extern` cannot supply the list of an outermost `module m(.*)`, which cannot see it.
  Against it, a declaration inside a module normally declares something local.

Ruled by the LRM judges (Inferred).

## 132. What a `bind` statement's connections and instance list mean (23.11, 6.10)

- An undeclared name in the connections of a bind creates an implicit net in the target:
  `bind t chk c(nosuch);`. 23.11 has the instance act as if it "was present at the very end of the
  target scope", where 6.10 makes a net. The `` `default_nettype `` in force at the bind applies.
  Binds that name the net share it; `.nosuch` or `.*` of another bind does not see it, since the
  order of binds must not matter. Against it, a bind is meant not to intrude on the target.
- An instance of another module in the target list is an error: with `b x();` in `top`,
  `bind a : top.x c i();` fails. The list selects "specified instances of the target scope" (23.11).
  Against it, the list could be read as a filter that selects nothing.

Ruled by the LRM judges (Inferred).

## 133. Nets joined through ports (23.3.3, 4.9.6)

- Across an `inout` port between a `wire` and a `wand`, a merged net is a `wand` (Table 23-1), and
  unmerged each net applies its own table to all the drivers. With the outer `wire` driven 1 and the
  `wand` port driven 0, the two sides read `0 0` merged and `x 0` unmerged. Merging is only
  "permissible" (23.3.3.7), so a portable test accepts both. Against it, the `tran` that 4.9.6
  describes might pass each net's resolved value and not its drivers.
- Merged nets of one type with different delays take the external delay: the wire/wire cell of
  Table 23-1 is "external", and the merged net has "the delay specified for that net". Against it,
  the clause is titled "dissimilar net types".
- A `force` on a net reaches the other side of an `inout` port: the port still conducts, and 10.6.2
  has a `force` on a net "override all drivers of the net". Against it, 10.6.2 speaks only of the
  net named.
- The bits of an `inout` connection of another width join from the least significant end, and the
  extra bits join nothing: a 4-bit net on an 8-bit port reads `zzzz1010`. 10.7 aligns assignments at
  the low bit, and item 8 of 37.16 speaks of an expression "not connected to any of the bits of the
  port" on a size mismatch. Against it, 10.7 covers assignments, and `alias`, the other two-way
  join, requires equal sizes.

Ruled by the LRM judges (Inferred).

## 134. Unconnected ports and unconnected interconnect (22.9, 23.3.3)

- An unconnected input takes its net type's own value, not always z: `tri0`, `tri1`, `trireg`,
  `supply0`, `supply1` and `wire` inputs read `01x01z`. The `'z` of 23.3.3.3 is what the missing
  connection supplies, and the net then resolves it: "Nets with drivers shall assume the output
  value of their drivers", and a `trireg` starts at x (6.6.5, 6.6.6, 6.7.1). Against it, 23.3.3.3
  says the input "shall have the value 'z".
- `` `unconnected_drive `` goes by where the module is defined, not where it is instantiated, and
  pulls unconnected variable ports too, "instead of the normal default" (22.9). A `real` port is not
  pulled, and a port that takes its default is connected. Against it, 23.3.3.2 gives an unconnected
  variable its initial value, and pulls belong to nets.
- An `interconnect` net connected to nothing is an error at the end of elaboration. 23.3.3.7.1 makes
  it "illegal for the type of a simulated net" to be an interconnect then, and a net that merges
  with nothing is its own simulated net. Against it, 23.3.3.7 defines a simulated net as the result
  of a merge.

Ruled by the LRM judges (Inferred).

## 135. Expressions connected to output ports (23.2.2.2, 23.3.3)

- An output may connect to a concatenation that mixes nets and variables: `m u({w, v});` with a wire
  `w` and a variable `v`. 23.3.3.3 allows "a concatenation of nets or variables". Against it, a port
  connection is a continuous assignment, whose syntax does not mix the two.
- An output's port expression may be `a + b`, as in `output .p(a + b)`: an output is driven "from a
  local output expression" (4.9.6). The expression is self-determined, so its carry is lost. The
  same expression on the instance side of an output, or on an input's port expression, is a target
  and is illegal. Against it, 23.2.2.2 names only elements, concatenations and assignment patterns.

Ruled by the LRM judges (Inferred).

## 136. `defparam` and parameter overrides (23.10, 6.20.1)

- Of several `defparam`s of one parameter in one file, the last wins. 23.10.1 says so and keeps
  "undefined" for multiple source files. Against it, C.4.1 says two `defparam`s give "undefined
  results" without that limit.
- A `defparam` does not supply a required value: `module m #(parameter P)();` needs an override at
  the instance. 6.20.1 has the value "specified in every instantiation", and 23.10.3 says it
  "requires an instantiation override". Against it, 23.10 counts `defparam` as an override.
- `defparam d[0].P = 7;` changes only that element of the instance array `d`, and
  `defparam d.P = 7;` is an error. A path with a select names one element, and 23.10.1 keeps a
  `defparam` in an element from changing "a parameter value outside that hierarchy". A connection
  spread across the array to a port whose width then differs between elements is an error (28.3.6).
  Against it, 28.3.5 says instances of an array differ "only by the index".
- `#(.P(), .P(2))` is an error, in either order: with `.P()` "the parameter retains its default
  value" (23.10.2.2), which `.P(2)` would make false. Against it, `.P()` is "without assigning
  anything to it", so there is only one assignment.
- A `defparam` whose target never exists is an error. 23.10.4.1 defers it only "until the next
  iteration", and after the last one the name refers to nothing. One inside an uninstantiated block
  does not exist. Against it, no sentence states the error.

Ruled by the LRM judges (Inferred).

## 137. Types and values of parameters (6.20.2, 6.20.3, 6.20.6)

- An integral value makes an untyped parameter "a logic vector of the same size" (6.20.2), even if
  it came from an enum: its sign follows the value, and `P.name()` is illegal. Against it, 23.10
  says it takes the "type" of the value.
- `parameter logic signed B = 8'hFF;` is one bit, -1; `int A = 8'hFF` is 255 in 32 bits and
  `signed C = 8'hFF` is 8 bits, -1. 6.9 has `logic` "without a range specification" be one bit, and
  only the bare `signed` leaves the size to the value. Against it, `logic signed` can be called "a
  signed type specification" with no range.
- `parameter P = '1;` is 32 bits of ones, as note 45 says: 6.20.2 gives an unsized value an MSB "of
  at least 31". Against it, 10.8 does not make this an assignment-like context, and a
  self-determined `'1` is one bit.
- `parameter signed P = 3.7;` is an integer of at least 32 bits, here 4. `signed` rules out a real
  parameter, the value is rounded (6.12.1), and a real has no size, so 6.20.2's rule for an
  "unsized" value gives the width. Against it, "unsized" is defined only for integer literals.
- `const int c = v;` is illegal for a static `c` and a variable `v`: 6.20.6 lists what a static
  constant can be set to, without variables, and gives only automatic ones "any expression". Against
  it, the list says "can", not "can only".
- A `parameter type class` does not accept an interface class, and `type interface class` does not
  accept a class. 6.20.3 restricts a type parameter by the keyword of a "basic data type", listing
  `class` and `interface class` apart. Against it, an interface class is loosely a kind of class.

Ruled by the LRM judges (Inferred).

## 138. Hierarchical names (23.6, 23.8, 23.9, 6.21)

- A static variable of an automatic function can be read by path, `top.f.s`. 6.21 permits
  hierarchical names for "static variables declared inside automatic tasks and functions". Against
  it, 23.6 says without exception that objects in automatic subroutines "cannot be accessed by
  hierarchical name references".
- An automatic variable can never be read by path, in a static task or block either. A path names
  one object that exists for the whole simulation, and 6.21 makes it "permissible to hierarchically
  reference any static variable". Against it, no sentence bans this case outright.
- `u[0].v` is illegal when `u` is a single instance. 23.6 allows a select only after names that
  "refer to instance arrays or loop generate blocks". Against it, the grammar allows it.
- An upward reference takes a module name at a nearer level before an instance name farther up:
  names are "searched first at the current level and then in higher level modules" (23.9). Instance
  precedence settles a tie within one level. Against it, the sentence that gives instances
  precedence states no such limit.
- A loop generate block with no iterations still ends the search in its own module: `g[0].v` there
  is an error, not a `g` farther up. 27.4 has the array "considered to be declared", and under 23.8
  a) a name found in the module is a downward reference from there. In a module above the reference
  the failed match continues upward. An unselected conditional block declares nothing (27.5).
  Against it, 23.8 looks for a scope, and none exists.

Ruled by the LRM judges (Inferred).

## 139. What generate constructs may contain and how blocks are named (27.2-27.6, A.1)

- A module, interface or program may not be declared in a generate block. Footnote 35 makes the item
  "only be legal" as a `module_or_generate_item`. Against it, 27.2 lists its exclusions and these
  are not among them.
- `generate` regions are legal in interfaces, programs and checkers, never nested: A.1.6 to A.1.8
  each include `generate_region`. Against it, 27.3 says regions "only occur directly within a
  module".
- An end name on an unnamed block is illegal: `if (1) begin int v; end : g`. 9.3.4 allows a
  "matching block name", and there is nothing to match. Against it, the stated error is for a name
  that is "different".
- A directly nested construct takes no number: after `if (1) if (1) begin ... end` the next block is
  `genblk2`. 27.5 has the nested blocks "treated as if they belong to the outer construct". Against
  it, 27.6 numbers each generate construct in the scope.
- `genblk1.v` written inside that block is illegal; write `v`. 27.6 says "an unnamed generate block
  has no name that can be used in a hierarchical name", and the assigned name is for "external
  interfaces". Against it, 23.6 and 27.5 allow hierarchical names from inside the block.

Ruled by the LRM judges (Inferred; `genblk1.v` is Text).

## 140. How generate schemes are evaluated (27.3-27.5)

- A case-generate matches as a `case` statement does (12.5, note 19 for reals): x and z compare
  exactly, the first match wins and a second `default` is an error. 27.3 gives it the syntax of the
  statement. Against it, 27.5 does not refer to 12.5.
- A genvar declared in the loop header is local to that loop, so two loops may each declare `i`, and
  a later loop cannot use it undeclared. 12.7.1 has a `for` loop declaration make "the variables
  local to the loop scope". Against it, 12.7.1 does it through an implicit block, which 27.4 does
  not mention.
- A generate condition is true when it is known and nonzero: `if (1'bx)` takes the `else` and
  `2'b1x` is true, as in 12.4, where true is "a nonzero known value". Against it, an x here is
  probably a mistake, and 27.4 makes an x genvar an error.
- In an uninstantiated block only syntax errors and duplicate names must be reported. 23.9 forbids
  duplicates "regardless of whether the generate block is instantiated", which implies that other
  checks follow instantiation. Against it, an undeclared simple name can be found from the text.
- A genvar behaves as an `integer`: it wraps, and a real assigned to it rounds, so `i = i + 0.4`
  from 1 repeats a value and is an error. 27.4 has a genvar "used as an integer". Against it,
  "integer" may mean a mathematical integer, or that reals are illegal.

Ruled by the LRM judges (Inferred).

## 141. Net aliasing (10.11)

- `wire` and `tri` are one type for `alias`, as are `wand` and `triand`, `wor` and `trior`: 6.6.1
  says wire and tri nets "shall be identical" in syntax and functions. Against it, Table 6-1 gives
  a list of "distinct types".
- An alias repeats another when it names an unordered pair of bits again:
  `alias a = b; alias b = a;` is an error, `alias a = b; alias b = c; alias a = c;` is legal, and
  `alias a = b = c;` already pairs `a` with `b`. 10.11 bans specifying a pair "more than once", not
  implying it. Against it, the VPI list of aliases in 37.76 does not show `a = b`.
- Two different bits of one vector may be aliased, `alias bus[1] = bus[0];`. The ban is on a signal
  aliased "to itself", and each bit resolves independently (6.6.7). Against it, the comment in the
  illegal example of 10.11 says "the bits of bus16 are being aliased to itself".
- One alias may join pairs of different types if each pair matches: with `wire a, c; wand b, d;`,
  `alias {a, b} = {c, d};` is legal. The rule is about "the nets connected". Against it, it can be
  read to cover every net of the statement.
- Aliased nets with different delays or charge strengths are an error: an alias names "the same
  physical net", which has one of each, and no side is external. A delay in a net declaration
  assignment belongs to the assignment (10.3.3). Against it, 10.11 does not list this error.
- Whole unpacked arrays may be aliased, element by element from the left. A net may have "A
  fixed-size unpacked array" type (6.7.1), and assignments (7.6) and ports (23.3.3.5) pair left to
  left. Against it, 10.11 overlays by packed-union rules, and a packed union holds no unpacked
  member.
- Parts of a user-defined nettype net may not be aliased: such a net is atomic, "a single connection
  point" (6.6.7). A whole element of an array of such nets may. Against it, 10.11 does not mention
  it.
- A constant select outside the vector is an error, wholly or partly: an alias names "the same
  physical net, or bits within a net", there is none, and 11.5.1 defines only reads and writes.
  Against it, by 11.5.1 the missing bit could simply join nothing.

Ruled by the LRM judges (Inferred).

## 142. Interface ports and their types (23.3.3.4, 25.3, 25.4, 25.9)

- A port `bus p` accepts an instance of `bus` with any parameter values, and takes them from it:
  after `bus #(16) i();`, `p.d` has 16 bits. 25.9 puts parameters into the type "used in the
  instantiation of an interface or the declaration of a virtual interface variable", and a port
  header is neither. Against it, `virtual PBus v8` with no parameters means the defaults (25.9), so
  a port could too.
- A generic `interface a` port may be connected by position; only `.a` and `.*` are errors. 25.3.3
  says "A named port shall be used" against an implicit one, and 25.5.3 connects generic ports by
  position. Against it, that "shall" is normative and examples are not.
- `p.W` through an interface port is a constant, usable in a `localparam` and a range. 23.7 a) makes
  a name that starts at an interface port "a select of that" port, not a hierarchical name, which
  6.20.2 would forbid; `i.W` through the instance name stays illegal there. Against it,
  `constant_primary` (A.8.4) has no form for a parameter reached through a port.
- What follows an interface port (see the note on ANSI port lists) takes its modport too:
  `bus.mp a, b` makes `b` a `bus.mp`. Array dimensions are not inherited, so in `bus a[4], b` `b` is
  a single `bus`. `var logic b` after one is an error, as it would be an `inout`. 23.2.2.3 says that
  parts which "are all omitted" are inherited from the previous port. Against it, its rule "If the
  direction is omitted, it shall be inherited from the previous port" could make any `logic b` there
  an error.
- `extern interface` and `interface bus (.*);` work as for modules, and programs do the same. Syntax
  25-1 has both forms, and 25.4 gives ports the "syntax and semantics" of modules'. Against it, 23.5
  says "module" throughout.

Ruled by the LRM judges (Inferred).

## 143. Interface instances: arrays, nesting and `defparam` (23.3.3.5, 23.4, 23.6, 25)

- A `defparam` is not allowed inside an interface; write `sub #(4) s();`. `parameter_override`
  belongs to `module_or_generate_item`, and `interface_or_generate_item` (A.1.6) omits it. Against
  it, 25.9 speaks of a `defparam` "declared outside the interface", as if one could be inside.
- Interface arrays connect left to left: `bus arr[0:3]` on `bus p[3:0]` makes `p[3]` be `arr[0]`.
  23.3.3.5 matches "left index to left index" for instance arrays, and 7.6 uses "left-to-right
  order". Against it, the sentence of 23.3.3.5 on array ports gives no order.
- A constant slice such as `arr[3:2]` may be connected to a port array of two, within range and in
  the declared direction. 7.4.5 defines a slice of "an array", and 28.3.5 selects an instance "in
  the same manner as referencing an element of an array". Against it, 23.6 gives instance arrays
  only a single index, the "instance select".
- The index of a port array must be constant: `p[k].v` with a variable `k` is an error. 23.6 takes
  "a constant expression" for a name of an instance array, and the port names one; run-time choice
  is what virtual interfaces are for. Against it, 23.7 a) calls `p[k]` a select, and array selects
  may vary.
- A nested interface sees the names around it, except in its modport lists. 23.4 makes "The outer
  name space is visible to the inner module" for one declared and instantiated in the same scope,
  and 25.5 bans names "declared by another enclosing interface" from modports. Against it, 23.9
  stops the search for a variable at a module boundary.

Ruled by the LRM judges (Inferred).

## 144. What a modport port is (25.5.4, 23.3.3)

- A modport port names the interface's item and copies nothing: 25.5 has it give "a local name for a
  hierarchical reference". So an `input` of a variable is a variable port, to which assigning is an
  error, and an `input` net is a net port, which 23.3.3.1 governs. An expression follows its
  operands. Against it, 25.5.4 gives a port only a type, and 23.2.2.3 makes a plain `input` a net.
- An `output` is the interface's own variable, not a copy driven by a continuous assignment: a write
  shows at once under every name, and two instances may use one modport. An implied assignment would
  make those two drivers of one variable, and 6.5 makes it "an error to have multiple continuous
  assignments", yet 25.7.4 connects two such modules. The rules of 6.5 still apply to the writes
  actually made. Against it, 23.3.3.2 implies an assignment "when a variable is connected to the
  output port of an instance".
- The bits of `.P(r[7:4])` are numbered 3 down to 0, `P[3]` being `r[7]`, since "The self-determined
  type of the port expression becomes the type for the port". A whole variable, member or element
  keeps its range, and an unpacked slice its indices (note 67). Against it, note 67's rule for
  slices suggests that a packed part-select keeps `[7:4]` too.
- One bit of an output that names a concatenation may be written: `p.P[0] = 1` for
  `output .P({a, b})` writes `b`. 11.4.12 bans writing to a select "of a concatenation", and this
  selects a port whose type is a vector. Against it, 11.4.12 extends its ban to "any equivalent
  use".
- An output may be a typed assignment pattern, `.P(T'{a, b})`, and assigning `P` writes `a` and `b`:
  25.5.4 allows "assignment pattern expressions of elements". An untyped `'{a, b}` has no type and
  is illegal. Against it, 10.9 bans one "in a port expression in a module, interface, or program
  declaration", and a modport is part of an interface declaration.
- `.P()` declares a port without a type, so using `p.P` is an error. 23.2.2.3 does not extend its
  default of `logic` to such ports: "The preceding rules do not apply". Against it, ports "that do
  not connect to anything" (25.5.4) could be writable ports whose writes vanish.
- A queue may be listed as `input` or `output`, and `p.q.push_back(4)` through an `output` changes
  the interface's queue. No continuous assignment exists, so 6.21 is not triggered; `.P(q[0])` is
  illegal, as references to elements "shall be limited to procedural blocks". Against it, 25.5.4
  refers to 23.3.3, where a port is a continuous assignment.

Ruled by the LRM judges (Inferred).

## 145. Access and names through a modport (23.6, 25.5, 25.7, 25.10)

- `arr.mp` on a whole interface array is illegal; name the modport in the header, `bus.mp p[4]`.
  25.5 calls the modport name "hierarchical from the interface instance", and 23.6 says of an array
  name that is not last in a path, "the instance select expression is required". `p.mp` on a port
  array is illegal for the same reason (inferred). Against it, the grammar admits the name as a port
  connection.
- A modport restriction follows the port down the hierarchy: a module that receives `p` of type
  `bus.mp` and passes it to a plain `bus q` port gives `q` only the modport. What is passed is the
  restricted view, and a modport serves to restrict access to objects "referenced through a port
  connection or virtual interface". Against it, 25.5 makes everything accessible if "no modport is
  specified in the module header or in the port connection".
- An imported prototype must also match in argument directions, return type and task against
  function. 25.7 has it specify "the types and directions of the arguments and the return value".
  Against it, the sentence on imports asks only for number, types and names.
- A nested interface instance stays accessible when the modport does not mention it, `p.s.x`. 25.10
  keeps "objects that are not permissible to be listed in a modport" accessible, and an instance
  cannot be listed. Tasks and clocking blocks can, so unlisted ones are closed. Against it, if
  "object" means data object, nothing is said of instances.
- A modport expression may use package constants and types, and `sub.x` through an instance the
  interface declares, but no name of an enclosing scope and no package variable. 25.5 excludes names
  "in particular" of "another enclosing interface". Against it, it also says "All of the names used
  in a modport declaration shall be declared by the same interface".

Ruled by the LRM judges (Inferred; `arr.mp` is Text).

## 146. Operations on virtual interfaces (25.9)

25.9 allows "Only the following operations" on a virtual interface variable.

- An instance that any `defparam` reaches cannot be assigned to a virtual interface, and no
  `defparam` can be inside the interface, so `defparam i.W = 16;` rules `i` out; write
  `bus #(16) i();`. 25.9 bars an instance holding values affected by a `defparam` "declared outside
  the interface". Against it, that wording implies that one could be declared inside.
- `v <= b;` is legal and updates the handle in the NBA region: it is the listed assignment,
  deferred, and 10.4.2 bars only nonblocking assignments "to automatic variables or to elements of
  dynamically sized array variables". Against it, the list writes the operator "( = )".
- `v.P`, a name a modport expression defines, is legal only if the type of `v` selects that modport.
  25.5.4 makes it "visible only through the modport connection". Against it, "connection" can be
  read as ports only.
- `m = v.mon;` is legal and means `m = v;` for a `virtual bus.mon m`: a handle stands for an
  instance, and 25.9 lets one "with no modport selected" be assigned where one is selected. A null
  `v` gives a null `m`, and a `v` of another modport is an error. Against it, the list of sources
  does not mention this form.
- A whole instance array may be assigned to an array of handles, `va = arr;`, left to left: each
  element assignment is the allowed one, from "An interface instance of the same type", and 7.6
  pairs equal sizes. Against it, the standard never uses an instance array as a value, and its own
  example writes `'{ b1, b2 }`.

Ruled by the LRM judges (Inferred).

## 147. Where a virtual interface member may be used (10.6, 16.12, 25.9)

- `force x = v.y;` and a procedural `assign x = v.y;` are legal and follow both `v` and `v.y`. 25.9
  has components "used in procedural statements", 10.6 says these "are procedural statements", and
  re-evaluates on a change of "any variable on the right-hand side". Against it, 10.6 treats the
  right side "just as a continuous assignment", where 25.9 forbids components.
- `v.cb.p` in a concurrent assertion is illegal, inside a procedure too; through an interface port,
  `b1.sb.p`, it is legal. Outside a procedure 25.9 has components "only be used in procedural
  statements"; inside one, a named property is replaced by its body before simulation (16.12,
  F.4.1), which needs a known instance. Against it, 25.9 makes "all the components" available, and
  an embedded assertion is a procedural statement.

Ruled by the LRM judges (Inferred).

## 148. Reassigning a virtual interface under a wait or a drive (9.4.2, 14.15, 14.16)

- `@(v.e)` on a named event keeps waiting on the event of the instance `v` named when the wait
  began. 15.5.1 unblocks "all processes currently waiting on that event" (note 115).
  `wait (v.e.triggered)` and `@(v.x)` on a data member follow the new handle. Against it, the
  example of 9.4.2 that follows a new handle could be extended to events.
- `@(v.cb)` and `@(v.cb.d)` keep waiting on the old instance: `cb` is an event (14.10), and 14.15
  has dynamic indices "evaluated once when the @ expression executes". Against it, 14.15 says this
  of slices, and 9.4.2 has ordinary expressions follow the handle.
- `v.cb.q <= e;` drives the instance `v` named when the statement ran. 10.4.2 evaluates a "virtual
  interface reference" of the target with the right-hand side, and 14.16 delays only "the processing
  of the drive". Against it, 14.16.1 says drives and nonblocking assignments "are not the same".

Ruled by the LRM judges (Inferred).

## 149. The end of a simulation with programs (9.2.3, 9.6.1, 24.3, 24.7)

- After the implicit `$finish` only `final` procedures run: a pending nonblocking update, a woken
  `always` and a `$strobe` are later events and are dropped (note 35). 24.3 terminates "immediately
  after" the program threads end, and `$finish` "causes the simulator to exit" (20.2). Against it,
  9.2.3 puts `final` "at the end of simulation time", and nothing says the current slot is
  abandoned.
- A nonblocking update already scheduled by a program happens although its program has ended, while
  the simulation goes on. 24.3 ends a program by having it "terminate all descendant threads", as
  24.7 does for `$exit`: and an update is an event of its own (4.9.4). Against it, 9.6.2 leaves such
  updates unspecified for a disabled task.
- `final` runs when events run out, even if a program still waits. 9.6.1 ends simulation "when there
  is no further activity of any kind", and 9.2.3 puts `final` at its end. Against it, 9.2.3 also
  names the end "due to an explicit or implicit call to $finish", and 9.6.1 names no call.

Ruled by the LRM judges (Inferred).

## 150. Regions, visibility and time units of programs (24.3, 24.5, 24.6)

- A program's input port follows the design in the Reactive region (note 50): the connection is a
  continuous assignment to a "program-scope object" (24.3.2), and 24.3.1 puts such an `assign`
  there. Against it, 23.3.3.7 permits merging a net port with the outer net, which would then follow
  in Active.
- A net that a program and the design both drive resolves in the region of the driver that changed:
  Active for a design driver, Reactive for a program driver. 24.3.2 puts resolution in the reactive
  set "immediately after an event causes a change to a driver on a program net", and a design driver
  is not one (4.9.1). Against it, the sentence before speaks of "resolution of nets on the other
  side" without that limit.
- A module that calls a program class's method through a base-class handle gets a run-time error and
  the method does not run. 24.5 says "Calling program subroutines from within design modules is
  illegal and shall result in an error", and 24.3.1 relies on it. Against it, the reason 24.5 gives
  is that the design be unaware of the testbench, which such a module is.
- A program's parameters, types and named blocks are closed to the design: `$display(p.W)` and
  `disable p.b` are errors, while `defparam` and `#(...)` overrides work (23.10.1). 24.6 makes
  program data "accessible only to programs". Against it, the error stated in 24.3 covers "program
  signals".
- A nested program takes the time unit and precision of the module or interface around it. 3.14.2.3
  leaves programs out of that rule because they "cannot be nested", and 24.3 nests them. Against it,
  rule a) names modules and interfaces only.

Ruled by the LRM judges (Inferred).

## 151. Package imports and exports (26.3, 26.6)

- An explicit import after a wildcard use of the same item is legal:
  `import p::*; int a = c; import p::c;`. 26.3 says "Importing an identifier from the same package
  multiple times is allowed". Against it, 26.5 makes a later explicit import of a wildcard-imported
  identifier an error, without that limit; its example has two packages.
- A package cannot export under one package's name what it imported under another's: after
  `import p2::x;`, `export p1::x;` is an error, and `export p2::x;` is meant. 26.6 requires the
  declaration "imported from the same package_name used in the export". Against it, an import
  through an export is "equivalent to an import of the original declaration".
- Importing a name the package does not offer is an error at the import, used or not: 26.3 has an
  explicit import import "the symbols specifically referenced", and there is none. `import p::*` of
  an empty package is legal. Against it, 26.3 states no such error, while 26.6 does for exports.
- `export p1::*` does not export what only a function of the package imported: an import is not to
  be "visible outside that importing scope" (26.3), and 26.6 exports what was imported "within the
  context of the exporting package". A wildcard import at package level that a function's reference
  uses does import into the package. Against it, that "context" can be read to include nested
  scopes.

Ruled by the LRM judges (Inferred).

## 152. `$unit::`, `p::` and items of the compilation unit (3.12.1, 23.7.1, 26.2)

- `$unit::x` is illegal when `x` is only imported into `$unit`, though a bare `x` finds it. 3.12.1
  gives the scope "all declarations that lie outside any other scope", and `x` is declared in its
  package. Against it, the search of that scope includes "any identifiers made available through
  package import declarations".
- `p::x` is illegal where another visible name `p` hides the package: with `int p;`, 23.7.1 has "::"
  denote the class scope operator once the prefix resolves, and a variable is not a class. Against
  it, Table 26-1 makes a package item reached by `::` visible "in any scope".
- A net declaration assignment is illegal in `$unit`: the scope takes items "that can be defined
  within a package" (3.12.1), and 26.2 excludes this one from packages. Against it, 3.12.1 does not
  say only those, and the grammar permits it.
- `p::x` is legal inside `p` for an item already declared, and an error for one declared later.
  Table 26-1 makes it visible "in any scope". Against it, 3.12 requires a package to be compiled
  before references to it.

Ruled by the LRM judges (Inferred).

## 153. Property initialization, wildcard equality and weak-reference copies (8.7, 8.12, 11.4.6)

- The initializers of one class's properties run in declaration order: `int a = 1; int b = a + 1;`
  gives 2. 10.5 calls an initializer "a special case of procedural assignment". Against it, 8.7 says
  only that "each property defined in the class shall be initialized" and names no order.
- An event property without an initializer keeps what a call from the base constructor assigned to
  it: the event it had is not given back, since that handle may already be stored elsewhere. Against
  it, 8.7 gives such a property its uninitialized value after the base constructor.
- Static properties of one class are initialized in declaration order too; between two classes the
  standard gives no order, only that all "shall occur before any initial or always procedures are
  started" (6.8, 10.5). Against it, 10.5 states no order even within a class.
- `==?`, `!=?` and `inside` are legal on handles and compare as `==` does. 11.4.6 says the wildcard
  operator "is equivalent to the logical equality operator" for class handles, interface class
  handles, chandles and `null`. Against it, 8.4 lists "Only the following operators" without them.
- A shallow copy of a `weak_reference` refers to the same object, and clearing one does not clear
  the other. 8.12 copies "All class properties, including the internal states". Against it, 8.30.3
  defines `get()` by the value "used to initialize the weak reference", and a copy runs no
  constructor.

Ruled by the LRM judges (Inferred).

## 154. Constructors and constant properties (8.15, 8.17, 8.19)

- A local variable declared before `super.new` already has its initial value there: after
  `int t = a * 2;`, `super.new(t)` passes it. 8.15 requires the call to be the first "statement",
  and a declaration is not one; 6.21 initializes automatic variables "on each entry to the call".
  Against it, 8.17 runs `super.new` "before any code defined in the function is evaluated".
- The single assignment that a `const` property allows in the constructor counts executions: one
  assignment in each branch of an `if` is legal, and a second execution is an error. 8.19 says "the
  assignment can only be done once". A method called from `new` may not assign it. Against it, the
  comment in the example, "one assignment in new -> OK", can be read as counting statements.
- Default values that `function new(default);` brings in keep the meaning they have in the
  superclass, even if the subclass declares the same name. 8.17 gives "the same" default values, and
  13.5.3 evaluates a default "in the scope containing the subroutine declaration". Against it, 8.17
  forbids defaults that name a local member, which hints at textual copying.

Ruled by the LRM judges (Inferred).

## 155. Local and pure virtual methods, hidden names (8.18, 8.20, 8.21, 23.9)

- A `local virtual` method is overridden by a subclass method of the same name, which must match it,
  `local` included: a base method calling `f()` reaches the subclass's `f`. 8.20 says "A virtual
  method shall override a method in all of its base classes". Against it, local members "are not
  visible within subclasses" (8.18), so the two might be unrelated.
- A name that is `local` in the base class is skipped, and the search continues outward: a subclass
  method reading `x` finds a `$unit` `x` behind the base's `local int x`. 8.18 says these members
  "are not visible within subclasses". `super.x` and `this.x` are errors. Against it, 8.13 makes all
  base members part of the subclass, which suggests finding the name and reporting access.
- `super.f()` is an error when `f` is pure virtual in the base, even if an implementation exists
  higher up: `super` selects the base's own version, and 8.21 says a pure virtual method has no
  implementation, unlike an empty body, "a legal, callable method". Against it, no clause states the
  error.

Ruled by the LRM judges (Inferred).

## 156. Out-of-block methods and the class scope operator (8.23, 8.24)

- An `extern` method without a body is an error, called or not: `extern` says the body "is to be
  found outside the declaration" (8.24). Against it, 8.24 states errors for duplicates and
  mismatches and none for a missing body.
- A prototype and its out-of-block declaration must match by meaning: `int a` may be restated as
  `bit signed [31:0] a`, but not renamed. 25.7 reads "exactly match" through the type matching of
  6.22.1. Default values must be "syntactically identical", and each identifier must resolve to the
  same declaration. Against it, 8.24 lists even an added class scope on the return type as an
  exception.
- The body of a nested class's method goes beside `Inner`, inside `Outer`, as `Inner::f`; writing
  `Outer::Inner::f` outside is an error. 8.24 wants it "in the same scope as the class declaration".
  Against it, the grammar accepts `Outer::Inner::` as a class scope outside.
- `A::vm()` in a derived class calls `A`'s version of a virtual method: the operator "uniquely
  identifies a member" of "a particular class" (8.23), as `super` does. Against it, 8.20 says "there
  is only one implementation of a virtual method per class hierarchy".

Ruled by the LRM judges (Inferred).

## 157. Specializations and forward declarations of classes (6.18, 8.25, 8.27)

- `C#(8'd1)` and `C#(8'sd1)` are different specializations of `class C #(p = 0)`, with separate
  static members: an untyped parameter takes "the type and range of the final value" (6.20.2), and
  signed and unsigned vectors do not match (6.22.1). Against it, 6.20.2 also says "a logic vector of
  the same size", with no sign.
- An ordinary class may extend a class that only `typedef class B;` has declared, if `B` is defined
  later; a cycle is an error. 8.25 lets a typedef name be a base class if it "shall resolve to a
  class type after elaboration". Against it, 8.26.4 requires declaration first for interface
  classes.
- `typedef class I;` is an error when `I` is an interface class; write `typedef interface class I;`.
  6.18 lists the two basic types and errs on a definition that "does not conform". Against it, the
  standard often counts an interface class as a kind of class.

Ruled by the LRM judges (Inferred).

## 158. Casting to and implementing interface classes (8.16, 8.20, 8.26)

- `$cast` from a superclass handle to an interface class succeeds when the actual object implements
  it. 8.26.5 allows the cast "if the actual object implements the interface class type". Against it,
  8.16 lists "only three cases".
- A typedef of a complete interface class may follow `implements` and `extends`: 8.26.4 bans type
  parameters and forward typedefs, so that the class "shall be declared before it is implemented or
  extended". Against it, A.2.2.1 asks for a class identifier.
- On a method that only implements an interface class prototype, `:extends` is an error and
  `:initial` is legal. 8.20 ties both to a method of a "base class" or "subclass", and from an
  interface class "nothing is inherited" (8.26.2). Against it, 8.26.6.1 calls such a method "a valid
  override".
- An override may return an interface class that extends the original return type, not a class that
  only implements it. 8.20 allows "a derived class type", and 8.13 makes derived classes
  "extensions". Against it, 8.26.5 lets the implementing class be assigned to the original type, the
  point of covariance.
- In a diamond where one side redeclares a method, the joining interface class must redeclare it
  too: 8.26.6.3 merges only the copies from "any single interface class", and here two classes
  supply the name (8.26.6.1). Against it, one declaration already overrides the other, so nothing is
  ambiguous.

Ruled by the LRM judges (Inferred).

## 159. A `randc` value that the constraints cannot take (18.4.2, 18.5.9)

- The call fails when the next `randc` value leaves the `rand` variables no solution: with
  `constraint c { x > y; }`, `randc bit [1:0] y` and `rand bit [1:0] x`, one call in four fails.
  18.4.2 solves `randc` first, "and this can sometimes cause randomize() to fail". Constraints
  without `rand` variables do filter the permutation. Against it, 18.3 says "If a solution exists,
  the constraint solver shall find it".
- A `randc` value taken in a failed call counts as used; if it were kept, every later call would
  fail. 18.4.2 hands values out "in order on successive calls". Against it, the variable then does
  not "cycle through all the values".

Ruled by the LRM judges (Inferred).

## 160. Names in an inline constraint block (6.20.1, 8.11, 18.7, A.8.2, G.5)

- `randomize() with () { x == 3; }` is restricted, and `x` is the caller's: the list is empty, so
  no unqualified name starts in the object. Syntax 18-10 allows the empty pair, and footnote 43
  uses "the optional parenthesized identifier_list" for the whole group, since G.5 leaves no
  parentheses after `with` in a scope randomize. 6.20.1 likewise counts a parameter_port_list,
  "even an empty one". Against it, an identifier_list has at least one identifier, and empty
  parentheses after `randomize` itself mean the default.
- `this.y` names the randomized object's `y`, in a restricted block too; `local::this.y` names the
  caller's. 8.11 makes `this` "the object that was used to invoke the subroutine", and 18.7.1 binds
  names qualified by `this` "to the class of the object handle". Against it, 18.7 starts "all other
  names" than the listed ones in the scope of the call.

Ruled by the LRM judges (Inferred).

## 161. Array sizes, hooks, modes and failures in `randomize` (18.4, 18.5.8, 18.6, 18.8)

- The size of a dynamic array switched off as a whole by `rand_mode(0)` is not random, so a
  constraint on it must hold already. 18.8 treats an inactive variable "the same as if it had not
  been declared rand". Switching elements off one by one leaves the size random. Against it, the
  call without an index affects "all the elements", and the array has no mode of its own.
- `pre_randomize` and `post_randomize` run at most once per object, however many handles or rings
  reach it: 18.5.8 collects "the set of objects". Against it, 18.6.2 speaks of "all of its random
  object members", which could count handles.
- What any `pre_randomize()` changes, a `rand_mode`, `constraint_mode` or handle, of its own object,
  a container or any other, applies to the call in progress: the hook exists to "set preconditions
  before the object is randomized". An object a hook attaches takes part, with both hooks; one
  detached or switched off after its `pre_randomize()` is not randomized and gets no
  `post_randomize()`. Against it, Tables 18-3 and 18-4 say "on subsequent calls".
- A container's `pre_randomize()` runs before those of the objects reached through it, and an object
  no longer reachable when its turn comes gets none: the hook goes to members "that are enabled".
  Against it, 18.6.2 names "obj and also all of its random object members" without an order.
- A static random variable is one variable: a call assigns it, and advances a `randc` cycle, once
  (18.4.2 returns the values "in order on successive calls"), and `randomize(args)` that leaves it
  out makes it inactive for the whole call, as its `rand_mode` is one for all objects (18.8).
  Against the last, 18.11 speaks of the variables "within that object".
- After a failed call a variable keeps the value `pre_randomize()` gave it: 18.6.3 has "random
  variables retain their previous values" against the solver, and nothing undoes the hook. Against
  it, to the caller the "previous values" are those before the call.
- An object removed when `randomize` shrinks a queue gets `pre_randomize()` only, unless another
  active handle reaches it; new null elements get neither. `post_randomize()` runs on the objects
  the call randomized, and only retained objects are (18.4). Against it, the hooks look like a
  pair.

Ruled by the LRM judges (Inferred).

## 162. `std::randomize` (18.11, 18.12, A.8.2)

- The parentheses may be omitted: `std::randomize with { a > 0; }`. A.8.2 and G.5 make them
  optional. Against it, Syntax 18-11 in 18.12, the clause that defines the feature, does not make
  them optional.
- A false soft constraint in a call without arguments is legal and the call returns 1: 18.5.13.1
  says a call that "only involves soft constraints" can never fail. Against it, 18.12 says a
  constraint that "evaluates to false (0)" makes the call return 0.
- A class handle as argument randomizes the object's variables under its constraints, with the
  thread's generator: 18.12 "behaves exactly the same as a class randomize method", and 18.14.2
  gives `std::randomize` to the thread. The handle is unchanged and the object's own RNG does not
  move. Against it, 18.12 presents the function for data "that do not belong to a class".
  Every `pre_randomize()` runs before any argument gets a value, and every `post_randomize()`
  after all have theirs (18.6.2).
- The indices and objects that select an argument are evaluated at the call too, and every
  argument is identified by them after the hooks.
- An element of an unpacked array, or a member of an unpacked structure or union, is a legal
  argument: 6.24.3 passes members, 18.8 has elements and members as random variables of their
  own, and naming a union member chooses the one to draw. A part of a packed value or of a string
  is not. An unpacked union as a whole is not, nor are two of its members in one call (18.4).
  Two members are refused only where constants alone show that they are of one union: the same
  variable, the same members, and equal constant indices. A call with an index that is not a
  constant is accepted, `std::randomize(us[i].a, us[i].b)` too, and the later write wins. Against
  it, Syntax 18-11 has identifiers only, and 7.3 footnote 20 allows no
  `rand` union member.
- A hierarchical name, a property through a class handle, `std::randomize(h.x)`, and a signal
  through a virtual interface are errors: 18.12 works on "the variables of the current scope".
  `this.x` is the variable itself, and so is a static property however it is named, `h.s`
  included. Against it, 23.7 calls `h.x` and a structure member both member selects.
- An argument is drawn as a plain variable, also if it is a `randc` property of an object in the
  same call: the function assigns variables of the scope, and a property's `randc` belongs to
  its class's `randomize()`. Against it, 18.4.2 speaks of `randomize()` without saying which.
- Handle arguments are evaluated once, at the call: a `pre_randomize()` that assigns a variable
  passed to `std::randomize` does not change which object takes part. 18.12 gives the arguments as
  "the variables that are to be assigned random values", and they are identified when the call is
  made. Against it, a handle held by an object follows what the hooks leave.
- A method may pass a property of its class to `std::randomize`; the class's constraints, modes and
  hooks play no part. 18.12 takes "the variables that are visible in the scope". Against it, it
  offers the function "instead of class member variables".
- `local::` is legal in a scope randomize and names the scope of the call, where plain names
  resolve too, save one that a loop variable hides. Footnote 43 says what "shall be illegal" there and omits it. Against it, `local::` exists
  to bypass an object's class, and there is none.

Ruled by the LRM judges (Inferred).

## 163. Random stability, random values and `$urandom_range` (18.3, 18.13, 18.14)

- Named and empty arguments to `$urandom_range` are legal, `.minval(3), .maxval(3)` or `(0, )`:
  18.13.2 gives a prototype, and 13.5.4 lets arguments "be bound by name". `$urandom_range(, 3)` is
  an error, since `maxval` has no default. This holds for any system function with a prototype.
  Against it, no clause applies prototype names to system functions.
- A shallow copy does not advance the thread's generator: the draw of 18.14.1 seeds a new RNG, and
  under 8.12 the RNG state is instead "copied to the new object". Against it, 18.14.1 speaks of an
  object "created using new", and `new p` uses `new`.
- A contained `rand` object is randomized with the outer object's generator: an object's RNG is
  "used exclusively by its randomize() method" (18.15), and the inner method is not called; calls on
  one instance are also "independent of calls to randomize() in other instances" (18.14.3). Against
  it, 18.14.1 gives each object an RNG "for all randomization methods in the class".
- A child thread's sequence may not be a shifted copy of its parent's or sibling's: 18.14.1 gives
  each thread "an independent RNG", seeded "with a unique value". Against it, the algorithm is open,
  and a shifted copy is unaffected by other threads.
- A randomized 4-state variable never holds x or z, with `std::randomize` too: 18.3 says
  "Constraints support only 2-state values". Against it, 18.3 allows "any value in their declared
  range".

Ruled by the LRM judges (Inferred).

## 164. Weights of `randcase` and `randsequence` (18.16, 18.17.1)

- A `randcase` sum that wraps to zero takes the first branch with a nonzero weight: 8'd128 and
  8'd128 always run the first. 18.16 has "smaller random numbers correspond to the first (top)
  weight statements", and takes no branch only if "all randcase_items specify zero weights". Against
  it, a weight "divided by the sum" is undefined here.
- A weight or repeat count with an x or z bit counts as zero, and so does a negative repeat count.
  12.7.2 treats one that is "negative, unknown or high-impedance" as zero; a weight is unsigned.
  Against it, weights must be "non-negative integral values", so an error could be argued.
- A real weight is a compile-time error, `2.0` included: weights are "integral" (6.11.1), and a
  weight is not an assignment that would convert it. `repeat (1.5)` of a production is an error too.
  Against it, 6.12 lists where reals are prohibited without weights.
- `randsequence` weights are exactly proportional, do not wrap, and are evaluated once per
  selection: 8'd200 and 8'd100 give 2/3 and 1/3. 18.17.1 makes the probability "proportional to its
  specified weight", with no precision rule. Against it, 18.16 is the closest relative and sets one.
- A list without `|` is generated whatever its weight, `Q : A := 0;`, since 18.17.1 says "A weight
  is only meaningful when assigned to alternative productions". If all alternatives weigh zero,
  nothing is generated, as in 18.16. Against it, 18.17.1 does not cover that case.

Ruled by the LRM judges (Inferred; the lone list is Text).

## 165. Jumps, `case`, `rand join` and values in `randsequence` (18.17)

- `break` in a code block ends the `randsequence` only, and a `continue` aimed at a loop outside it
  is illegal. 18.17.6 has `break` force "a jump out of the randsequence block". Against it, 12.8
  asks only that `continue` be "in a loop".
- `case` items after the match are still evaluated: 18.17.3 says they are "all of which are
  evaluated and compared in the order in which they are given", and follows 12.5 only "except as
  noted". Against it, the sentence may loosely restate 12.5's rule on order.
- `rand join` interleaves the whole elements of each chosen production list, each one step: with
  `S2 : repeat (2) C;` the repeat stays together. 18.17.5 interleaves "to depth of 1". A code block,
  `if`, `case`, `repeat` or nested `rand join` counts as one. Against it, length is counted in
  "productions not yet interleaved", and a code block is not a production.
- `rand join (1)` is legal and means 1.0, and `rand join (2)` is out of range. In an operation with
  a real, an integral value is "converted to real" (11.3.1). Against it, "shall be a real number"
  may mean the type.
- A production's return value may be read anywhere later in the rule, in arguments and in `if`,
  `case` and `repeat` expressions: 18.17.7 declares the variable "Within a rule". Before the
  production is generated the value is undefined. Against it, 18.17.7 names only code blocks as
  where it "can be read".
- A typed production that ends without `return` has its type's default value, 0 for `int` and x for
  `logic`, as an unassigned variable does (Table 6-7); 8.21 notes of a function that sets nothing,
  "Will return 'x". Against it, 18.17.7 calls the value "undefined" for a production not generated,
  and this one was.
- Two productions with one name are illegal: "All production identifiers are local to the scope"
  (18.17), and an identifier declares "only one item within a scope" (23.9). No passage speaks
  against it.

Ruled by the LRM judges (Inferred; two productions with one name is Text).

## 166. Immediate assertions: a dangling `else`, and failures in constant functions (16.3, 13.4.3)

- In `if (a) assert (b) s1; else s2;` the `else` belongs to the `assert`, the nearest construct that
can still take one, as 12.4 has it for "the closest previous if". In `if (a) cover (b) s; else t;`
it is the `if`'s, since `cover` takes none. Against it, 12.4 speaks only of `if`.
- A severity task reached in a constant function call, a failing assertion's default `$error`
included, reports at elaboration, and `$error` or `$fatal` stops the simulation from starting.
13.4.3 ignores system tasks "except for the elaboration severity system tasks". Against it,
20.10.1 says elaboration tasks "shall be called outside procedural code".

Ruled by the LRM judges (Inferred).

## 167. What a deferred assertion's action may be, and when its operands are read (16.4)

- A nonvoid function is a legal action, with a warning when called bare, and so is `void'(f())`: the
16.4.2 example calls one. Against it, 16.4 lists void functions and examples are informative.
- A subroutine with an `output` or `inout` formal is illegal as the action: 16.4 offers arguments
"by value as an input" or "by reference as a ref or const ref". Against it, the sentence says
"may".
- A whole queue, dynamic or associative array, a class handle, an element of a dynamic container, a
non-static class property and a plain `ref` formal may not be passed by reference. 16.4 forbids
"automatic or dynamic variables", and Annex P counts queues and class handles as dynamic. Against
it, Annex P is informative.
- In `show(arr[i])` the `i`, and the `obj` of `obj.method()`, are fixed when the assertion executes,
and `arr[i]` is read later: 16.4.2 has "the subroutine arguments of the action block" evaluated on
each failure. Against it, a reference is read with "the current values of the underlying variables
in the Reactive region", which could include `i`.
- A `final` action may write its call's automatic variables, not static locals or outside variables.
4.4.2.9 forbids writing "any net or variable"; variables of the call alone are no part of the
settled state. Against it, a static formal is written by the copy-in and persists too.
- `cover #0 (a) begin ... end` is illegal: a deferred cover is a deferred assertion, and only a
single call can be queued. Against it, the "shall" sentence of 16.4 names the `action_block`,
which `cover` does not have.

Ruled by the LRM judges (Inferred).

## 168. The time step of a `$past` gate (16.9.3, 16.5.2)

`expression2` of `$past`, as in `$past(v, , en)`, is read with its current value when the clock
event occurs, as the `iff` of a gated clock is; it is not sampled. So `en` falling in a time step
before the edge drops that tick. The same holds in procedural code and with an explicit or inferred
clock, and `$past(v, , $sampled(en))` asks for the sampled gate. 16.9.3 counts the time steps "in
which the event ev iff expression2 occurred", and 9.4.2.3 says of `iff` that the event "only
triggers if the expression after the iff is true". Against it, the normative F.6.2 puts `e2` in the
sequence beside the clock, as a sampled Boolean.

Ruled by the LRM judges (Inferred).

## 169. When `expect`, `restrict` and `$finish` leave an action unrun (16.14, 16.17)

- A disabled `expect` unblocks in the time step of the disable and runs neither action. The process
continues once the property "completes its evaluation", and a disabled one is over. Against it,
16.17 blocks "until the given property succeeds or fails".
- `restrict property` is illegal in an action block: it has "the same semantics" as
`assume property` (16.14.4), which is banned there. Against it, the prohibitions do not name it.
- After an `expect` in module code the next statement runs in the Active region, in a program in the
Reactive region. 14.10 has a module process woken from the Observed region execute "in the first
Active region after the Observed region". Against it, the pass and fail code is Reactive, and no
sentence moves the thread back.
- An attempt still undecided at `$finish` runs no action and no default `$error`, whether it waits
on `s_eventually`, `always` or a clock that stopped; a deferred report not yet matured is dropped.
40.5.2 counts attempts "that have not yet reached any conclusion" as in progress. Against it,
16.12.3 says of a finished trace that "the assertion a1 will fail". Deviation: Clotho runs the
fail action of an undecided attempt (#665).

Ruled by the LRM judges (Inferred).

## 170. Concurrent assertions in procedures and terminated processes (16.14.6, 9.2.2.2.1)

- A plain static operand of a concurrent assertion in `always_comb` is in the sensitivity list; its
clocking event and action block are not. 9.2.2.2.1 takes what is read in the block, with no
exception for these operands, and 16.14.6.2 advises not to "use consts in this example". Against
it, the procedure reads only constant and automatic values when it queues the assertion.
Deviation: `always_comb` is also sensitive to reads in the action block (#452).
- A concurrent assertion is illegal in a task, function, class method or `final` procedure; a `fork`
block in `initial` or `always` may hold one. 16.14 lists where one may stand. Against it, the
grammar allows it and the list says "may".
- Pending instances and deferred reports of a process ended by `disable fork` or `kill` still
mature: neither is a flush point, and 9.6.3 separates them from `disable`. Against it, `disable`
of the child's block flushes, so two ways of ending one process differ.
- Disabling a forked child's outermost block, or a block or task around it, flushes the child's
queue: 16.4.2 and 16.14.6.2 list "The outermost scope of the process is disabled". Against it,
16.4.4 says
disabling a task or an inner scope does not flush "any pending reports". Deviation: a `disable`
leaves pending procedural concurrent assertions queued (#414).
- A `const'(s)` cast in `disable iff` keeps the value saved when the instance was queued: 16.14.6.1
saves const expressions and automatic variables. Against it, 16.12 takes the values "in the
current simulation cycle".
- An instance queued from a reactive region matures in the same time step, and starts in it if the
clock ticked: a pending instance is Observed-region work (4.5). Against it, no clause calls a
queue entry an event.

Ruled by the LRM judges (Inferred).

## 171. Which clock a procedural or generated assertion takes (16.13, 16.14.7, 16.16)

- `$inferred_clock` in a property instantiated under `@(negedge clk) p` is the negedge, whatever the
default clocking: it follows "clock flow rules to the point where $inferred_clock is called".
Against it, a top-level property takes its event "at the location of the assertion statement".
- `triggered` in a disable condition may refer to a sequence on another clock if the sequence is
explicitly clocked: no clock flows into a disable condition (16.13.3). Against it, 16.9.11 says
the clocks "shall always be the same".
- A multiclocked property may take its leading clock from the default clocking and not from the
procedure: the `a3` example of 16.16 is illegal as its comment says, and writing the clock makes
it legal. Against it, rule c of 16.16 treats the inferred clock "as though it had been written".

Ruled by the LRM judges (Inferred).

## 172. A default clocking in a generate block (14.11, 14.12, 16.16)

A default clocking in an instantiated generate block is the default of the whole module, interface,
program or checker, for `##n` and for assertion clocks alike. Two in one module are an error,
whether in two blocks, two loop iterations, or a block and the module; `if (N) ... else ...` may
choose one. 14.12 says the scope "includes the module, interface, program, or checker that contains
the declaration", and 14.11 asks about the "current module". 27.3 does not make the block a module
here: a default does not reach instantiated modules, so the module's own would not reach into it.
Against it, 14.12 first limits the default to "the scope containing the default clocking
specification statement", and 16.15 gives `default disable iff` a scope per generate block.

Ruled by the LRM judges (Inferred).

## 173. Which instances an assertion control call reaches (20.11)

- `$assertoff(1)` without a list affects the assertions in the top-level modules only: calls with no
list "affect the whole design", and levels count from its tops. Against it, levels are defined
below a specified module instance.
- Only instances count as levels: generate and named blocks of a listed module belong to its level,
and levels do not apply to an assertion listed by name. 21.7.1.2 counts so for `$dumpvars`.
Against it, 23.6 calls each generate block and task a "hierarchical level".
- A variable in the scope list is an error: the arguments name "any scopes or individual
assertions". Against it, the syntax admits any hierarchical identifier.
- A real argument is illegal, `$assertcontrol(4.0)`: each "shall be an integer expression". Against
it, the term is undefined and reals convert elsewhere.
- A call with a value outside the tables, an x bit or a negative level does nothing, with a warning;
a mask of 0 selects nothing. The tables give the "valid values". Against it, unknown mask bits
could simply be ignored.

Ruled by the LRM judges (Inferred).

## 174. What switching assertions off or their actions off reaches (20.11)

- Off or Kill in the Active region prevents that tick's attempt: "Concurrent assertions are
evaluated in the Observed region" (16.5), and after Off "No new attempts will be started".
- A procedural instance already queued survives Off and not Kill, and after Off a matured instance
starts at its next clock: pending instances "may still mature". Against it, Off also says no new
attempts start.
- Neither Off nor Kill in the Reactive region stops an action already decided, since a matured
report "may no longer be flushed" (16.4.1). Against it, Kill aborts what is executing.
- PassOff and FailOff leave pending instances and deferred reports alone: what is "already
executing" is not affected. Against it, a pending instance has evaluated nothing.
- With its action switched off a deferred assertion does not evaluate the action's arguments, and
switching it on later in the step does not bring the report back: they are evaluated when "a
pending assertion report is queued". Against it, 16.4.2 also evaluates them "even though the
action block itself is not executed".
- After PassOff and then NonvacuousOn an immediate assertion's pass action runs, and VacuousOff
never affects it: a plain expression is never vacuous. Against it, 16.14.8 defines vacuity only
for properties.
- An `expect` counts as executing from the moment it is reached, before its first tick. Against it,
its first evaluation is "on the next clocking event".

Ruled by the LRM judges (Inferred; Off or Kill in the Active region is Text).

## 175. An event trigger in a function called from a continuous assignment (13.4.4)

A function that executes `-> e` may be called from a continuous assignment or a static initializer;
one that executes `->> e` may not. 13.4.4 restricts events that "cannot become active until after
that function returns", and `->` acts at once (15.5.1). Against it, 13.4.4 lists event triggers
beside three deferred constructs.

Ruled by the LRM judges (Inferred).

## 176. The pass action of a vacuous success (16.12.7, 16.14, 16.17, 20.11)

- An attempt of `assert`, `assume` or `cover property` that succeeds vacuously runs the pass
statement once, unless an assertion control has turned vacuous pass actions off. 20.11: "By
default, the pass action is executed on vacuous success." Against it, 16.14.8 says such a success
"is not considered a pass or a failure". Deviation: Clotho does not run it (#526).
- `expect` runs its pass statement and then goes on: the implication "succeeds and returns true"
(16.12.7), and the process unblocks "When the property succeeds or fails". With vacuous pass
actions off the statement is skipped and the process still goes on. Against it, the same sentence
of 16.14.8.
- The operator that made the attempt vacuous does not matter: a true attempt runs the pass
statement, a false one the fail statement, a disabled one neither. 16.14.1 runs the pass
statements when the property "is evaluated to be true". Against it, 16.14.8 keeps vacuous
successes apart in what it counts.

Ruled by the LRM judges (Text).

## 177. Sampled values without a history, in action blocks and in aborts (16.5.1, 16.9)

- Before the first tick, `$past` of an automatic variable or const cast is its current value:
`$past(b[i])` in a loop is bit `i` of the initial `b`. 16.9.3 says that loop returns "the past
value of the i-th bit of b". Against it, 16.5.1 gives "any other variable" its type's default,
which would make `i` 0.
- A clocking block input that has not sampled has its type's default, x for `logic`, whatever the
signal's initial value, in `$past(cb.a)`: a clockvar is an object of its own and its declaration
assigns none. Against it, 16.18 calls assertions on `a` and `cb.a` equivalent.
- In a delayed action block `$sampled` and the past value functions give the values of the tick
where the attempt ended, since there they "are evaluated in the same context as in the assertion";
a plain signal is read when the block runs. Against it, 16.9.3 counts `$past` back from the step
"in which $past is evaluated".
- Future functions are legal in an abort condition and illegal in a clocking event or `disable iff`:
16.9.4 allows them "only in property_expr or in sequence_expr". Against it, by the grammar an
inner clocking event is inside `property_expr`. Deviation: `accept_on` and `reject_on` read the
current value of their condition, not the sampled one (#538).
- `const'(x)` in a module-level assertion is read once, when the attempt starts, and keeps that
value for the attempt: 6.24.1 treats it "as though it had been used to define a const variable".
Against it, 16.5.1 says only "the current value of its argument".

Ruled by the LRM judges (Inferred).

## 178. Sequence operators (16.7, 16.9)

- An x operand neither matches nor ends `b[->n]` or `b[=n]`: 16.9.2 asks for "no match of the
operand strictly in between". Against it, the equivalence there is written with `!b`, and `!x` is
x.
- `empty ##1 empty` is empty, so `(1[*0] ##1 1[*0]) ##1 b` matches `b`: `##1` is associative
(F.3.4). Against it, 16.9.2.1 states its rule for a `seq` that "may be empty or nonempty" in a way
that needs an end point.
- `a within seq` gives a match for each place `a` fits in each match of `seq`: 16.9.10 defines it
through `intersect`, where "Each such pair results in a match". Against it, the same clause asks
only for "some subinterval". Deviation: `cover sequence` reports only the first match of an
attempt (#528).
- `a ##1 e throughout b` is an error without parentheses: `##` binds tighter (Table 16-1), so the
left operand of `throughout` would be a sequence. Against it, the grammar has one derivation, the
legal one.
- A delay, repetition count, tick range or `$past` tick count with an x or z bit is an error: 16.7
wants "an integer value" that "can only be 0 or greater". Against it, `#x` is zero (9.4.1).

Ruled by the LRM judges (Inferred).

## 179. Sequence and property declarations and their operands (16.6, 16.8, 16.10)

- An array, structure or string may be a whole assertion expression, true if its packed bits are:
16.6 asks only that the type be "cast compatible with an integral type". Class handles, chandles
and unpacked unions have no such cast. Against it, 12.4 defines truth for numbers only.
- A module-level assertion may read elements of dynamic arrays, queues and associative arrays: 16.6
says how sampled elements stay alive and uses `q[0]` in a property. Against it, 6.21 limits such
references "to procedural blocks".
- A formal written `[3:0] x` has type `logic [3:0]`, to which the actual is cast, as a declaration
with only a range has (6.7.1, 6.8). Against it, 16.8 says "There is no default type for a formal
argument". Deviation: an actual is not cast before it replaces the formal (#645).
- Too many actuals, an unknown name and a formal bound twice are errors: actuals are "bound to
formal arguments by name or by position", and an extra one has nothing to bind to. Against it,
16.8 lists its errors without these.

Ruled by the LRM judges (Inferred).

## 180. Recursive properties (16.12.17, F.7)

- A strong operator may not be applied to a property that depends on a recursive one: after
flattening it instantiates one (16.12). Against it, the sentence of 16.12.17 on dependent
properties names only `not`.
- A cycle of mutual recursion needs an advance in time somewhere, not at every instance: F.7 gives
the "precise versions" of the restrictions, and 16.12.17 declares such a `p3`/`p4` pair legal.
Against it, the prose wants all recursive instances "after positive advances in time".
- A recursive property may be the right operand of `implies`, not its left, nor an operand of `iff`,
`#-#` or `#=#`, which hide a `not` or a strong `nexttime` (F.3.4.3). Against it, the restriction
lists its operators without these, and `reject_on` shows that a hidden `not` is not always fatal.

Ruled by the LRM judges (Inferred).

## 181. Property operators, ranges and aborts (16.12)

- `not a |-> b` and `a implies b |-> c` are errors without parentheses: `not` and `implies` bind
tighter than `|->` (Table 16-3), and an antecedent is a sequence. Against it, the grammar's only
derivation is the legal one.
- An `else` in a property belongs to the nearest `if` that lacks one, as in 12.4 and in generate
constructs, where it "always belongs to the nearest if construct". Against it, neither rule is
stated for properties.
- A real `case` expression in a property compares by value, so `-0.0` matches `0.0` and NaN nothing:
16.12.16 takes the comparison from 12.5. Against it, F.3.4.3.5 defines it through `===`, which
Table 11-1 forbids for a real.
- `eventually [3:1]` and `eventually [-1:1]` are errors, like every other reversed or negative tick
range, since F.3.4.3.9 defines `s_always` through `eventually`. Against it, the restriction stands
in the clause on `always`.
- `s |=> accept_on (r) @(posedge c2) p` sees an `r` that pulses before the first `c2` tick: the
consequent starts one step after the match and `accept_on` has no clock of its own (F.5.1.2).
Against it, 16.12.7 starts the consequent at "the clock tick after the end point". Deviation: an
asynchronous abort takes effect only at the next clock tick (#654).

Ruled by the LRM judges (Inferred).

## 182. What a clocking input samples (14.3, 14.13)

- Before the first clocking event, and for a skew that reaches before time 0, an input reads the
declared initial value of the static signal, else the type's default. 14.13 makes it "the signal's
sampled value". Against it, a clockvar could be storage nothing has written.
- With an edge skew, a change in the time step of that edge is included: 14.13 samples at "the
Postponed region of the time step skew time units prior to the clocking event". Against it, an
edge skew could mean just before the edge, as `#1step` does.
- `negedge #1` is one unit after the edge for an output and one before it for an input: "Input skews
are implicitly negative". Against it, it reads as after the edge both times.
- A skew that names the clock's own edge is that edge at distance zero, like `#0`. Against it, 14.3
puts inputs "before the clock", but the default output skew is already 0.

Ruled by the LRM judges (Inferred; the change in the time step of a numeric skew is Text).

## 183. Clocking block declarations (14.3, 14.4)

- Two defaults for one direction are an error: 14.3 says "A single skew can be specified for the
  entire block". Against
it, the grammar allows two.
- A name declared twice in one direction is an error, even identically: each declaration "defines a
clockvar"; `input a; output a;` is what `inout` says. Against it, the name rules do not list a
clocking block as a scope.
- A skew that evaluates to 0, a parameter or a literal that rounds to 0, is an explicit `#0`: 14.4
lets a skew "be specified as a parameter". Against it, explicit could mean the literal token.
Deviation: a `#0ns` skew is misreported (#657).

Ruled by the LRM judges (Inferred).

## 184. When a synchronous drive happens and what it writes (14.11, 14.16)

- `#1 cb.v <= ##2 e` after cycle 1 lands in cycle 4: a drive between events acts "as if they had
executed at the time of the next clocking event". Against it, the example of 14.16.2 says cycle 3,
and examples are informative.
- Drives to different bits of one variable all take effect: 14.16.2 speaks of "the last value", and
each drive updates the bits it names. Against it, read literally one drive is kept.
- The index and handle of the target are evaluated when the drive executes, as in a nonblocking
assignment (10.4.2), and so is a variable count in `##n`, read once. Against it, 14.16 calls only
the right-hand side "evaluated immediately".
- A structure member may be driven, `cb.s.valid <= 1;`: `clockvar_expression` takes a select, which
includes members (A.8.4). Against it, 14.16 lists only "a bit-select, slice, or the entire
clocking block output".
- A constant count that is fractional, negative, x or z is an error, and such a value at run time
counts as 0; a real 2.0 is legal. 14.11 asks for "a non-negative integer value", and `repeat`
treats such counts as zero (12.7.2). Against it, `#2.5` is rounded and a negative delay wraps.
- A module's default clocking also applies in a program nested in it that has none, not in an
instantiated program. 14.12 omits programs from both of its lists. Against it, it says the default
is valid "only within" the scope.

Ruled by the LRM judges (Inferred).

## 185. When covergroup events occur and which object they see (19.3, 19.4)

- `return`, `break` and `continue` trigger `@@(end f)` for each named block or subroutine they
leave, innermost first: only "disabled" blocks are excluded. Against it, 9.6.2 likens `disable` to
these jumps.
- `@@(end go)` in an embedded covergroup sees only calls on its own object, the one `obj` names at
the call. 19.4 samples "on every change of data member m_z". Against it, one method declaration
serves all objects.
- `end` of a named fork block comes when the parent may continue, at once for `join_none`, and an
empty named block triggers `begin` and `end`: "the finish time is controlled by the type of join
construct used" (9.3.3). Against it, statements of the block run after that.
- A derived covergroup may be assigned in the constructor of the class that declares it: the classes
of the 19.4 examples have no base class, so "parent class" is not the base. Against it, the 19.4.1
example assigns only in the base.
- A virtual interface may stand in the clocking event: an `input` argument keeps the handle given to
`new`, a `ref` argument or property follows it, and null is fatal. 19.3 lets the event "refer to
arguments". Against it, 25.9 keeps components to procedural statements.

Ruled by the LRM judges (Inferred).

## 186. Which value bins a coverpoint has (19.5)

- An enum coverpoint has one automatic bin per constant, and `auto_bin_max` does not limit it: "For
an enum coverage point, N is the cardinality of the enumeration". Against it, 19.11.1 gives a
formula with `auto_bin_max` for all automatic bins, which would make 100% unreachable.
- A bin value with x matches a sample with x in the same position, with a warning, on a 4-state
coverpoint; a 2-state one drops it, and a range with an x bound is always dropped. 19.5.4: "the
comparison is done using ===". Against it, 19.5.7 exempts only wildcard bins from dropping.
- `bins a[] = {3.5, 3.5};` is one bin, as a repeated integral value is. Against it, 19.5.1 asks for
  "a separate bin for each individually-specified value". Deviation: `bins b[]` makes a bin for each
repeat (#662).
- Two bins of one name in a coverpoint are an error: a coverpoint "creates a hierarchical scope",
and an identifier declares "only one item within a scope". Against it, 23.9 does not list
coverpoints.
- An unpacked array inside a bin's braces stands for its elements, as in an `inside` set, to which
19.5.1 refers (11.4.13). Against it, 19.5.1.2 already has a form for arrays.
- On a signed coverpoint, a range with one signed and one unsigned integer end and no `$` is one of
bit patterns of the coverpoint's type, as 11.8.1 compares operands of which one is unsigned; 19.5.7
does not say in which type such ends are ordered. An end the type can hold stands for its pattern,
and an upper end above the largest pattern is clipped to it. A lower end above the largest pattern,
a negative end the type cannot hold, or reversed patterns leave the range empty. On a signed byte,
`[-3:8'hFE]` is -3 to -2, `[0:8'hFF]` is every value and `[-2:8'h03]` is empty. `$` is the type's
own extreme in the type's order, so `[8'hFE:$]` is -2 to 127 (`cover_values_in_type`).

Ruled by the LRM judges (Inferred).

## 187. The size of a fixed bin array (19.5.1)

The bracketed size of `bins b[n]` must be known and greater than zero, judged as written. A constant
zero, negative or x size is a compile error; one that depends on a covergroup argument or instance
constant is a run-time error at `new`, which creates no instance. It never means no bins. 19.5.1
asks for "a single positive integral expression", and `int a[0];` is an error for the like wording
of 7.4.2. Against it, the sentence has no "shall", and 19.5.7 only warns about bad bin values.

Ruled by the LRM judges (Inferred).

## 188. Where coverage options may be set and what they accept (19.7, 19.10)

- `cross_retain_auto_bins` belongs to a covergroup or cross definition, not a coverpoint: Table 19-2
gives a coverpoint no such member. Against it, 19.7 says "covergroup or coverpoint definition" of
a group of options.
- With automatic cross bins removed, a cross's total is its user-defined bins: the removed bins "are
removed" (Table 19-1). `ignore_bins` or `illegal_bins` alone remove none, as 19.5.3 excepts
"ignored or illegal bins" for coverpoints. Against it, 19.11.2 counts them among user-defined
cross bins.
- A new `distribute_first` affects only instances created afterwards: 19.5.1.1 evaluates the bins
"at the time the covergroup instance is constructed". Against it, an option may be assigned "at
any time".
- `type_option.comment` takes any constant string expression in the definition and any string
procedurally, as its syntax says. Against it, Table 19-3 says `string_literal`.
- A constant weight of 2.5 is a compile error, a variable one a run-time error that changes nothing,
and 2.0 is legal; `goal` and `at_least` round. "The specified weight shall be a non-negative
integral value." Against it, the member is an `int`, to which a real converts.
- A `real_interval` of zero or less is an error: it is a width. Against it, no sentence states a
limit.

Ruled by the LRM judges (Inferred).

## 189. What merged and unmerged instances report (19.8, 19.11)

- Clearing `merge_instances` gives the average over each instance's whole history.
  `get_inst_coverage` "Only applies when the merge_instances type option is set" (Table 19-1), and
  19.11.3 averages the instances. Against it, that option "Enables the tracking", so the data might
  not exist.
- When merging, `get_inst_coverage`'s two arguments receive the type's numbers, as its returned
value is the type's (Table 19-1). Against it, 19.8 takes a covergroup's numbers from "the same
instance".
- Merged bin counts are the union of the bins by name; unmerged counts are a sum over instances.
19.11.3 counts "2 out of 3 type bins". Against it, 19.8 says "aggregated numbers of bins" without
a condition.
- Without merging each instance uses its own `at_least`; the maximum applies when merged. 19.11.3
averages "the coverage of a covergroup instance". Against it, 19.11.1 says "cumulative coverage".
- Instances no longer referenced still count and keep sampling: 19.8 counts "all instances". Against
it, nothing says an instance outlives its last handle.

Ruled by the LRM judges (Inferred).

## 190. Weights, empty items and what is left out of a score (19.11)

- `get_coverage()` looks at `type_option.weight` and `get_inst_coverage()` at `option.weight` to
choose 0.0 or 100.0 for an empty item: a type method has no instance. Against it, 19.11 says "the
covergroup's weight" for both.
- If all unmerged instance weights are 0 the result is 0.0, or 100.0 if the type weight is 0: "Any
zero denominator in the coverage calculation". Against it, 19.11.1 says this of coverpoints only
for no bins.
- An instance with nothing to cover is left out of the average, and `$get_coverage` is 100.0 when
every type is excluded: such a covergroup "does not contribute". Against it, the average's formula
has no exclusion.
- A cross bin with no products, or only ignored ones, is not counted: the total counts bins "that
contribute towards coverage". Against it, 19.11.2 names only `ignore_bins` and `illegal_bins` as
excluded.

Ruled by the LRM judges (Inferred).

## 191. `ref` and `inout` formals of `sample` (19.3, 19.8.1)

A `ref` formal of `sample()` is legal and read-only, and an `inout` one is an error: formals "shall
not designate an output direction", and `inout` copies out, while `ref` is "different from input,
output, or inout" (13.5.2). Against it, 19.3 names "output or inout" where 19.8.1 names only output.

Ruled by the LRM judges (Inferred).

## 192. What converts to a string without a cast (6.16, Table 6-9, 11.4.11, 11.4.13, 11.10)

A string literal does, and so does a concatenation, replication or `?:` built only from string
literals. An operator that computes with a literal treats it as a number (11.10), so its result
needs a cast, and so does a form with a number in any part: `s = -"a"`, `s == ("a" ^ "b")`,
`s = c ? "a" : 8'h41`, `s = {8'h41, "c"}`, `s inside {["a" : 8'h7a]}` and `{s, "0" + n}`
are illegal. So is a tolerance range in a string comparison, `[A +/- B]` or `[A +%- B]`, whose
bounds are computed (11.4.13).

Inferred, except the `?:` and concatenation assignments, which the text settles. Code:
`patches/slang-literal-operator-result.patch`. Tests: `tests/string_test.cpp` ("a number does
not convert to a string without a cast").

## 193. `@*` as the control of an assignment or a `->>` (9.4.2.2, 9.4.5, 15.5.1)

`a = @* b;`, `a <= repeat (2) @* b;` and `->> @* e;` are illegal. The grammar admits them, but
9.4.2.2 defines the event list of `@*` only from the statement of a procedural timing control,
and these have none, so the form has no defined meaning.

Ruled by the maintainer. Code: `patches/slang-implicit-event-no-statement.patch`.
Tests: `tests/event_test.cpp` ("@* cannot be an intra-assignment event control").

## 194. Which places of a `foreach` list need a dimension (12.7.3, 20.7)

Every place counts, filled or not: `foreach (e[i,])` over `real e[2]` is illegal, because the
second place names a dimension the array does not have. An element that is a scalar `bit`, a
real, a class handle or an enum over a scalar adds no dimension; a predefined integer type and a
`string` add one.

Inferred; the leading form `e[, j]` is settled by the text. Code:
`patches/slang-foreach-extra-variables.patch`. Tests: `tests/loop_test.cpp` ("foreach with more
loop variables than dimensions is illegal").

## 195. A production's `ref` formal inside a fork around the `randsequence` (9.3.2, 18.17.7)

It may be referred to. 9.3.2 bars a `ref` formal inside a `fork ... join_any` or `join_none`;
here the fork encloses the whole scope of the formal, and the process that binds it is the one
that uses it, as with a task called from a fork.

Inferred. Code: `patches/slang-randseq-body-context.patch`. Tests:
`tests/randsequence_test.cpp` ("a production uses its own ref formal inside a fork around the
randsequence").

## 196. Width, sign and rounding of literals (5.7.1, 5.8)

- `'sh8000_0000` is positive 2147483648 and at least 33 bits wide: an unsized number has "at least
the minimum width needed to properly represent the value, including a sign bit". Against it, the
`s` designator leaves the bit pattern alone, and `4'shf` is -1.
- `{'1, 1'b0}` is legal and equals `2'b10`: the unsized numbers of 11.4.12 are those of 5.7.1, "a
simple decimal number or a number with a base specifier but no size specification", and `'1` is
neither. Against it, 5.7.1 also calls `'1` "an unsized unsigned single-bit value".
- `logic [15:0] u = -8'd250;` stores `ff06`: the minus is "a unary plus or minus operator", applied
in the width of the assignment, as in the `U = -4'd12` example of 11.4.3.1. Against it, 5.7.1
sign-extends a sized negative literal.
- A time literal is scaled to the time unit and not rounded: with 1ns/100ps,
`realtime t = 2.15ns;` holds 2.15, `#2.15ns` waits 2.2 ns and `#(2.15ns + 2.15ns)` waits 4.3 ns.
3.14.1 rounds "delay values" when they are used. Against it, "Time values in a design element are
accurate to within" the precision could mean that the literal is rounded.

Ruled by the LRM judges (Inferred).

## 197. String literals: arrays of bytes, quotes, escapes and tabs (5.3, 5.9)

- `byte a[0:3] = "AB";` stores 41, 42, 00, 00, and a longer string loses its rightmost characters:
5.9 has it "left justified", and strings are zero-padded elsewhere. Against it, left justification
says nothing about the other elements.
- A string literal may fill a fixed-size array, dynamic array or queue whose elements are of `byte`
or an equivalent type, one element per character for the last two; `logic [7:0]` elements are not
equivalent, and an associative array is illegal. 5.9 names "an unpacked array of bytes". `""` gives
one element, since it is one zero character. Against it, 7.4.4 calls 8-bit fields of a packed
vector "bytes". Deviation: a queue or dynamic array of `byte` is refused (#365), and so is an array
of `bit [7:0]` (#383).
- The first three quotes end a triple-quoted string, so `"""a""""` is a syntax error: "only a
triple quote will end it". Against it, the syntax also allows `"` as an ordinary character.
- `"\xg"` is an error: the table of 5.9.1 gives `\x` with "1 to 2 hex_digits", and the fallback
covers only an escaped character "not appearing in Table 5-1". Against it, the syntax derives `\x`
as any escaped ASCII character.
- A tab typed in a string is a character of it: 5.3 says tabs "shall be considered significant
characters in string literals". Against it, a tab is itself a nonprintable character, which 5.9
does not allow there.

Ruled by the LRM judges (Inferred).

## 198. Reals that become integers, and integers beside reals (6.12.1, 11.8.2)

- A real too large for its target is rounded exactly and keeps its low bits: `byte b = 300.0;`
stores 44 and `int i = 5.0e9;` stores 705032704. NaN and infinity give x, or 0 in a 2-state
target, and a `repeat` of one runs zero times. 6.12.1 rounds to "the nearest integer" with no width
limit. Against it, no clause states the width of the intermediate integer. Deviation: Clotho
saturates NaN and infinity (#754).
- An integer beside a `shortreal` is rounded to `shortreal` first: with `int i = 16777217;` and a
`shortreal f` of 1.0, `i + f` is 16777216. 11.4.11 says for `?:` that "the integral expression is
cast to shortreal". Against it, 11.8.2 says "converted to real", which gives 16777218.
- `case (r) inside 2.5: ...` is legal with a real selector: 11.4.13 compares nonintegral
expressions with `==`. Against it, 12.5 words `case` matching as a comparison of bits.
- `a dist {1.5 := 1, 2.5 := 3}` is legal for a `rand real`: 18.5.3 allows "integral or real
expressions". Against it, the operator table lists `dist` with integral operands.
- A `default:` value in an assignment pattern is evaluated as if assigned to each element:
`int a[2] = '{default: 2.5};` stores 3 and 3, and with 8-bit 200 and 100 `'{default: x + y}` gives
300. 10.9.1 evaluates it "in the context of each assignment to an element". It gives no type to an
untyped pattern inside it, and an integer for an enum element still needs a cast. Against it, 10.8
says flatly that this is not an assignment-like context.

Ruled by the LRM judges (Inferred).

## 199. Bit-stream and size casts of handles, unions and reals (6.24.1, 6.24.3)

- A bit-stream cast of a class handle converts the members of the object, base class members first,
and a null handle gives no bits: `shortint'(c)` of an object with two `byte` members 1 and 2 is
`0102`. 6.24.3 lists classes among the bit-stream types. Against it, 6.22.5 has no exception for
a handle's own value. Deviation: Clotho casts the handle's bits (#757), and streams them (#475).
- An unpacked union, or a type that contains one, cannot be bit-stream cast: the list of bit-stream
types in 6.24.3 has no union, and 7.3 says of its storage that there is "no required
representation". Against it, the example of 6.24.1 casts such a structure.
- `32'(r)` on a real is an error: a size cast needs "an integral value". `w'(r)` with a 32-bit
typedef `w` rounds. Against it, "to 32 bits using either casting or assignment" reads naturally as
`32'()`.

Ruled by the LRM judges (Inferred).

## 200. What a chandle may be used in (6.14)

- `@(c)` on a chandle is an error: chandles "shall not be used" in "sensitivity lists or event
expressions". Against it, 9.4.2 says when an event on a chandle is created. Deviation: Clotho
accepts it (#504).
- `c == null`, `c == d` and `if (c)` are legal; `c == 0`, `!c` and `c && d` are errors: "Only the
following operators are valid on chandle variables", the four equality operators, and the Boolean
value is for tests. Against it, `!` takes any operand with a truth value. Deviation: Clotho accepts
`!c` (#504).

Ruled by the LRM judges (Inferred).

## 201. Matching and equivalent types, `ref` formals and `type(this)` (6.22, 6.23, 13.5.2)

- A queue or fixed-size array cannot be passed to `ref int a[]`: 13.5.2 wants "equivalent data
types", which includes the same kind of array, and allows "No casting". Against it, the second
paragraph of 7.7 is not limited to passing by value.
- Elements of a `ref` formal pair with the actual's from the left, as in assignment: with
`int a[3:0]` passed to `ref int p[0:3]`, `p[0]` is `a[3]`. 7.6 determines correspondence "by the
left-to-right order of elements". Against it, a reference might be expected to keep its indices.
- `static type(this) m;` is an error and `var static type(this) m;` is correct: 6.23 says "it shall
be preceded by the var keyword". Against it, the standard's own example omits it.
- `type(logic) == type(logic [0:0])` is 0: `logic` is a scalar, and no matching rule of 6.22.1 joins
it to an array; the two are only equivalent. Against it, 6.11.1 says the built-in integral types
have "predefined widths", which rule e) of 6.22.1 could use. Deviation: Clotho prints 1 (#759).
- `type(real) == type(realtime)` is 1: realtime is "treated synonymously with real", so they are one
type under two names. Against it, the closed list of 6.22.1 does not name the pair.

Ruled by the LRM judges (Inferred).

## 202. What `$cast` accepts (6.24.2)

- `$cast` to an enum checks the value before converting it: with `enum bit [1:0] {A, B} e;`,
`$cast(e, 5)` and `$cast(e, 1'bx)` return 0 and leave `e` alone. 6.24.2 asks "whether an expression
lies within the enumeration values". Against it, converting first, as for a static cast, would make
5 into `B`.
- `$cast` between an `int` and a 32-bit unpacked struct returns 0, and as a task is a run-time
error: "the arguments are singular" is true only when both are, so the pair needs assignment
compatibility. Against it, the static cast is legal. Deviation: Clotho refuses a struct (#726).
- `$cast` works between `int` and `string`, but a string goes into an `int` only with exactly four
characters; any other length returns 0. Both explicit casts exist, and a wrong length is a run-time
size error. Against it, 6.24.2 defines validity by types only.

Ruled by the LRM judges (Inferred).

## 203. Enum declarations: base types, x values and generated names (6.19)

- A typedef of a one-dimensional vector is a legal enum base: `enum nib_t {A} v;` with
`typedef logic [3:0] nib_t;`. Adding a dimension, `enum nib_t [1:0]`, is an error, since the syntax
allows one. Against it, `integer_vector_type` is only a keyword in the grammar.
- `enum logic [1:0] {A = 'hx}` is an error and `'x` is legal; with a signed base `'hx` is legal too.
6.19 makes it an error to set a value "outside the representable range of the enum base type", and
unsigned extension of `'hx` adds zeros. Against it, `'hx` is meant as x of any width.
- `enum integer {A[2] = 'x}` is an error: `A1` needs the value after x, and an unassigned name after
an x is an error. `A[1] = 'x` is legal. Against it, 6.19.2 calls such names "associated" with
values.
- `A['h9:'hB]` declares `A9`, `A10`, `A11`, and `A[08:09]` declares `A8`, `A9`: the names are made
by "incrementing or decrementing" numbers, so they are plain decimal. Against it, "nameN" could
mean the characters as written.
- `enum {A = 2.6}` is an error and `A = int'(2.6)` gives 3: 6.19 calls these "integer value
expressions" and judges their range by discarded bits, which a real does not have. Against it,
"in the context of a cast" would round to 3.

Ruled by the LRM judges (Inferred).

## 204. Enum values in expressions (6.19.3, 6.19.4)

- Two different enumerations may be compared, and their numbers are compared: enum variables "are
auto-cast into integral values". A warning is allowed. Against it, 6.19.3 says they are
"type-checked in assignments, arguments, and relational operators".
- `u.e = 5;` needs a cast even where `e` is an enum member of a union; `u.i = 5;` may leave 5 in
`u.e`. 6.19.4 requires the cast whenever the type differs. Against it, 6.19.3 excepts a value that
is "a member of a union" with an enumerated type.
- `c[0]` is legal, to read or write, if the enum's base type is a vector: an enum is integral and
takes its base type in an expression. Against it, a bit write avoids the enum's type check.
- `u.BUSY`, naming a member through an instance, is legal in an ordinary expression and is not a
constant expression: "Hierarchical names can be read". Against it, the constant expression grammar
admits only package- and class-scoped members.

Ruled by the LRM judges (Inferred; the hierarchical name is Text).

## 205. Converting between strings and numbers (6.16)

- `atohex`, `atooct` and `atobin` take x, z and `?` as digits, and `atoi` does not: 6.16.9 scans
"digits", and those of 5.7.1 include them. `"0x1F".atohex()` is `32'h00000x1f`. Against it,
`$sscanf` and `$readmemh` list x and z explicitly and 6.16.9 does not.
- A value that does not fit keeps its low 32 bits: `atoi("4294967297")` is 1. "Truncation is
possible without warning" (6.16.9), and truncation drops high bits. Against it, the clause does not
say which bits.
- x and z bits become 0 in a cast to `string`, and the zero characters are then removed:
`string'(16'hxx41)` is `"A"`. A character is a `byte`, which is 2-state. Against it, the conversion
steps of 6.16 do not mention x.
- `icompare` folds to lower case, so `_` sorts before the letters: 6.16.7 refers to C's `strcmp`,
whose usual case-blind counterpart folds so. Against it, upper-case folding fits the words as well.

Ruled by the LRM judges (Inferred).

## 206. Strings and integral operands (6.16, 11.4.12.2, Table 6-9)

- `{s, i}` and `{s, u[0]}` with integral `i` and `u` are errors: each operand "can be a string
literal or an expression of string type". Only literals, and expressions built from them, convert
without a cast. Against it, 11.4.12.2 says "all other arguments are implicitly converted".
- `s == i` is an error for the same reason, and `s == string'(i)` is legal. Against it, the table of
operators allows any operand type for `==`.
- `s = {0{s}}` gives the empty string, and so does `{0{"a"}}` (note 101). The zero replication makes
a string wherever it stands, so `v = {{0{"a"}}, "bc"}` with a vector `v` needs a cast. Against it,
11.4.12.1 allows a zero replication beside a sized operand for parameterized code.
- `s = c ? "yes" : "no";` gives `"no"` for a false `c` and `""` for an unknown one: each literal is
assigned to a string. `{s, c ? "a" : "b"}` is legal too. Against it, 11.4.11 alone gives an
integral value, which would need a cast.

Ruled by the LRM judges (Inferred).

## 207. Characters and methods of a string (6.16, 10.4.2)

- A string index is converted to `int` first, so `s[i]` with an all-x `i` is `s[0]`: indexing is
"semantically equivalent" to `getc` and `putc`, which take an `int`. Against it, every other index
of the language treats x as invalid.
- `s[0] <= "x";` is an error, while `s <= "x";` is legal for a static `s`: a nonblocking assignment
may not write an element that may be gone when the update happens. Against it, 6.4 says a string is
not an array.
- `s[1:2]` is an error; `substr` does it. Part-selects are for vectors and slices for arrays, and a
string has only a single index. Against it, the syntax allows it.
- `"abc".len()` is an error and `string'("abc").len()` is 3: a method belongs to "a particular data
type" (5.13), and a literal is a packed array until it meets a string. Against it, the syntax allows
any primary there.

Ruled by the LRM judges (Inferred).

## 208. Default values of structure and union members (7.2.2, 7.3)

- A member's default value does not stop a continuous assignment from driving the member: with
`struct {int a = 5; int b;} s;`, `assign s.a = x;` is legal, while an initializer on `s` is not.
10.3.2 forbids "an initializer in the declaration" of the variable, and a member default is part of
the type. Against it, 7.2.2 calls the default "an initial assignment".
- A structure that contains a union at any depth may not give its members defaults:
`struct {int a = 1; struct {union {int i; shortreal f;} u;} n;} s;` is an error. A structure type
that already has defaults may be a member beside a union. 7.2.2 says of structures "containing a
union", and elsewhere "contain" covers any depth. Against it, the ban has no stated reason, which
argues for reading it narrowly. Deviation: Clotho accepts a nested integral union (#504).
- A union member may not have a default: `union {int a = 3; int b;} u;` is an error. 7.2.2 gives
defaults to "members of a structure data type". Against it, the syntax allows it. Deviation: Clotho
accepts it (#504).

Ruled by the LRM judges (Inferred).

## 209. Member names, `===` on reals and members of a call result (7.2, 11.4.5, 13.4.1)

- Two members of one structure or union with one name are an error: members are "referenced by
name". Against it, the clauses on name spaces do not list structures.
- `===` is illegal on a structure or array that contains a real, while `==` is legal: the operation
applies to each singular value, and `===` takes "Any except real and shortreal". Against it, the
operand's type is a structure, not a real. Deviation: Clotho accepts it (#504).
- `f().a` is legal for a function returning a structure: a call "may be used as an implicit
variable". The parentheses are required. Against it, the call syntax allows only a range after a
call. Deviation: Clotho refuses a select of a call result (#424).

Ruled by the LRM judges (Inferred).

## 210. Signing and dimensions of packed structures and unions (7.2.1, 7.3.1, 7.4.1)

- In `struct packed signed {logic [3:0] n;} [1:0] v;` each element is signed and the whole array is
not, as for a packed array of a signed typedef. `signed` belongs to the structure, which "is
determined by its signedness", and an array is signed only if it "is declared as signed". Against
it, 7.4.1 makes elements of an unnamed type unsigned. Deviation: Clotho makes the whole array
signed (#480).
- A packed dimension on a packed union is legal, and `soft` alone suffices:
`union soft {bit [7:0] a; bit [3:0] b;} [1:0] u;`. The syntax footnote asks that "the soft and/or
packed keyword shall also be used". Against it, the list of packed array element types in 7.4.1
says "only" and omits unions. Deviation: Clotho refuses the dimension after `soft` alone (#383).

Ruled by the LRM judges (Inferred).

## 211. Slice bounds and array indices (7.4.5, 11.5.1, 11.5.2)

- Slice bounds against the declared direction are illegal, `a[0:1]` of `int a[3:0]`: 7.4.5 refers to
11.5.1, which orders the bounds. Against it, 7.4.5 states no such rule of its own.
- A real index or size is illegal, `a[r]` and `int c[2.0];`: sizes need a "constant integer
expression" and addresses an "integer expression". Against it, 6.12 lists where reals are
prohibited and does not name arrays.
- An index expression is as wide as its own operands: with `bit [1:0] k = 3;`, `a[k + 2'd1]` is
`a[0]`. Nothing around an index widens it. Against it, 11.5.2 does not repeat the rule that 11.5.1
gives for vectors.

Ruled by the LRM judges (Inferred).

## 212. What a union may hold, and what its tag costs (7.3, 7.3.2, 25.9)

- An untagged union may hold no string, dynamic array, queue, associative array, class handle or
event, at any depth: "Dynamic types and chandle types shall not be used in untagged unions", and
Annex P counts class handles and arrays of dynamic types. An event is a handle too. Against it,
Annex P is informative and omits events. Deviation: Clotho accepts some of them (#504).
- A virtual interface is illegal in every union, tagged ones too: they "shall not be used as ports,
interface items, or as members of unions", also when nested deeper. Against it, 25.9 speaks only of
members.
- The tag of a tagged union with one member takes no bits: `$bits` of
`union tagged packed {bit [7:0] a;}` is 8. 7.3.2 gives the tag "the minimum number of bits needed
to code for all the member names". Against it, 7.3.2 also calls the tag "additional bits".

Ruled by the LRM judges (Inferred; a direct virtual interface member is Text).

## 213. What can be done with a whole unpacked union (6.4, 6.24.3, 11.2.2, 20.6.2)

An unpacked union can be assigned as a whole, but `==` on it or on a structure containing it is
illegal, and so is `$bits` of either. 11.2.2 lists only structures and arrays as comparable
aggregates, an untagged union has "no required representation", and 20.6.2 sends `$bits` to 6.24.3
"for a definition of legal types", which has no union. A tagged union is compared with `matches`.
Against it, 6.24.1 prints `$bits` and a cast of a structure with a union member. Deviation: Clotho
accepts `==` (#504).

Ruled by the LRM judges (Inferred).

## 214. Constant patterns and tagged values (11.9, 12.6, 12.6.1)

- x and z in a constant pattern match themselves under `if`, `?:` and plain `case ... matches`:
`2'b1x matches 2'b1x` is true. `casez` and `casex` have "the same semantics" except for the bits
they ignore. Against it, "equal to its value" could mean `==`, with x counting as failure.
- A constant pattern is converted to the width of the value and keeps its x and z bits:
`b matches -1` is true for `bit [7:0] b = 8'hff;`. The value and the pattern "have the same type".
Against it, 12.5 compares at the longest width, and here an oversized constant is truncated and may
match. Deviation: x and z are lost against a 2-state value (#775).
- A tagged expression takes any value that could be assigned to the member, `tagged R 3` for a real
member `R`: it is an assignment-like context, and 11.9 accepts "a legal initializer for the member
type". Against it, 11.9 also says "shall have the corresponding member type".

Ruled by the LRM judges (Inferred).

## 215. Pattern forms and `&&&` predicates (12.6)

- A pattern may omit only what the text allows: the value of a `void` member, and members of a
structure pattern with named members. `v matches tagged Valid` for a non-`void` member and
`'{1, .n}` for three members are errors; `.*` serves. Against it, the syntax allows both, and
"ignored" would be a natural meaning. Deviation: Clotho accepts the tagged form (#504).
- A name bound again in a later clause hides the earlier one: "Each pattern introduces a new scope".
A warning is reasonable. Against it, both scopes end at one place, so they could be read as
overlapping.
- A clause with an x value does not stop evaluation: in `u &&& v matches tagged Invalid ? 1 : 2`
with an x `u`, the match still runs, and if it fails the predicate is 0. 12.6 defines fail as
0, and x is not 0. Against it, "all of them shall succeed", and x is not success.
- A parenthesized predicate is illegal, `(v matches p) ? a : b`: `matches` appears only in the
predicate syntax, and parentheses enclose expressions. No passage speaks for it.
- A structure pattern does not match an array: 12.6 covers "structures, tagged unions, and
constants". A whole array still matches `.n` or `.*`. Against it, the syntax fits, and assignment
patterns use it for arrays.

Ruled by the LRM judges (Inferred; the parenthesized predicate is Text).

## 216. Keys of an assignment pattern (10.9.1, 10.9.2)

- `string` is a legal type key, as the example of 10.9.2 needs. Against it, the syntax of a type key
omits `string`, and the syntax is normative.
- `default:1` on a `logic [1:0][3:0]` member stores `8'h11`: the default stops at a "simple bit
vector type", which a multidimensional packed array is not. Against it, 10.9.2 introduces
`default` for elements of "unpacked arrays".
- A type key does not open a vector: `'{logic:1, default:0}` leaves a `logic [7:0]` member 0. A
simple bit vector is a unit for `default`, and type keys descend the same way. Against it, 10.9.1
descends "if the array is multidimensional", which could include a vector's dimension.
- An integer needs a cast to reach an enumeration under every key: `'{default:0}` is an error for
an enum member, and a type key for the enum serves. The value is assigned, and an assignment to an
enum requires the cast. Against it, "shall be castable" would then add nothing.
- A member key or `default` given twice is an error; of two type keys for one type the last wins:
"the last value shall be used". Against it, the syntax groups `default` with type keys.
- A `default` that reaches an unpacked union is an error unless the value has that union type: the
value is assigned to the union itself. Against it, 5.10 says `'{default:0}` sets "all elements".
- A type key without `default` reaches into nested structures: "the type and default specifiers are
applied recursively". Against it, that sentence stands where `default` is explained.

Ruled by the LRM judges (Inferred).

## 217. Index keys, sizes and targets of assignment patterns (10.9, 13.5.3, 23.2.2.4)

- An index key outside the array, or with x or z, is an error: a key gives a value "for a keyed
element", so it must name one. Against it, 7.4.5 lets a write with an invalid index do nothing.
- For a queue or dynamic array the size is the largest index key plus one, and 0 without index
keys: `'{2:5, default:1}` gives 1, 1, 5 and `default` reaching a queue member leaves it empty.
`'{2:5}` alone is an error. The target is resized to its source, so the pattern must give the size.
Against it, no clause states it. Deviation: Clotho refuses these (#383).
- `'{0{1}}` is legal and gives an empty queue: a replication is "an entire single dimension", and a
queue's may be empty. Against it, 10.9.1 refers to 11.4.12.1, which restricts a zero count.
Deviation: Clotho rejects it (#383) and ignores a queue's replication count (#749).
- `'{a, b} = q` with a queue `q` of the wrong size is a run-time error that writes nothing: 7.6 has
"no operation shall be performed". Against it, 7.6 speaks of arrays, and a pattern is not one.
Deviation: Clotho rejects the untyped form (#349) and does not check the typed one (#380).
- An unpacked argument or port may not have a default: defaults are for "each singular" one, and an
unpacked array is not singular. Against it, the syntax allows it. Deviation: Clotho accepts it on
a port (#504).
- Index keys for a slice target are the array's own indices: `a[1:2] = '{2:5, 1:6};` writes `a[1]`
and `a[2]`. 21.4 keeps addresses within "the bounds of the slice's range". With a variable position,
`a[i +: 2]`, index keys are illegal. Against it, numbering from 0 would need no exception.

Ruled by the LRM judges (Inferred).

## 218. `new[]`: its target, size and initializer (7.5.1)

- `new[]` on a subarray that does not exist does nothing, and a warning is allowed: with
`int a[2][][];`, `a[1][0] = new[2];` leaves `a[1]` empty. A write with an invalid index "shall
perform no operation". Against it, the neighbouring examples marked "illegal" mean compile errors.
- `da_t d = new[3];` is legal when `da_t` is a typedef of a dynamic array: 7.5.1 asks that the
left side "indicates a dynamic array". Against it, the syntax writes `[ ]` there.
- The size is converted as if assigned to a `longint`, so `new[a + b]` keeps the carry and
`new[2.5]` has size 3: "The type of this operand is longint". Against it, the list of
assignment-like contexts does not name `new[]`. Deviation: Clotho drops the carry (#731) and
rejects a real size (#383).
- A negative size is a run-time error, even for a constant, and leaves the array alone: the error
depends on "the value of this operand". A tool may reject it at compile time only where the
statement is certain to run. Against it, 6.24.3 reports size errors "as soon as it is possible",
but for casts.
- `new[3]('{1, 2})` and `new[3]({x, y})` are legal: the initializer is an argument of the left
side's type. Against it, a concatenation "shall not appear in any other context" than an
assignment-like one. Deviation: Clotho takes only a dynamic array there (#525).

Ruled by the LRM judges (Inferred).

## 219. Slice bounds and the kind of a slice (7.4.5, 7.6, 7.10.1)

- A slice written against the array's direction is a compile-time error, `d[2:1]` of a dynamic
array, except on a queue, where it is empty. A slice is "one or more contiguous elements", and
7.10.1 gives queues the empty result "Unlike other arrays". Against it, the order rule of 11.5.1 is
worded for the significance of bits.
- A slice of a fixed-size or dynamic array is a fixed-size array, and a slice of a queue a queue:
`d[0:1] == e` is illegal for dynamic `d` and `e`. A slice's size "shall be constant". Against it,
7.6 names "a fixed-size array or a slice" as two things.
- `q[i +: c]` is cut to the queue like `q[a:b]`: `q[2 +: 4]` of `{1, 2, 3}` is `{3}`. 11.5.1 makes
an indexed select the equivalent range, and 7.10.1 cuts those. Against it, 11.4.14.4 pads a
streamed range even for a queue.
- A queue slice as a target means the elements left after cutting, and the source must have that
many, or nothing is written: a slice never grows a queue. 7.10.1 says `Q[a:b]` with `b` beyond the
end "is the same as Q[a:$]". Against it, 7.4.6 allows writing only constant-width slices.
Deviation: a write to a queue slice is dropped (#720).

Ruled by the LRM judges (Inferred).

## 220. Which arrays are compatible in assignments and arguments (6.22.2, 7.6, 7.7)

- Only the outermost dimension may differ in kind: with `int A[2][100:1]; int D[3][][];`,
`A = D[2];` is a compile-time error and `A[0] = D[2][0];` is checked at run time. Faster dimensions
"shall meet the requirements for equivalence". Against it, the standard's own example shows
`A = D[2]` as legal.
- `int b[2][3]` cannot be passed to `int a[][]`, except to the formal of an imported DPI function.
7.7 makes the rules those of assignment, and only DPI has "a relaxation of the argument-matching
rules". Against it, 7.7 names dynamic arrays where it says any size is accepted.
- "Compatible" element types and the "same index type" of associative arrays mean equivalent:
`int a[int]; bit signed [0:31]` indices match, and `logic` elements do not match `int`. 7.7 calls
`logic` for `int` an "incompatible element type". Against it, 6.22.3 uses "compatible" loosely.
- `int [$:3]` and `int [$]` are equivalent types: queues are equivalent if both are "the same kind
of array" with equivalent elements, and 7.10.5 discards an excess. No passage speaks against it.

Ruled by the LRM judges (Inferred; bounded queues as equivalent types is Text).

## 221. Unpacked array concatenations (10.10, 11.4.5)

- Each item is evaluated on its own: with 8-bit `a = 200, b = 100`, `r = {a + b};` stores 44 in an
`int` element while `r = '{a + b};` stores 300, and `{'1}` gives 1. Only the items of patterns are
assignment-like contexts. Against it, 7.10.4 equates `{q, 6}` with `push_back(6)`, whose argument
would keep a carry.
- An associative array may be an item and adds its elements in index order; its default adds
nothing. An item may be "an unpacked array", and streaming fixes the order. Against it, 7.9.9
forbids assigning an associative array to another array.
- `q = c ? {x, y} : {};` is legal: both arms are assignment-like contexts of the target's type. An
unknown `c` gives the empty queue, since the sizes differ. Against it, 11.4.11 asks for the arms'
own types, and these have none.
- `q == {}` is illegal, and `q.size() == 0` or a cast serves: a concatenation "shall not appear in
any other context", and comparison is none. Against it, 7.10.1 writes `Q[n:n] === {Q[n]}`.

Ruled by the LRM judges (Inferred).

## 222. Associative literals, defaults and self-assignment (7.9.11, 10.9)

- Assigning a literal without a default removes the earlier default, while `delete()` keeps it:
"the whole array contents can be replaced using an array literal", and a default does not affect
the methods. Against it, "contents" might mean entries only.
- A positional literal is illegal, `a = '{1, 2, 3};`: these literals "use the '{index:value}
syntax", and an associative array has no positions. Against it, no clause calls it illegal.
- `a = a` leaves the array and its default unchanged, though references into it become outdated:
the value is computed before it is assigned. Against it, 7.9.9 read as steps clears the target
first.

Ruled by the LRM judges (Inferred).

## 223. When a nonexistent associative element comes to exist (7.8.6, 7.8.7)

- Calling a method that updates a nonexistent element creates it: `aq[3].push_back(1);` leaves one
entry, and so do `push_front` and `insert`. `aq[8].size()` creates nothing, and neither does
`delete`, which has no element to remove. 7.8.7 allocates for "both a read and write operation". Against it,
7.8.7 names only assignment targets and reference actuals.
- Passing a member of a nonexistent element by reference creates the element: after `f(b[2].x);`
the other members of `b[2]` have their defaults. 7.8.7 shows `b[2].x = 5` allocating. Against it,
the sentence on references names the element itself. Deviation: the member initializers are
ignored (#225).
- Passing an element with an x index by reference is legal and creates nothing: the formal is a
detached variable that starts with the value a read would give, a user default included. The index
is invalid, and a reference may refer to a variable whose changes are "not visible outside".
Against it, "the write shall be ignored" could mean that the formal still reads that value after a
write. Deviation: a read at an x index ignores the default (#722).

Ruled by the LRM judges (Inferred).

## 224. Traversal, index conversion and `foreach` of associative arrays (7.8, 7.9, 12.7.3)

- `first`, `last`, `next` and `prev` with nothing to return give 0, also with an argument narrower
than the index: -1 means that an index was delivered truncated. Against it, the condition for -1 in
7.9.8 speaks only of types.
- `first` and `last` on an empty array leave the argument unchanged: there is no index to assign.
Against it, 7.9.4 and 7.9.5 do not say so, while `next` and `prev` do.
- `next` and `prev` convert their argument to the index type before comparing, so an `int unsigned`
that `first` filled with -1 continues the traversal. An index is evaluated "in terms of a cast to
the index type". Against it, 7.9.8 describes conversion only on the way out. Deviation: Clotho
rejects an argument of another width (#383).
- An integer may index an array whose index type is an enum: the cast to the index type covers it.
Against it, 6.19.4 requires an explicit cast for an integer assigned to an enum, and 6.22.3 has no
implicit one. Deviation: Clotho rejects it (#383).
- `foreach` visits an associative array in index order, and a class-indexed one in the array's own
arbitrary order: 18.5.13.1 ranks soft constraints by "iteration order" and leaves it open only
where no order is defined. Against it, 12.7.3 is silent.

Ruled by the LRM judges (Inferred).

## 225. What keeps a reference to a container element (7.10.3, 13.5.2)

- Assigning a whole associative array outdates references to its old elements: they are "removed
from the array" when the entries are cleared. Against it, 13.5.2 names queues and dynamic arrays
for assignment and leaves associative arrays out. Deviation: the run stops (#118).
- Assigning an element or a slice outdates no reference; assigning the whole queue or dynamic array
does: 7.10.3 names "an entire queue". Against it, "updated by assignment" can include an element
write. Deviation: `q = q` outdates nothing (#118).
- A reference follows the bound of the actual queue, not that of the formal: a push through
`ref int f[$:1]` onto an unbounded queue keeps every element, and one through an unbounded formal
is still cut to a bounded actual. A reference shares "the same representation". Against it, 7.10.1
limits "a queue declared with" a bound.

Ruled by the LRM judges (Inferred).

## 226. Missing queue elements by reference, and element reads outside procedures (6.21, 7.10.1)

- A nonexistent queue element passed by reference is a detached variable, `q[$+1]` included, and a
method that updates one is ignored, except on `q[$+1]`, where it creates the element. A method that
changes its element is a write; passing by reference is not, and only associative arrays allocate
for it. Against it, 7.8.7 could be extended to `q[$+1]`. Deviation: `q[$+1]` is refused (#164).
- `assign y = q[0];` is illegal and `assign n = q.size();` is legal: "elements or members of dynamic
variables" are for procedural code, and "dynamic" means a size that can change, not a lifetime.
Against it, the term is undefined there.

Ruled by the LRM judges (Inferred).

## 227. Indices in array methods (7.4.5, 7.8.1, 7.12.1, 7.12.4)

- On a wildcard `[*]` array, methods that return elements or one value are legal, and only those
that hand out an index are not: the `*_index` locators and `item.index`. 7.12.4 and 7.12.1 ban just
these, as the clauses of 7.9 ban traversal. Against it, 7.8.1 refuses methods that return "an index
value or array of values", and a queue of elements is an array of values. Deviation: Clotho refuses
the locators (#65) and the reductions (#717) on associative arrays.
- `item.index` can be asked only about dimension 1, and another dimension is an error, at run time
if the number is not constant: a method visits the elements of one dimension, so it has one index.
Against it, 7.12.4 numbers the higher dimensions.
- `q.min(, i)` is legal and `i` is unused: the syntax allows it, and only an iterator argument
"without also specifying a with clause" is banned. Against it, the reason for that ban applies to
`i` too. Deviation: Clotho rejects it (#383).
- `a[5:3].find_index` returns indices of `a`, 3 to 5: a slice is a selection of the array's
elements, and 7.12.4 speaks of "the actual array indices". A queue slice is a new queue and counts
from 0. Against it, numbering every slice from 0 would give one rule.

Ruled by the LRM judges (Inferred).

## 228. Keys, order and conditions of the locator methods (7.12.1, 12.4)

- `unique`, `min` and `max` without `with` are illegal on class handles and unpacked structures:
the clause may be omitted only "if the relational operators (<, >, ==) are defined" for the element
type. No passage speaks against it.
- `unique` and `unique_index` compare bit for bit, x and z included; each NaN is its own entry and
0.0 and -0.0 are one. The result has one entry "for each of the expression values found", and x is
a value. Against it, 7.12.1 names `==`, not `===`.
- `min` and `max` never return a known value when a smaller or larger known one exists, but may
return an unknown one: an x comparison is not true. Against it, one could demand a known result
whenever there is one.
- The order of the results of `find` and `find_index` is not fixed: the array is traversed "in an
unspecified order". Clotho returns array order. Against it, only `unique` is said to be unordered,
a sentence needed only if the others are ordered.
- The `with` expression of `find` selects as an `if` condition would: integral, real, chandle and
event values work and a virtual interface does not. `2'b1x` selects, being nonzero whatever the x
is, and `2'bxx` does not. 16.6 reads a Boolean as "the condition of a procedural if statement".
Against it, 12.4 also says "nonzero known value".

Ruled by the LRM judges (Inferred; the ban on `unique` without `with` is Text).

## 229. Ordering methods: direction, unknown keys and references (7.10.3, 7.12.2, 13.5.2)

- `sort` puts the smallest element at the left bound, `a[3]` of `int a[3:0]`: array order is left
to right in assignment and concatenation. Against it, "ascending" could mean by index.
- Comparable keys come out in order, and where x and z keys land is open, as for NaN (note 48):
no element may stand before one that is definitely smaller. Against it, with x in the array no
total order exists, so the whole result could be called undefined.
- A reference to an element stays with its position across `sort`, `rsort`, `reverse` and
`shuffle`: the lists of what outdates a reference in 13.5.2 and 7.10.3 do not name them. Against
it, 7.12.2 says the methods "reorder the elements", and a queue reference follows its element
through `push_front`.

Ruled by the LRM judges (Inferred).

## 230. Result of a reduction, and of `map` on a default (7.12.3, 7.12.5)

- A reduction of one element returns it unchanged, x and z included: the elements are "joined by"
the operator, and one has no join. Against it, an operator applied to z gives x elsewhere.
Deviation: Clotho folds it with a start value (#740).
- `sum` and `product` of a real array are legal, and `and`, `or` and `xor` are not: the operation
must be defined for the element type. Against it, 7.12.3 says "unpacked array of integral values".
Deviation: Clotho rejects a real reduction (#383).
- Any element type can be reduced with a `with` expression whose type the operation accepts, as
`s.sum() with (item.len())` on strings. 7.12.3 asks for it "for the type of the expression".
Against it, the same first sentence of 7.12.3.
- A reduction of an enum array has the enum type, assignable without a cast even when the value is
no member; `sum() with (item + 0)` does not have the enum type. The result has "the same type as
the array element type". Against it, 6.19.3 wants a cast before a value outside the enumeration
reaches an enum variable.
- The array that `map` returns on an associative array has no default: each element is replaced,
and a default is not an element. Against it, a user who maps a table with a default would expect
missing keys to keep working.

Ruled by the LRM judges (Inferred).

## 231. Width, form and case of formatted numbers (21.2.1)

- A signed `%d` has room for the most negative value, 4 columns for 8 bits: decimals are
"right-justified in a fixed-width field". Against it, the "largest possible value" of 8 signed bits
is 127.
- A real with no format specification prints as `%g`, inside `%p` too: `$display(1.6,,0.0)` prints
`1.6 0`, as the examples of 20.3.3 do. Against it, it is `%f` that is called "decimal format".
Deviation: trailing zeros are kept (#807).
- The precision of `%g` counts significant digits and `%g` chooses its form by the rule of C, not by
length: `%10.3g` of 3.14159 prints `3.14`, and `%g` of 100000.0 prints `100000`. Reals have "the
full formatting capabilities available in the C language". Against it, 21.2.1.2 speaks of "3
fractional digits" and of the "shorter" form.
- `%E` and `%G` print an uppercase exponent, and `%X` prints the same digits as `%x`: C governs the
real formats only, and the case of `x` and `X` has a meaning of its own. Against it, the table of
formats describes `%e` and `%E` together.
- `%0h` drops leading zeros only, so `12'hxxx` prints `xxx`: the rule is "no leading spaces or
zeros", and x is neither. Against it, `x` alone would read back as the same value.

Ruled by the LRM judges (Inferred).

## 232. Text under `%s` and `%c`, and escapes in a format (5.9, 21.2.1)

- `%s` of zero prints nothing, and the zero bytes that pad a byte array on the right are not
printed: `byte b[0:4]` holding `hi` prints `hi`, since "leading zeros are never printed" and 5.9
pads that side of an array. Against it, the `$value$plusargs` example shows padding. A zero
  element between two characters prints as a zero byte does in a packed value (note 33).
- `%c` prints the low byte of its argument, `B` for `16'h4142`: a conversion to fewer bits drops the
upper ones. Against it, no sentence covers nonzero upper bits.
- A string literal that supplies the value of a `%s` is plain text: `$display("%s", "100%d")` prints
`100%d`. It "replaces the format specification", and an argument has one role. Against it, 21.2.1
makes no exception for such literals.
- `\045` is a percent sign and starts a format: an escape stands for its character before the text
is read. Against it, `\` and `%` are listed as separate mechanisms.

Ruled by the LRM judges (Inferred).

## 233. Arguments that do not fit a format (21.2.1.1, 21.3.3)

- An empty argument where a format needs a value is an error, `$display("%d",,5)`: "a corresponding
expression argument shall be supplied". In a format known only at run time the mismatch is a
warning. Against it, an empty argument "produces a single space character".
- A real under `%d`, `%h`, `%o`, `%b`, `%c` or `%s` is rounded into a `longint` first: `%0d` of 2.5
prints `3`, and the 21.2.2 example prints `$realtime` with `%0d`. An integral value under `%e`,
`%f` or `%g` is converted to real. Against it, the lists of what a specification "may be used with"
could be exhaustive.
- A `string` variable under any of these is an error, and needs a cast. Deviation: Clotho refuses
it as unsupported (#90).
- `%v` takes one bit: a variable has strong strength, a bit of a vector net has that bit's strength,
and a wider argument is an error. 28.16.2.2 uses `%v` on `logic` variables. Against it, only nets
have strengths.

Ruled by the LRM judges (Inferred).

## 234. `%m` names and a settled pulldown under `%v` (21.2.1.5, 23.6, 28.10)

- `%m` prints `genblk<n>` for an unnamed generate block, the name 27.6 gives so that "external
interfaces can refer to it". Against it, the block "has no name that can be used in a hierarchical
name".
- In an unnamed procedural block, even one with declarations, `%m` prints the enclosing name: the
scope is "unnamed". Against it, `%m` then does not identify the scope.
- `%m` puts `::` after a package, a class and `$unit`: a method of class `C` in module `top` is
`top.C::f`, as the VPI full name has it. Against it, 23.6 knows only periods. Deviation: Clotho
joins them with `.` (#808).
- A name that needs escaping prints with its backslash and a space, the last one too: escaped
identifiers "end with white space". Against it, neither character is part of the identifier.
Deviation: Clotho drops both (#809).
- A settled `pulldown` prints `Pu0` under `%v`, not the `StX` of the example: it has "pull
strength". The example reads at time 0, which races. Against it, the example says the line "shall
display".

Ruled by the LRM judges (Inferred).

## 235. `%u`, `%z` and `%p` of aggregates, unions and strings (21.2.1)

- `%u` and `%z` write unpacked structures and unpacked unions, a union through its first member,
and not unpacked arrays: the bullets define the former and exclude only arrays. Against it, they
"shall not be used with any unpacked aggregate type".
- `%p` prints an untagged packed union as one number, `18` for `8'h12`, since it is singular.
Against it, "only the first declared elements" is said of unions without qualification.
- `%p` prints an empty array as `{}`, a structure holding one as `'{q:{}, n:1}`, and a `void` member
as `'{Invalid}`: the output is "a legal interpretation of the assignment pattern syntax". Against
it, `{}` alone is not a pattern.
- `%p` escapes quotation marks, backslashes and newlines in strings, by the same rule. Against it,
`%p` is to print the value.

Ruled by the LRM judges (Inferred).

## 236. When `$strobe` and `$monitor` display (4.4.2.9, 21.2.2, 21.2.3)

- `$finish` drops the strobes and monitor displays still pending, since it "causes the simulator to
exit", and `$strobe` in a `final` procedure is an error: it would schedule an event there. Against
it, 21.2.2 promises output at the end of the step. Deviation: `$strobe` in `final` is accepted
(#504).
- Displays of one Postponed region may come in any order: the region hands out "any event" of it.
Against it, statement order could extend to what the statements schedule.
- Every `$monitor` call displays at the end of its step, changed or not, as the examples show.
Against it, the text ties displays to changes.
- A value that changes and returns within a step still causes a display: the trigger is that a
variable "changes value". Against it, there are no new values to show. Deviation: Clotho compares
end-of-step values only (#810).
- `$time`, `$stime` and `$realtime` cause no display wherever they stand, as in `$time/10`: the
exception names the functions. Against it, the quotient is an expression that changes value.
Deviation: only a bare call is exempt (#813).

Ruled by the LRM judges (Inferred).

## 237. Turning a monitor on and off (21.2.3)

- `$monitoron` displays at once, and a later change in the same step displays again: it "shall
produce a display immediately after it is invoked". Against it, "immediately" may only mean
without waiting for a change.
- `$monitoroff`, or a new `$monitor`, cancels the display already due for the step: only one list
"can be active at any one time". Against it, the display was already due.
- `$monitor` without arguments does nothing and leaves the active list running, and an early
`$monitoron` only sets the flag: a list is set up by a call "with one or more arguments". Against
it, `$display` without arguments prints a newline.
- The flag is one for the simulation: a new `$monitor` leaves it as it is, and `$monitoroff` works
before any list. 21.2.3 gives its value only at the beginning of simulation.
- `$monitoron()`, `$monitoroff()` and `$dumpon()` mean the same as without parentheses: a system
task call may have an empty list. Against it, the syntax of `$monitoron` shows none.

Ruled by the LRM judges (Inferred).

## 238. What `$strobe` and `$monitor` may read, and their files (13.3.2, 21.2, 21.3)

- A function in an argument may write only its own variables, and everything it reads is monitored:
the trigger is an expression that "changes value". Against it, `@*` watches only arguments.
Deviation: an illegal write is accepted (#504).
- `$strobe` may not use automatic variables, wherever they are declared, loop variables included:
13.3.2 bans constructs that "might refer to them after that point". Against it, 13.3.2 names only
tasks.
- The file descriptor of `$fstrobe` or `$fmonitor` is read once, at the call, and changing it
triggers no display: `$fclose` cancels operations "on a file descriptor", which binds them to a
value. Against it, other arguments are read at the end of the step. Deviation: it is read again
(#289).
- Closing one channel of a multichannel descriptor stops output to that file only. Against it, the
operation on the descriptor is "implicitly cancelled". Deviation: `$fclose` cancels nothing (#289).
- A change of strength alone displays an argument shown with `%v`, not one shown with `%b`. Against
it, strength is not value.
- `$sampled` in a monitored argument causes a second display in the next step that runs, when the
sampled value changes. Against it, no variable changes in that step.
- `$strobe` as the action of a deferred assertion prints the values from when the assertion was
evaluated: by-value arguments are "fully evaluated at the instant the deferred assertion
expression is evaluated". Against it, `$strobe` shows end-of-step data.

Ruled by the LRM judges (Inferred).

## 239. Opening files and writing text to variables (21.3.1, 21.3.3)

- `$fopen` without a type truncates, and `w+` and `a+` files can be read: each appending row of the
table says "Append", and update means "reading and writing". Against it, 21.3.4 allows reading
"only if" the file was opened with an `r` or `r+` type.
- A file opened with `a` or `a+` is at its end after `$fopen`, so `$ftell` gives its size and a
read before a `$rewind` or `$fseek` gives EOF: Table 21-6 opens it "at EOF" (Inferred, not by
the judges). Against it, C leaves the position of the first read open, and glibc starts at 0.
- Text written to a byte array fills it from the left bound and zeroes the rest: an assignment sets
its whole target. Against it, 5.9 names no fill value for arrays.
- A dynamic array or queue of `byte` is a legal target and is resized to the text; an associative
array is not. Against it, memory loads do not resize. Deviation: refused (#365).
- A byte array here has elements matching `byte`, signed or unsigned: `bit [7:0] a[4]` serves and
`logic [7:0] a[4]` does not, since `byte` may be declared unsigned. Against it, plain `byte` is
signed. Deviation: `bit [7:0]` is refused (#383).
- A byte array used as a format is read from its left bound, and trailing zero bytes are padding.
Against it, 21.3.3 does not mention the format argument here. Deviation: refused (#89).
- An enumeration cannot be the output variable: the text is assigned as a string literal is, which
needs a cast. Against it, an enumeration is integral. Deviation: accepted (#504).
- `$fwrite(fd, )` writes one space: an empty argument is "a comma at the beginning or end of the
argument list". Against it, the comma may only introduce an empty list.
- Output to descriptor 0 goes nowhere and is no error: no bit of it selects a file. Against it, 0
usually means that `$fopen` failed.

Ruled by the LRM judges (Inferred).

## 240. Reading text, errors and positions (21.3.4 to 21.3.7)

- Text read into an integral variable is right-justified and zero-filled; into a byte array it
starts at the left bound and keeps the first characters. 5.9: "If the size differs, it is left
justified". Against it, 21.3.4.2 does not cite it.
- `$fgets` accepts a byte array, and at end of file leaves its variable unchanged: nothing is
transferred. Against it, a stale value is easy to misuse.
- `%3c` reads one character: `%c` matches "a single character" and the width is a maximum. Against
it, C reads three.
- `$fscanf` on a descriptor that cannot be read returns -1 and leaves its arguments unchanged.
Against it, `$fgets` and `$fread` return 0.
- A successful `$rewind`, `$fseek` or `$ungetc` clears `$feof`, as in C. Against it, `$feof` is true
where the end "has previously been detected".
- End of file is not an error for `$ferror`. Against it, `$fgetc` returns EOF "if an error occurs"
too.
- `$ferror` reports the last operation on the descriptor it is given, and descriptor 0 reports a
failed `$fopen`. Against it, "the most recent file I/O operation" is unqualified. Deviation:
some failures are not recorded (#298).
- `$ftell` is one less after `$ungetc`, and stays 0 at the start: it gives where the next operation
reads. Against it, "The file itself is unchanged".
- `$fseek` with an operation other than 0, 1 or 2 returns -1 and does not move. Against it, no
sentence calls it an error.

Ruled by the LRM judges (Inferred).

## 241. What the conversions of `$fscanf` and `$sscanf` store (21.3.4.3)

- A leading x or z extends into a wider target: `$sscanf("x1", "%h", v)` gives `16'hxxx1`, as a
literal would. Against it, `$value$plusargs` pads with zeros. Deviation: padded with zeros (#802).
- `%u` and `%z` read whole 32-bit units, even for a `byte`, skip no white space, and can read
structures and unions: data are written "in units of 32 bits". Against it, 21.3.4.3 says they shall
not be used with "any unpacked aggregate type". Deviation: refused (#88).
- `%f` into an integer rounds and `%d` into a real converts, as an assignment does. Against it, the
integer codes list only integral targets. Deviation: real conversions are refused (#86).
- L and H read as x: the 21.2.1.4 example prints `0xz` for the group holding them.
- Uppercase conversion codes are accepted: `%F` reads as `%f`. Against it, the table lists
lowercase. Deviation: refused (#765).
- `%m` is not counted in the result, which counts "input items". Against it, it does assign.
Deviation: `%m` is refused (#88).
- `$sscanf("5", "%*d%d", a)` returns 0, not EOF: the suppressed conversion came first, and EOF is
only for input that ends "before the first matching failure or conversion".
- `$sscanf("10.345", "%t", t)` gives 10350000.0: the decimal text is rounded, ties away from zero,
as the example has it. Against it, an example is not a rule. Deviation: `%t` is refused (#88).

Ruled by the LRM judges (Inferred; L and H, and the suppressed conversion, are Text).

## 242. Words and targets of memory files (21.4)

- A number that no name of an enumerated element has is an error and ends the load, while a number
too wide for a 2-state integer is truncated: it is "an out of range value". Against it, "a given
type" could include `byte`. Deviation: not checked (#634).
- `$writememh` writes the numeric value of an enumerated element, which `$readmemh` takes back.
Against it, "ordinal" usually means position.
- A short file need not draw a warning unless the call gives both addresses, though it may: the
example makes the "final check" only in that case. Against it, a default range is implied too.
- Missing elements of an associative array are skipped on writing, each entry with its address:
writing defaults would create elements on reading back. Against it, a missing element does read as
a value.
- `?` is not a digit of a data file: 21.4 lists x, z and the underscore. Against it, 5.7.1 makes
`?` another z. Deviation: accepted (#803).
- An underscore is allowed in an `@` address, and an x or z digit there is an error. Against it,
only digits are mentioned.
- A packed variable, a single word, and arrays of `real`, `string` or unpacked structures are not
targets: the tasks load "unpacked arrays of packed data". Against it, "can be" is not "shall be".
- Each subarray of an uneven array takes as many words as it has elements, since "the current size
of the array is fixed". Against it, the layout is shown for regular arrays. Deviation: refused
(#91).

Ruled by the LRM judges (Inferred).

## 243. What the VCD dump tasks write (21.7.1, 21.7.2)

- A real is written with `%.16g`, the format the clause requires, so 0.1 + 0.2 is `r0.3`. Against
it, the stated purpose is to keep 53 bits.
- `$dumpfile;` writes `dump.vcd`: "The filename is optional". Against it, the syntax requires it.
- `$dumpvars(1)` covers the variables of every top-level module, and levels count instances only:
tasks and named or generate blocks belong to their module. Against it, 23.6 calls each a level.
Deviation: only the whole design is dumped (#62).
- A block is no argument of `$dumpvars`: arguments "can specify entire modules or individual
variables". Against it, they "specify which scopes of the model to dump".
- `$dumpoff` leaves out reals, which have no x, and events, which would read as triggered, except an
event that triggered in the step while dumping was on (21.7.1.4 records those changes). Against
it, "every selected variable is dumped as an x value". Deviation: a real is written as `rNaN`.
- `$dumpon` while on, `$dumpoff` while off, and either before `$dumpvars` write nothing, and so does
`$dumpall` while off: nothing is recorded outside "the simulation period during which the dump
shall take place". Against it, the `$dumpall` example reads as if values were dumped throughout.
- A checkpoint holds the values at the end of the step, and a later change in that step is not
listed again. Against it, "its value at that time" could mean the call.
- A variable that changes and returns within a step is written once: it did "change during" the
increment. Against it, the entry repeats the old value. Deviation: nothing is written
(docs/design/waveforms.md).
- `$version` includes the `$dumpfile` call as written, if there was one: it names "the $dumpfile
system task used to create the file". Against it, the example omits it. Deviation: it is missing
(#768).

Ruled by the LRM judges (Inferred).

## 244. How a VCD file declares variables (21.7.2, 21.7.5)

- A reference keeps a vector's declared range, `b[-1:4]`; several packed dimensions and packed
structures are `[n-1:0]`, and `logic [0:0]` is a vector with `a[0:0]`. Packed dimensions are
"collapsed into a single dimension". Against it, the grammar's index has no sign.
- An unnamed generate block is a `begin` scope, an interface, program or package a `module` scope,
and the variables of an unnamed procedural block are omitted, having no name to stand under.
Against it, `$dumpvars` dumps "all the variables in the model". Deviation: they are dumped under a
made-up name (docs/design/waveforms.md).
- Unpacked arrays are dumped element by element, `mem[0]` and so on, which viewers can read.
Deviation: "Unpacked arrays and automatic variables are not dumped" (21.7.5). Ruled by the
maintainer.
- A packed union is `reg`; unpacked unions, `string`, `chandle`, class handles and virtual
interfaces are omitted, since only "some SystemVerilog types can be dumped". A net of a
user-defined nettype follows its data type. Against it, `%p` can print an unpacked union.
- `realtime` is written as `realtime`, and `wire logic [3:0]` as `wire`. Against it, `realtime` is
a synonym of `real`, and the type table maps `logic` to `reg`.
- An event appears only if it was triggered. Against it, `$dumpvars` lists "all variables dumped".
- A name is written without a backslash when it is legal without one, and escaped otherwise.
- Names share an identifier code only if their values are written in the same format (21.7.2.2:
"Each type is dumped in its own format"), have one size and are equal whenever one is dumped. So a
scalar and a `[0:0]` vector of one value have two codes. Against it, 21.7.2.3 b) lets names "be
mapped" to one code and states no condition.
- Each `$var` line gives the net type its name was declared with, also for nets the simulator merges
(23.3.3.7); an `interconnect` takes that of the net it merges with. Against it, the merged net "shall
be that of the dominating net".

Ruled by the LRM judges (Inferred).

## 245. Rounding of `$time`, `$stime` and `$realtime` (3.14, 20.3)

- `$time` rounds to the nearest unit, ties away from zero, as delays do (note 56): at 1ns/100ps,
2.5 ns reads 3. It "returns an integer", and 6.12.1 rounds a real so. Against it, 6.12.1 is about
type conversion and 3.14.1 does not cite it.
- `$stime` is the low 32 bits of `$time`, cut after scaling to the module's unit: at 1ns/1ps,
5000000 ns reads 5000000. Against it, the clause cuts "the current simulation time".
- `$realtime` is not rounded to the module's precision: a 1ns/1ns module woken at 1.4 ns reads 1.4.
"The time precision does not cause rounding of these values". Against it, 3.14.1 says "time values"
are accurate to within the precision.

Ruled by the LRM judges (Inferred).

## 246. `%t` and the arguments of `$timeformat` (20.4.3, 21.2.1.3)

- The digits that `%t` drops are rounded once, from the exact value, ties away from zero: 1.25 ns
with one digit is `1.3 ns`. Times are exact until a delay is used. Against it, C's `%.1f` gives 1.2.
- `%0t` prints without padding whatever `$timeformat` set: 16.3 shows its `%0t` printing "assert
failed at time 10." under the default width of 20. Against it, the width is set "for all %t
formats".
- `precision_number` counts fractional digits, and a negative one is an error: the example calls 5
"five fractional digits". Against it, the range is stated for it and `units_number` alike.
- `$timeformat` takes four arguments or none: the syntax brackets them as one group. Against it, the
table gives a default for each.
- An out-of-range argument is an error, and that call changes nothing: units "shall be integers in
the range from 2 to -15". Against it, the clause never says "error". A units number outside the range,
or a negative precision number, reports an error at run time and changes nothing.
- The default unit of `%t` is the global precision, whichever construct set it. Against it, the
table read literally speaks of directives only.

Ruled by the LRM judges (Inferred).

## 247. Time units across a design (3.14, 20.4, 22.7)

- After `` `resetall `` a compilation-unit `timeunit` still applies: no directive is then in effect,
so the next rule of 3.14.2.3 decides. Against it, 22.7 calls the default tool-specific after a
reset.
- Every precision in the compiled source counts towards the global one, also one that no element
uses: 3.14.3 counts "all" statements and directives. Skipped `` `ifdef `` text does not count.
Against it, the VPI speaks of the instantiated design.
- `#1step` is one global time step in every module: "The step time unit is equal to the global time
precision". Against it, a delay is rounded to the module's precision, which would make it 0.
Deviation: refused (#454).
- `$printtimescale` prints the full hierarchical name, `top.c1`, as the example prints `b_dat.c1`.
Against it, `<design_element_name>` could mean the module.

Ruled by the LRM judges (Inferred).

## 248. `$finish`, `$stop` and empty parentheses (20.2, 20.10, A.8.2)

- `$finish()`, `$printtimescale()`, `$timeformat()` and `$random()` mean the same as without
parentheses: a system call may have an empty list, and the standard writes `$random()`. Against it,
the syntax shows `( n )` only with an argument.
- After `$finish` only `final` procedures run: the rest of the step, pending strobes included, is
dropped. It "causes the simulator to exit". Against it, nothing forbids finishing the step first.
- `$finish` and `$stop` accept 0, 1 and 2. A constant 3 is a compile error; a variable holding 3 is
reported, prints as 1 and still finishes: the syntax is `0 | 1 | 2`, and the argument only selects
the message. Against it, 20.2 has no "shall". Deviation: larger values are accepted (#826).
- The "module that invoked" a time function is the design element containing the call, a package or
program included, which 3.14.2.2 gives a time unit of its own. Against it, the word is "module".

Ruled by the LRM judges (Inferred).

## 249. The strings `$typename` returns (20.6.1)

- No space precedes a packed range: `bit[2:0]`. Rule h adds spaces between identifiers and
keywords only. Against it, an example shows one.
- A resolved typedef has no scope prefix, `bit[9:1]`: only user-defined names are prefixed. Against
it, an example shows `A::`.
- An enum's base type is printed unless it is plain `int`: `enum bit[1:0]{R=2'd0,G=2'd1}m.e$1`.
The base is part of the type. Against it, the rule names only signing. Deviation: omitted (#818).
- One `$` stands for the whole of the array's name, `int$[0:1][0:2]`, and other arrays print as
declared: `int$[$]`, `int$[]`, `int$[string]`. Against it, no rule mentions the latter.
- The prefix is the hierarchical instance name, `top.s1.t_5`: each instance "creates a unique
type". Against it, a module's name would fit the examples too.
- `reg` prints as `logic` and `realtime` as `real`, the two "denote the same type" rule. Against it,
only typedefs are said to be resolved.
- A class prints its scoped name, a net its data type, a handle its declared class, and a
specialization adds its parameter values. The result of an operator is a plain vector, `bit
signed[31:0]` for two `int`s, as computed values are `[n-1:0]`. Against it, `int` is as natural.
Deviation: the operand type is kept (#820).

Ruled by the LRM judges (Inferred).

## 250. What `$bits` accepts (6.24.3, 20.6.2)

`$bits` gives the width that a bit-stream cast of its operand would have; note 59 has classes.

- `$bits` of a `real`, a `shortreal`, an `event`, a `chandle` or an unpacked union, or of an array
or structure that holds one, is an error: 20.6.2 refers to 6.24.3 "for a definition of legal
types", which has none of them. A packed or `soft` union gives its largest member, plus its tag.
Against it, the example of 6.24.1 takes `$bits` of a structure with such members.
- For `$bits` (note 981 has the array queries), strings, resizable arrays, class handles and
anything that contains one are dynamically sized:
`$bits` of such a type name is an error and of a variable is legal. Annex P includes "data types
that include such data types". Against it, `typedef int T[3][];` has a fixed first dimension.
Deviation: a call returning one is accepted (#333).
- A constant `$bits` may not have a hierarchical operand, as the other query functions and
parameters may not. Against it, 20.6.2 has no such sentence.
- `$bits` of a `string` parameter is not constant: it is valid at elaboration "only if the
expression contains fixed-size data types". An untyped parameter set to a literal is a vector.
Against it, the value itself is constant. Deviation: accepted (#504).

Ruled by the LRM judges (Inferred).

## 251. How many dimensions the array query functions count (20.7)

- An enum has no dimension: `$dimensions` is 0 and `$size` is x. 20.7 gives 1 to a type
"equivalent to a simple bit vector type", and an enum is not equivalent to one. Against it, 20.7
opens with "integral" types, which include enums. Deviation: counted as a vector (#816).
- A packed structure or an `int` counts as one dimension, but packed struct, enum and string
elements add none to an array. Only the integer types are "treated as a packed array". Against it,
a packed struct alone reports 1.
- A scalar has the range `[0:0]`: an n-bit type is treated as `[n-1:0]`. Against it, a scalar has
no range. Deviation: it has no dimension (#781).
- A string answers like a dynamic array of bytes: `$left`, `$right`, `$size` and `$increment` of
`"abc"` give 0, 2, 3 and -1. Against it, 6.24.3 says so for casts.
- `$dimensions` of an array with a string index is legal: the ban is on "use on associative array
dimensions", and it names none. Against it, "these functions" could include it.

Ruled by the LRM judges (Inferred).

## 252. Bounds and dimension arguments of the array query functions (20.7)

- A dimension argument with an x or z bit gives x, as an unknown index is treated like one out of
bounds. Against it, 20.7 does not mention unknown values.
- A part-select or an operator result has the range `[n-1:0]`, and an unpacked slice `[0:n-1]`:
they are bounds of a type, which is fixed at elaboration while the position need not be. Against
it, 21.4 speaks of "the bounds of the slice's range". Deviation: the selected indices are kept
(#815).
- The functions that ask about one dimension are illegal on a wildcard index, since `*` is no
"index types with integral values". Against it, the indices are integral.
- A bound that does not fit the 32-bit result keeps its low bits, so an `int unsigned` key of
`32'hF0000000` makes `$high` negative. Against it, the result is then not the highest index.
The maintainer's decision below covers wider index types.

Ruled by the LRM judges (Inferred).

Maintainer's decisions:

- A run-time dimension number that selects an associative dimension without an integral index
type gives x, where a constant one is an error. `--sanitize=bounds` reports it. Inside a
constant function, such a run-time number is an error at elaboration, as the constant is.
- A query on an associative dimension whose index type is wider than 32 bits returns a 4-state
value of that width and signedness, a deliberate departure from "The return type is integer":
the same clause asks for the lowest and highest allocated index, which an `integer` cannot
hold. For an unsigned index type, the -1 of `$increment` is then all ones.
- Extending that decision, not yet signed off: with a dimension number only known at run time,
such an array's query returns a signed 4-state type that holds each value of the index type,
one bit wider than an unsigned one, so that -3 and -1 of another dimension keep their value.

## 981. When an array query is a constant expression (20.7, 11.2.1)

- A query on a variable is a constant only if the outermost dimension of its first argument is
fixed, whatever the element types, the inner dimensions and the function: 20.7 asks that the
type operator on the argument "return some fixed-size type". `$size(names)` of `string
names[3]` is 3, while `$size(dd, 2)` and `$dimensions(dd)` of `int dd[][3]` are no constants,
although neither value can change, and no query on a plain `string` variable is one. Against
it, `$bits` counts an array of strings as dynamically sized.
- A query on a constant, such as a parameter that is a dynamic array, is a constant. Against it,
20.7 states its conditions without separating constants from variables.
- A type name follows the same line: with `typedef int T[3][];`, `$size(T)` is 3.

Ruled by the LRM judges. Inferred, not yet signed off: that a fixed outermost dimension is
enough with strings, class handles, events, `chandle`s, virtual interfaces or variable-sized
dimensions inside it, that a query on a constant is a constant, and the rule for type names.

## 253. `$random`, seeds and `$dist_*` (18.13, 20.14, Annex N)

- A `$random` draw that exceeds the largest integer returns 2147483647: the C code leaves the
conversion undefined, and the arguments "bound the values returned". Against it, keeping the low
bits gives a large negative number.
- The first seed is the tool's choice, so no output of an unseeded call is portable; 0 is the
natural one. Against it, the values are to repeat "across different implementations".
- Where the algorithm of Annex N returns early, as `$dist_uniform(s, 3, 3)` does, the seed is
unchanged. Against it, "a different value is returned" each time.
- `$dist_erlang` with a mean that is not positive returns what the algorithm computes, and may
warn: the mean that "shall be greater than 0" is the user's duty. Against it, the sibling functions
warn and return 0.
- Seeds and arguments convert as if assigned to a 2-state signed 32-bit integer, both ways for the
seed: they are "integer values". Against it, the C code takes a pointer to a 32-bit variable.

Ruled by the LRM judges (Inferred).

## 254. Conversion and math functions on values they cannot represent (20.5, 20.8)

- `$rtoi` keeps the low 32 bits and gives x for infinity and NaN: a result that does not exist is
x in a 4-state type. Against it, overflow is not mentioned. Deviation: infinity and NaN give numbers
(#754).
- `$itor(32'hffffffff)` is 4294967295.0: it is the conversion of 6.12.1, which takes the operand as
it is. Against it, the name suggests an `integer` argument.
- `$bitstoreal` reads x and z bits as 0 and fits its argument to 64 bits, and `$bitstoshortreal` to
32. Against it, the text covers patterns that `$realtobits` made.
- `$clog2` returns an `integer` and does not take a real: it takes "an integer or an arbitrary sized
vector value" (note 53 has x bits). Against it, reals convert elsewhere.
- A domain error of a math function gives the IEEE 754 result, printed as in C, with no error:
`$ln(0.0)` is `-inf`. They "shall behave the same" as the C functions. Against it, C leaves part of
this open.
- `$signed` and `$unsigned` need an integral operand, so a string or an unpacked structure is an
error too (note 96 has reals). The note that equates them with a cast is not normative.

Ruled by the LRM judges (Inferred).

## 255. `__FILE__`, `unconnected_drive` and `default_nettype` (22.8, 22.9, 22.13)

- `` `include `__FILE__ `` is illegal, also through a macro: it is a directive "in the middle of
another directive". Against it, 22.13 says that it "expands". Deviation: accepted (#504).
- `` `unconnected_drive `` applies to the modules declared under it, not to those instantiated
there: the directives stand between declarations. Against it, a port is unconnected at an instance.
- It also drives unconnected integral variable ports, such as `input var logic [3:0] a`: "All
unconnected input ports". A real port keeps 0.0. Against it, a pull is a net concept. Deviation:
refused (#75).
- Under `` `default_nettype none ``, `input a` and `input logic a` are errors: such a port takes the
default net type. Against it, 6.10 does not list ports among implicit nets. Deviation: only a
warning (#504).
- An unconnected `input a` under `` `default_nettype tri1 `` is 1: an undriven `tri1` net is 1.
Against it, 23.3.3.3 says it "shall have the value 'z".

Ruled by the LRM judges (Inferred).

## 256. How macro text and arguments are substituted (5.2, 22.5.1)

Substitution works on whole tokens in one pass, and only ` `` ` joins tokens.

- White space at the ends of an argument is not part of it. Against it, arguments are substituted
"literally".
- `` `OP_``n `` joins the name before the usage is looked up: macros in macro text are replaced
"after the outer macro is substituted". Against it, ` `` ` "delimits lexical tokens".
- Between two `` `" ``, `"` starts a string literal, whose characters are not substituted, and `//`
starts a comment. The former is stated: it "always starts a string literal". Against the latter,
users expect `//` to be text there.
- Macro text never merges with its neighbours: `` `W'd5 `` and `` -`MINUS 1 `` are legal, parts of a
number may be macros. Against it, the ban on split tokens could cover the contact.
- A formal named in another formal's default is not replaced: expansion "does not introduce new uses
of the formal arguments". Against it, the sentence is about macro usages.
- A comment counts as one space and its commas and parentheses separate nothing: `` `"a/**/b`" `` is
`"a b"`. Against it, a comment "shall not become part of the substituted text".
- A comma directly inside `[]` belongs to the argument, as in `m[i,j]`. Against it, the syntax box
asks for an expression.
- The `MACRO4` example of 22.5.1 has typing errors, two kinds of dash among them; the behaviour it
describes stands.

Ruled by the LRM judges (Inferred; a string literal between `` `" `` is Text).

## 257. `__LINE__`, directives over lines and macro names (5.6, 22.2, 22.12)

- `` `__LINE__ `` in macro text gives the line on which the usage ends, and in an argument its own
line: text waits "until the macro is used", and lines count "as each line is read". Against it, the
first line of the usage serves messages better.
- The condition of `` `ifdef `` may stand on the next line: the directive runs to `` `endif ``.
Against it, support for several lines is to be specified.
- A `` `pragma `` ends at its newline: "compiler directives shall be all on one line". Against it,
22.2 promises an end in 22.11, which gives none.
- A keyword may not name a macro or a formal of one unless escaped: it "may not be used as a
user-defined identifier". Against it, 22.5.1 forbids only directive names. Deviation: accepted
(#504).

Ruled by the LRM judges (Inferred).

## 258. Types a DPI declaration may carry (35.5.5, 35.5.6, 35.6)

- A packed vector result is illegal, `function bit [15:0] f()`: only scalar `bit` and `logic` are
allowed. Against it, the standard's own example has one.
- An enum result is legal when its base type is: "The base type determines whether an enumeration
type is considered a small value". Against it, no list of result types names enums. Deviation:
rejected (#383).
- Queues, associative arrays and structures with dynamic members are illegal formals, and `int d[]`
is an open array in an import and an error in an export. Against it, "Unpacked array" is allowed
without limit.
- `void` is no argument type: the syntax of a port has none. Against it, 35.5.6 lists it.
- `input string s=null` is an error, since strings have no null value. Against it, an example
writes it.
- An exported function may leave its result type implicit, a scalar `logic`. Against it, an import
needs an explicit type and "The same restrictions apply".

Ruled by the LRM judges (Inferred).

## 259. DPI names and signatures (35.4, 35.5, 35.7)

All declarations of one C name must fit one C function.

- An import inside a class or checker is an error: their items include no DPI declaration. Against
it, imports may stand "anywhere where SystemVerilog subroutine definitions are permitted".
- One C name may not be both imported and exported, while an import may be exported under another
name: global names "shall be unique". Against the latter, an import is implemented in C.
Deviation: export of an import is rejected (#383).
- `ref` is illegal in an exported subroutine: an export has the header an import would have. Against
it, 35.7 carries over restrictions on types, and `ref` is a mode.
- An enum equals its base type, while `int` and `bit signed [31:0]`, and `bit [7:0]` and
`bit [8:1]`, differ: the signature "includes dimensions and bounds". Against it, the two 32-bit
types match by 6.22.1. Deviations: the pair is accepted and bounds are ignored (#504), and an enum
and its base are rejected (#383).
- An import task and an import function of one C name conflict: a task's C `int` acknowledges a
disable. Against it, the C prototypes are identical.
- Signatures are compared after elaboration, so instances of one import with different widths are
an error. Against it, the source has one declaration.
- A C keyword is accepted as a linkage name: the rule is about characters only, and the foreign
language need not be C. Against it, in C `int` is no identifier.

Ruled by the LRM judges (Inferred).

## 260. Elements that are dynamic, missing or sliced (6.21, 7.4.5, 7.8.7, 7.12.2, 13.5)

- `assign c = s[0];` on a `string` is illegal and `assign d = s.getc(0);` is legal: "Variables of
type string are dynamic", and their elements are for procedural code. Against it, indexing is
"semantically equivalent" to `getc`.
- A missing associative element passed as `inout` is created at the call, so no warning about a
missing entry is due: a construct that does "both a read and write operation" allocates first. An
`input` actual only reads. Against it, 13.5.2 describes two separate copies.
- A `ref` actual that does not exist, `a[i]` out of range or `s[i].x`, gives the formal a variable
of its own that starts as a read would, a member's default included; writes reach nothing. As for
an outdated reference, they are "not visible outside". Against it, a dropped write should leave the
formal unchanged.
- An ordering method on a slice reorders those elements inside the array or queue: a slice "is an
unpacked array". Only elements that exist move. Against it, `Q[a:b]` "yields a queue".

Ruled by the LRM judges (Inferred).

## 261. Type comparisons, type keys, tagged constants and `$cast` of fields (6.23, 10.9, 11.2.1)

- `if (type(T) == type(real))` and `case (type(T))` are legal in procedural code: the comparisons
are "constant expressions". The branch not taken must still compile. Against it, the syntax of a
primary has no type reference.
- With `typedef int row_t[3]; row_t m[2];`, `m = '{row_t:'{1, 2, 3}, int:9};` leaves both rows
`1 2 3`: a type key descends only into "unmatched subarrays". Against it, "If more than one type
matches the same element, the last value shall be used".
- A tagged expression is no parameter value, `localparam u_t P = tagged Narrow 8'hAB;`; a constant
function can return it. The syntax of a constant expression has no tagged form. Against it, a
parameter may be "an expression of literals".
- A `$cast` into a packed structure checks its enumeration fields, as it checks a tag (note 76):
the value must be one of the type's values. Against it, 6.24.2 defines an invalid assignment by
types.

Ruled by the LRM judges (Inferred).

## 262. Monitor changes, closed files and text stored by system tasks (21.2.3, 21.3)

- `$monitoron` after a change in the same step prints twice, at once and at the end of the step:
only `$monitoroff` or a new `$monitor` cancels the display due. Against it, the immediate display
is to "establish the initial values".
- Two changes that cancel in a monitored `a + b` still display once: the argument "changes value".
Against it, there are no new values.
- Output to a closed descriptor is dropped and the run goes on, with a warning allowed. 21.3.1 says
such output is not "allowed" and names no consequence, and `$ferror` reports the error. Against it,
"not allowed" could mean a run-time error.
- `$swrite(q)` with no text gives a queue of `byte` one zero element, and a string length 0: the
text is assigned by the "string literal assignment to variable rules". Against it, no characters
were produced. Deviation: a queue target is refused (#365).
- `$sscanf(s, "%s %s", s, t)` reads all of `s` first: `str` "may be an expression", whose value the
call receives. Against it, the clause describes reading and storing item by item.
- A `logic [7:0]` array is an error for `%s` and `$fgets`, which take an "unpacked array of byte";
`$fread` loads one. Against it, 7.4.4 calls 8-bit fields "bytes".
- An item converted for a target that does not exist, `a[i]` out of range, is counted by
`$sscanf`: the count is of "input items". Against it, they are to be "matched and assigned".

Ruled by the LRM judges (Inferred).

## 263. Enumerated addresses and x digits in memory files (21.4)

- With index names for 2 and 5, the word after address 2 goes to 3, which is an error: an address
is a number that is "incremented" between loads, and names only give its values. Against it, the
next element is 5.
- An x or z digit for a 2-state enumerated element is an error, even if a name has value 0: the
conversion to 0 is stated "For 2-state integer types". Against it, the same clause opens with
"2-state types, such as int or enumerated types".

Ruled by the LRM judges (Inferred).

## 264. What a default argument sees (6.19, 13.3.2, 13.5.3, 23.9)

- A default never sees the formals of its subroutine, its locals, or the labels of an enum that a
formal declares inline: it is "evaluated in the scope containing the subroutine declaration", and all
of them are declared in the subroutine. With a module constant `GREEN`, the default in
`task show(input enum {RED, GREEN} c, input int n = GREEN);` means that constant. (23.9 uses the
local item where a name is referenced within a task.)
- If the name does not resolve there, the declaration is the error, also when no call uses the
default. 13.5.3 calls `task t2 (output o = b)` "illegal, b cannot be resolved".

Ruled by the LRM judges (Inferred; the second point is Text).

Deviation from the second point, decided by the maintainer (#1161): stock uvm-core computes the
default of `verbosity` from `severity`. A name that the containing scopes do not declare, and that is a
formal declared before this one, is that formal, with a warning. A name that they declare only later
is used before its declaration (6.21) and stays the error. It reads the value of that argument
in the call, converted to the formal's type, and the actual is evaluated once; a `ref` formal is the
variable that was passed. An `output` formal has no value yet, and a write or a non-`const ref` pass
would change the argument, so those stay errors, as do a later formal, the formal itself and a local.
So does such a default in an interface class method, which 8.26.8 requires to be constant.

Where a call is waited on or watched (`wait`, `@`, `@*`, `always_comb`, a continuous assignment,
`$monitor`, `$strobe`), an omitted argument whose default reads an earlier formal and more than values
(a class property, a virtual interface member or a virtual interface that it picks, an event's state, a
user subroutine) is refused,
and has to be written out (#1182).

Code: `patches/slang-default-argument-scope_formal.patch`, `Lowerer::bind_earlier_args`. Tests:
`tests/task_test.cpp`.

## 265. What a method that changes its object may be called on (11.4.11, 13.4.1, 13.5)

A variable, and also the result of a function call or a part of one, which 13.4.1 lets be used
as a variable: not a constant, a net or a value. `(c ? x : y).sort()` is illegal: the operator yields a value.

Inferred. Code: `patches/slang-modifiable-method-objects.patch`. Tests:
`tests/array_ordering_test.cpp` ("a method cannot change a constant, a net or the value of an
operator").

## 266. Where a sequence must be able to match (16.12.22, 16.12.9, 16.14.3)

A sequence that admits no match is illegal as a property and as the left operand of `|->`, `|=>`,
`#-#` and `#=#`; the last two are defined by the implications (16.12.9). `cover sequence` uses its
sequence as neither, so such a sequence is legal there, although 16.14.3 counts its matches as
if it were an antecedent.

Inferred. Code: `src/Sva.cpp`. Tests: `tests/sva_test.cpp` ("a sequence that can never match is
neither a property nor an antecedent").

## 267. Real numbers in `$fscanf`, `$sscanf` and `$value$plusargs` (21.3.4.3, 21.6, 6.12.1, 6.24.1)

- `.5` and `5.` are numbers under `%f`, `%e` and `%g`, and `.` is not: Table 21-7 sets no place for
  the point. Against it, 5.7.2 wants a digit on both sides, for a literal.
- `1e`, `1e+` and `1ex` are matching failures, and the characters before the offending one are
  used up. The `e` can begin an exponent, so the field goes on with it. Against it, `1` is already
  a number.
- A number too small for the variable gives zero with its sign. 21.3.4.3 gives an infinity for one
  too large, and `$value$plusargs` does the same.
- A value converts to the type of the variable as a cast converts it. `%f` into an integral
  variable rounds, and `%d`, `%h`, `%o`, `%b` and `%c` into a real give the number's value, with
  x and z bits as 0. The text of `%f` becomes a `real` first, also for a `shortreal`. An infinity
  gives an integral variable x, or 0 when it is 2-state, because no integer is nearest to it. A
  plain assignment should too and does not yet (#754).
- `%f` into a `string` or an array of byte and `%s` into a real are illegal, because no such cast
  exists. Against it, no sentence forbids them.
- `$value$plusargs` writes `'bx` unless all of the remainder is one number, for `1.5abc`, `1e` and
  `-`. In a real that is 0.0.
- `%F`, `%E`, `%G` and `%X` mean the same as in lower case. 21.3.4.3 names the upper-case form of
  other letters only.

Ruled by the LRM judges (Inferred). Code: `src/runtime/NumberText.h` (`RealReader`),
`src/runtime/Io.cpp` (`read_number`, `store_field`), `src/lower/SystemTasks.cpp`
(`check_scan_target`). Tests: `tests/lrm/formatted_input`.

## 268. Errors and names in constraint blocks (18.3, 18.5.12, 11.4.7, 11.4.13)

- An operator that gives x, an index or handle that has no element or object, and an x or z
  value make an evaluation error in a constraint. A constant with x bits or a division by zero
  is one too. Only `&&`, `||`, a false left side of `->`, and the unselected arm of `?:` discard
  it. An error that follows from state alone fails `randomize()` with a run-time error; one that
  depends on random values only excludes those values (18.3, 18.5.12, 11.3.5, 11.4.3, 7.4.5).
- A read of an element with an invalid index is an error in a constraint, not the Table 7-1
  value (7.4.5): 18.5.12 names out-of-bounds indices among the errors that guards avoid, and 18.3
  rules out x. `&&` and `||` discard it in either operand order, as Figure 18-3 gives for an
  error operand after a deciding one (Inferred).
- Only `&&`, `||`, `->` and the unselected arm of `?:` discard such an error. A cast, a mask or
  `$countones` over an x operand does not discard it, and a zero divisor in a state expression is
  an error too. An input tests each 4-state state operand for x and each divisor for zero (11.3.5,
  11.4.3, 18.5.5, Inferred).
- The condition of `->` or `?:` must have a value: an error in it is an error of the whole
  construct, whatever the body is (18.5.12, 11.4.7). So `a -> b` differs from `!a || b` when `a`
  is an error.
- A constraint holds no x or z: `==?`, `!=?`, `===` and `!==` are illegal, and so is an x or z
  literal. The mask form `(x & 4'b1010) == 4'b1000` says the same (18.3, 11.4.13).

- In a constraint, an error in any member or range bound of `inside` is an error of the whole set,
  even if another member matches and in any order; `inside` never discards one (Inferred,
  the two LRM judges; 11.3.5, 18.5.12). So `x inside {1, s}` with an x in `s` fails the call.
- The items of a set of constraints, such as `{ f; k.n == x; }`, are constraints each, not a
  conjunction that a false item can discard: an error in one fails the call even when another item is
  false (18.5.5, 18.5.12, Inferred). So `r -> { f; k.n == x; }` with a null `k` fails for either value
  of `r`, as `r -> f; r -> k.n == x;` does. A state guard that is false leaves the body out.
Ruled by the LRM judges (Inferred). Code: `src/lower/Constraints.cpp`. Tests:
`tests/lrm/constraint_blocks`, `tests/randomize_test.cpp`.

## 269. When the actual of an output or inout argument is evaluated (13.3, 13.5, 4.9.3, 4.9.7, 9.6.3)

Copy-in and copy-out are two assignments, one at the call and one at the return, and each evaluates
the actual when it is made. Only `ref` binds the actual at the call.

```
function automatic void f(output int o); i = 2; o = 7; endfunction
function automatic void g(inout int o);  i = 2; o = o + 1; endfunction
i = 0; f(a[i]);     // writes a[2]
i = 0; g(a[i]);     // reads a[0], writes a[2]
f(a[next()]);       // one call of next, at the return; an inout makes two
```

- An output goes to the variable the actual names at the return, for a scalar, a container with or
  without a bound, and a task that takes time. 4.9.7 has the copy-out behave "in the same manner as
  does any blocking assignment", and 4.9.3 determines the target of one when it is made. Against it,
  13.3 says the enabling statement defines "the variables that receive the results". (Inferred)
- An inout can be read from one variable and written to another. Against it, `a[i] += 2` evaluates
  its index once, but 11.4.1 states that as an exception, and there is none here. (Inferred)
- The LRM leaves the order of the copy-outs of one call open. Clotho makes them in the order of the
  formals, each with its actual evaluated just before, so `two(i, a[i])` uses the new `i`. (Inferred)
- A call ended by `process::kill` or `disable fork` copies nothing out. 13.5 makes the copy-out part
  of the return, which it never reaches, and the example in 9.6.3 relies on it. Against it, 9.6.2
  leaves the results of a disabled task unspecified. (Inferred)

After a `disable` of the task itself, which 9.6.2 leaves unspecified, an inout has the value it had
at the call, and what an output receives is unspecified. This note is not about system tasks, which bind their
output arguments at the call.

Ruled by the LRM judges (Inferred).

Code: `src/lower/Subroutines.cpp` (`build_call_args`, `emit_call_copyouts`). Tests: `tests/task_test.cpp` ("copy-out: ...").

## 270. How unpack sizes its operands (11.4.14, 11.4.14.3, 11.4.14.4, 6.24.3)

```
{<<byte{len, payload with [0 +: len], crc}} = q;  // C1 22 11 02: len 2, payload 11 22, crc C1
{>>{n, b, a with [0 +: n]}} = 32'h01050607;       // n 1, b 05 06, a 07
{>>{b, n, a with [0 +: n]}} = 32'h05060107;       // b 05 06 01, n 7: an error, a has no bits
{>>{n, a with [0 +: n]}} <= 24'h021122;           // the new n, 2
{>>{n, a with [0 +: count()]}} = 24'h021122;      // count reads the old n
{>>{h, p}} = 32'h01020304;                        // byte h, shortint p[$]: an error
```

- **`<<` with a count from the stream itself.** The stream is the whole source, and bits left over
  are a run-time error. The count is read from reversed bits, so how many bits to reverse would have
  to be known before it, and several lengths can agree with the counts in them. This departs from
  11.4.14.3, which lets a source have "more bits than are needed" and takes them "from its left (most
  significant) end", and from the receiver in the example of 11.4.14.4, which works here only while
  the queue holds one packet. Where no range reads its number of elements from the stream, the size
  is known and the leftmost bits are taken, also if a range reads its position.
- **An operand with a range is not greedy**, before or after one without a range, since 11.4.14.4
  has the range "explicitly specify the extent".
- **What the greedy operand leaves.** It is to "accept all the available data (excluding subsequent
  fixed-size items)". Bits are set aside for the fixed-size operands after it, and for the ranges
  after it whose number of elements depends on neither it nor an operand between it and the range.
  Those are evaluated when the greedy operand is reached, a little before their array is. Nothing is
  set aside for any other range, and it is a run-time error if that one then needs bits. Not taken:
  the largest size with which every range gets what it asks for. That gives a result in more cases,
  but takes a search that evaluates the ranges once for each size, although 11.4.14.4 speaks of one
  evaluation "immediately before" the array is unpacked, and a range that agrees with several sizes
  gets an arbitrary one.
- **A range sees what the statement has unpacked before it**, also under `<=`, where the variable
  still has its old value: "the expression can refer to data that are unpacked by the same operator
  but before the array". That is what the range expression reads itself, under any name. The body of a
  function it calls, and a `ref` argument, read the variable, which has its old value: under `<=`
  10.4.2 schedules the update, so no other reading is possible. Under `=`, not taken: the function sees
  the new value, as if each operand were assigned when it is unpacked. The statement would then give
  another result with `=` than with `<=`, and an error would leave some operands assigned.
- **The statement is one action.** The operands are assigned, or their updates scheduled, once every
  range is evaluated and every size checked. An error leaves all of them as they were, except one that
  the range has changed, as `n++` does. What a range or a function in it writes to an operand is
  replaced in the end. The rest of a range reads what the range has written itself, also through an
  `output` argument or a built-in method such as `first`. It does not read what the body of a function
  has written, directly or through a `ref` argument: those are the variable, not the unpacked value.
- **When a size comes from the stream.** The number of elements depends on an operand if the range
  expression reads it. Where it cannot be told whether two names are one variable (two handles, a
  `ref` argument, two computed indices), they count as one for how many bits are set aside or
  reversed. The range still reads the variable it names.
- **A range that selects nothing is legal**: `[0 +: n]` and `[0 : n-1]` with `n` 0, and `[3:1]`, which
  7.10.1 has as an empty queue. A negative count, an unknown bound and an index below 0 of a queue or
  dynamic array are errors of the run, also with constant bounds, because the range is evaluated just
  before its array is streamed. Against it, zero is not one of the "positive values" 11.4.14.4 asks
  for, but its own ranges start at 0; `d[3:1]` is no legal slice; and 11.5.1 lets a tool reject a
  constant index when compiling. The rule is the same on both sides.
- **A source range past the end** gives default values for the elements that are not there. For a
  fixed-size array that is also a run-time error, since the values "shall" lie within its bounds.
  Against it, the text on packing mentions no error.
- **A range partly outside a fixed-size array takes all its bits.** Those of the elements that are
  not there are dropped, the others are written, and it is a run-time error. Against it, "only the
  range that lies within the array is unpacked" can mean that the range is cut first.
- **Bits left over that do not fill an element of the greedy operand are an error**, at compile time
  where the types give the sizes, and nothing is assigned. The operand is to "accept all the
  available data", and 6.24.3 has the same case as an error for a cast. Against it, the example
  `100'b11111` drops surplus bits, but all its targets have a fixed size. An assignment to one
  variable, `p = {>>{24'h010203}}`, is widened with zeros instead (11.4.14).
- **A dynamic array of elements that grow gets one element**, or none for an empty stream, and that
  element takes everything: `byte q[$][$]` gets one queue. Its size is "the smallest number of
  elements" that can hold the data. Against it, "any remaining dynamically sized items are left
  empty" can include the inner queue.
- **A stream assigned to a struct with a dynamic member** sizes the first one to hold the stream and
  adds zeros at the right end, even if they land in a later member. Against it, 11.4.14 speaks of a
  variable with a "number of elements".
- **An associative array as an operand** has its present entries written in index order, is never
  greedy, and gets no new entry. A string or queue in an entry can be the greedy item. `aa = {>>{v}}` is an error. Against it, 6.24.3 lists it among the
  dynamically sized arrays, but its keys cannot come from the bits.
- **A bounded queue** is filled as if it had no bound and then cut, with a warning. The dropped
  elements do not move to later operands (7.10.5).
- **The target does not widen the source**: `{>>{c, s}} = a + b` with 8-bit `a` and `b` is one bit
  short. 11.4.14.3 calls `23'b1` too few bits for 96. Against it, 10.7 sizes a right-hand side by
  its target.
- **A concatenation as an operand** is the same as its parts, each an integral variable or a select
  of one. Against it, 11.4.12 treats a concatenation as a value.
- **`@*` leaves out a variable that is only unpacked into**, and includes the names in a range or an
  index. Against it, the operands of a stream are expressions in the grammar, not lvalues.

Ruled by the LRM judges (Inferred, and Open for the ranges that are not legal), except the bounded
queue as the only target (Text). Decided by the maintainer, where the clause is open: what the greedy
operand leaves, and what a function sees under `=`. Code: `src/lower/StreamUnpack.cpp`,
`src/lower/StreamReads.cpp`. Tests: `tests/lrm/set_membership_and_streaming`,
`tests/streaming_test.cpp`.

## 274. `foreach` constraints over arrays that are not random (18.5.7.1, 18.5.12)

- A guard around a `foreach` is evaluated whether or not the loop has elements, so an error in it
  fails `randomize()` also over an empty array (18.5.12, Inferred).
- An array that cannot be reached, through a null handle or an invalid index on the way to it, is
  an evaluation error and not an empty array, whatever its kind and whether or not the body reads
  it. A state guard that is false removes the `foreach`; a random guard does not (18.5.12,
  18.5.7.1, 8.4, Inferred).
- A constraint `foreach` with no loop variable, as `foreach (aa[])`, iterates no dimension, and
  its body holds once, also when the array is empty (18.5.7.1, Inferred). The procedural
  `foreach` of that form still runs its body zero times (note 47).

Ruled by the LRM judges. Code: `src/lower/Constraints.cpp`. Tests: `tests/lrm/constraint_blocks`.

## 271. `constraint_mode()` through a base handle, rand members, static blocks (18.5.2, 18.5.8, 18.5.10, 18.9, 8.23, 8.25)

- A same-named derived block replaces the base block, so `b.c.constraint_mode(0)` through a base
  handle acts on the block the object has under that name. The base block is not in the object
  (18.5.2 "shall replace"; "like virtual methods"). Against it, 8.14 gives "the original members"
  through a base handle. Inferred.
- The unnamed form `obj.constraint_mode(0)` acts on the constraints of `obj` only, not those of
  its `rand` member objects, which are objects of their own (18.9 "within the specified object";
  18.8 says the same of a handle variable). Against it, 18.5.8 calls member objects "contained
  within" the object. Inferred.
- A static constraint block has one mode for each specialization of its class, since the class
  is the scope of its mode (18.5.10 "that particular class"; 8.25). Against it, 18.5.10 says "all
  instances". Inferred.
- `A::s.constraint_mode(0)` on a static block that is not pure is legal and sets its one mode, with no object
  (8.23 class scope "to all static elements", "constraints"; 8.9, 8.10; A.8.2, A.8.4). Against it,
  18.9 gives only `object[.constraint_identifier]`. Inferred. A pure static block has no block to act on, so
  `A::s` is an error wherever it stands, outside a class too (18.5.10). On a non-static block, `A::n.constraint_mode(0)` in a
  non-static method of the class hierarchy is legal and acts on `this` when the object has that block; outside the
  class it is an error, as no object is given.
- A static block named through a handle is the block that the handle's object has under that name,
  as for a non-static block (18.5.2): `a.s.constraint_mode(0)` with `A a = d;` turns off `D::s`.
  The mode is one for the class, so the call affects every object that uses the selected block
  (18.5.10). Against it, 18.5.10 "that particular class" can be read as the class of the handle.
- `super.s.constraint_mode(0)` names the base block `A::s`, for every object that has it (an error if `A::s` is pure), and not
  the object's own block (8.15, 18.5.10). Non-static `super.c` and `A::c` name that class's block, legal only if
  the object has it; a plain `c` is the object's block (8.15, 8.23, 18.5.2). Inferred; the LRM judges' first
  reports differed. Pure (static or not), or replaced between the method's class and the named class: E0420. Replaced only
  below the method's class: a FATAL run-time stop, no mode change. Against the stop: no clause states it, and
  a B method that works on every B object fails once someone derives C and replaces `c`.
- A static block named through a null handle is an error, for the set and the query form, as a
  null handle is in any other use (8.4). The run ends with "dereference of a null class handle".
  Against it, 18.9 does not state the error.

Ruled by the LRM judges, two independent rulings agreeing. Maintainer question open: whether the
scoped form `A::s.constraint_mode(0)` is accepted (accepted here), since 18.9's syntax line does
not name it. Code: `src/lower/Random.cpp`. Tests: `tests/lrm/constraint_mode`.

## 272. Sizes of rand dynamic arrays and queues in constraints (18.4, 18.5.7.1, 18.5.11, 18.5.12, 18.3)

- The sizes are chosen by the constraints that do not depend on the elements of an array without a
  size. A constraint depends on the elements when it iterates the array or names one of them, and an
  `if` or `->` over a braced set is one constraint for each member (18.5.6). Inferred.
- Only the sizes are kept. The other variables of that solve are chosen again with the elements,
  under all constraints (18.3; 18.5.7.1 makes only the size state). Inferred.
- A chosen size that leaves no solution fails `randomize()`, without another size being tried, and
  the arrays keep their sizes and elements (18.5.7.1, 18.6.3). Inferred.
- A size has the probability of its share of the solutions of the solve that chooses it; the number
  of element values does not count. Inferred.
- A constraint over elements, as `a[0] == 5`, waits for the size and does not influence it: inside
  it the size of that array is state, and an index past the end is an evaluation error. Inferred.
- A size is constrained where a constraint in force uses it with `size()` as a random variable.
  With the state of the call, and all random variables and sizes unknown, a use counts when it is
  reached from the root of the constraint through nodes that are undecided: a decided node, such as
  a guard or a term of `&&` that is false, a term of `||` that is true, the arm of a `?:` that state
  does not take or a constraint that is true, uses nothing below it (18.5.12; Inferred). So do a
  block that is off and the array's own `foreach` (18.4, 18.5.7.1, 18.9). With `g` 0,
  `g && a.size() > 3`, `!g || a.size() > 3` and `(g && a.size() > 3) || n == 4` use no size. With
  `m` random, `m -> a.size() == 3` uses it, also where `m` can be 0.
- The elements a constraint reads are those a solve evaluates, also in a part that is true
  whatever they are: in `(x == 1) -> ((a[0] == 5) -> g)` with `g` 1, an index past the end of `a`
  is still an error of the constraint (18.5.12, Figure 18-3), so `a` is sized first. Inferred.
- Members of one `if`, `->` or braced set that name elements of the same arrays are taken as one
  constraint: an element that one of them reads makes the size state in all of them.
- A size waits for an array where a constraint in force reads elements of that array and uses the
  size. A block that is off or a false guard makes nothing wait. A guard inside a `foreach` body
  does not lift the wait of what the body uses, since its iterations are not known while the array
  has no size. Inferred.
- A size that shares a constraint with one that waits is chosen with it, so that the discarded value
  of the one does not decide the other, unless another size waits for it (18.5.7.1). Inferred.
- Resizing keeps the elements in front; new ones start at the default (18.4, 7.5.1, 7.10).
- With the array's `rand_mode` off, or left out of `randomize(x)`, size and elements are state
  (18.8, 18.11; Inferred for `rand_mode`).
- The solver chooses only sizes the array can have: 0 to 2^31-1, or to the bound of a queue
  (7.10.1). Inferred.
- A constraint over the elements of one array that uses the size of another leaves that size random
  until the first array's size is fixed, then chooses it with that constraint. Inferred. Clotho does
  not support sizes that wait for each other (E0419), also where each has constraints of its own.
  Where only the values of a call make them wait, that call fails with an error.
- An array listed in `randomize(x)` is random for the call, size included, also when it is not
  declared `rand` (18.11; Inferred). Clotho refuses such an argument (E0223).
- The query functions `$size`, `$high`, `$right` and `$bits` are state: they constrain no size and
  make none random (18.4 constrains a size "using the size method"; 18.5.11 makes function results
  state). They read the size the call has chosen, so a constraint with one waits for that size.
  Against it, 7.5.2 and 20.7 call `$size` equivalent to `size()`. Inferred; the judges did not agree.
  Clotho refuses a query of part of such an array, or of
  a value that holds one, such as `$size(q[1:$])` (E0412).
- The number of elements of a `rand` dynamic array or queue of another object is not state to a
  call, which may choose it (18.5.8), through a handle that is not `rand` too. Clotho refuses it
  (E0409). Of an array of class handles it is state: Clotho chooses no such count (E0412).

The LRM sets no limit on a size; Clotho stops the run with an error on one above 2^24.

Ruled by the LRM judges. Code: `src/lower/Constraints.cpp`, `src/runtime/Constraints.cpp`. Tests:
`tests/lrm/constraint_sizes`.

## 273. Name lookup and hooks in calls with inline constraints (8.11, 8.18, 18.5.7.1, 18.6, 18.7, 18.11)

- A plain name that is a member of the object's class is that member, whatever its kind: a
  constraint block or a type makes `n == lim` illegal, and a method is called. The caller's
  variable is `local::lim`, or listed out by an identifier list (18.7, 18.7.1, 23.9). Against it,
  18.7 speaks of the "scope for resolution of variable names".
- A loop variable of a `foreach` in the block hides a property of the object of the same name
  (18.5.7.1 gives it the whole construct). Against it, 18.7 says the lookup "begins with" the
  object's class. A variable declared around the call, as the iterator of an enclosing array
  method or a pattern variable, is of the scope containing the call: the object's names come
  before it, and `local::` finds it (7.12, 18.7, 18.7.1).
- A dotted name is the object's only if all of it resolves there; else all of it is looked up in
  the caller (18.7, 23.7). Against it, 23.8 b) stops at the first match.
- `this` and `super` are the randomized object, also where the call is in a module or a static
  method, and in a restricted block whether or not the name after them is listed (8.11, 18.7,
  18.7.1). Against it, footnote 46 wants a surrounding class.
- A listed name that the object lacks is an error where it is used, and harmless where it is not
  (18.7, 18.11). Against it, 18.7 lets only variables of the list "resolve into" the class, which
  can be read as a first lookup with the usual second one.
- A `local` or `protected` member that the code around the call may not access is skipped, and the
  name is the caller's (8.18, 18.7, note 155). Against it, the member is declared in the class, so
  the name can be said to resolve there, with access checked afterward.
- The block reads the caller's variables, and follows its handles, after `pre_randomize()` has run
  (18.6.2, 18.7, 18.5.8 c). Against it, arguments of a call are evaluated before it.
- `local::` may qualify the array of a `foreach`, as it may other names (18.7.1, 18.5.7.1).
  Against it, Annex A does not let `ps_or_hierarchical_array_identifier` begin with it.
- `obj.randomize(null) with` calls both hooks around the check, and no hook of a member object,
  which takes no part (18.6.2, 18.6.3, 18.11.1). Against it, a checker computes no new values.
- A name is a random variable of the call only where the code shows that it is one of the object
  randomized: a name found in the object, or the receiver of the call followed by such a name, as
  `local::obj.x` or, in a method of the object, `local::x`. Every other name of the caller's is a
  state variable, also where it happens to refer to a variable of the object when the call runs,
  as another handle to it or a `ref` formal can; such a constraint may be false of the values the
  call leaves (13.5.2, 18.3, 18.7.1). Against it, 18.3 makes being random a property of the
  variable, not of its name.
- The receiver of the call followed by a name is the object's variable where their indexes are
  equal constants, or the same variables under the same operators: `this.k` and `k` are one
  variable, so `local::a[k]` is the receiver `a[this.k]`. Indexes written otherwise name a
  state variable, also where they select the same element. Where a name begins as the
  receiver does and has an index that cannot be compared, the block is refused (18.7.1).
- `super.randomize() with` is legal (A.8.2). Against it, 18.7 also writes the call as
  `class_variable_identifier . randomize`, and `super` is no object.
- `super.randomize()` randomizes the whole object, with the derived class's variables and
  constraints (18.6.1, 18.5.8, 18.6.3). Against it, `super.f()` runs the base class's version of
  an ordinary method (8.15).
- In its block a name starts in the base class and then in the scope of the call, so
  `this.y` is an error where only the derived class has `y`, and a `y` found from the calling
  method is random all the same (18.7, 18.5.8). Against it, the object's class is the derived
  one.
- `super.randomize(y)` is an error where the base class has no `y` (18.11). Against it, the
  object has one.
- `super.randomize()` runs the hooks of the object's class (18.6.2). Against it, 18.6.2 calls the
  hooks virtual only in appearance, because `randomize()` is.

Ruled by the LRM judges (Inferred).

Code: `patches/slang-z-with-randomize-lookup.patch`, `src/lower/Constraints.cpp`. Tests:
`tests/lrm/inline_constraints`.
