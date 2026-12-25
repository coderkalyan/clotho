# TODO — missing mechanisms

This file lists the mechanisms and feature sets Clotho lacks. It does not list
small gaps: a self-contained gap that one change closes is a GitHub issue. What
the LRM describes and neither place lists is meant to work. Every missing
construct is refused loudly by the compiler rather than accepted silently
(`docs/PRINCIPLES.md`); entries marked (performance) are not refusals.

The file only shrinks. Nothing is added for a gap an issue can hold, and when a
mechanism is built its entry is deleted.

Rules; `tests/todo_test.cpp` enforces those on shape:

- A top-level entry names one missing mechanism: the piece of the compiler or
  runtime that, once built, makes every shape under it work. `[ ]` is a
  mechanism stated whole; `[~]` lists the refused shapes it blocks as `[ ]`
  children, each named by the LRM construct and clause.
- The entry is the unit of work. Children are its scope, not tasks: a change
  closes the whole entry and deletes it. Closing some children, or replacing an
  entry with a narrower one, needs the maintainer's approval, and a split then
  follows mechanism lines, never easy shape against hard shape.
- An entry or child is at most three lines. Why a change was made belongs in its
  commit message.
- No source line numbers, internal phase labels, measurements, oracle results
  or history. Those go stale; the code and the commit log keep them.
- Merge entries that turn out to need the same mechanism. Never add one for a
  single shape.

Good:

    - [~] **Net merging below a whole net** (23.3.3) — two nets cannot be made
      one over part of their bits.
      - [ ] **Port that is a select** — needs sub-signal aliasing.

Bad (a shape as its own entry, a narrowed claim, and history):

    - [ ] **`inout` port that is a part-select of a wider net** — landed for
      whole nets; a select is refused for now, which used to ...

Milestones, in order; lower ones unblock higher ones. Each entry names the
milestones its shapes fall in:

- **M1 — Verilog-2005 RTL.** Typical synthesizable Verilog-2005 runs end to end.
- **M2 — Icarus Verilog parity.** Everything Icarus Verilog handles: full
  Verilog-2005 plus its SystemVerilog subset and tooling.
- **M3 — Common SystemVerilog.** What open-source tools accept: user types,
  packages, interfaces, dynamic data, basic classes, immediate assertions.
- **M4 — Industrial SystemVerilog and UVM.** A real UVM testbench runs: full
  OOP, randomization, concurrent assertions, coverage, DPI.
- **M5 — Full LRM.** Everything else: VPI, specify and timing, nettypes,
  configurations, checkers, the complete system task library.

## Mechanisms inside supported features

### Values and storage

