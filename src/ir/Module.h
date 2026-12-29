#pragma once

// Module: the container that owns a design's processes and the signals they
// reference. The process IR (Ir.h) models one process and refers to signals by
// opaque `Signal` handle; this is the enclosing object that resolves those
// handles to names / types and holds the lowered processes together.
//
// Ownership: a Module owns the InternPool shared by every process it holds, so
// each Process's `Ir.pool()` stays valid for the module's lifetime. The pool is
// heap-held and the Module non-movable, so a Module is the owning root,
// typically held behind a unique_ptr by the front-end.

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "InternPool.h"
#include "Ir.h"
#include "TypeModel.h"

namespace clotho::ir {

// One level of the scope a declared variable sits in below its instance, as the
// VCD scope_type of LRM 21.7.2.1 names it: a sequential block, a fork, a function
// or a task, or a generate block, which scope_type has no kind for. The outermost
// level of a package's or `$unit`'s variable, which has no instance, is the
// package or `$unit` itself.
struct DumpScope {
    enum class Kind : uint8_t { Begin, Fork, Function, Task, Generate, Package };

    Kind        kind = Kind::Begin;
    std::string name;

    bool operator==(const DumpScope&) const = default;
};

// A declared net / variable / port of the module. Its index in Module::signals
// IS the `Signal` handle the process IR carries.
struct SignalInfo {
    // Port direction, or Internal for a signal that is not a port.
    enum class Direction : uint8_t {
        Internal,
        Input,
        Output,
        Inout,
    };

    // Declared name.
    std::string name;
    // Location of the declaration's name token, for "go to declaration" and for
    // attributing a diagnostic to the signal. A bare SourceLoc, not a SourceSpan:
    // a large design has a signal per bit-ish, so 8 bytes here is a real cost and
    // an extent buys nothing a declaration lookup needs. SourceLoc{0} for a
    // compiler-synthesized signal (a driver slot, a synthesized event net).
    SourceLoc loc = SourceLoc{ 0 };
    // Interned type in the module's pool.
    Ref type = Ref::Invalid;
    // Direction relative to the module boundary.
    Direction dir = Direction::Internal;
    // A net (wire/tri/uwire), as opposed to a variable. An undriven 4-state net
    // defaults to z (LRM 6.6); an undriven variable defaults to x. Also the
    // seed condition for the may-z analysis (Analysis.h).
    bool is_net = false;
    // A named event (LRM 15.5), modeled as a synthetic 1-bit signal that owns
    // wait queues but carries no data value: `-> e` services its Any-edge queue
    // and stamps a per-event trigger time, `@(e)` / `always @(e)` subscribe, and
    // `e.triggered` compares the stamp to the current instant. `type` is a
    // 1-bit logic placeholder; the value planes are never read or written, so
    // value-oriented passes (VCD, edge classification) skip it.
    bool is_event = false;
    // A procedural variable of automatic lifetime that has signal storage, as one
    // of a block in a static process does. It is not dumped (LRM 21.7.5).
    bool automatic = false;
    // Force the canonical aggregate storage mirror (never may-z-narrowed) for an
    // unpacked array, even when a plain array would otherwise take flat storage.
    // Set on a compiler temp that materializes a by-value array actual so its
    // storage is layout-compatible with the callee's canonical aggregate formal.
    bool force_agg = false;
    // The pending flag of a clocking block's synchronous drive (LRM 14.16). A drive
    // lowers to plain stores, so a store of this flag is what says a body schedules one.
    bool clocking_pend = false;
    // Elaboration-constant contents, as the pool value whose canonical bytes are
    // this signal's whole image (element-major planes for an array). Set only on
    // a compiler-materialized constant table: a parameter with an aggregate value
    // that a runtime index reads (`localparam int P[0:3]; x = P[i]`, LRM 6.20).
    // Such a signal has no writer anywhere in the design; the backend bakes the
    // bytes into its state field's static initializer and skips the power-on
    // fill, so materializing a table costs no instructions at any point.
    Ref const_data = Ref::Invalid;
    // This event is design-wide change notifier number `shared_notify`
    // (ChangeNotify::shared), or ~0 for any other signal. Carried by the signal so
    // that it reaches the backend with it, whatever unit the signal lands in.
    uint32_t shared_notify = ~uint32_t{ 0 };
    // The block, function or task scopes the variable is declared in inside its
    // instance, package or `$unit`, outermost first. A whole-design dump nests
    // the variable in them (LRM 21.7.2.1 scope_type, 21.7.5). The names are what
    // the dump writes, so an unnamed block has one assigned. Empty for a variable
    // of the instance's own scope, and for a package's or `$unit`'s that the dump
    // neither writes nor warns of.
    std::vector<DumpScope> dump_scope;
    // What the declaration tells a dump beyond `type`.
    types::VcdDecl vcd;

    // Whether this is a variable the source declares for a lifetime a dump can
    // show: not an automatic one (LRM 21.7.5), and not one the compiler made,
    // such as a function's implicit return variable, which has no location.
    bool declared_static() const {
        return !automatic && loc != SourceLoc{ 0 };
    }

    // A `ref` may lead to this variable, and a lookup by address has to tell it from every
    // other: alias_copies gives it no other name's storage, and gives its own to none.
    bool keep_apart = false;

    bool operator==(const SignalInfo&) const = default;
};

// One elaborated instance in the design hierarchy. The frontend flattens every
// instance's signals into the module-wide table (Signal handles stay flat and
// globally unique); this tree records which scope each signal was declared in,
// so the backend can rebuild a per-module-definition state struct type and
// compose the types nested per instance. Signals of generate blocks belong to
// the enclosing instance's scope; storage the compiler adds is in no scope's
// `signals`, only in its instance's `locals`.
struct InstanceScope {
    // Design-unique scope handle, assigned by the frontend (Module::alloc_scope_id)
    // when the node is created. Process::scope refers to it, and the backend maps
    // it to the scope's addressing anchor — the authoritative process-to-instance
    // attribution the module-deduplication work keys on.
    uint32_t id = 0;
    // Instance name (the top module's name for a top scope).
    std::string name;
    // Hierarchical name segment for `%m` (LRM 5.6.1, 23.6), keeping `\name ` on escaped names;
    // empty when equal to `name`.
    std::string hier_name;
    const std::string& escaped_name() const {
        return hier_name.empty() ? name : hier_name;
    }
    // Module definition name. Instances of one definition with the same
    // parameterization declare identical signal type sequences, so the backend
    // keys state-type deduplication on this (verified against field types).
    std::string def_name;
    // Signals declared directly in this scope, in declaration order.
    std::vector<Signal> signals;
    // Child instances, in declaration order.
    std::vector<InstanceScope> children;

