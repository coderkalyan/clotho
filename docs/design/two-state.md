# Native 2-state (`bit`) lowering

**Status: landed.** A 2-state value (`bit`, sized ints) is a native single `iW`
LLVM value — storage, operators, conversions, the call ABI — with no x/z
plane at all. This is normative for tier-3 2-state handling; the sections
below are the as-built design (originally written as a proposal, now accurate
to the shipped code).

**Not yet:** `**` on a 2-state operand still routes through the 4-state
`rt_pow` runtime call instead of a native exponentiation-by-squaring loop;
comparisons/reductions/logicals emit a 4-state 1-bit result that instcombine
folds to native rather than lowering natively. Both are perf follow-ups, not
correctness gaps.

## Representation

A 2-state value is a single `iW` value; a 4-state one is `i(2W)` (must|may)
plus an optional `iW` z. The plane itself records nothing about which
encoding it holds — that comes from the value's `ValueType.four_state`,
derived per-instruction from its operands and read off the IR type at the call
site (never stored on the plane, so there is no second piece of state to keep
in agreement). `lower_inst` dispatches each operator to the 4-state lowering
or the native 2-state one by its operands' domain.

slang unifies the domain of context-determined operands (inserting a
`ConversionExpression` to 4-state if either operand of `a + b` is 4-state), so
a binary op's two operands always share a domain by the time Clotho lowers it;
`ir::verify` asserts this (`operand-domain`). Self-determined operands (shift
amount) only contribute value bits.

## Storage

`slot_type(width, four_state=false, has_z=false)` is `int_ty(width)` — half
the old packed `int_ty(2*width)`. Load/store/default-init/array-init/NBA-shadow
for a 2-state slot read and write the raw `iW` directly; the zero default
already special-cased to 2-state, now just narrower.

## Conversions

An IR integer type is a width and a domain, no sign; a conversion is one of
five instructions carrying the target type, and the frontend decides fill
direction (LRM 11.8.3 source signedness for assignment/cast, 11.8.2 propagated
type for an operand) — never the value's own.

- **`ToTwo`** (4-state → 2-state, LRM 6.3.1 x/z→0): one `trunc` to the must
  plane — must is already 0 for both x and z.
- **`ToFour`** (2-state → 4-state): must = may = value, z = 0 — the value
  duplicated into both planes.
- **`ZExt`/`SExt`/`Trunc`**: plain native width-change ops for 2-state; the
  same op repeated per plane for 4-state.

## Operators (2-state, both operands)

All native, no X branch, no LUT: `add`/`sub`/`mul`, bitwise, shifts (masked as
the 4-state path masks shift-by->=width poison), `icmp` (comparisons and
reductions never produce X for 2-state), case-equality identical to `==`/`!=`
(no x/z to match). Div/mod: LRM 11.4.3 divide-by-zero → X, which collapses to
0 in 2-state — a guarded native `udiv`/`sdiv` with the zero-divisor and
`INT_MIN/-1` cases guarded off, same shape as the 4-state path minus plane
bookkeeping. Mux and logicals reduce the condition to `i1` and use native
`select`/`and`/`or`/`xor`.

## Edge sensitivity

`service_wait_queue` compares old vs new `mm`; for 2-state `mm` is `iW`, so
posedge/negedge/any-edge are native `~old&new` / `old&~new` / `old!=new` — no
X in the plane means no spurious ambiguous edges, strictly simpler than
4-state.

## Sized aliases

`byte`/`shortint`/`int`/`longint` are 2-state, `integer`/`time` are 4-state;
slang canonicalizes this and `lower_type` already picks the right
`bit_type`/`logic_type` + signedness. No IR change needed here.