- [~] **By-value aggregate and container values** (7.2, 7.4, 7.4.5, 11.4.11; M1, M2, M3, M5) —
  an unpacked struct, array, slice or container value that is not a variable has no by-value
  ABI and no temp to live in.
  - [ ] **`?:` over a queue, dynamic array or associative array, or a fixed array of them**
    (11.4.11) — an ambiguous condition needs both arms staged in container temps.
  - [ ] **`?:` over aggregates of a type distinct from the target's** (11.4.11, 6.22.2) — arms
    equivalent to, but interned differently from, the assignment target need a converting copy.
  - [ ] **By-value read of a whole unpacked struct or array** (7.2, 7.4) — as an operand outside
    copy, equality, argument and `%p` positions.
  - [ ] **By-value read of a slice** (7.4.5) — a constant or indexed slice as a concatenation
    operand or as the receiver of an array method (`a[i +: 2].sum()`) is refused.
  - [ ] **Struct-element array slice** (7.4.5) — refused as an assignment source, as a
    subroutine actual and as an `input` port connection.
  - [ ] **Slice copy between aggregate frame locals** (7.4.5) — `o = x[0:1];` and
    `return x[0:1];` are refused.
  - [ ] **Dynamic-array slice with aggregate elements** (7.4.5) — a struct or heap-handle element
    is refused.
  - [ ] **Array slice as a `ref` actual** (13.5.2) — no slice has an anchored place a pointer can
    name, so it is refused.
  - [ ] **Whole-array or slice assignment from a concatenation or streaming result** (10.10,
    11.4.14) — an unpacked-array source that is not a variable, pattern or call is refused.
  - [ ] **Streaming concatenation as an unpacked-aggregate actual** (11.4.14.3) — an lvalue on an
    `output` / `inout` formal and an rvalue on an `input` formal are refused.
  - [ ] **Whole aggregate element of an associative array in a by-value context** (7.8) — as a
    subroutine argument or a raw rvalue; refused in the backend.
  - [ ] **Associative-array literal with an aggregate value element** (7.9.11) — refused; it
    needs a per-leaf store per entry.
  - [ ] **Queue or associative-array parameter with aggregate elements** (6.20, 11.5.1) — cannot
    be seeded for a runtime read.
  - [ ] **Dynamic-array rvalue materialization** — a dynamic-array value that is not a variable
    (a call result or slice) has no temp-handle path, as a container element value or as the
    source of a queue assignment; queues have one.
  - [ ] **Non-variable index of a container key type** (7.8.5) — with a dynamic-array or
    associative-array key type, a literal, slice or call result as the index is refused.
  - [ ] **Dynamic array or queue assigned to a fixed-size array** (7.6) — `f = d;` is refused;
    the sizes have to be compared at run time.
  - [ ] **Dynamic array or queue bound to a fixed-size formal, and a fixed-size array bound to
    an output or inout container formal** (13.5, 7.6) — refused; same run-time size compare.
  - [ ] **Queue from an unpacked-array cast or a replication** (7.10) — refused.
  - [ ] **Dynamic or unpacked array spliced into a queue concatenation** (10.10) — `q = {q, d}`
    is refused.
  - [ ] **Queue or dynamic-array member from a pattern or concatenation** (7.5, 7.10) — refused.
  - [ ] **Assignment-pattern lvalue over a container, handle or non-variable source** (10.9) — a
    queue, dynamic-array or associative-array right-hand side, a `string` / handle member, or a
    call or concatenation source, is refused.
  - [ ] **Blocking intra-assignment onto a string, a whole unpacked array or an
    assignment-pattern lvalue** (9.4.5) — `s = #5 t`, `mem = #5 other`; the store path evaluates
    the LHS before the RHS.
  - [ ] **`inside` set member that is a container with non-singular elements** (11.4.13) — a
    queue, dynamic array or associative array of aggregates is refused.
  - [ ] **Pattern matching over an unpacked aggregate subject** (12.6) — `case ... matches` or
    a structure pattern over an unpacked struct or array.
  - [ ] **Assignment pattern as a queue or dynamic-array actual or return value** (10.9) —
    `return '{1, 2, 3};` from a queue function and `'{0}` on an `int n[]` formal are refused.
  - [ ] **Dynamic array `new[n](q)` initialized from a queue** (7.5.1) — refused.
- [~] **Port copies of strings, containers and aggregates** (23.3.3; M3) — a port copy is a
  continuous assignment, and there is none over handle or aggregate storage.
  - [ ] **`string` ports** — a string port, including a string reached through a struct member
    or a container element, is refused.
  - [ ] **Queue, dynamic-array or associative-array port** (23.3.3) — a container port
    connection is refused; it needs a handle-aware continuous copy.
  - [ ] **`inout` / `ref` aggregate ports** — needs change detection over aggregate storage.
  - [ ] **Aggregate port driven by a `'{...}` pattern or call** — refused.
- [~] **Unpacked union storage** (7.3, 7.3.2; M1, M3, M5) — members overlay one flat bit plane,
  so only integral members fit.
  - [ ] **Unpacked union with a non-integral member** (7.3) — a `real`, `string`, unpacked
    aggregate or handle member is refused.
  - [ ] **Non-integral member of an unpacked tagged union** (7.3.2) — a `real`, `string`,
    unpacked aggregate or class payload is refused, and so is a pattern over one (12.6).
  - [ ] **Table 7-1 default of an unpacked union** (7.3, Table 7-1) — the first member's default
    is not produced, so an ambiguous `?:` over an aggregate holding an unpacked union is refused.
  - [ ] **Unpacked tagged union in `force` / `release`, DPI and container elements** (7.3.2) —
    each position is refused for the unpacked form.
- [~] **Bit-level stream buffer** (11.4.14, 6.24.3; M3) — streaming handles only what packs at
  a width and granule known at compile time.
  - [ ] **`with` clause on a stream operand** — refused.
  - [ ] **Width not a multiple of the destination granule** — e.g. `bit [5:0] q[$]` into a
    string, or a 12-bit value into a byte queue, is refused.
  - [ ] **Block reversal of a dynamically sized stream** (11.4.14.2) — `{<<S{...}}` into a
    string, queue or dynamic array is refused; block placement needs the total width.
  - [ ] **Unpack from a dynamically sized source** (11.4.14.3) — `{>>{q}} = s` is refused.
  - [ ] **Associative-array operand or member** (11.4.14.1) — streamed in index-sorted order;
    refused.
  - [ ] **Non-integral leaf or element in a streamed aggregate or container** (11.4.14.1,
    20.6.2) — a string leaf, a class handle (also under `$bits`) and a container of aggregates
    or containers are refused, packing and unpacking.
  - [ ] **Unpack into a nested `{<<S{...}}` or with a slice size that does not divide the
    target** (11.4.14.3) — refused.
  - [ ] **Bit-stream casting** (6.24.3) — `{<<{...}}` / `{>>{...}}` as cast operands, and a cast
    from a queue or dynamic array to a packed type.