    static constexpr uint32_t no_unit = UINT32_MAX;
    // The Design unit this instance expands (flatten), or no_unit for a module
    // built without one, whose every scope is a unit of its own.
    uint32_t unit = no_unit;
    // What the unit's LLVM module and the symbols of its code are named, the
    // same for every instance of the unit: the definition name and a hash of
    // the unit's own content (flatten), so an edit to another unit renames
    // nothing here and no instance name or design-wide number appears in it.
    // Empty when `unit` is no_unit.
    std::string unit_key;
    // Every signal the instance defines, in its unit's signal order: `signals`
    // and the storage the compiler adds to the unit without declaring it in the
    // scope (driver slots, constant tables, assertion state). Empty when
    // `unit` is no_unit; the scope then defines exactly `signals`.
    std::vector<Signal> locals;
    // The flat signal each extern signal declaration of the unit is bound to in
    // this instance, in the unit's signal order: one entry per UnitSignal whose
    // import is not kLocal (a signal of another instance, of a package, or the
    // net a bound port aliases), so every instance of a unit has the same
    // entries and a unit's code can name its imports by position. A
    // declaration that only supplies a layout (Import::Kind::Representative)
    // names no storage of this instance's and holds `no_extern`. Empty when
    // `unit` is no_unit.
    static constexpr Signal no_extern = static_cast<Signal>(UINT32_MAX);
    std::vector<Signal>     externs;
    // The flat function each of the unit's own function declarations is in this
    // instance, in the unit's function order: the unit's code names its
    // functions by position (a function's ordinal), and the instances of one
    // unit hold the same ones. Empty when `unit` is no_unit.
    std::vector<FunctionId> fn_locals;
    // The flat function each extern function declaration of the unit is bound
    // to in this instance (a hierarchical call, a call through an interface
    // port, a package subroutine), in the unit's function order, so a unit's
    // code names its imported functions by position. Empty when `unit` is
    // no_unit.
    std::vector<FunctionId> fn_externs;
    // The flat `disable` target (Module::disable_targets) and the flat covergroup
    // type (Module::cover_types) each of the unit's own declarations is in this
    // instance, in the unit's order (imported ones left out), so a unit's code
    // names its own by position. Empty when `unit` is no_unit.
    std::vector<uint32_t> disable_locals;
    std::vector<uint32_t> cover_locals;
    // The assertion monitors (Module::monitors) the instance's unit declares, in
    // the unit's order: `monitor_count` of them from flat monitor `monitor_base`,
    // so a unit's code names a monitor of its own by position (an `expect`'s
    // waiter queue is a field of the instance's record). 0 when `unit` is
    // no_unit.
    uint32_t monitor_base  = 0;
    uint32_t monitor_count = 0;
    // Declared signals with no storage of their own, each a second name for the
    // signal `target` and equal to it at every instant: a copy alias
    // (alias_copies in Design.h) or a port whose parent supplies its storage. No
    // body names one, so only consumers of declared names (the VCD dump) read
    // this. `pos` is how many entries of `signals` the alias was declared after,
    // so a consumer can list both in declaration order.
    struct Alias {
        SignalInfo info;
        Signal     target{ 0 };
        uint32_t   pos = 0;
    };
    std::vector<Alias> aliases;
};

// How a process is scheduled. The fine-grained trigger condition lives in the
// process's wait list (Process::wait_events); this only separates one-shot
// startup processes from those that re-arm and rerun whenever they are woken.
enum class Activation : uint8_t {
    // Runs once, before any Initial/Always process starts, to apply static
    // variable declaration initializers (LRM 6.8). Its stores set state without
    // generating events, so no process observes an edge from initialization.
    PreInit,
    // Runs once per time step, before any process body of that step (LRM 4.4.2.1
    // Preponed). Only compiler-synthesized: it captures the sampled values a
    // concurrent assertion reads, because LRM 16.5 defines an assertion over the
    // values a variable held before the step's updates. The backend emits it as a
    // thunk called from sim_drain's post-tick block and once from emit_main, so
    // "before any body" holds at time zero too.
    //
    // Its stores set state without generating events, like PreInit: a shadow is
    // compiler-internal and nothing may wake on it. LRM 4.4.2.9 forbids value
    // changes once Postponed is reached, and sampling is equivalent to sampling
    // in the previous Postponed region -- this is that, done where clotho can
    // observe it, and it touches no design net.
    Preponed,
    // Runs at each settled point of a time step -- after the Active / Inactive /
    // NBA set has drained, before the Reactive region (LRM 4.4.2.5 Observed).
    // Only compiler-synthesized: the region exists "for evaluation of property
    // expressions when they are triggered", which is where a concurrent
    // assertion's monitor steps its automaton. Pass/fail code is NOT run here --
    // 4.4.2.5 requires it to be scheduled into the Reactive region of the same
    // time slot, which is what Inst::Tag::ReactivePend does.
    //
    // Emitted like Preponed and for the same reason: the backend runs it
    // explicitly (emit_run_once), so it is filtered out of the seed and
    // subscribe loops and its wait_events are never consulted. A body detects
    // its own clocking event from the values Preponed sampled, per LRM 16.5.
    //
    // Unlike Preponed, its stores are ordinary design writes that generate
    // events, so an Observed body can wake an Active process; the drain returns
    // to the active region when that happens (see emit_active_run).
    Observed,
    // Runs in the Re-NBA region (LRM 4.4.2.8), after the Reactive and Re-Inactive
    // queues of the time slot have settled and beside the update region that
    // commits the nonblocking assignments reactive code made. Only
    // compiler-synthesized, and today only for a clocking block's synchronous
    // drives: LRM 14.16 puts a zero-skew drive "in the Re-NBA region of the time
    // step corresponding to the clocking event", which is after every process that
    // could issue one -- an Active-region process woken by the clocking block
    // event, and a program's Reactive code alike.
    //
    // Emitted like Observed (emit_run_once), so it is filtered out of the seed and
    // subscribe loops and its wait_events are never consulted. Its stores are
    // ordinary design writes: the reactive drain re-settles the active set when one
    // wakes a process, which is what makes the driven value visible in the same
    // time slot. A body must be idempotent, because LRM 4.4.2.8's loop can re-enter
    // the region within one slot (LRM 14.16.2 names the resulting glitch).
    ReNba,
    // Runs once at time zero, then completes (an `initial` block).
    Initial,
    // An `initial` procedure of a `program` block (LRM 24.3): a one-shot process
    // like Initial, but seeded onto the reactive ring instead of the active one,
    // so its body runs in the Reactive region of the time slot rather than the
    // Active one. That is the whole difference -- a program initial is an
    // ordinary process with a coroutine frame, not a zero-time thunk, so it may
    // suspend on `@`, `wait` or a `#delay` and resume. The backend restores the
    // region on each resume (emit_suspend), because a waker pushes onto the
    // active ring without knowing the region its sleeper belongs to.
    Reactive,
    // Re-armed after each run and rerun whenever one of its wait events fires
    // (an `always` block or a continuous `assign`).
    Always,
    // Runs once at the end of simulation (a `final` block, LRM 9.2.3), on both
    // the natural-drain and `$finish` exit paths, after every other process has
    // settled. Zero-time: the body contains no timing controls, so it runs to
    // completion in a single resume.
    Final,
};

// The kind of signal change a wait event triggers on.
enum class Edge : uint8_t {
    // 0 -> 1 transition: @(posedge s).
    Positive,
    // 1 -> 0 transition: @(negedge s).
    Negative,
    // Any value change: level-sensitive sensitivity (@(s), @(a or b), @*) and,
    // for now, both-edge triggers.
    Any,
};

// One entry of a process's wait list: the process wakes when `signal` undergoes
// `edge`. A list of these is a process's full sensitivity.
struct WaitEvent {
    Signal signal = Signal{ 0 };
    Edge   edge   = Edge::Any;
    // Intra-body waits only: the SSA value of the event handle to park on, when the
    // wait names an event that has no signal of its own -- an array element, a class
    // property, a subroutine formal. kNoWaitHandle otherwise, including for a plain
    // `@(e)` on a declared event, which resolves through `signal`.
    //
    // A process's STATIC sensitivity can never carry one: it is subscribed from the
    // seed loop, a different function with no access to the body's values. A
    // sensitivity list that would need a handle is left in the body instead, where
    // it lowers as an ordinary intra-body wait (build_process).
    Index handle = kNoWaitHandle;
    // Intra-body waits only: the SSA value of a virtual interface handle, when the
    // wait names a member reached through one (`@(posedge vif.clk)`, LRM 25.9).
    // `signal` is then a REPRESENTATIVE of that member -- some instance's copy,
    // naming which member -- and this says which instance is actually waited on.
    // kNoWaitHandle otherwise. Mutually exclusive with `handle`.
    Index inst = kNoWaitHandle;

    bool operator==(const WaitEvent&) const = default;
};

// What thread runs a body. LRM 13.4.4 lets only a thread of an initial or always procedure
// call a function that schedules an event (ir/Schedules.h).
enum class CallerKind : uint8_t {
    Unset, // no process: lowering states one for each
    Allowed,
    StaticInit,
    Sampling,
    Observed,
    ClockDrive,
    Final,
    Continuous,
    EventControl,
    Postponed,
};

// One lowered process plus the metadata the IR body itself does not carry: how
// it is activated and the wait events that wake it.
struct Process {
    // Whether the process runs once at startup or re-arms on its wait events.
    Activation activation = Activation::Always;
    // Sensitivity list: the signal events that wake the process. Empty for an
    // `initial` block, and (for now) for processes whose sensitivity is implicit
    // or not yet inferred (continuous assigns, @*).
    //
    // For an Always it is the leading control of the forever loop the process is (LRM
    // 9.2.2, 9.4.2): `always @(list) body` is `forever begin @(list) body end`. The
    // backend has the seed subscribe it once while the body holds no park that arms the
    // process's wake word, and otherwise waits for it at the top of the loop
    // (TagInfo::arms_wake; S1 of docs/design/scheduler-rules.md). The two are the same
    // process to everything above the backend. For `build` and `run` the list of an
    // `always` procedure leaves out what only its own blocking assignments write
    // (prune_self_waits in Design.h, S31), which can never fire while it waits.
    std::vector<WaitEvent> wait_events;
    // True for a continuously-active process (continuous assign, module-port copy,
    // always_comb / always_latch): it must evaluate once at time zero so it settles
    // from the declaration-initialized values, then re-evaluate on its wait events
    // (LRM 9.2.2.2, 10.3). An edge- or explicit-list-sensitive `always` leaves this
    // false: it runs only when a wait event fires. Only meaningful with a non-empty
    // wait list (a sensitivity-less process already runs once via the seed loop).
    bool self_start = false;
    // An always_comb / always_latch procedure (LRM 9.2.2.2, 9.2.2.3): its time-zero run
    // happens "after all initial and always procedures have been started", so that its
    // outputs are consistent with their effects on its inputs. The seed loop enqueues
    // such a process behind every other body instead of in source order. A continuous
    // assignment is also `self_start` but is not a procedure, so alone it keeps its place
    // (LRM 4.9.1 leaves its time-zero order open); fused into one group with such a
    // procedure it starts with it, a group being one body. Meaningful only with
    // `self_start`.
    bool starts_after_procedures = false;
    // A continuously-active process whose home region is the reactive region set
    // rather than the active one: a continuous construct declared inside a
    // `program` (LRM 24.3.1 -- "The continuous assignment assign tclk = clk;
    // would also be scheduled in the Reactive region"), and, once ports land, a
    // program port copy. Such a body is seeded and woken onto the reactive CONTINUOUS
    // ring, which the reactive drain empties before the reactive ring program code
    // runs from (docs/design/program-blocks.md), and its parks are reactive-home;
    // nothing else about it differs from an ordinary Activation::Always process.
    //
    // A flag rather than a new Activation, because the two questions are
    // orthogonal. Activation says WHEN a body runs, and is dispatched on
    // throughout the frontend, the analysis pass, the backend and the printer;
    // this says only which ring runs it. Every Activation::Always path -- static
    // subscription, the self_start time-zero settle, comb fusion, trigger masks,
    // ProcessFacts -- applies verbatim to a program's continuous assign, and a
    // new enumerator would fork all of them.
    //
    // Never set on an Activation::Reactive process: a program `initial` is
    // one-shot and states its region in the activation itself. The backend relies
    // on that to keep the LRM 24.3 implicit-finish countdown counting `initial`
    // procedures only (build_program_fns). Costs nothing: it lands in the padding
    // the flags around it already leave before `span`.
    //
    // This says "program code" for the REGION question only. It does NOT make the
    // process a thread originating in an `initial` procedure, which is the
    // separate test LRM 24.3's termination rule and 24.7's `$exit` are scoped by:
    // 24.7 ignores a call "from a thread or its descendent thread that does not
    // originate in an initial procedure in a program", and a continuously-active
    // process never does. So the backend's per-program termination, its
    // implicit-finish countdown and its `$exit` owner closure all key on
    // Activation::Reactive and deliberately treat a reactive-home process as
    // NON-originating -- correct on the clause, not conservative.
    bool reactive_home = false;
    // What thread this body is (LRM 13.4.4). A user `always` and a continuous assignment
    // are both Activation::Always, and only the first may schedule an event through a call.
    // `final` may not: it runs after the drain has ended.
    CallerKind caller_kind = CallerKind::Unset;
    // The backend names the thread around each call of this body, for the statements it may
    // reach to test (rt_schedule_check).
    bool names_caller = false;
    // This body writes a `fork` that stops the run if its thread may not.
    bool checks_schedule = false;
    // Drives the net that an event control over an expression waits on (Lowerer::synth_event_net).
    // The backend evaluates it at each change of an operand rather than queueing it, so that the
    // net changes while the write that changed it is still running (LRM 9.4.2).
    bool event_net = false;
    // Full source extent of the AST construct that produced this process (the
    // continuous assign, always block, ...). A span rather than a point because
    // this is what an editor highlights and what an inferred-hardware hint
    // attaches to; processes number in the thousands, so the extra 8 bytes are
    // free. Empty for a compiler-synthesized process (a wire resolver, a port
    // copy, the PreInit initializer pass).
    SourceSpan span;
    // The lowered process body.
    Ir ir;
    // Scope id (InstanceScope::id) of the instance whose definition declared
    // this process, or no_scope for a process that belongs to no single
    // instance (package/$unit lowering, a resolver of a net driven from several
    // scopes).
    static constexpr uint32_t no_scope = ~0u;
    uint32_t scope = no_scope;