### Assignment, events and processes

- [~] **Deferred record with an owned payload or a target that is not a signal** (10.4.2,
  9.4.5; M1, M2, M3) — a nonblocking record holds flat bits for a signal; it owns no handle,
  has no heap-side payload, and cannot name a frame or an object.
  - [ ] **String or whole-container target of a timed form** (`s <= #5 t`, `q <= #2 r`) — the
    record has no owned-handle tail; needs an owned copy freed on every drop path.
  - [ ] **String or container operand of a streaming target in a nonblocking form** — refused.
  - [ ] **Nonblocking assignment to a string character** (10.4.2) — `s[i] <= c` is refused; it
    needs a masked character record rather than a whole-string one.
  - [ ] **Whole queue or dynamic array from a literal, a fixed array or another container
    kind** (10.4.2) — `q <= '{1, 2}`, `q <= d`, `q <= f`, and `d <=` anything but a dynamic
    array or `new[n]`.
  - [ ] **Associative-array literal** (7.9.11) — `a <= '{k: v}` is refused; a keyed literal has
    no upfront size to stage into a temp handle.
  - [ ] **Aggregate target with a container member** (10.4.2) — a plain form onto one with a
    queue or dynamic-array member, and the timed form onto one with any container member.
  - [ ] **Conditional RHS over a whole aggregate in a timed form** (9.4.5) — refused.
  - [ ] **Indexed array-slice target in a timed form** (`a[i +: n] <= #5 x`) — refused.
  - [ ] **Runtime-offset select of a very wide vector as a timed target** — needs a heap-side
    record payload; also refused for a plain NBA to a vector that takes a timed one.
  - [ ] **Class property target** — `c.x <= v` and an unqualified `x <= v` inside a method, of
    any type including `string`, are refused; staging is keyed by signal and an object body
    has none.
  - [ ] **Static subroutine's formal as the target** (6.21) — refused: formals live in the
    per-call frame, not static storage. Automatic variables are illegal NBA targets.
  - [ ] **Single-record whole-array copy (performance)** — each element of an unpacked-array
    NBA is deferred separately instead of as one memcpy record.
- [~] **Event control that knows which term woke it and waits on storage that is not a static
  signal** (9.4.2; M2, M3) — a wait node records no per-term fired marker, and a wait names a
  signal.
  - [ ] **Per-event `iff` in a multi-event list** (9.4.2.3) — `@(posedge a iff x or b)` needs
    identification of the waking source.
  - [ ] **`iff` on a nonblocking intra-assignment event** (9.4.2.3) — only enabled occurrences
    may count down, so a `repeat` count cannot reuse the body guard.
  - [ ] **Method call, class-property, virtual-interface-member or string term in a list with
    a signal or a named event** — `@(c.get() or posedge clk)` needs a per-registration marker.
  - [ ] **Such a term as the control of `<= @(...)` or `->> @(...)`, or as a clocking event**
    (15.5.1, 9.4.5) — a record or a clock is not a process that can sample it.
  - [ ] **`->> repeat(n) @(x) e` with a runtime `n`** (15.5.1) — refused.
  - [ ] **`->> @(posedge c iff en) e`** (15.5.1, 9.4.2.3) — `iff` on the controlling event.
  - [ ] **`->> @(a or b) e`** (15.5.1) — needs one registration per edge and a shared one-shot
    claim.
  - [ ] **`@` on an event held in a subroutine argument or an automatic variable** (9.4.2,
    15.5.2) — a wait names a signal, and such an event has none.
  - [ ] **Event expression reading a subroutine's local or formal** (9.4.2) —
    `@(posedge ack[p])` inside a task, with `p` a formal, is refused.
  - [ ] **Event control on a `real` expression** — `@(x.r)` and other `real`-typed member,
    select or expression operands are refused; only integral operands lower.