    bool operator==(const Process&) const = default;
};


// -- Concurrent assertions (LRM 16) ------------------------------------------
//
// A compiled concurrent assertion, as plain data. The front-end builds an SVA IR
// through libsva's C API, lowers it to a monitor, and copies the tables out into
// this; the backend reads only this. libsva therefore links into the front-end
// alone -- nothing here depends on it, and no libsva code runs in a simulated
// process. See docs/design/concurrent-assertions.md.
//
// Every mask below is a bit set over automaton states, least-significant bit of
// word zero first, `words` words per row. The backend materializes a row as one
// arbitrary-precision LLVM constant, so `words` is a transport detail rather than
// a codegen one.

// What to do with a verdict. The first four mirror libsva's sva_kind and are
// checked at the boundary.
//
// Expect is clotho's own and deliberately last: libsva has no expect kind and
// needs none -- an `expect`'s PROPERTY semantics are exactly an assert's, so it
// is compiled as SVA_ASSERT and the directive distinction is carried here, the
// way `cover_matches` carries the one libsva's single cover kind cannot. What it
// selects is the SEEDING and the blocking wait (LRM 16.17): an attempt starts
// when the statement executes rather than every cycle, and the executing process
// is parked until that attempt resolves. See Inst::Tag::ExpectWait.
enum class AssertionKind : uint8_t { Assert, Assume, Cover, Restrict, Expect };

// The verdict lattice (LRM 16.12.2, docs/design/sva-property-layer.md 5).
//
// One obligation attempt is in exactly one of these three states after every
// cycle, and the three are mutually exclusive and exhaustive by construction:
// Holds is an attempt that reached a `last` state, Fails is one with no live
// state left, and Pending is one still running. Neither of the resolved two is
// derivable from the other -- an attempt seeded into a cycle whose first letter
// does not hold is empty immediately, which is a Fails and not an absence -- so
// occupancy is tracked rather than inferred (see MonitorState::occupied).
//
// Named, rather than left implicit in the three masks the step computes, because
// `not` is what makes the third member load-bearing: negating Holds is Fails and
// negating Fails is Holds, but negating Pending is Pending, and only the
// end-of-trace disposition below tells the two apart.
enum class AssertionVerdict : uint8_t { Pending, Holds, Fails };

// What a still-pending attempt does when the trace ends (LRM 16.12.2).
enum class AssertionStrength : uint8_t { Weak, Strong };

// The whole of the weak/strong distinction: which resolved verdict Pending
// collapses to at the end of the trace. `not` swaps the strength it carries, so
// this is the one rule negation has to invert -- which is why it is a named
// function rather than a `strength == Strong` spelled at each of the places that
// asks (both end-of-trace emitters, and the strength inversion in Sva.cpp).
constexpr AssertionVerdict verdict_at_end_of_trace(AssertionStrength strength) {
    return strength == AssertionStrength::Strong ? AssertionVerdict::Fails : AssertionVerdict::Holds;
}

// How the backend tracks the attempts one assertion has in flight. A monitor
// uses exactly one of these, chosen by libsva and reported at the boundary; see
// docs/design/sva-property-layer.md 3.
//
// Ring is the bounded discipline. The obligation's longest match bounds how many
// attempts can overlap, so every attempt gets a state vector of its own out of a
// pool of `depth`. Exact, and it is what every bounded property uses.
//
// Counted is what an UNBOUNDED obligation needs -- `always p`, `s_eventually p`,
// the `until` family -- where no bound sizes a pool at all. The obligation
// automaton is DETERMINISED instead, so an attempt occupies exactly one state and
// two attempts in one state have the same future by construction; the tracker
// then carries a COUNT per state rather than a vector per attempt. The number of
// states is fixed, so the storage is too, and only the counts grow.
//
// Merging the attempts into one state vector WITHOUT determinising is unsound,
// which is why this is a second discipline and not a verdict rule: a dead attempt
// has no state to be seen in, so the union of the live sets hides its failure.
// Measured exhaustively over every 6- and 8-cycle trace in ../libsva/test/merge.zig,
// with a two-cycle counterexample on `a ##1 b`.
enum class AssertionTracking : uint8_t { Ring, Counted };

// One conjunct of a guard: an index into AssertionMonitor::roots, possibly
// complemented. `negated` is the TWO-VALUED complement of the root's collapsed bit,
// not the user's `!`.
//
// Clotho's own lowering never sets it: libsva's IR requires two-valued atoms, which
// obliges a three-valued front-end to supply negation normal form with each polarity
// as its own atom, so clotho's `!a` is an atom over `!a` and collapses x to false
// there (concurrent-assertions.md 5.2-5.3). What libsva sets it for is its own
// STRUCTURAL negation -- the determinisation's cell splitter partitions the valuation
// space into `a` and not-`a` cells -- and that partition is over the collapsed
// decision "did the guard hold", which is what keeps it total under x. See lower/SvaMonitor.cpp's
// automaton_satisfy.
struct AssertionLiteral {
    uint32_t root = 0;
    bool negated = false;

    bool operator==(const AssertionLiteral&) const = default;
};

// A guard cube: the conjunction of literals[start .. start + len). An empty cube
// is `true`.
struct AssertionCube {
    uint32_t start = 0;
    uint32_t len = 0;

    bool operator==(const AssertionCube&) const = default;
};

// One automaton: a Glushkov position automaton. One state per letter occurrence,
// no epsilon transitions, and homogeneous -- every transition entering a state
// carries the same guard, so a guard belongs to the state rather than to an edge.
struct AssertionAutomaton {
    uint32_t state_count = 0;
    // Words per state mask: (state_count + 63) / 64.
    uint32_t words = 0;
    // Guard index per state, into AssertionMonitor::cubes.
    std::vector<uint32_t> guard_of;
    // state_count * words: the states enterable one cycle after each state.
    std::vector<uint64_t> follow;
    // States a match may begin in, and states that complete one. `words` each.
    std::vector<uint64_t> first;
    std::vector<uint64_t> last;
    // States an attempt has FAILED in. Only meaningful when the obligation is
    // determinised (AssertionTracking::Counted), where the construction is TOTAL
    // and a dead attempt sits in a real state instead of vanishing -- which is
    // exactly what lets a count be read off it.
    //
    // Wider than the trap alone: every state with no path left to a `last` one is
    // in here too. An attempt that can no longer reach an exit has already failed,
    // and waiting for it to reach the trap would move the failure's cycle.
    std::vector<uint64_t> dead;
    // cubes.size() * words: per guard, the mask of states carrying it. Lets the
    // satisfied-state mask fold over guards instead of gathering per state.
    std::vector<uint64_t> guard_states;