- [~] **Abort of a call chain suspended in, or owned by, another frame** (9.6.2, 24.7; M1, M4)
  — a suspended callee cannot be unwound from outside, and a function has no abort exit.
  - [ ] **`disable` of a target that can suspend in a callee** (9.6.2) — a target parked in a
    time-consuming task call or an `expect` cannot be aborted. A block or task whose body calls
    a subroutine that forks is refused too: nothing records that the children belong to it.
  - [ ] **`$exit` in a subroutine no single program instance owns** (24.7) — the exiting
    program must come from the calling thread.
  - [ ] **`$exit` inside a function** (24.7) — a function has no abort exit for its caller to
    poll.
- [~] **Deferred immediate assertion reports** (16.4; M3) — a pending report is a queued
  message with no identity, no thread and no region of its own.
  - [ ] **Subroutine-call action block** — a user task or void function as the action is
    refused.
  - [ ] **`$display` / `$write` / `$fatal` action** — refused.
  - [ ] **`disable` of one deferred assertion** (16.4.4) — `disable a1;` naming an assertion's
    label is refused: a pending report carries no identity of its assertion to cancel by.
  - [ ] **Flush at a resume the process cannot see** (16.4.2) — a process holding a deferred
    assertion is refused `wait fork` and `wait_order`.
  - [ ] **Action block scheduled in the Reactive region** — the report matures through the
    deferred queue instead of scheduling the action block in Reactive.
- [ ] **Iteration from the reactive region set back through Observed** (24.3.1; M4) — a
  clocking block or concurrent assertion clocked by a program signal is refused.

### Nets, ports and hierarchy

- [~] **Net merging and aliasing below a whole net** (23.3.3, 28.8; M2, M3) — two nets become
  one only as whole nets of one width; the one-pass driver fold cannot merge parts or conduct.
  - [ ] **`inout` / `ref` port that is a select, or connection that is a select or
    concatenation** (23.2.2.1, 23.3.3) — needs sub-signal aliasing.
  - [ ] **`inout` / `ref` connection to a net of another width** — the bits they share connect
    and the rest of the wider side is unconnected.
  - [ ] **Two ports bound to one internal net, connected to different nets** (`module m(a, a)`)
    — the two connected nets become one net; needs merging the nets of one scope.
  - [ ] **Port expression that is not a select of one internal net** (23.2.2.1, 23.2.2.2) — a
    non-ANSI concatenation port `module m({a, b})` and an ANSI `.p(expr)` port are refused.
  - [ ] **Port coercion to inout of a port that is not a whole net of its own width**
    (23.3.3.1) — with `--allow-port-coercion`, a connection to a select, concatenation,
    expression or net of another width is refused.
  - [ ] **Interface net driven from both sides** (25) — a net continuously driven from inside
    and outside the interface is refused, as for `inout` ports.
  - [ ] **Modport expression over a select or concatenation** (25.5.4) — `.name(sig[hi:lo])`
    and concatenation forms are refused.
  - [ ] **Bidirectional pass switches** (28.8) — `tran`, `rtran`, `tranif0`, `tranif1`,
    `rtranif0`, `rtranif1`; conduction is a net merge.
- [~] **Driver on part of a net** (6.6, 10.3.3, 28.16; M2) — a driver stores a whole net; none
  is split into per-net or per-bit stores.
  - [ ] **Concatenation-operand driver of a multiply-driven net** (6.6) — needs a split into
    per-net stores.
  - [ ] **Continuous assignment delay on a select, concatenation or aggregate target**
    (10.3.3).
  - [ ] **Delayed gate with a bit-addressed output on a single-driver net** (28.16).
  - [ ] **Concatenation or part-select gate output terminal**.
- [~] **Unpacked-array and unpacked-struct nets** (6.6, 28.16; M2) — resolution folds packed
  planes only.
  - [ ] **Multiple-driver resolution** (6.6) — needs per-element slots and resolvers.
  - [ ] **Net delay** (28.16) — needs a leaf-wise inertial replay.
- [ ] **Rise, fall and turn-off delays** (10.3.3, 28.16, 28.6; M2) — `#(r, f)` and `#(r, f, t)`
  on a continuous assignment, on any gate or switch (including `cmos` / `rcmos` and tri-state
  turn-off) and on a net declaration with or without an assignment.
- [~] **Per-bit strength on net values** (6.6.4, 28.13, 28.14; M2) — a net value carries no
  strength, so nothing can weaken, store or print one.
  - [ ] **`trireg` nets** (6.6.4) — strength, charge storage, capacitance strengths and decay;
    also refused as the simulated net of an inout port collapse (23.3.3.7).
  - [ ] **Drive strength on `wand` / `wor` nets**.
  - [ ] **Strength through MOS switches** (28.13, 28.14) — switches drive strong and the
    r-variants do not reduce it; refused when the output net is resolved against a
    driver or weak pull and the strengths do not order as strong (LRM_NOTES note 38).
  - [ ] **`%v` strength format** (21.2.1.4) — in `$display`, `$sformat` and runtime formats.