    bool operator==(const AssertionAutomaton&) const = default;
};

// What an abort does to the attempts it covers, once its condition holds. The
// distinction a monitor-wide reset does not draw: a reset ABANDONS an attempt
// and leaves no verdict at all, while an accept DISCHARGES it, which is a pass
// an assert's action block and a cover's tally both count.
enum class AssertionAbortEffect : uint8_t { Accept, Reject };

// One `accept_on` / `reject_on` and their `sync_` forms (LRM 16.12.7), scoped to
// part of the property rather than to the whole monitor the way `disable iff`
// is. Mirrors libsva's sva_monitor_abort_* read-out.
struct AssertionAbort {
    // Index into AssertionMonitor::roots of the abort condition.
    uint32_t root = 0;
    AssertionAbortEffect effect = AssertionAbortEffect::Reject;
    // Whether the condition wants the Preponed sample. The `sync_` forms do; the
    // plain ones read live values, the same mechanism `disable iff` uses.
    bool sampled = false;
    // Whether firing settles the whole attempt, or only clears the states in
    // `mask` and leaves the rest of it running -- a reject under a disjunction
    // kills its own disjunct and no more.
    bool resolves_attempt = true;
    // Whether the abort's scope reaches the antecedent, i.e. it sits ABOVE an
    // implication rather than below one. Then it also covers the cycles an
    // attempt spends matching its antecedent, before any obligation exists, and
    // an antecedent match ending a cycle the condition holds in resolves with
    // the abort's verdict instead of seeding one. Always false without a
    // trigger.
    bool covers_trigger = false;
    // The obligation states the abort guards, `obligation.words` of them. An
    // abort is armed for a pending attempt exactly when that attempt can reach a
    // state in here, which is what confines it to the cycles the property
    // beneath it is really being evaluated in.
    std::vector<uint64_t> mask;

    bool operator==(const AssertionAbort&) const = default;
};

struct AssertionMonitor {
    // The directive's source-level label, for a report. Empty when unlabelled.
    std::string label;
    AssertionKind kind = AssertionKind::Assert;
    // `cover sequence` rather than `cover property` (LRM 16.12.6). The two lower
    // to the identical automaton and libsva has one SVA_COVER for both, so this
    // rides alongside `kind` instead of inside it: all it selects is the tally,
    // sequence MATCHES against attempts that succeeded. False for every other
    // kind.
    bool cover_matches = false;
    AssertionStrength strength = AssertionStrength::Weak;

    // What steps the monitor: one clock edge is one cycle.
    Signal clock{ 0 };
    Edge edge = Edge::Positive;

    // Boolean expressions evaluated once per cycle, one bit each, in this order.
    // Each is a root instruction in `body` producing a 1-bit value.
    std::vector<Index> roots;
    // Interned guard cubes over `roots`. Cube 0 is empty (always holds) and cube
    // 1 is the reserved unsatisfiable one.
    std::vector<AssertionCube> cubes;
    std::vector<AssertionLiteral> literals;
    // Index into `roots` of the disable-iff condition. Always a real root: an
    // assertion that never disables carries a constant false, which folds away.
    uint32_t reset_root = 0;
    // The aborts scoped to part of the property, in the order libsva lowers
    // them: INNERMOST first, because lowering appends outward. Where two of them
    // fire on one attempt in the same cycle the OUTERMOST wins, so a consumer
    // scans this list backwards -- `accept_on(a) (reject_on(b) p)` with both high
    // holds, per LRM 16.12.7. Empty for a property with none, the common case.
    std::vector<AssertionAbort> aborts;

    // The antecedent of an implication. `has_trigger` false means the property is
    // a bare sequence and an attempt starts every cycle.
    bool has_trigger = false;
    // Whether an attempt starts on the trigger's last cycle (|->) or the cycle
    // after (|=>). Meaningless without a trigger.
    bool overlap = false;
    AssertionAutomaton trigger;

    // The property's sequence. One attempt per seeding.
    AssertionAutomaton obligation;
    // Attempts that can be pending at once -- the obligation's longest match, so
    // the number of state vectors the backend allocates. Meaningful only under
    // AssertionTracking::Ring. A counted monitor has no pool to size, because its
    // obligation has no bounded longest match for one to be derived from.
    uint32_t depth = 1;
    // Antecedent attempts the trigger must tell apart: how many attempt ids a
    // backend rotates through, one id SET per trigger state. LRM 16.14.1 starts an
    // evaluation of the consequent per antecedent MATCH, so a cycle several matches
    // end in owes a verdict per match, and telling them apart is what this sizes.
    //
    // ZERO when one bit answers "did the antecedent match" and the whole mechanism
    // folds away, which is the common case: no trigger at all, an antecedent matching
    // in a single cycle (`a |=> b`), or one whose matches all span the SAME number of
    // cycles (`(a ##1 b) |-> c`) -- distinct start cycles then end in distinct cycles,
    // so at most one match can end per cycle. libsva's number, not derived from the
    // trigger's longest match, because that last case is invisible to a length.
    //
    // Never unbounded: an antecedent with no bounded longest match is refused
    // (SVA_ERROR_UNBOUNDED_ANTECEDENT), so a non-zero window is always a real bound.
    uint32_t trigger_window = 0;
    // Which discipline the backend must emit for this monitor.
    AssertionTracking tracking = AssertionTracking::Ring;

    // Full extent of the assert/cover statement, for the failure report.
    SourceSpan span;
    // Precomputed "<file>:<line>: " prefix of the failure report, so the backend stays
    // slang-free. The scope after it (the instance, which differs between instances,
    // and the assertion's label) is added where the report is emitted.
    std::string banner;

    bool operator==(const AssertionMonitor&) const = default;
};

// Direction of a subroutine formal argument (LRM 13.5). Out / Inout copy the
// formal back to the caller at completion (tasks only for now). Ref binds the
// formal to the actual's live storage — no copy either way; the callee reads and
// writes it through a passed pointer (functions and tasks). arg_dirs is populated
// for functions too once any formal is non-In.
enum class ArgDir : uint8_t {
    // Copy in at call (input).
    In,
    // Copy out at completion (output).
    Out,
    // Copy in at call and out at completion (inout).
    Inout,
    // Pass by reference: the formal aliases the actual's storage, accessed live
    // through a pointer. No copy-in / copy-out.
    Ref,
};

// The DPI-C canonical scalar type of a DPI import formal or return (LRM 35.5.6,
// the by-value subset of Table 35-1): each maps to a native C scalar passed in a
// register, so the boundary is a width coercion, not a marshal. Wider SV types
// (packed vectors, open arrays, strings) use the svBitVecVal / svLogicVecVal
// pointer ABI and are not lowered yet — the frontend loud-fails them, so this
// enum has no "not scalar" member. Only meaningful on an is_dpi Function.
enum class DpiCType : uint8_t {
    Void,        // void return
    Byte,        // SV byte      -> char       (i8, signed)
    Shortint,    // SV shortint  -> short      (i16, signed)
    Int,         // SV int       -> int        (i32, signed)
    Longint,     // SV longint   -> long long  (i64, signed)
    Real,        // SV real      -> double
    Shortreal,   // SV shortreal -> float
    BitScalar,   // SV bit       -> svBit   (unsigned char: 0/1)
    LogicScalar, // SV logic/reg -> svLogic (unsigned char: 0/1/2=Z/3=X)
    Chandle,     // SV chandle   -> void*   (opaque handle, i64 <-> ptr)
    String,      // SV string    -> char*   (input: rt_string_data; return: copy-in)
    // Packed vectors wider than a scalar map to a by-pointer chunk array (LRM
    // 35.5.6.2). Always passed as a pointer, every direction. Never a return type
    // (slang rejects a packed-array DPI return — a return is a "small value").
    BitVec,   // SV 2-state packed (bit[N] / time / packed struct) -> svBitVecVal*
    LogicVec, // SV 4-state packed (logic[N] / integer)           -> svLogicVecVal*
    // An unsized `[]` (open) array formal (LRM 35.5.6.2) -> svOpenArrayHandle. The
    // element's own DpiCType is carried in Function::dpi_arg_elem_ctypes; the
    // bounds come from the actual at each call.
    OpenArray,
};

// A lowered SystemVerilog function or task. Its body is an Ir whose leaves are
// Arg (parameters), Local (frame storage), and Signal (module signals it
// references); it ends every path in a Ret. A function becomes one plain LLVM
// function called at each `call` site (recursion / `automatic` lifetime fall out
// of normal stack frames). A task (is_task) becomes a switched-resume coroutine,
// like a process, so it can consume time (#delay / @event); it is driven at each
// `task_call` site and blocks the caller until it completes (LRM 13.3).
struct Function {
    // Function / task name (for the emitted symbol and diagnostics).
    std::string name;
    // Return type; `pool.void_type` for a void function (no return value). A task
    // is always void.
    Ref return_type = Ref::Invalid;
    // Parameter types, in declaration order. The frontend resizes each input call
    // argument to the matching type; output / inout arguments pass by pointer.
    std::vector<Ref> param_types;
    // Direction of each parameter, parallel to param_types. Populated whenever any
    // formal is non-In (tasks always, and a function with a ref formal); empty for
    // a plain all-input function.
    std::vector<ArgDir> arg_dirs;
    // As Process's, for a body the runtime runs with no thread of its own ($strobe and
    // $monitor arguments). Any other function runs on its caller's: Allowed.
    CallerKind caller_kind  = CallerKind::Allowed;
    bool       names_caller = false;
    // A thread that may not schedule an event may run this body, so each statement in it
    // that does tests for one.
    bool checks_schedule = false;
    // True for a task: lowered as a coroutine that may suspend on timing controls.
    bool is_task = false;
    // True for a synthetic fork-child body (LRM 9.3.2): a coroutine spawned at a
    // `fork`, whose completion epilogue decrements a shared join record and wakes
    // the parent when the count reaches the record's wake_at (rather than a task's
    // unconditional single-parent resume). Its only formals are the enclosing frame
    // locals the fork captured by reference (ForkInfo::args), so a child of a fork
    // in a process body is parameterless. Implies is_task.
    bool is_fork_child = false;
    // The `disable` target id naming this task (LRM 9.6.2), or kNoDisableTarget.
    // A targeted task links each activation onto the target's list at entry and
    // unlinks in the epilogue, so a `disable` can end EVERY activation, which is
    // what 9.6.2 requires and what a single occupant slot cannot express.
    uint32_t disable_target = kNoDisableTarget;
    // Join discipline of the fork site that owns this child; only meaningful with
    // is_fork_child, and identical for every child of a site. The child's epilogue
    // needs it because the record's OWNERSHIP differs: under `join` the parent
    // outlives every child, so the record is a slot in the parent's frame and no
    // child ever frees it; the other two kinds let a child outlive the parent, so
    // the record is heap-allocated and reference-counted and the last one out frees
    // it (lower_fork_inst).
    ForkKind fork_kind = ForkKind::Join;
    // The `disable` target ids of every named block this fork child was forked
    // inside, innermost last (LRM 9.6.2: a block's forked children are activity
    // within it). Only meaningful with is_fork_child. The child links one node onto
    // each target's list in its RAMP, before it has run, so a `disable` that lands
    // while it is still queued (a `join_none` / `join_any` sibling) still ends it.
    std::vector<uint32_t> fork_targets;
    // A DPI-C import (LRM 35): the body is native C resolved at JIT link time by
    // extern_name, not lowered from IR. The backend emits an external declaration
    // (dpi_arg_ctypes / dpi_ret_ctype give the native C signature) and marshals
    // each scalar argument at the call site (see lower_dpi_call). `ir` is a
    // trivial void return, never lowered.
    bool is_dpi = false;
    // A `pure` DPI import (LRM 35.6): side-effect-free and value-only, so the
    // backend marks its declaration readnone + willreturn for the optimizer.
    bool is_pure = false;
    // A DPI import TASK (LRM 35.8) rather than an import function. An SV task has
    // no return value, but its C prototype returns `int` -- the disable-protocol
    // channel of LRM 35.9, which no SV expression can observe ("Calls to import
    // tasks in SystemVerilog code are indistinguishable from calls to native
    // SystemVerilog tasks"). So the C return is PRESENT while dpi_ret_ctype stays
    // Void: declare_dpi_import emits i32 and lower_dpi_call binds no result Plane,
    // discarding the value until the disable protocol lands (phase T3).
    bool is_dpi_task = false;
    // C linkage name of a DPI import (the `c_identifier`, or the SV name when the
    // import omits it — LRM 35.5.4). Empty for a non-DPI function.
    std::string extern_name;
    // DPI C scalar type of each parameter (parallel to param_types) and the
    // return. Only populated when is_dpi.
    std::vector<DpiCType> dpi_arg_ctypes;
    DpiCType              dpi_ret_ctype = DpiCType::Void;
    // For each OpenArray argument, the element's own DpiCType (Byte/Int/BitVec/
    // LogicVec/...); DpiCType::Void for a non-OpenArray argument. Parallel to
    // dpi_arg_ctypes; only populated when is_dpi.
    std::vector<DpiCType> dpi_arg_elem_ctypes;
    // A `context` DPI import (LRM 35.5.3): its call sets the current scope -- the one
    // svGetScope answers and an export several scopes share dispatches on -- to the
    // scope that declares the import, and puts the caller's back when it returns.
    // `dpi_scope` names that scope without naming an instance, so every instance of a
    // specialization lowers identically: for a subroutine of an instance it is the
    // generate blocks between the instance and the declaration (".blk[1]", empty for
    // the instance body itself), which the backend appends to the instance's path;
    // for a package's or `$unit`'s, which belong to no instance, it is the whole name.
    // Only meaningful when dpi_context.
    bool        dpi_context = false;
    std::string dpi_scope;
    // Full source extent of the subroutine declaration. Empty for a
    // compiler-synthesized body (a $strobe/$monitor thunk, a fork child).
    SourceSpan span;
    // InstanceScope::id of the instance whose definition declared this body, which is
    // what Inst::Tag::InstPath names inside it; Process::no_scope for a body that
    // belongs to no instance (package / `$unit` code). The frontend leaves it unset:
    // a unit's functions are its instance's by position, and flatten, which makes
    // one copy per instance, assigns it.
    uint32_t scope = Process::no_scope;
    // InstanceScope::unit_key of the unit that declares the function, which names
    // its symbol; flatten sets it, like `scope`. Empty for a body built without a
    // unit.
    std::string unit_key;
    // The lowered body.
    Ir ir;
    // Storage type of every frame local, indexed by the Local handle's index:
    // the parameter copies, the return variable, body-local declarations and
    // temporaries. It follows `ir` so that an initializer takes it after the
    // body is built, which adds temporaries to it (hir::Builder::finish()).
    std::vector<Ref> local_types;

    bool operator==(const Function&) const = default;
};

// An `export "DPI-C"` directive (LRM 35.5 / 35.8): a SystemVerilog function or
// task made callable from native C. The backend emits a C-ABI thunk named
// `extern_name` that marshals C arguments to the subroutine's plane ABI, calls it
// against the design-state global, and marshals the result back. `func` is the
// lowered SV subroutine (an ordinary IR Function).
struct DpiExport {
    FunctionId            func;
    std::string           extern_name;   // C linkage name (the c_identifier)
    std::vector<DpiCType> arg_ctypes;    // parallel to the function's formals
    std::vector<ArgDir>   arg_dirs;      // direction of each formal (In / Out / Inout)
    DpiCType              ret_ctype;
    // An exported TASK (LRM 35.8): `func` is a coroutine (Function::is_task), so
    // the thunk drives it the way lower_task_call_inst does -- ramp, coro_resume,
    // coro_done -- rather than making a plain call, and its C prototype returns
    // `int` whatever ret_ctype says (a task has no SV return; the int is 35.9's
    // disable channel). ret_ctype is always Void here.
    bool is_task = false;
    // The scope the export is declared in, spelled as Function::dpi_scope spells the
    // scope of a context import. A c_identifier exported from several scopes (LRM
    // 35.4) is one C symbol with one DpiExport per scope, and the symbol runs the
    // export of the scope that is current when C calls it.
    std::string scope;
};

// Deepest inheritance chain a class may have (LRM 8.13 puts no limit on it).
// Every class descriptor carries a fixed-width ancestor display, so the depth of
// the destination class is a constant offset at a `$cast` site; the width has to
// be one design-wide constant for that offset to be independent of the object's
// own class. Exceeding it is a loud frontend failure.
inline constexpr uint32_t kMaxClassDepth = 16;

// A class's runtime descriptor: its virtual-dispatch table (LRM 8.20) plus the
// type identity a dynamic `$cast` tests (LRM 8.16). Every class has one, so an
// object body always carries a descriptor pointer at field 0.
struct ClassDesc {
    Ref class_ref;
    // slots[k] is the FunctionId of the override occupying vtable slot k for this
    // concrete class.
    std::vector<FunctionId> slots;
    // Design-wide unique id of this class, never 0. Ids are unique and nothing
    // more -- no order, no density -- so minting one needs no knowledge of any
    // class but this one. See docs/design/classes.md.
    uint32_t type_id;
    // Design-wide id of the declaration the class comes from. Classes with different type ids
    // share it if they are specializations of one generic class, or one class declared in
    // several instances of a module or interface.
    uint32_t decl_id;
    // Interface classes (LRM 8.26). `iface_slots[i]` is the body this class
    // supplies for the interface method whose design-wide NAME index is i; a hole
    // (a name declared only by interfaces this class does not implement) holds
    // Module::iface_unreachable, which no legal dispatch reaches. Shorter than
    // Module::iface_slot_count when the class needs no high index -- the backend
    // pads, because the offset of an entry must be one design-wide constant.
    // Empty for a class that implements no interface class: such a class can never
    // be the object behind an interface handle, so its table is never read.
    std::vector<FunctionId> iface_slots;
    // Ids of every interface class this class implements, transitively AND through
    // its base chain (LRM 8.26.2: a subclass implicitly implements everything its
    // superclass implements). One bit each in the descriptor's bitmap.
    std::vector<uint32_t> iface_ids;
    // An abstract (virtual or interface) class, of which there is no object (LRM 8.21): its
    // tables are never dispatched through.
    bool is_abstract = false;
};

// -- Functional coverage (LRM 19, docs/design/functional-coverage.md) ----------
//
// The static half of the coverage model: what the frontend could evaluate at
// lowering time. Everything below is emitted verbatim as read-only constants
// beside the design (the backend's cover model emission) and read by
// src/runtime/Coverage.h's identically-shaped structs; the run-time half (hit
// counts, instances, percentages, the report) lives entirely in the runtime.
//
// Bin bounds are constant here because a non-constant one is refused in the
// frontend for now: LRM 19.5.1 allows a covergroup formal in a bin range, which
// makes the bin SET a per-instance run-time quantity. See the design document
// on what lifting that costs.

// One inclusive value range of one bin, in the coverpoint's own value space.
struct CoverRange {
    uint64_t lo;
    uint64_t hi;