- [~] **Force and procedural continuous assignment beyond a whole variable or net** (10.6.1,
  10.6.2; M2) — a force site is one unit found by a scan of procedural blocks, and only some
  store paths carry its gate.
  - [ ] **`release` of part of a wider net force** (10.6.2) — `force n = v; release n[0];`
    should free only bit 0; executing the release while that force is active is a fatal error.
  - [ ] **`force` of an input or inout port target** (10.6.2) — the port-copy driver does not
    honour the force.
  - [ ] **Intra-assignment timing on a write to a `force` target** (9.4.5, 10.6.2), also as a
    concatenation operand — suppression must be decided when the deferred update commits, but
    the deferred record carries no gate.
  - [ ] **`force` / `release` of a concatenation** (10.6.2) — a concatenation of variables, nets
    or constant net bit/part-selects as the target.
  - [ ] **`force` / `release` of an unpacked array or aggregate net, or of one element of an
    unpacked net array** (10.6.2) — refused.
  - [ ] **`force` or procedural `assign` inside a task or function** (10.6.1, 10.6.2) — a net
    force there, and a variable `force` or `assign` that no procedural block also holds, is
    refused: the scan reads procedural blocks only.
  - [ ] **Procedural `assign` / `deassign` of a concatenation of variables** (10.6.1) — refused.
  - [ ] **`force` or procedural `assign` of a `string`, `chandle` or class-handle variable**
    (10.6.1, 10.6.2) — refused.
- [~] **One signal map across top-level modules** (23.6; M2) — each top lowers with its own
  signal map.
  - [ ] **Cross-top hierarchical reference** — `top2.sig` from `top1`. Calls into another top
    work; `$unit` code or a method calling `top.f()` is refused, and so is a later top's
    function returning a class handle.
  - [ ] **Virtual-interface wait in a `$unit` class body bound by a later top** — a multi-top
    design binds such a body at the first top, so the wait stays never-bound.
  - [ ] **Wait on a member in every instance, instances under a later top** — a read in a
    called function through a formal, a local or a property of another object waits on the member in every
    instance of the interface lowered so far, which in a multi-top design leaves out those
    of later tops. Each wake of such a wait registers it again on every instance.
- [~] **Virtual-interface context beyond one instance's signals** (25.9; M4) — the context
  record a handle names carries its own signals only.
  - [ ] **Member or clocking block of an interface instantiated inside the interface a handle
    names** (`vif.i.d`) — the context record does not carry its children's.
  - [ ] **Virtual-interface expression as the clock of a clocking block, covergroup or
    assertion** (14.3, 19.4, 16.5, 25.9) — refused.
  - [ ] **Parameter or other member with no signal storage** — `vif.P`, or a clockvar the
    interface's instances do not provide.
  - [ ] **Modport expression port** (25.5.4) — reached through a modport-qualified handle.
  - [ ] **Subroutine call through a handle to an interface with no signals or no elaborated
    instance** — refused rather than lowered against an instance layout.

### Observability and foreign code

- [~] **Waveform dump of signals that are not packed vectors** (21.7; M2, M3) — a dump writes
  one VCD `$var` per packed signal; nothing walks leaves, and VCD has no variable-length value.
  - [ ] **String signal** (21.7.2) — needs a format with variable-length values such as FST.
  - [ ] **Multidimensional array**.
  - [ ] **Unpacked struct or unpacked array** — a dump over one is refused; needs one `$var`
    per leaf.
  - [ ] **Container or class-handle signal** — a dump over a queue, dynamic array,
    associative array or class handle is refused.
  - [ ] **Formals of other types** (21.7.2.1) — a static subroutine's unpacked, string,
    container and class-handle formals are not dumped.
  - [ ] **Scope of a class method's statics and formals** (21.7.2.1) — statics dump in the
    instance's scope and formals not at all; `scope_type` has no class.
  - [ ] **Tagged union** (21.7) — dumped as one flat anonymous `$var`, so the active member
    name is not recoverable.
- [~] **DPI argument marshalling beyond scalars and one-dimensional open arrays** (35.5.6; M4)
  — no runtime-sized marshal scratch, no recursive descriptor, no size contract for strings.
  - [ ] **Import `output` / `inout` string argument** — C writes back an unbounded `char*`
    with no size contract.
  - [ ] **Export `output` / `inout` string argument and string return** — the returned `char*`
    has no defined lifetime and the same unbounded copy-out.
  - [ ] **Export open-array arguments** — needs open-array formals in the general subroutine
    ABI.
  - [ ] **Open-array actual of a queue, or of a dynamic array of packed elements** — needs a
    runtime-sized marshal scratch.
  - [ ] **Multi-dimensional open arrays** — needs `svGetArrElemPtr2/3` and a recursive
    descriptor.
  - [ ] **Unpacked struct or fixed-size unpacked array argument** (35.5.6) — a non-open
    unpacked formal is refused.
  - [ ] **Open array of scalar `bit` / `logic`, `real`, `string` or `chandle` elements**
    (35.5.6.1) — refused.
- [~] **DPI tasks that suspend or are disabled** (35.8, 35.9; M4) — an imported-task call runs
  on the simulator's stack.
  - [ ] **Exported task that consumes time** — each in-flight imported-task call needs its
    own machine stack; a suspending exported task is a run-time fatal.
  - [ ] **Disable protocol** (35.9) — `svIsDisabledState`, `svAckDisabledState` and honouring
    the imported task's `int` return.

## Missing feature sets

### Structural Verilog

- [ ] **User-defined primitives** (M2) — combinational and sequential UDPs, including
  edge-sensitive tables with `*`, `r` and `f`.
- [~] **Specify blocks, timing checks and back-annotation** (M2, M5) — nothing of a `specify`
  block is modelled.
  - [ ] **Module path delays and the basic timing checks** — `(a => b) = 3;`, `$setup`,
    `$hold`, `$setuphold`, `$width`, `$period`.
  - [ ] **Specify path forms** — edge-sensitive, state-dependent, conditional and `ifnone`
    paths, and path polarity.
  - [ ] **Full timing-check set** — `$recovery`, `$removal`, `$recrem`, `$skew`, `$timeskew`,
    `$fullskew`, `$nochange`, and `$setuphold` with notifiers.
  - [ ] **SDF annotation** — `$sdf_annotate`.
  - [ ] **Pulse-style controls** — pulse filtering control in specify blocks.
- [ ] **User-defined nettypes** (M5) — `nettype` declarations, including one in a package,
  their resolution functions and a net delay on such a net.
- [ ] **Generic interconnect** (M5) — `interconnect` nets.

### Randomization

- [~] **Constraint solver and the random-variable model** (18; M4) — there is no solver, and a
  random variable is a whole integral property with one mode bit.
  - [ ] **Constraint blocks** — relational, `inside`, `->`, `if`/`else`, `foreach`,
    `solve … before`, `dist`, `soft` and `unique` constraints, array reduction methods,
    function calls, `disable soft` and constraint inheritance.
  - [ ] **Inline constraints** — `randomize() with { … }`, on an object and on
    `std::randomize`.
  - [ ] **`constraint_mode()`** — enabling and disabling constraint blocks.
  - [ ] **`rand` dynamic arrays, queues, associative arrays and unpacked structs** — not
    accepted as random variables.
  - [ ] **`rand real`** — a real-typed random variable.
  - [ ] **`randomize(x)` naming a non-`rand` property** — in-line random variable control over
    a state variable.
  - [ ] **`rand_mode()` on a subelement** — mode control below a whole property.
  - [ ] **`std::randomize` of a class handle** (18.12) — needs the handle's own virtual
    `randomize`.
  - [ ] **`randomize()` of a class in a property-type cycle** (18.6) — a call reached while
    that class is still being laid out is refused.

### Concurrent assertions

- [~] **Property layer with per-state obligations** (16.12; M4) — a monitor has one trigger,
  one end-of-trace disposition and one tracking mode.
  - [ ] **Property operator over an operand that raises its own obligation** — only
    `nexttime[n]` and `always [m:n]` operands lower.
  - [ ] **Abort operator below `not`, a property `and`, `always [m:n]` or a followed-by**
    (16.12.14) — `not accept_on(c) p` and `accept_on(c) p and q` are refused.
  - [ ] **`implies` with operands of equal strength** — includes the default weak form.
  - [ ] **`iff`** — always refused.
  - [ ] **Implication with an unbounded antecedent** — e.g. `b[=2] |=> c`; the trigger is
    nondeterministic, so attempts cannot be counted per state.
  - [ ] **Multi-cycle operand of an unbounded `always` or left operand of `until`** — needs a
    second subset construction over the determinised operand.
  - [ ] **Property mixing tracking disciplines** — e.g. `always (a |=> b)`.
  - [ ] **`case` property over a non-integral selector or label** (16.12.16) — refused.