    bool operator==(const CoverRange&) const = default;
};

enum class CoverBinKind : uint8_t {
    Normal,
    Ignore,
    Illegal,
    // A `default` bin (LRM 19.5): catches what no other bin of the coverpoint
    // takes and is excluded from the coverage computation. Carries no ranges.
    Default,
};

struct CoverBin {
    // The FULL LRM 19.5.1 bin name, rendered by the frontend: "lo", "b[7]",
    // "auto[0:1]". Rendered once, here, because 19.11.3 compares bins across
    // instances BY NAME, so a second naming implementation would be a silent
    // mis-merge.
    std::string             name;
    CoverBinKind            kind = CoverBinKind::Normal;
    std::vector<CoverRange> ranges;

    bool operator==(const CoverBin&) const = default;
};

struct CoverPoint {
    std::string name;
    // "<file>:<line>: ", for the illegal-bin fatal and the report.
    std::string           banner;
    std::vector<CoverBin> bins;
    // Resolved instance options (LRM 19.7).
    uint32_t weight   = 1;
    uint32_t goal     = 100;
    uint32_t at_least = 1;
    bool     is_signed = false;
    // option.comment and type_option.comment (LRM 19.7, 19.7.1), shown in the
    // coverage report: empty when unset.
    std::string inst_comment;
    std::string type_comment;
    // type_option.weight and type_option.goal of the coverpoint (LRM 19.7.1).
    uint32_t type_weight = 1;
    uint32_t type_goal   = 100;

    bool operator==(const CoverPoint&) const = default;
};

struct CoverType {
    // The covergroup type name, or the property name for a class-embedded
    // covergroup, whose type is anonymous in slang.
    std::string name;
    std::string banner;
    // The type says nothing of where it is instantiated: the instance path a report
    // names an instance by ("top.u1.") is read when the covergroup is constructed
    // (CoverOp::New), so the instances of one module share the one type.
    std::vector<CoverPoint> points;
    // option.weight, and type_option.weight (the weight in $get_coverage).
    uint32_t                weight       = 1;
    uint32_t                type_weight  = 1;
    uint32_t                goal         = 100;
    bool                    per_instance = false;
    // option.at_least of the covergroup: the default its coverpoints took.
    uint32_t                at_least     = 1;
    // option.name (LRM 19.7, Table 19-1): the name each instance starts with, unset
    // when the group leaves it to the tool.
    std::optional<std::string> inst_name;
    // option.comment and type_option.comment of the covergroup, shown in the report.
    std::string inst_comment;
    std::string type_comment;
    // type_option.goal (LRM 19.7.1).
    uint32_t type_goal = 100;

    bool operator==(const CoverType&) const = default;
};

// `ChangeNotify::field` entry for an edge no `@` / `wait` in the design asks for,
// so no notifier is laid out and no store classifies that transition.
inline constexpr uint32_t kNoNotify = ~uint32_t{ 0 };

// Where a class property's change notifiers live in the object body (LRM 9.4.2).
//
// A non-edge `@obj.p` fires on any change in p's value and an edge one on the LSB
// transition of Table 9-2 -- the same classification a blocking store to a SIGNAL
// already performs. So a waited-on property carries one hidden `event`-typed
// property per edge kind actually waited on somewhere in the design, laid out
// immediately after the property itself, and a store to p classifies its old ->
// new transition and wakes the matching notifier's waiter list. Waiting is then
// literally `@(obj.<hidden event>)`, which needs no new wait machinery at all.
//
// Only the edges the design uses are laid out, so `@obj.p` alone costs one hidden
// property and `@(posedge obj.p)` alone costs one, not three.
//
// A CONTAINER property (queue / dynamic array / associative array) is the one
// exception to "classify at the store": its value is the container's CONTENTS,
// which no old -> new word comparison can describe, and `q.size()` is computed
// rather than stored. It therefore carries a single Any notifier that fires on
// every MUTATION, which is sound only for the level-sensitive `wait` of LRM
// 9.4.3 -- see docs/design/classes.md, "Waiting on a container property".
//
// A property that a method called from an `@` or `wait` reads has no object for the
// waiter to name: the method can reach any object. Such a property has a notifier
// for the whole design instead (`shared`), an event that a change of the property
// on ANY object fires, which LRM 9.4.2 allows ("An implementation may cause the
// event expression to be reevaluated when changing the value or size even if the
// members are not referenced by the method or function"). Its waiters re-evaluate
// their expression on every wake, so the extra fires cost a re-test each.
struct ChangeNotify {
    Ref class_ref = Ref::Invalid;
    // Object-body field index of the notified property.
    uint32_t prop_field = 0;
    // Object-body field index of the notifier event per Edge, or kNoNotify.
    std::array<uint32_t, 3> field{ kNoNotify, kNoNotify, kNoNotify };
    // The property is a container, so `field[Any]` fires on mutation and the
    // other two are always kNoNotify (`@` over a container is refused).
    bool container = false;
    // The number of the property's design-wide notifier (SignalInfo::shared_notify),
    // or kNoNotify.
    uint32_t shared = kNoNotify;

    // Whether a change of kind `edge` has anything to fire.
    [[nodiscard]] bool wants(Edge edge) const {
        return field[static_cast<uint32_t>(edge)] != kNoNotify || (edge == Edge::Any && shared != kNoNotify);
    }
};

// A class whose instances are weak references (LRM 8.30): `std::weak_reference
// #(T)`, or a class derived from one. `referent_field` is the object-body field
// that holds the referent's handle. It is typed as the handle it is, so loads,
// stores and copies treat it as any handle property. The backend alone treats it
// differently: it leaves the field out of the class's trace map and names it there
// instead (rt_gc_map::weak_referent), and the collector stores null in it when the
// referent is reachable no other way. A wait on `get()` parks on that field's
// any-change notifier, which is an ordinary ChangeNotify entry.
struct WeakClass {
    Ref      class_ref      = Ref::Invalid;
    uint32_t referent_field = 0;
};

// An interface instance a virtual interface handle can name, by InstanceScope::id. `type` tells
// the types of handle apart: definition and parameter values (LRM 25.9). A handle that can name
// one instance can name all of the same type, and no other.
struct VifScope {
    uint32_t scope = 0;
    uint32_t type  = 0;
};

// The state of a variable that a `force` or procedural `assign` statement targets (LRM 10.6):
// hidden 2-state i32 signals, each 0 while the variable is free of that kind of statement and
// otherwise the id of the one that holds it. A blocking or nonblocking assignment updates the
// variable only while both are 0, a procedural `assign` only while `force_site` is.
struct ForceState {
    Signal force_site{ 0 };
    // Only for a target of a procedural `assign` (LRM 10.6.1).
    std::optional<Signal> assign_site;
};

class Module {
    // Owner of `pool`. Declared first so it is constructed before the reference.
    std::unique_ptr<InternPool> pool_owner_;

public:
    Module()
      : Module(std::make_unique<InternPool>()) {}
    // Adopt the pool an already-built IR references (flatten hands over its
    // Design's).
    explicit Module(std::unique_ptr<InternPool> pool)
      : pool_owner_(std::move(pool))
      , pool(*pool_owner_) {}
    Module(const Module&)            = delete;
    Module& operator=(const Module&) = delete;