- [~] **Sequence automaton beyond one clock and no data** (16.9, 16.10, 16.13; M4) — the
  automaton is a Glushkov lowering with one clock and no per-attempt valuation.
  - [ ] **Multiclock sequences and properties** (16.13) — needs a per-letter clock attribute
    and a rewritten automaton step; also blocks `@$global_clock` beside another clock.
  - [ ] **Local variables and sequence match items** (16.10) — needs a register automaton that
    carries a valuation per attempt.
  - [ ] **Recursive properties** (16.12.4) — needs a fixpoint over the property graph.
  - [ ] **Repetition with a zero lower bound** — it admits the empty sequence.
  - [ ] **`first_match` past the automaton state limit** (16.9.8) — its operand is
    determinised, so a large one is refused.
  - [ ] **`.triggered` on a same-clock sequence** — not lowered.
  - [ ] **`.matched`** (16.13.6) — needs multiclock sequences.
  - [ ] **Sequence event `@seq`** (9.4.2.4) — a process cannot wait on a sequence's end point;
    refused.
- [~] **Assertion clocks and sampled values beyond a plain packed variable on one edge** (16.5,
  16.9.3, 16.16; M4) — only a packed variable sampled on a `posedge` or `negedge` lowers.
  - [ ] **Assertion clock with an `iff`, an `edge` or no edge** (16.5, 16.16) —
    `@(posedge clk iff en)`, `@(edge clk)` and `@(clk)` are refused.
  - [ ] **`$inferred_clock`** (16.14.7) — and any inferred clock that is not the event control
    leading the enclosing procedure, when there is no default clocking.
  - [ ] **Non-packed sampled variable** (16.5, 16.6) — aggregate, container, string and event
    operands of an assertion expression are refused.
  - [ ] **Sampled value function with an explicit clocking argument** (16.12.14) — refused on
    `$past`, `$rose`, `$fell`, `$stable` and `$changed`; unclocked contexts need it.
  - [ ] **Sampled value function over an expression** — the operand must be a plain variable.
  - [ ] **Sampled value function outside an assertion expression** (16.9.3) — in procedural
    code; needs history rings keyed to the default clocking.
  - [ ] **User function call in an assertion expression** (16.9.1, 4.4.2) — its body is not
    traced to add the variables it reads to the sampled set.
  - [ ] **System function outside the 20.9 bit-vector family** — e.g. `$time`.
- [~] **Assertion action block as a thread of its own** (16.14.1, 16.17, 9.6; M4) — the action
  block runs on the monitor's thread inside the Reactive drain.
  - [ ] **User task call** — the task body is not traced for what it may suspend on.
  - [ ] **Deferred immediate assertion** (16.4) — it matures in Observed, which reactive code
    is already past.
  - [ ] **`forever` loop** — the region drain that resumed the body never regains control.
  - [ ] **`wait fork` / `disable fork`** (9.6.1, 9.6.3) — the block has no thread of its own.
  - [ ] **`expect`** — needs an action block that can suspend in Reactive.
- [~] **`expect` statement beyond one plain property per process** (16.17; M4) — refused
  forms.
  - [ ] **`expect` over an implication** — refused.
  - [ ] **`disable iff` on an `expect`** — refused.
  - [ ] **`expect` inside a task or function** — refused.
  - [ ] **A second `expect` attempt while one is running** — a run-time fatal.
- [~] **Assertion control state for every assertion kind** (20.12; M4) — control state exists
  per concurrent assertion found by a declaration walk.
  - [ ] **Non-constant arguments** — need a run-time dispatch over every assertion in scope.
  - [ ] **Control of immediate, deferred and `expect` assertions** — they lower inline with
    no per-assertion state to gate.
  - [ ] **`unique` / `priority` violation control** — not gated.
  - [ ] **Control task reached only through a virtual method call** — the declaration walk
    does not follow virtual dispatch.

### Clocking, coverage and checkers

- [~] **Clocking blocks beyond `#1step` sampling and `#0` drives of whole clockvars** (14; M4)
  — no per-clockvar history, no pending-drive ring, one edge of one signal as the event.
  - [ ] **Input skew other than `#1step`/`#0`, output skew other than `#0`** — needs a
    per-clockvar history keyed by time; an edge skew needs a second event per block.
  - [ ] **Net-typed clocking output** (14.16) — needs a `'z`-initialized
    `(strong1, strong0)` driver joined to the net's resolution.
  - [ ] **Cycle-delayed drive `cb.sig <= ##n expr`** (14.16.2) — needs pending drives in a
    ring indexed by cycle offset.
  - [ ] **Bit-select or slice drive target** — a synchronous drive of part of a clockvar.
  - [ ] **Clocking item bound to an expression** (14.5) — slices and concatenations.
  - [ ] **Clocking event other than one `posedge`/`negedge` signal** — any other edge kind,
    an `iff` qualifier or a multi-signal event.
  - [ ] **Clocking item of a `string`, unpacked aggregate or container type** (14.3) —
    refused.
  - [ ] **Assertion item declared inside a clocking block** (14.3, 16.16) — refused.
- [~] **Functional coverage beyond constant integral bins sampled by one event** (19; M4) — the
  bin set is built at compile time per covergroup type.
  - [ ] **`with function sample(args)`** — a covergroup sampled with caller-supplied values.
  - [ ] **Covergroup formals and non-constant bin bounds** (19.5.1) — the bin set becomes
    per-instance and must be built at construction.
  - [ ] **Covergroup declared in a class** (19.4) — its event needs a per-object subscription.
  - [ ] **Event list as the coverage event** — `covergroup cg @(a or b);`.
  - [ ] **Block events `@@(begin blk)` / `@@(end blk)`** — no block entry or exit hook exists.
  - [ ] **Cross coverage** — implicit coverpoints, automatic cross bins, `binsof` /
    `intersect` / `!` / `&&` / `||`, `with (expr) [matches N]`, `cross_retain_auto_bins`,
    `cross_num_print_missing`.
  - [ ] **Transition bins** — `trans_list`, `[* r]` / `[-> r]` / `[= r]`, `default sequence`
    and overlapping matches.
  - [ ] **Set-expression bins** (19.5.1.2, 19.6.1.4) — not implemented.
  - [ ] **Real coverpoints and `type_option.real_interval`** — need a second bin algebra over
    floats.
  - [ ] **`type_option.merge_instances`** (19.11.1) — union by bin name, with `max(at_least)`
    across instances; `option.get_inst_coverage` then decides what `get_inst_coverage()` returns.
- [ ] **Checkers** (M5) — `checker` / `endchecker` declarations, including one in a package,
  their assertions, free variables and instantiation.

### Tooling

- [ ] **Debugger breakpoints and stepping** (M2) — the DAP adapter refuses every stop-shaped
  request.
- [ ] **VPI** (M5) — object-model access (`vpi_handle`, `vpi_get`, `vpi_get_value`),
  value-change and start/end-of-simulation callbacks, `vpi_put_value`, and the assertion and
  coverage extensions.

## Performance

- [~] **Modular compilation (performance)** (M2) — the design is lowered and compiled as one
  flat module.
  - [ ] **Per-specialization lowering** — every elaborated instance is lowered separately
    into one flat module instead of once per specialization into a unit.
  - [ ] **Per-unit code generation** — the modules are built in one serial pass in one LLVM
    context before the compile pool starts; unit code depends on whole-design type and class
    numbers.
  - [ ] **Compilation caching across runs** — syntax trees, lowered units and objects are
    rebuilt each run; needs content-addressed caches.
  - [ ] **Process fusion across instances** — groups fuse only within one instance, and
    comb-fused groups never share a subscription across instances, so a comb chain through
    many instances runs one wake per instance.
  - [ ] **Port copies that stay processes** (23.3.3.7) — a program's or interface's port, a
    select or non-integral port, and a port net that resolves, pulls or delays still copy.
- [~] **Design-wide liveness and constant facts (performance)** (M2) — no per-port read
  summary and no fixpoint over constant drivers crosses an instance boundary.
  - [ ] **Unread output ports** — logic whose only reader is an output port no parent reads
    still runs; needs the per-port "read" summary.
  - [ ] **Constant nets** — a signal whose only drivers are constants is stored and loaded at
    run time, and logic computed only from such signals runs.
  - [ ] **Stores into unread signals in live processes** — a process that stays still
    computes and stores the values of the unread signals it writes.
  - [ ] **Eager combinational values** — `sink_eager` gates a comb process by its readers'
    guards; not a default arm, an edge-triggered reader or a reader in another unit, and the
    process still wakes.
- [~] **Collector beyond one mutator and a non-moving heap (performance)** (8.4; M4) — the
  heap never moves an object and collection assumes one mutator.
  - [ ] **Evacuating collection** — the heap is non-moving.
  - [ ] **Multi-mutator collection** — collection assumes one mutator.