    // Shared intern pool backing every process's constant / type handles. Owned
    // here so all processes outlive their pool reference.
    InternPool& pool;
    // DPI-C exports (LRM 35.5): SV functions exposed as C-callable thunks.
    std::vector<DpiExport> dpi_exports;
    // Compiled concurrent assertions (LRM 16). Indexed by the monitor id a
    // process body refers to; see AssertionMonitor.
    std::vector<AssertionMonitor> monitors;
    // Covergroup types (LRM 19), indexed by the type index a CoverInfo carries.
    // One entry per covergroup DECLARATION per instance, not per source
    // covergroup: a covergroup declared in a module instantiated twice covers two
    // different sets of signals and reports as two types.
    std::vector<CoverType> cover_types;
    // The first top instance's name. Every top gets its own DPI svScope (LRM 35.5.3),
    // registered from `tops()`; this is only the fallback name for a
    // design with no top instances at all, and the default `name` for a multi-top
    // module.
    std::string top_name;
    // Module name.
    std::string name;
    // Whether lowering may write a large array in a loop. `synth` prints a write of each element
    // and has no form for the loop.
    bool element_loops = true;
    // Femtoseconds per wheel tick (the design's finest time unit). Used by %t to
    // convert a tick-valued time argument to real time. 1 when unitless.
    uint64_t tick_fs = 1;
    // The interface instances a virtual interface handle can name (LRM 25.9). The instances one type of handle can name
    // must present one runtime context record and one canonical signal shape, because an access through a handle is
    // emitted once for all of them. Empty when the design declares no virtual interface.
    std::vector<VifScope> vif_scopes;
    // The signals of those instances, by member: each set is one member of one type of handle, with
    // the signal of every instance that has one. What a design connects to an instance can leave a
    // signal out of it (a bound port) or add one (a driver's storage), so the instances' signals
    // correspond by name and not by position. A signal the compiler numbers within its instance can
    // be stored differently from the others of its set.
    std::vector<std::vector<Signal>> vif_members;
    // The subroutines that calls through a handle name (LRM 25.9), one set for each
    // subroutine of each type of handle: the body of every instance of that type. A call
    // through a handle (VirtualCallInfo::via_handle) runs the one whose instance the handle
    // names.
    std::vector<std::vector<FunctionId>> vif_methods;
    // Per flat signal, 1 when it is the storage a child's port is bound to
    // (Import::Kind::Port: a bound value port, an inout): code of the child's unit
    // reaches it through a binding in every instance, so it takes one shape and
    // one port layout whatever binds it (docs/design/modular-compilation.md,
    // "Bound value ports"). Empty for a module built without units.
    std::vector<uint8_t> port_bound;
    // Default %t time-unit exponent (10^n seconds): the smallest time precision
    // across all design timescales (LRM Table 20-3). Seeds the runtime's
    // $timeformat default at startup.
    int32_t timeformat_units = 0;
    // Interface classes (LRM 8.26, docs/design/classes.md). All three are
    // zero / unset in a design that declares no interface class, and then no
    // descriptor grows a byte: the two counts are what gate the interface regions
    // of class_desc_ty, so the emitted layout is bit-identical to what a design
    // without the feature has always had.
    //
    // `iface_count` is the number of distinct interface classes, i.e. the number of
    // bits (rounded up to whole words) in every descriptor's implemented-interface
    // bitmap. `iface_slot_count` is the number of distinct interface method NAMES,
    // i.e. the number of entries in every implementing class's interface-method
    // table. Both must be design-wide for a dispatch or an implements test to reach
    // its datum at a constant offset from a handle whose class it does not know.
    uint32_t iface_count      = 0;
    uint32_t iface_slot_count = 0;
    // The never-executed body a hole in an interface-method table points at
    // (ClassDesc::iface_slots). Built at most once, by whichever Lowerer first
    // registers a class that implements an interface class.
    std::optional<FunctionId> iface_unreachable;

    // Allot the next design-unique InstanceScope id (frontend, at node creation).
    uint32_t alloc_scope_id() {
        return next_scope_id_++;
    }
    // Which `disable` target ids name a TASK rather than a named block. A task
    // target is aborted through its activation list, a block target through its
    // single occupant slot, and the id alone does not say which.
    std::vector<uint8_t> disable_target_is_task;
    // For a target that IS its procedure's outermost scope and whose procedure holds
    // deferred assertions: that procedure's process index, so a REMOTE `disable` can
    // bump the target's generation counter rather than its own (LRM 16.4.4). Filled
    // as processes are created; `no_flush_proc` where the rule does not apply.
    static constexpr uint32_t no_flush_proc = ~0u;
    std::vector<uint32_t>     disable_flush_proc;

    // Number of `disable` target ids allocated (LRM 9.6.2). One id per targeted
    // named block per elaborated instance, so this is the length of the backend's
    // per-target occupant tables. Zero for a design with no `disable`.
    uint32_t disable_targets = 0;

    // Keyed by flat signal. Lowering fills it before it finishes any body that assigns one of
    // these variables (hir::Builder::finish reads it). Empty in a design that forces nothing.
    ankerl::unordered_dense::map<uint32_t, ForceState> force_states;

    // An unpacked net that a `force` targets -> the signal its drivers write in place of
    // it (LRM 10.6.2); the net's resolver stores the net from that signal and the forces.
    // Keyed by flat signal. Lowering fills it before it finishes any body that drives one
    // (hir::Builder::finish redirects the writes). Empty in a design that forces none.
    ankerl::unordered_dense::map<uint32_t, Signal> net_driver_storage;

    // The state of `s`, or null when no `force` or procedural `assign` targets it.
    [[nodiscard]] const ForceState* force_state(Signal s) const {
        const auto it = force_states.find(static_cast<uint32_t>(s));
        return it == force_states.end() ? nullptr : &it->second;
    }

    // Append a signal; the returned Signal handle is its index in `signals`.
    Signal add_signal(SignalInfo info) {
        const auto index = static_cast<uint32_t>(signals_.size());
        signals_.push_back(std::move(info));

        return static_cast<Signal>(index);
    }

    // Append a process; its index in `processes` is its identity.
    void add_process(Process proc) {
        processes_.push_back(std::move(proc));
    }

    // Reserve a function slot and return its id before the body is built, so a
    // recursive call can resolve the id while the body is still being lowered. The
    // slot must be filled with set_function before the module is used.
    //
    // The return type is declared here, not with the body: a call's value is typed
    // by the callee's return type, and a call to a function whose body is still
    // being built (recursion, a forward reference) is typed before set_function.
    FunctionId reserve_function(Ref return_type) {
        const auto index = static_cast<uint32_t>(functions_.size());
        functions_.emplace_back();
        functions_.back().return_type = return_type;
        return static_cast<FunctionId>(index);
    }

    // Fill a previously reserved slot with the built function, whose return type
    // is the one reserved.
    void set_function(FunctionId id, Function fn) {
        assert(functions_[static_cast<uint32_t>(id)].return_type == fn.return_type);
        functions_[static_cast<uint32_t>(id)] = std::move(fn);
    }

    const Function& function(FunctionId id) const {
        return functions_[static_cast<uint32_t>(id)];
    }

    void set_function_types(FunctionId id, Ref result, std::vector<Ref> params, std::vector<Ref> locals) {
        Function& f   = functions_[static_cast<uint32_t>(id)];
        f.return_type = result;
        f.param_types = std::move(params);
        f.local_types = std::move(locals);
    }

    size_t function_count() const {
        return functions_.size();
    }

    const SignalInfo& signal(Signal s) const {
        return signals_[static_cast<uint32_t>(s)];
    }

    void set_signal_type(Signal s, Ref type) {
        signals_[static_cast<uint32_t>(s)].type = type;
    }

    void set_process_names_caller(size_t process) {
        processes_[process].names_caller = true;
        names_callers_                   = true;
    }

    void set_process_checks_schedule(size_t process) {
        processes_[process].checks_schedule = true;
    }

    void set_function_names_caller(FunctionId id) {
        functions_[static_cast<uint32_t>(id)].names_caller = true;
        names_callers_                                     = true;
    }

    // Whether any body names a thread around its calls (rt_caller_swap).
    bool names_callers() const {
        return names_callers_;
    }

    void set_function_checks_schedule(FunctionId id) {
        functions_[static_cast<uint32_t>(id)].checks_schedule = true;
    }

    // Lowering failed somewhere, so what the module says of the design has holes: a class
    // may lack its descriptor. Nothing simulates such a module.
    void set_incomplete() {
        incomplete_ = true;
    }

    bool incomplete() const {
        return incomplete_;
    }

    void mark_clocking_pend(Signal s) {
        signals_[static_cast<uint32_t>(s)].clocking_pend = true;
    }

    std::span<const SignalInfo> signals() const {
        return signals_;
    }

    std::span<const Process> processes() const {
        return processes_;
    }

    // Append one top instance's completed scope tree (one per top-level module).
    void add_top(InstanceScope scope) {
        tops_.push_back(std::move(scope));
    }

    // The design hierarchy, one tree per top-level module. Empty for a module
    // built without hierarchy info; the backend then treats every signal as
    // belonging to one flat root scope.
    std::span<const InstanceScope> tops() const {
        return tops_;
    }

    // Register a class's runtime descriptor. Every class has one: the slots drive
    // virtual dispatch (LRM 8.20) and `type_id` plus the base chain give the
    // ancestor display a dynamic `$cast` tests (LRM 8.16). `iface_slots` and
    // `iface_ids` are empty unless the class implements an interface class (LRM
    // 8.26).
    void set_class_desc(Ref                     class_ref,
                        std::vector<FunctionId> slots,
                        uint32_t                type_id,
                        uint32_t                decl_id,
                        std::vector<FunctionId> iface_slots = {},
                        std::vector<uint32_t>   iface_ids   = {},
                        bool                    is_abstract = false) {
        class_descs_.push_back(
          { class_ref, std::move(slots), type_id, decl_id, std::move(iface_slots), std::move(iface_ids), is_abstract });
    }

    // Record an interface class's bitmap bit (LRM 8.26). Keyed on the interned Ref
    // because that is what a `$cast` site carries; two tops interning one interface
    // as two nominal Refs register the same id twice, which is exactly what keeps
    // the test sound across that duplication (see class_desc).
    void set_iface_type_id(Ref iface_ref, uint32_t id) {
        iface_type_ids_.push_back({ iface_ref, id });
    }

    // The bitmap bit of an interface class type, or nullopt when the Ref is not one.
    std::optional<uint32_t> iface_type_id(Ref iface_ref) const {
        for (const auto& [ref, id] : iface_type_ids_) {
            if (ref == iface_ref) {
                return id;
            }
        }
        return std::nullopt;
    }

    // Record that `class_ref` is the built-in `process` class (LRM 9.7). Its object
    // names a native control block, which the object's finalizer releases
    // (docs/design/processes.md). Keyed on the interned Ref, like
    // set_iface_type_id, so each Lowerer that interns `std::process` registers its own.
    void set_process_class(Ref class_ref) {
        process_classes_.push_back(class_ref);
    }

    bool is_process_class(Ref class_ref) const {
        for (const Ref r : process_classes_) {
            if (r == class_ref) {
                return true;
            }
        }
        return false;
    }

    // Record that `class_ref` is a weak-reference class (WeakClass).
    void set_weak_class(Ref class_ref, uint32_t referent_field) {
        for (const WeakClass& w : weak_classes_) {
            if (w.class_ref == class_ref) {
                return;
            }
        }
        weak_classes_.push_back(WeakClass{ .class_ref = class_ref, .referent_field = referent_field });
    }

    // The weak-reference record of `class_ref`, or null for any other class.
    const WeakClass* weak_class(Ref class_ref) const {
        for (const WeakClass& w : weak_classes_) {
            if (w.class_ref == class_ref) {
                return &w;
            }
        }
        return nullptr;
    }

    // The descriptor of a class type, or null when the type has not been lowered
    // as a class (every lowered class registers one).
    const ClassDesc* class_desc(Ref class_ref) const {
        for (const ClassDesc& cd : class_descs_) {
            if (cd.class_ref == class_ref) {
                return &cd;
            }
        }
        return nullptr;
    }

    // Every registered class descriptor. Whole-design analyses need the slot
    // layout to reason about virtual dispatch, which can reach any function
    // occupying a slot.
    [[nodiscard]] std::span<const ClassDesc> class_descs() const {
        return class_descs_;
    }

    // Visits every function a dispatch can run: those in the class method tables and the
    // targets of calls through virtual interfaces.
    template<class F>
    void for_each_dispatched(F&& visit) const {
        for (const ClassDesc& cd : class_descs_) {
            std::ranges::for_each(cd.slots, visit);
            std::ranges::for_each(cd.iface_slots, visit);
        }
        for (const std::vector<FunctionId>& targets : vif_methods) {
            std::ranges::for_each(targets, visit);
        }
    }

    // Record the object-body field index of one change-notifier event of a class
    // property (LRM 9.4.2). Keyed on the interned class Ref plus the property's own
    // field index, so a base-class method writing an inherited property finds the
    // notifier at the base-relative index prefix layout gives it, while the derived
    // class registers the same property again under its own Ref.
    void set_change_notify(Ref class_ref, uint32_t prop_field, Edge edge, uint32_t notify_field, bool container) {
        for (ChangeNotify& cn : change_notifies_) {
            if (cn.class_ref == class_ref && cn.prop_field == prop_field) {
                cn.field[static_cast<uint32_t>(edge)] = notify_field;
                cn.container                          = container;
                return;
            }
        }
        ChangeNotify cn;
        cn.class_ref                          = class_ref;
        cn.prop_field                         = prop_field;
        cn.field[static_cast<uint32_t>(edge)] = notify_field;
        cn.container                          = container;
        change_notifies_.push_back(cn);
    }

    // Give a class property its design-wide notifier (ChangeNotify::shared).
    void set_change_notify_shared(Ref class_ref, uint32_t prop_field, uint32_t shared, bool container) {
        assert(shared != kNoNotify && "a design-wide notifier has a number");
        for (ChangeNotify& cn : change_notifies_) {
            if (cn.class_ref == class_ref && cn.prop_field == prop_field) {
                cn.shared    = shared;
                cn.container = container;
                return;
            }
        }
        ChangeNotify cn;
        cn.class_ref  = class_ref;
        cn.prop_field = prop_field;
        cn.shared     = shared;
        cn.container  = container;
        change_notifies_.push_back(cn);
    }

    // The change notifiers of one class property, or null when nothing in the design
    // waits on it. The empty-table early-out is what makes a design that waits on no
    // property pay nothing here: the store path asks this at every member select.
    const ChangeNotify* change_notify(Ref class_ref, uint32_t prop_field) const {
        if (change_notifies_.empty()) {
            return nullptr;
        }
        for (const ChangeNotify& cn : change_notifies_) {
            if (cn.class_ref == class_ref && cn.prop_field == prop_field) {
                return &cn;
            }
        }
        return nullptr;
    }

    // Every interface class bitmap bit, in registration order.
    [[nodiscard]] std::span<const std::pair<Ref, uint32_t>> iface_type_ids() const {
        return iface_type_ids_;
    }

    // Every Ref registered as the built-in `process` class, in registration order.
    [[nodiscard]] std::span<const Ref> process_classes() const {
        return process_classes_;
    }

    // Every waited-on class property's notifiers.
    [[nodiscard]] std::span<const ChangeNotify> change_notifies() const {
        return change_notifies_;
    }

    // Every weak-reference class, in registration order.
    [[nodiscard]] std::span<const WeakClass> weak_classes() const {
        return weak_classes_;
    }

    // Hand the pool to a new owner, as partition does once it has copied every
    // body out. The module must not be used afterwards except to be destroyed.
    [[nodiscard]] std::unique_ptr<InternPool> release_pool() {
        return std::move(pool_owner_);
    }

private:
    // Signal table; index == Signal handle.
    bool                    incomplete_    = false;
    bool                    names_callers_ = false;
    std::vector<SignalInfo> signals_;
    // Lowered processes, in creation order.
    std::vector<Process> processes_;
    // Lowered functions; index == FunctionId handle. A deque so a slot can be
    // reserved default-constructed (recursion) and assigned later, with
    // references handed out by function() staying stable as the table grows.
    std::deque<Function> functions_;
    // Instance hierarchy, one scope tree per top-level module.
    std::vector<InstanceScope> tops_;
    // Class descriptors, one per lowered class.
    std::vector<ClassDesc> class_descs_;
    // Interned interface class Ref -> bitmap bit (LRM 8.26). One entry per Ref, so
    // an interface reached through two Lowerers appears twice with one id.
    std::vector<std::pair<Ref, uint32_t>> iface_type_ids_;
    // Interned Refs of the built-in `process` class (LRM 9.7), one per Lowerer that
    // lowered it.
    std::vector<Ref> process_classes_;
    // Change notifiers of waited-on class properties (LRM 9.4.2), one entry per
    // (class Ref, property field). Empty in a design that waits on no property,
    // which is what change_notify's early-out keys on.
    std::vector<ChangeNotify> change_notifies_;
    // The weak-reference classes (LRM 8.30), one entry per class Ref.
    std::vector<WeakClass> weak_classes_;
    // Next InstanceScope::id (see alloc_scope_id).
    uint32_t next_scope_id_ = 0;
};

// The type of the storage that the lvalue `lv` of `body` names, bit and part selects aside.
// It comes from the variable, not from a type an instruction names, except in an object,
// whose class names it, and in a slice, which has a type of its own. Invalid if `lv` is no
// place. `fn` is the function `body` belongs to; without one a local has the type its
// instruction names. `Body` is an Ir, or the Builder of one.
template<class Body>
Ref place_type(const Module& m, const Function* fn, const Body& body, Index lv) {
    using Tag           = std::remove_cvref_t<decltype(body.tag(lv))>;
    const auto& p       = body.payload(lv);
    const auto  element = [&](Index container) {
        return types::type_of(m.pool, place_type(m, fn, body, container)).element;
    };
    switch (body.tag(lv)) {
        case Tag::Signal:
            return m.signal(p.signal).type;
        case Tag::Local:
            return fn != nullptr ? fn->local_types[p.local.index] : p.local.type;
        case Tag::IfaceSignal:
            return m.signal(body.template extra_data<IfaceMember>(p.op_extra.extra).signal).type;
        case Tag::Call:
            return m.function(body.template extra_data<CallInfo>(p.extra).func).return_type;
        case Tag::CallVirtual:
            return m.function(body.template extra_data<VirtualCallInfo>(p.extra).func).return_type;
        case Tag::HandleDeref:
            return p.op_type.type;
        case Tag::MemberSelect: {
            const Type& t = types::type_of(m.pool, place_type(m, fn, body, p.op_extra.op));
            const auto  i = body.template extra_data<MemberSelect>(p.op_extra.extra).field_index;
            return m.pool.struct_fields(t.fields_id)[i].type;
        }
        case Tag::ElemSelect:
        case Tag::AssocSelect:
            return element(p.op_extra.op);
        case Tag::AssocDefault:
        case Tag::QueuePopBack:
        case Tag::QueuePopFront:
            return element(p.op_type.op);
        case Tag::ArrSlice:
            return body.template extra_data<ArrSlice>(p.op_extra.extra).slice_type;
        case Tag::BitSelect:
            return place_type(m, fn, body, p.binary.l);
        case Tag::PartSelect:
        case Tag::DynPartSelect:
            return place_type(m, fn, body, p.op_extra.op);
        default:
            return Ref::Invalid;
    }
}

} // namespace clotho::ir
