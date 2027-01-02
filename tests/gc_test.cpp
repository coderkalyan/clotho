#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "Capture.h"
#include "ConfigMatrix.h"
#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"
#include "ir/SimConfig.h"
#include "runtime/Gc.h"
#include "runtime/Runtime.h"

using namespace clotho;
using test::run_capture;

namespace {

// One Immix block (Gc.h:36). The shipped default is 8 MiB
// (SimConfig.h `gc_nursery_bytes`) and no design in this file allocates a tenth
// of that, so under the default the ordinary cadence would reach every safepoint
// with the budget still unspent, never collect, and every case below would pass
// while testing nothing.
//
// Not smaller: rt_gc_init floors nursery_bytes at one block, so asking for less
// silently gets this anyway. The budget-path case therefore paces its
// expectations off bytes actually allocated, not off the number configured here.
constexpr uint64_t nursery_bytes_small = RT_GC_BLOCK_BYTES;

// A budget no run can spend, which is the never cadence: nothing requests a
// collection, so the run ends with every object it allocated still in the heap.
// Not a mode of the collector -- the same generated code and the same runtime, with
// the one number that paces collections out of reach.
constexpr uint64_t nursery_bytes_never = UINT64_MAX;

// The budget a run gets without `--gc-nursery` (SimConfig.h). It fills two 4 MiB chunks,
// so a run with this budget has a committed heap past the 4 MiB floor of the rule that
// read the heap, however small its live set is. The cases of the collection kind need
// that, and nursery_bytes_small cannot give it.
constexpr uint64_t nursery_bytes_default = 8ull << 20;

// Nonzero `gc_full_every` means "one full collection per N collections"
// (Gc.h:241-244), so a value no design in this file can reach selects a
// YOUNG-ONLY run. That is the only configuration in which "a young collection
// kept this alive" is a statement about the young path: under stress young and
// full alternate, so a full collection traces the whole heap a safepoint or two
// after any store and would mask a missing write barrier. The largest design
// below collects a few hundred times.
constexpr uint32_t full_every_never = 1u << 24;

// The two cadences that collect, named because `run_stats(src, expected, true)`
// says nothing about which one it selected. Ordinary is what every run gets: a
// collection is due once the nursery budget is spent. Stress is `--gc-stress`: a
// collection at every safepoint.
constexpr bool cadence_ordinary = false;
constexpr bool cadence_stress   = true;

ir::SimulationConfig gc_cfg(bool stress, uint64_t nursery_bytes = nursery_bytes_small,
                            uint32_t full_every = 0) {
    ir::SimulationConfig cfg;
    cfg.gc_stress        = stress;
    cfg.gc_nursery_bytes = nursery_bytes;
    cfg.gc_full_every    = full_every;
    return cfg;
}

// The primary oracle for the whole file. LRM 8.4 gives an object no destructor
// and no `delete`, so a program cannot observe reclamation: a design must print
// the same bytes whether the collector never runs, runs when the budget is spent,
// or runs at every safepoint, and a collector that changes observable behaviour
// is a bug by definition (garbage-collection.md).
//
// The never cadence is the reference: nothing in it can be freed early, so a
// wrong answer the two collecting cadences agree on -- a mark that misses a root
// whenever it runs, a finalizer that frees a buffer still in use -- disagrees
// with it. Stress is the cadence that bites: it collects at every safepoint, so a
// root the collector does not know about turns from a rare corruption into a
// deterministic wrong answer.
//
// The comparison is on the expected text, so it is only as strong as what a case
// prints. Inside the cases, the `Junk` filler hands a wrongly-freed granule
// straight back out overwritten with 0x5A5A5A5A, so a read of a collected object
// sees the pattern rather than stale-but-intact bytes, and the `string` property
// on the object under test turns the same mistake into an AddressSanitizer
// heap-use-after-free under -DCLOTHO_SANITIZE=ON.
//
// A design that needs thousands of allocations for the ordinary cadence to collect
// passes a second source for the stress run, the same design with a smaller count:
// stress collects at every allocation whatever the count, and in an extra-asserts build
// each of its collections checks every object, so its cost grows with the square.
void check_cadences(std::string_view   source,
                    const std::string& expected,
                    std::string_view   stress_source,
                    const std::string& stress_expected) {
    CHECK(run_capture(source, gc_cfg(cadence_ordinary, nursery_bytes_never)) == expected);
    rt_gc_stats never = {};
    rt_gc_get_stats(&never);
    CHECK(never.collections == 0u);
    CHECK(run_capture(source, gc_cfg(cadence_ordinary)) == expected);
    CHECK(run_capture(stress_source, gc_cfg(cadence_stress)) == stress_expected);
}

void check_cadences(std::string_view source, const std::string& expected) {
    check_cadences(source, expected, source, expected);
}

// `text` with every `token` replaced by `with`.
std::string with_token(std::string text, std::string_view token, std::string_view with) {
    for (size_t at = text.find(token); at != std::string::npos; at = text.find(token, at + with.size())) {
        text.replace(at, token.size(), with);
    }
    return text;
}

std::string with_count(std::string text, std::string_view token, int count) {
    return with_token(std::move(text), token, std::to_string(count));
}

// Run one cadence and read the collector's counters back. rt_gc_init zeroes
// rt_gc_stats and rt_gc_shutdown leaves it alone, so what is read here belongs
// to exactly this run, and `objects_live` / `bytes_live` hold what the LAST
// collection computed rather than a teardown recount. Two consequences every
// caller below depends on:
//
//   - a run with no collection reports objects_live == 0, so every reclamation
//     bound is paired with a `collections` assertion; without that pair the
//     bound passes vacuously on a collector that never ran.
//   - `finalized` counts finalizers run by a COLLECTION only; the teardown sweep
//     reports separately and does not touch the struct. That is what separates
//     "this garbage was reclaimed while the design ran" from "the process
//     exited", and it is the whole cycle-collection oracle.
//
// `full_every` selects the collection KIND policy for the run and defaults to 0,
// which is "let the runtime choose"; the generational cases pass
// full_every_never to get a run with no full collection in it at all.
rt_gc_stats run_stats(std::string_view source, const std::string& expected, bool stress,
                      uint64_t nursery_bytes = nursery_bytes_small, uint32_t full_every = 0) {
    CHECK(run_capture(source, gc_cfg(stress, nursery_bytes, full_every)) == expected);
    rt_gc_stats st = {};
    rt_gc_get_stats(&st);
    return st;
}

} // namespace

// -- 1. Observational identity ------------------------------------------------
//
// There is no differential oracle for a collector (garbage-collection.md):
// iverilog cannot check something the LRM makes unobservable. The substitute is
// that the class operations keep working under a heap that is being swept
// underneath them. Each expected string here is the behaviour class_test.cpp
// already pins for the same construct; what these cases add is that it survives
// both collection cadences byte for byte.

// Construction, inheritance, virtual dispatch through a base handle, a handle
// returned out of a subroutine and passed into another, and a down-cast that
// reads the object's own class from field 0 (LRM 8.4/8.20, $cast at
// ir/llvm/Inst.cpp, lower_inst). The collector keeps nothing inside an object, so
// none of this arithmetic has anything to step over (Gc.h).
TEST_CASE("gc: identity - construction, inheritance, virtual dispatch, $cast") {
    constexpr std::string_view src = R"(
        module m;
            class Base;
                int    id;
                string kind;
                virtual function string who(); return "base"; endfunction
            endclass
            class Derived extends Base;
                int extra;
                virtual function string who(); return "derived"; endfunction
            endclass
            function automatic Base make(input int id);
                Derived d;
                d = new;
                d.id    = id;
                d.extra = id * 2;
                d.kind  = "made";
                return d;
            endfunction
            function automatic int read_id(input Base b);
                return b.id;
            endfunction
            initial begin
                Base    b;
                Derived d;
                int     r;
                b = make(7);
                $display("%s %0d %0d", b.who(), b.id, read_id(b));
                r = $cast(d, b);
                $display("%0d %0d %s", r, d.extra, d.kind);
            end
        endmodule
    )";
    check_cadences(src, "derived 7 7\n1 14 made\n");
}

// Shallow copy (LRM 8.12): value properties are independent in the copy, handle
// properties are SHARED. Both halves are load-bearing for a collector -- the
// copy must be a distinct object with its own header, and the shared `peer` must
// be one object with two referents, not two objects. `new src` allocates without
// running the constructor, which is the allocation path most likely to forget
// the header.
TEST_CASE("gc: identity - shallow copy shares handles and separates values") {
    constexpr std::string_view src = R"(
        module m;
            class Bag;
                int    n;
                string label;
                Bag    peer;
            endclass
            function automatic Bag clone_of(input Bag src);
                Bag c;
                c = new src;
                return c;
            endfunction
            initial begin
                Bag a, b, c;
                a = new; a.n = 1; a.label = "a";
                b = new; b.n = 2; b.label = "b";
                a.peer = b;
                c = clone_of(a);
                c.n      = 99;
                c.label  = "c";
                c.peer.n = 42;
                $display("%0d %s %0d %s %0d %b", a.n, a.label, c.n, c.label, b.n, c.peer == b);
            end
        endmodule
    )";
    check_cadences(src, "1 a 99 c 42 1\n");
}

// The same operations with time in them: a blocking task that allocates and
// suspends, an always-process that allocates per edge, and a process that loops
// over both. Every #delay and every edge is a safepoint (garbage-collection.md),
// so under stress this design is collected several times per iteration
// while handles are live in three different frames at once.
TEST_CASE("gc: identity - allocation across suspensions in a process and a task") {
    constexpr std::string_view src = R"(
        module m;
            class Tick;
                int    seq;
                string tag;
            endclass
            bit  clk;
            Tick last;
            int  seen = 0;
            task automatic hold(input int k);
                Tick t;
                t = new;
                t.seq = k;
                t.tag = "task";
                #3;
                seen = seen + t.seq;
            endtask
            initial begin
                clk = 0;
                for (int i = 0; i < 24; i++) #5 clk = ~clk;
            end
            always @(posedge clk) begin
                last = new;
                last.seq = seen;
                last.tag = "always";
            end
            initial begin
                for (int i = 1; i <= 4; i++) begin
                    hold(i);
                    @(posedge clk);
                end
                $display("%0d %s", seen, last.tag);
            end
        endmodule
    )";
    check_cadences(src, "10 always\n");
}

// -- 2. Reachability through every root class ---------------------------------
//
// The use-after-free cases. Each holds exactly one object through a window in
// which the collector runs, reachable through one root class and no other, and
// then reads it. Two shared devices make these fail loudly instead of quietly:
//
//   - a `Junk` class whose body has the SAME shape as the object under test, and
//     a process that allocates and drops it continuously during the window. A
//     line freed by a wrong collection is handed straight back out and
//     overwritten with 0x5A5A5A5A, so the read sees the filler pattern instead
//     of its own stale-but-intact bytes. Without the filler these cases pass on
//     a collector with no roots at all.
//   - a `string` property on the object under test. Its buffer is real malloc'd
//     memory freed by the emitted finalizer (Gc.h:80-84), so under
//     -DCLOTHO_SANITIZE=ON a wrongly-collected object turns the %s into an
//     AddressSanitizer heap-use-after-free rather than a text diff.

// A static class property is ONE slot with module-signal storage
// (declare_static_prop, lower/Types.cpp) and reaches the collector through
// the emitted clotho.gcroots table (garbage-collection.md). The object is
// allocated inside a static METHOD and never touched by the process, so no
// coroutine frame ever holds the handle -- the precise root table is the only
// thing that can keep it alive, and a conservative frame hit cannot mask a
// missing table entry.
TEST_CASE("gc: an object reachable only from a static class property survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Registry;
                static Cell slot;
                static function void install(input int a);
                    slot = new;
                    slot.v   = a;
                    slot.tag = "static-rooted";
                endfunction
            endclass
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(posedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            initial begin
                Registry::install(91);
                repeat (6) @(posedge clk);
                $display("%0d %s", Registry::slot.v, Registry::slot.tag);
            end
        endmodule
    )";
    check_cadences(src, "91 static-rooted\n");
}

// A module-scope handle lives in the design state buffer (@clotho.state), the
// first row of the root table in garbage-collection.md. Same construction as
// the static case: allocated in a plain function, whose locals are on the native
// stack and therefore gone at the region boundary where the collection runs
// (non-coroutine code needs no registration because none of its frames
// exist there).
TEST_CASE("gc: an object reachable only from module-scope design state survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Cell held;
            Junk sink;
            function automatic void install(input int a);
                held = new;
                held.v   = a;
                held.tag = "design-state-rooted";
            endfunction
            bit clk;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(posedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            initial begin
                install(55);
                repeat (6) @(posedge clk);
                $display("%0d %s", held.v, held.tag);
            end
        endmodule
    )";
    check_cadences(src, "55 design-state-rooted\n");
}

// The conservative frame-root path (garbage-collection.md). A suspended
// process has no stack: its locals are in a heap coroutine frame whose layout
// CoroSplit chose, reachable only through the intrusive rt_gc_frame node linked
// at the ramp (Gc.h:107-124). Nothing else designates this object -- no design
// state, no static, no other handle -- so if the registry is not linked, not
// scanned, or unlinked too early, the object is freed while the process sleeps
// and the filler overwrites it.
//
// The local MUST be `automatic` inside an `always` block. A declaration in an
// `initial` block is static in SystemVerilog, and clotho gives it storage in the
// design state buffer, where it is a PRECISE root -- an earlier version of this
// case did exactly that and passed with the frame registry never consulted. The
// pins assertion below is what keeps that from happening again silently.
TEST_CASE("gc: an object reachable only from a process suspended on posedge survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            always @(posedge clk) begin
                automatic Cell only = new;
                only.v   = 4242;
                only.tag = "frame-rooted";
                repeat (3) @(posedge clk);
                $display("%0d %s", only.v, only.tag);
            end
        endmodule
    )";
    // Four completed activations: the body consumes its own trigger plus three
    // more posedges before printing, and the clock has 16.
    const std::string expected = "4242 frame-rooted\n4242 frame-rooted\n"
                                 "4242 frame-rooted\n4242 frame-rooted\n";
    check_cadences(src, expected);
    // Negative space: the object is designated by nothing precise, so a run that
    // reports no conservative pin did not reach it through the frame registry and
    // this case has stopped testing what it names.
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
    CHECK(st.conservative_pins > 0);
}

// A blocking task is its own coroutine with its own frame (setPresplitCoroutine
// at ir/llvm/Subroutines.cpp, declare_task), so its locals are a SECOND frame that must be in the
// registry while the caller's frame is suspended in the call. A registry that
// only links process ramps and not task ramps passes the case above and fails
// this one. The suspension is a #delay rather than an edge, covering the other
// half of the quiescent-edge set (F1: after rt_wheel_advance returns).
TEST_CASE("gc: an object reachable only from a suspended blocking task survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Junk sink;
            task automatic hold(input int a);
                Cell only;
                only = new;
                only.v   = a;
                only.tag = "task-frame-rooted";
                #20;
                $display("%0d %s", only.v, only.tag);
            endtask
            initial begin
                for (int i = 0; i < 30; i++) begin
                    #1;
                    for (int k = 0; k < 64; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial hold(77);
        endmodule
    )";
    check_cadences(src, "77 task-frame-rooted\n");
}

// The frame-registration predicate, adversarially. `frame_may_hold_gc_ref`
// (ir/llvm/Analyses.cpp) decides whether a coroutine registers its frame at all: a
// process that provably cannot hold a reference pays nothing, which is what keeps
// the collector off the critical path of class-free RTL now that every run has
// one. That makes the predicate soundness-critical in the worst way -- a missed
// door frees a live object -- so each of its five doors
// (ir/llvm/Analyses.cpp, frame_may_hold_gc_ref) gets a shape here that reaches a handle WITHOUT
// the obvious one (a plainly class-typed declared local assigned from `new`):
//
//   r1  the handle arrives only as a function's return value
//   r2  the handle is only read out of module-scope state into a frame local
//   r3  the handle only ever lives inside an aggregate frame local
//   r4  the handle is only reachable through a `ref` formal's activation
//   r5  the handle is held only by a fork child, which is its own coroutine
//
// Every one is held across a suspension while a filler process recycles freed
// lines and poisons them, so a frame the predicate wrongly skips reads back
// filler rather than its own value.
TEST_CASE("gc: the frame-registration predicate misses no way a frame holds a handle") {
    constexpr std::string_view src = R"(
        module m;
            class Box;
                int a, b, c, d;
                function new(int v); a=v; b=v+1; c=v+2; d=v+3; endfunction
                function int sum(); return a+b+c+d; endfunction
            endclass
            typedef struct { int tag; Box bx; } Wrap;
            bit clk = 0;
            Box shared;
            int r1, r2, r3, r4, r5;
            always #1 clk = ~clk;
            always @(negedge clk) begin
                for (int j = 0; j < 300; j++) begin
                    automatic Box k = new(-1);
                    if (k.a == 12345) $display("unreachable");
                end
            end
            function automatic Box make(int v); return new(v); endfunction
            always @(posedge clk) begin
                automatic Box fromfn = make(10);
                @(posedge clk);
                r1 = fromfn.sum();
            end
            always @(posedge clk) begin
                automatic Box loc = shared;
                @(posedge clk);
                if (loc != null) r2 = loc.sum();
            end
            always @(posedge clk) begin
                automatic Wrap w;
                w.tag = 1;
                w.bx  = new(20);
                @(posedge clk);
                r3 = w.bx.sum();
            end
            task automatic bump(ref int slot, Box keepalive);
                #2;
                slot = keepalive.sum();
            endtask
            always @(posedge clk) begin
                automatic Box t = new(30);
                bump(r4, t);
            end
            always @(posedge clk) begin
                fork
                    begin
                        automatic Box f = new(40);
                        #3;
                        r5 = f.sum();
                    end
                join
            end
            initial begin
                shared = new(50);
                #40;
                $display("%0d %0d %0d %0d %0d", r1, r2, r3, r4, r5);
                $finish;
            end
        endmodule
    )";
    const std::string expected = "46 206 86 126 166\n";
    check_cadences(src, expected);
    // As in the posedge case: no precise root designates r1/r3/r4/r5's objects, so
    // a run with no conservative pin did not reach them through a frame at all.
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
    CHECK(st.conservative_pins > 0);
}

// Worklist correctness. 256 links hang off one design-state handle, so marking
// must traverse the whole chain from a single root: the mark phase is an
// explicit bounded worklist and never recursion
// (garbage-collection.md), and a worklist with a fixed cap, a lost
// grey-object push, or a depth limit collects the tail of this chain. The walk
// is bounded at 4096 so a chain corrupted into a ring reports a wrong sum
// instead of hanging the suite.
TEST_CASE("gc: an object reachable only through a deep handle chain survives") {
    constexpr std::string_view src = R"(
        module m;
            class Link; int v; string tag; Link next; endclass
            class Junk; int v; string tag; endclass
            Link head;
            Junk sink;
            function automatic void build(input int n);
                Link cur;
                for (int i = 0; i < n; i++) begin
                    cur = new;
                    cur.v    = i;
                    cur.tag  = "link";
                    cur.next = head;
                    head     = cur;
                end
            endfunction
            function automatic int walk();
                Link cur;
                int  s = 0;
                cur = head;
                for (int i = 0; i < 4096 && cur != null; i++) begin
                    s   = s + cur.v;
                    cur = cur.next;
                end
                return s;
            endfunction
            bit clk;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(posedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            initial begin
                build(256);
                repeat (6) @(posedge clk);
                $display("%0d", walk());
            end
        endmodule
    )";
    check_cadences(src, "32640\n");
}

// A `ref` formal bound to a class property is a raw INTERIOR pointer into the
// object body that passes no witness chain -- a class body never moves, so
// nothing signals invalidation (F6, ir/llvm/StateLayout.cpp, ref_actual_arg). The task nulls
// the only precise root before suspending, so across the #20 the object is
// designated by nothing but that interior pointer, and keeping it alive is
// exactly rt_gc_find_object's interior resolution (Gc.h:244-250): a validator
// that only accepts object starts frees the object here.
//
// `v` is deliberately NOT the first property. rt_gc_find_object resolves an
// address strictly inside [start, start + size), so a ref to the property at
// offset 0 is bit-identical to the handle and would be resolved by any
// object-start check at all -- the case would look like it covered interior
// resolution while covering nothing. `head` pushes `v` off the object start.
//
// Honest limit: the caller's own frame is scanned conservatively, so if the
// backend spills the base handle while forming the argument, that spill is a
// second (ambiguous) root, and that one IS an object start. The case cannot
// prove which of the two saved the object; it can only fail loudly if neither
// does.
TEST_CASE("gc: an object reachable only through a ref into a class property survives") {
    constexpr std::string_view src = R"(
        module m;
            class Box;  int head; int v; string tag; endclass
            class Junk; int head; int v; string tag; endclass
            Box  boxed;
            Junk sink;
            int  observed = 0;
            function automatic void install(input int a);
                boxed = new;
                boxed.head = 32'h0BADF00D;
                boxed.v    = a;
                boxed.tag  = "ref-rooted";
            endfunction
            task automatic bump(ref int r);
                boxed = null;
                #20;
                r        = r + 1;
                observed = r;
            endtask
            initial begin
                for (int i = 0; i < 30; i++) begin
                    #1;
                    for (int k = 0; k < 64; k++) begin
                        sink = new;
                        sink.head = 32'h5A5A5A5A;
                        sink.v    = 32'h5A5A5A5A;
                        sink.tag  = "junk";
                    end
                end
            end
            initial begin
                install(41);
                bump(boxed.v);
                $display("%0d", observed);
            end
        endmodule
    )";
    check_cadences(src, "42\n");
}

// -- 3. Containers of class handles -------------------------------------------
//
// P4's subject (garbage-collection.md). A container's payload is malloc'd,
// not GC-heap memory, so no root path the collector had before this phase can
// reach the handles inside it: a precise root table describes state-buffer words,
// and a conservative frame scan finds only a pointer to a ring that
// rt_gc_find_object correctly rejects because it is not in a block. Handle-bearing
// containers are therefore walked precisely, from their handle through their
// element descriptor's new GC fields (Runtime.h:909-932).
//
// The question every case below is built around is which containers are ROOTS,
// which is decided purely by where the container's own storage lives
// (Gc.h:234-244):
//
//   design state, static class property  ->  a root, in the static table
//   frame local                          ->  a root while the activation lives,
//                                            rt_gc_container_add / _remove
//   class property                       ->  NOT a root: traced through the
//                                            owning object's rt_gc_map leaves
//
// One clotho-specific fact decides which row a declared local lands in, and it is
// not the `automatic` keyword: declare_local gives every procedural local static,
// signal-like storage (lower/Types.cpp), and a process has no frame of locals at all
// (ir/llvm/ProcessBodies.cpp, lower_group). So a container declared in an `always` block is a
// SignalSlot in the first row, and only a task's or function's locals, which do get
// real frame slots (build_frame_layout, ir/llvm/Subroutines.cpp), take the
// second.
//
// Both directions of getting that wrong are bugs, and they fail differently. A
// root that is missing frees live objects, so those cases run the devices --
// the Junk filler that recycles and poisons freed lines, and a `string` property
// that turns a wrong collection into an ASan heap-use-after-free rather than a
// value diff. A class-property container wrongly registered as a root leaks its
// whole subtree forever instead, which no output can show, so that direction is
// asserted on rt_gc_stats.

// A module-scope `Cell q[$]` puts the rt_queue itself in the design state buffer,
// so its storage is a root -- but the handles live in the malloc'd ring, one
// indirection past everything the root table describes. Nothing else
// designates these four objects: they are allocated and pushed inside a plain
// function, whose locals are on the native stack and therefore gone at the region
// boundary where the collection runs. A collector that registers
// state-resident containers but never walks one, or walks only q[0], hands the
// freed line straight back to the filler and reads 0x5A5A5A5A here.
TEST_CASE("gc: objects reachable only from a queue in design state survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Cell q[$];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                Cell c;
                for (int i = 0; i < 4; i++) begin
                    c = new;
                    c.v   = base + i;
                    c.tag = "queue-root";
                    q.push_back(c);
                end
            endfunction
            function automatic int total();
                int s = 0;
                foreach (q[i]) s = s + q[i].v;
                return s;
            endfunction
            initial begin
                install(11);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s %s", q.size(), total(), q[0].tag, q[3].tag);
            end
        endmodule
    )";
    const std::string expected = "4 50 queue-root queue-root\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// The same shape through a dynamic array, whose payload is a separate malloc'd
// block with its own descriptor (rt_elem_dynarr, Runtime.h:902). A walker written
// for the queue's ring and never wired to rt_dynarr passes the case above and
// frees every object here.
TEST_CASE("gc: objects reachable only from a dynamic array in design state survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Cell d[];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                Cell c;
                d = new[4];
                for (int i = 0; i < 4; i++) begin
                    c = new;
                    c.v   = base + i;
                    c.tag = "dynarr-root";
                    d[i]  = c;
                end
            endfunction
            function automatic int total();
                int s = 0;
                foreach (d[i]) s = s + d[i].v;
                return s;
            endfunction
            initial begin
                install(21);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s %s", d.size(), total(), d[0].tag, d[3].tag);
            end
        endmodule
    )";
    const std::string expected = "4 90 dynarr-root dynarr-root\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// And through an associative array, which is the one the other two walkers cannot
// be reused for: element payloads are one SlotVec heap block per entry and
// unordered_dense relocates them on rehash (runtime/AssocArray.cpp, AssocMap), so the walk
// has to go through rt_assoc_visit (Runtime.h:939-941) rather than over a
// contiguous span. A walker that treats the map as an array of stride-sized slots
// reads freed or unrelated memory and marks nothing that is here.
TEST_CASE("gc: objects reachable only from an associative array in design state survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Cell map[string];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                Cell c;
                for (int i = 0; i < 4; i++) begin
                    c = new;
                    c.v   = base + i;
                    c.tag = "assoc-root";
                    map[{"k", string'(48 + i)}] = c;
                end
            endfunction
            function automatic int total();
                int s = 0;
                foreach (map[k]) s = s + map[k].v;
                return s;
            endfunction
            initial begin
                install(31);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s", map.num(), total(), map["k0"].tag);
            end
        endmodule
    )";
    const std::string expected = "4 130 assoc-root\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// The other root storage class: a STATIC class property, which is its own storage
// block rather than the design state buffer (declare_static_prop,
// lower/Classes.cpp, lower_class_type) and reaches the collector through its own table entry. A
// container-root table emitted only for @clotho.state passes the three cases above
// and frees everything the UVM factory holds, which is exactly this shape.
TEST_CASE("gc: objects reachable only from a container in a static class property survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Factory;
                static Cell pool[string];
                static function void install(input int base);
                    Cell c;
                    for (int i = 0; i < 4; i++) begin
                        c = new;
                        c.v   = base + i;
                        c.tag = "static-assoc-root";
                        pool[{"p", string'(48 + i)}] = c;
                    end
                endfunction
                static function int total();
                    int s = 0;
                    foreach (pool[k]) s = s + pool[k].v;
                    return s;
                endfunction
            endclass
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            initial begin
                Factory::install(41);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s", Factory::pool.num(), Factory::total(),
                         Factory::pool["p0"].tag);
            end
        endmodule
    )";
    const std::string expected = "4 170 static-assoc-root\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// Methods of a package's classes, its functions and a module store in statics of the package. Their
// code is not in root's module, so it finds the flag and card bytes of a static through a constant. Each
// round stores new objects after collections have seen the static, so a store that the collector
// misses frees an object that is still used.
TEST_CASE("gc: objects reachable only from the statics of a package and its classes survive") {
    constexpr std::string_view src = R"(
        package pk;
            class Cell; int v; function new(int v); this.v = v; endfunction endclass
            class First; static Cell unrelated[$]; static Cell one; endclass
            Cell last;
            Cell shelf[string];
            Cell given[int];
            class Outside; static Cell queued[$]; static Cell latest; endclass
            class Store;
                static Cell queued[$];
                static Cell keyed[int];
                static Cell fixed[3];
                static Cell latest;
                static function void add(int v);
                    Cell c;
                    c = new(v);        queued.push_back(c);
                    c = new(v + 100);  keyed[v] = c;
                    c = new(v + 200);  fixed[v % 3] = c;
                    c = new(v + 300);  latest = c;
                endfunction
                static function int total();
                    int s = 0;
                    foreach (queued[i]) s += queued[i].v;
                    foreach (keyed[k]) s += keyed[k].v;
                    foreach (fixed[i]) if (fixed[i] != null) s += fixed[i].v;
                    return s + latest.v;
                endfunction
            endclass
            function automatic void put(int v);
                Cell c;
                c = new(v + 400);  last = c;
                c = new(v + 500);  shelf[$sformatf("k%0d", v)] = c;
            endfunction
            function automatic int total();
                int s = last.v;
                foreach (shelf[k]) s += shelf[k].v;
                return s;
            endfunction
            function automatic int from_module();
                int s = Outside::latest.v;
                foreach (Outside::queued[i]) s += Outside::queued[i].v;
                foreach (given[k]) s += given[k].v;
                return s;
            endfunction
        endpackage
        module m;
            pk::Cell sink;
            initial begin
                for (int v = 0; v < 6; v++) begin
                    pk::Store::add(v);
                    pk::put(v);
                    sink = new(v + 600);  pk::Outside::queued.push_back(sink);
                    sink = new(v + 700);  pk::Outside::latest = sink;
                    sink = new(v + 800);  pk::given[v] = sink;
                    for (int i = 0; i < 64; i++) sink = new(-1);
                    #1;
                end
                $display("%0d %0d %0d", pk::Store::total(), pk::total(), pk::from_module());
            end
        endmodule
    )";
    // 0 + ... + 5, the same + 6 * 100, 203 + 204 + 205, 305; 405, 15 + 6 * 500; and 705, 15 + 6 * 600, 15 + 6 * 800.
    const std::string expected = "1547 3420 9135\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// A container declared inside a process body. `automatic` does not put it in a
// coroutine frame -- per the header above it is signal storage, so it belongs to
// the static container table exactly like the module-scope cases. What `automatic`
// does buy is a per-entry re-default at the declaration point, which frees the
// previous ring and leaves an empty queue AT THE SAME ADDRESS.
//
// That is what this case is for. Registration is by address, so it has to hold
// across 16 activations each of which releases and re-fills the ring: a collector
// that dropped the table entry when a ring was freed, or that cached the ring
// pointer instead of re-reading the handle at every collection, frees objects the
// current activation is still holding. The module-scope cases cannot show that --
// their rings are built once.
//
// 32 objects rather than one, deliberately. The handles pass through this frame as
// SSA temporaries on their way into the ring, and a stale spill is a conservative
// root, so one or two may be pinned by accident; 32 cannot be, and the sum
// is over all of them. Reading only q[$] would let a spill mask a missing
// registration entirely -- the trap the design doc documents twice.
TEST_CASE("gc: objects reachable only from a queue local to a suspended process survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic Cell make(input int i);
                Cell c;
                c = new;
                c.v   = i;
                c.tag = "process-local-queue";
                return c;
            endfunction
            always @(posedge clk) begin
                automatic Cell q[$];
                automatic int  s = 0;
                for (int i = 1; i <= 32; i++) q.push_back(make(i));
                repeat (3) @(posedge clk);
                foreach (q[i]) s = s + q[i].v;
                $display("%0d %0d %s %s", q.size(), s, q[0].tag, q[31].tag);
            end
        endmodule
    )";
    // Four completed activations, as in the posedge case: the body consumes its
    // own trigger plus three more, and the clock has 16.
    const std::string line     = "32 528 process-local-queue process-local-queue\n";
    const std::string expected = line + line + line + line;
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// A blocking task is its own coroutine (setPresplitCoroutine at
// ir/llvm/Subroutines.cpp, declare_task) and its locals DO get real frame slots, so `Cell q[$]`
// here is the shape rt_gc_container_add / _remove exists for (Gc.h:265-268): the
// frame holds only a pointer to a malloc'd ring, which rt_gc_find_object rejects
// because it is not in a block, so scanning the frame conservatively cannot help
// and the container has to register itself as a root at element init and
// deregister at deinit. Nothing in the static table covers it, and the case above
// goes through that table instead -- so a build with no add/remove pair at all
// passes there and frees all 32 objects here. The suspension is a #delay rather
// than an edge, covering the other half of the quiescent-edge set (F1).
TEST_CASE("gc: objects reachable only from a queue local to a suspended task survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Junk sink;
            function automatic Cell make(input int i);
                Cell c;
                c = new;
                c.v   = i;
                c.tag = "task-queue-rooted";
                return c;
            endfunction
            task automatic hold(input int base);
                Cell q[$];
                int  s = 0;
                for (int i = 1; i <= 32; i++) q.push_back(make(base + i));
                #20;
                foreach (q[i]) s = s + q[i].v;
                $display("%0d %0d %s %s", q.size(), s, q[0].tag, q[31].tag);
            endtask
            initial begin
                for (int i = 0; i < 30; i++) begin
                    #1;
                    for (int k = 0; k < 64; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial hold(100);
        endmodule
    )";
    const std::string expected = "32 3728 task-queue-rooted task-queue-rooted\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// A container inside a class body is NOT a root (Gc.h:242-244): the queue's
// storage is inside the object, so it is reached by tracing the owning object's
// rt_gc_map leaf table (Gc.h:81-93) and stops being reached the moment that
// object dies. This is the case that requires the leaf table to be emitted for
// real -- P2 shipped `nleaves == 0` with the whole managed-property job left to
// the finalizer, and against that map these eight objects are unreachable from
// anything and get freed while `h` is alive and holding them.
TEST_CASE("gc: objects reachable only from a queue property of a live object survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell;   int v; string tag; endclass
            class Junk;   int v; string tag; endclass
            class Holder; string name; Cell q[$]; endclass
            Holder h;
            bit    clk;
            Junk   sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                Cell c;
                h = new;
                h.name = "holder";
                for (int i = 0; i < 8; i++) begin
                    c = new;
                    c.v   = base + i;
                    c.tag = "class-property-queue";
                    h.q.push_back(c);
                end
            endfunction
            function automatic int total();
                int s = 0;
                foreach (h.q[i]) s = s + h.q[i].v;
                return s;
            endfunction
            initial begin
                install(51);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s %s", h.q.size(), total(), h.name, h.q[7].tag);
            end
        endmodule
    )";
    const std::string expected = "8 436 holder class-property-queue\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// The mirror, and the direction with no observable symptom: when the OWNING object
// dies its container must stop keeping anything alive. 50 holders, each with a
// seven-element queue, all built in a plain function and unreachable the moment it
// returns -- 400 objects that must be reclaimed while the design runs.
//
// What this catches is the tempting shortcut of registering every handle-bearing
// container as a root when it acquires its first handle element: the queue inside
// a dead holder is then a root nothing ever removes, its seven cells are immortal,
// and objects_live climbs to the full 400. It tolerates one collection of lag --
// a holder collected in cycle N may only release its cells in N+1 -- which is
// sound, merely conservative, and is what the 32-object margin is for.
TEST_CASE("gc: the container of a dead object keeps nothing alive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell;   int v; string tag; endclass
            class Holder; string name; Cell q[$]; endclass
            int built = 0;
            function automatic void build_one(input int c);
                Holder h;
                Cell   e;
                h = new;
                h.name = "owner-that-dies";
                for (int i = 0; i < 7; i++) begin
                    e = new;
                    e.v   = c * 8 + i;
                    e.tag = "owned-by-a-dead-holder";
                    h.q.push_back(e);
                end
                built = built + 8;
            endfunction
            initial begin
                for (int c = 0; c < 50; c++) begin
                    build_one(c);
                    #1;
                end
                $display("built %0d", built);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "built 400\n", cadence_stress);
    // Negative space first: with no collection every bound below is vacuous.
    CHECK(st.collections >= 25u);
    CHECK(st.objects_allocated >= 400u);
    CHECK(st.finalized >= 350u);
    CHECK(st.objects_live <= 32u);
}

// Ring wraparound, which is the queue walker's one arithmetic obligation: the
// live elements occupy physical slots (head + i) mod cap (runtime/Containers.cpp, q_elem)
// and pop_front advances head rather than shifting (rt_queue_pop_front). The design
// forces the wrap rather than hoping for it: 16 pushes settle cap at 16 with
// head == 0 (growth linearises, q_reserve), 12 pop_fronts move head to
// 12 without dropping capacity, and the next 12 pushes fit without a grow -- so
// they land in physical slots 0..11 while the four survivors sit at 12..15.
//
// Those 12 wrapped elements are the only reference to their objects, and a walker
// that computes base + (head + i) * stride without the modulus does not see one of
// them: it walks off the end of the ring instead. The four unwrapped survivors are
// what keeps that from being a wholly-empty queue, so the case cannot pass by
// walking nothing.
TEST_CASE("gc: the queue walker follows ring wraparound") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Cell q[$];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void fill_and_wrap();
                Cell c;
                for (int i = 0; i < 16; i++) begin
                    c = new;
                    c.v   = 1000 + i;
                    c.tag = "pre";
                    q.push_back(c);
                end
                for (int i = 0; i < 12; i++) begin
                    c = q.pop_front();
                    c = null;
                end
                for (int i = 0; i < 12; i++) begin
                    c = new;
                    c.v   = i;
                    c.tag = "wrapped";
                    q.push_back(c);
                end
            endfunction
            function automatic int total();
                int s = 0;
                foreach (q[i]) s = s + q[i].v;
                return s;
            endfunction
            initial begin
                fill_and_wrap();
                repeat (6) @(posedge clk);
                $display("%0d %0d %s %s %s", q.size(), total(), q[0].tag, q[4].tag,
                         q[15].tag);
            end
        endmodule
    )";
    // 1012..1015 survive the pops (4054) plus the 12 wrapped 0..11 (66).
    const std::string expected = "16 4120 pre wrapped wrapped\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// An associative array KEYED by a class handle (LRM 7.8.3). The key is a strong
// reference and the collector has to decode it out of the normalized key bytes,
// which hold the object's identity number, big-endian (key_leaf_word,
// ir/llvm/AssocArrays.cpp; rt_gc_identity). This is the ONE-WORD case of the key
// shape: `{ handle }` (Runtime.h, rt_key_*). It is the only shape the
// deleted RT_ELEM_FLAG_KEY_HANDLE bit could express, so keeping it here is what pins
// that generalizing one flag into a shape did not cost the degenerate case. Here the
// VALUE is a plain int, so the key path is the only reference to any of these four
// objects and a collector that traces element payloads but not keys frees all of them.
//
// The readback is through first / next, so the case also pins that a key surviving
// collection is still a findable key: it is read back into `k` and dereferenced,
// which is a use-after-free on both its body and its `string` if it was freed.
TEST_CASE("gc: an object held only as an associative-array key survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            int  keyed[Cell];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                Cell c;
                for (int i = 0; i < 4; i++) begin
                    c = new;
                    c.v      = base + i;
                    c.tag    = "key-rooted";
                    keyed[c] = (base + i) * 2;
                end
            endfunction
            // Order-independent: 7.8.3 makes handle-key traversal order arbitrary,
            // so this sums over every entry rather than checking a sequence.
            function automatic int walk();
                Cell k;
                int  s = 0;
                if (keyed.first(k)) begin
                    s = s + k.v + keyed[k];
                    while (keyed.next(k)) s = s + k.v + keyed[k];
                end
                return s;
            endfunction
            function automatic string first_tag();
                Cell k;
                if (keyed.first(k)) return k.tag;
                return "none";
            endfunction
            initial begin
                install(61);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s", keyed.num(), walk(), first_tag());
            end
        endmodule
    )";
    const std::string expected = "4 750 key-rooted\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// The third element shape, between a bare handle and a nested container: an
// AGGREGATE element that holds a handle inside its byte image. Its descriptor
// lists that handle by its offset within the image, alongside the string leaf it
// already carried for deep-copy and free (Runtime.h:913-916) -- so this is the one
// case where `nhandles` and `leaves` describe the same element and both have to be
// right. A walker that only recognises a whole-element handle (offset 0, the shape
// of the four cases above) frees all four objects here; one that reads the handle
// at the wrong offset within the image marks `seq` or the rt_string as if it were
// a handle, which names no object, so it marks nothing.
TEST_CASE("gc: objects reachable only from a queue of structs holding handles survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { int seq; Cell c; string label; } Wrap;
            Wrap wq[$];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                Wrap w;
                for (int i = 0; i < 4; i++) begin
                    w.seq   = i;
                    w.c     = new;
                    w.c.v   = base + i;
                    w.c.tag = "aggregate-element";
                    w.label = "wrap";
                    wq.push_back(w);
                end
            endfunction
            function automatic int total();
                int s = 0;
                foreach (wq[i]) s = s + wq[i].c.v + wq[i].seq;
                return s;
            endfunction
            initial begin
                install(71);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s %s", wq.size(), total(), wq[0].label, wq[3].c.tag);
            end
        endmodule
    )";
    // 71..74 plus the four seq values.
    const std::string expected = "4 296 wrap aggregate-element\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// Nesting, three container levels deep: a queue of queues of dynamic arrays of
// handles (LRM 7.10 with 7.5). A nested container element carries no handle
// offsets of its own -- its handles are found by recursing through
// rt_elem_ops::inner (Runtime.h:913-919) -- so the 27 objects here are three
// `inner` hops from the design-state root. A depth-1 walk (only the outer queue's
// own element images) or a depth-2 one frees every one of them, which is what
// makes this a test of the walk being an explicit worklist rather than a
// hand-unrolled level or two.
//
// The rows are built in a plain function and pushed by value, so the deep copy in
// the outer queue is the only surviving reference: the local row containers are
// deinit'd at return, which also exercises the removal half of the frame-local
// registration on a container that held handles.
TEST_CASE("gc: objects reachable only through three levels of nested containers survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Cell nest[$][$][];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void build();
                Cell rowq[$][];
                Cell arr[];
                Cell c;
                for (int i = 0; i < 3; i++) begin
                    rowq.delete();
                    for (int j = 0; j < 3; j++) begin
                        arr = new[3];
                        for (int k = 0; k < 3; k++) begin
                            c = new;
                            c.v    = i * 9 + j * 3 + k;
                            c.tag  = "nested";
                            arr[k] = c;
                        end
                        rowq.push_back(arr);
                    end
                    nest.push_back(rowq);
                end
            endfunction
            function automatic int total();
                int s = 0;
                foreach (nest[i]) begin
                    foreach (nest[i][j]) begin
                        foreach (nest[i][j][k]) s = s + nest[i][j][k].v;
                    end
                end
                return s;
            endfunction
            initial begin
                build();
                repeat (6) @(posedge clk);
                $display("%0d %0d %0d %0d %s", nest.size(), nest[2].size(),
                         nest[2][2].size(), total(), nest[2][2][2].tag);
            end
        endmodule
    )";
    // 27 objects, values 0..26.
    const std::string expected = "3 3 3 351 nested\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// The shape this whole phase exists for: garbage-collection.md names the UVM
// component tree as the reason the collector has to walk containers at all, since
// uvm_component holds its children in an associative array of handles. Ten
// components: a root, three agents, two drivers each, every child holding its
// parent back, so the tree is one strongly-connected component whose every edge
// but the first is a class-property associative array.
//
// The survival half. `root` is the only root, and every other object is reached
// only by walking an assoc property of a live object -- rt_gc_map leaves into
// rt_assoc_visit, once per level. The walk also reads each grandchild's `parent`
// name back and adds a decisive 100000 if it does not match, so a collector that
// keeps the children alive but corrupts or misses the back edges is not a pass.
TEST_CASE("gc: a live UVM-shaped tree of assoc children stays reachable") {
    constexpr std::string_view src = R"(
        module m;
            class Junk; int id; string name; endclass
            class Comp;
                int    id;
                string name;
                Comp   parent;
                Comp   children[string];
                function automatic void add(input string n, input Comp c);
                    children[n] = c;
                    c.parent    = this;
                endfunction
            endclass
            Comp root;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.id   = 32'h5A5A5A5A;
                    sink.name = "junk";
                end
            end
            function automatic Comp mk(input int id, input string name);
                Comp c;
                c = new;
                c.id   = id;
                c.name = name;
                return c;
            endfunction
            function automatic void build_env();
                Comp agent, driver;
                root = mk(1, "root");
                for (int i = 0; i < 3; i++) begin
                    agent = mk(10 + i, {"agent", string'(48 + i)});
                    root.add(agent.name, agent);
                    for (int j = 0; j < 2; j++) begin
                        driver = mk(100 + i * 10 + j, {"driver", string'(48 + j)});
                        agent.add(driver.name, driver);
                    end
                end
            endfunction
            function automatic int walk();
                int s = root.id;
                foreach (root.children[n]) begin
                    s = s + root.children[n].id;
                    foreach (root.children[n].children[mm]) begin
                        s = s + root.children[n].children[mm].id;
                        if (root.children[n].children[mm].parent.name !=
                            root.children[n].name) s = s + 100000;
                    end
                end
                return s;
            endfunction
            initial begin
                build_env();
                repeat (6) @(posedge clk);
                $display("%0d %0d %s", root.children.num(), walk(),
                         root.children["agent2"].name);
            end
        endmodule
    )";
    // 1 + (10+11+12) + (100+101+110+111+120+121).
    const std::string expected = "3 697 agent2\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
}

// The reclamation half, and the gate on M4: drop the root of that tree and the
// whole subtree must go. Nothing here is observable to the design (LRM 8.4), so
// this is asserted on the collector's counters, with `collections` first so the
// bound cannot pass vacuously.
//
// Refcounting cannot reclaim any of it -- verilator#4651, quoted in the design doc: "Assuming
// each and every component references its children and parent, currently no
// uvm_components will ever be freed" -- and neither can a tracing collector whose
// container-root table wrongly contains `children`, which would make every tree
// ever built immortal. 30 trees of 10, so the bound is two orders of magnitude
// below the 300 allocated.
TEST_CASE("gc: a dropped UVM-shaped tree of assoc children is reclaimed") {
    constexpr std::string_view src = R"(
        module m;
            class Comp;
                int    id;
                string name;
                Comp   parent;
                Comp   children[string];
                function automatic void add(input string n, input Comp c);
                    children[n] = c;
                    c.parent    = this;
                endfunction
            endclass
            int built = 0;
            function automatic Comp mk(input int id, input string name);
                Comp c;
                c = new;
                c.id   = id;
                c.name = name;
                built  = built + 1;
                return c;
            endfunction
            function automatic void build_env();
                Comp root, agent, driver;
                root = mk(1, "root");
                for (int i = 0; i < 3; i++) begin
                    agent = mk(10 + i, {"agent", string'(48 + i)});
                    root.add(agent.name, agent);
                    for (int j = 0; j < 2; j++) begin
                        driver = mk(100 + i * 10 + j, {"driver", string'(48 + j)});
                        agent.add(driver.name, driver);
                    end
                end
            endfunction
            initial begin
                for (int c = 0; c < 30; c++) begin
                    build_env();
                    #1;
                end
                $display("built %0d", built);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "built 300\n", cadence_stress);
    CHECK(st.collections >= 15u);
    CHECK(st.objects_allocated >= 300u);
    // Every tree is garbage the instant build_env returns; only the last one can
    // still be live when the final collection runs.
    CHECK(st.finalized >= 260u);
    CHECK(st.objects_live <= 32u);
}

// The key shape P4 refused and this phase describes: an associative array whose KEY
// is an unpacked struct or fixed array CONTAINING a class handle. What replaced the
// one-bit RT_ELEM_FLAG_KEY_HANDLE is a SHAPE -- `nkeyshape` words in `keyshape`
// that say where the 8 big-endian bytes of each handle's identity number sit inside
// one normalized key span (Runtime.h, rt_key_*) -- so a handle at any offset, and several handles per
// key, are describable. The cases of this section are the fixed layouts; a key
// that holds a string or a container is at the end of this file.
//
// There are two independent ways to get the table wrong, and the cases below are
// chosen to separate them:
//
//   - stopping at offset 0, which is every walk a flag bit could describe. The
//     nonzero-offset and several-handles cases fail on it; the bare handle-key case
//     still passes, which is why that one alone proves nothing here.
//   - reusing the STORAGE offsets. An unpacked struct's storage is an LLVM struct
//     GEP'd by field index (agg_member, ir/llvm/Aggregates.cpp), so a handle member is
//     8-byte aligned and its predecessors are padded; the serialized span is
//     `ceil(W/8)` per leaf with no padding at all (containers.md, agg_key_bytes at
//     ir/llvm/AssocArrays.cpp, agg_key_bytes). The two agree only by accident, and the mixed-width
//     case exists to make them disagree by three bytes.
//
// Every case holds its objects ONLY in key bytes and runs the Junk filler, so an
// object the collector loses is recycled into 0x5A5A5A5A junk with a freed `string`.
// The readback then either sums junk or is an ASan use-after-free on the tag, instead
// of reading its own stale-but-intact value and passing.

// Offset 0, the entry the old flag bit could have described, but reached through the
// aggregate path: the span is 12 bytes, the handle is the first leaf, and the `int i`
// leaf behind it is what a walk that treats the whole span as one handle gets wrong.
TEST_CASE("gc: an object held only inside a struct assoc KEY survives (offset 0)") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { Cell c; int i; } k_t;
            int  keyed[k_t];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                k_t k;
                for (int i = 0; i < 4; i++) begin
                    k.c      = new;
                    k.c.v    = base + i;
                    k.c.tag  = "key-agg-0";
                    k.i      = i;
                    keyed[k] = (base + i) * 2;
                end
                k.c = null;
            endfunction
            // Order-independent: the handle is the FIRST leaf of the span, so 7.8.3's
            // "deterministic but arbitrary" handle ordering decides the traversal
            // order and this sums every entry rather than checking a sequence.
            function automatic int walk();
                k_t k;
                int s = 0;
                if (keyed.first(k)) begin
                    s = s + k.c.v + k.i + keyed[k];
                    while (keyed.next(k)) s = s + k.c.v + k.i + keyed[k];
                end
                return s;
            endfunction
            function automatic string first_tag();
                k_t k;
                if (keyed.first(k)) return k.c.tag;
                return "none";
            endfunction
            initial begin
                install(61);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s", keyed.num(), walk(), first_tag());
            end
        endmodule
    )";
    // Keys 61..64 (250), their `i` leaves 0..3 (6), their values 122..128 (500).
    const std::string expected = "4 756 key-agg-0\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    // Paired with the filler: without allocation churn "a lost object reads back as
    // poison" is a claim about a heap nothing ever recycled, and the survival above
    // could pass on a collector that freed the keys into untouched memory.
    CHECK(st.objects_allocated >= 512u);
}

// The case a flag bit could never express, and the most valuable one in the set: the
// handle is the SECOND leaf, at serialized offset 4 behind one `int`. Three distinct
// bugs land here. A walk that only knows offset 0 marks the `int i` bytes, which
// name no object, so it marks nothing. A walk off by one leaf reads the
// wrong 8 bytes for the same result. A walk on STORAGE offsets reads the 8 bytes at
// byte 8 -- the member's padded LLVM offset -- which run 4 past the end of a 12-byte
// span.
//
// The leading `int` also makes the traversal order deterministic (the handle bytes
// are never reached by the memcmp), so unlike the offset-0 case this one can name
// WHICH object it recovered at each end of the map.
TEST_CASE("gc: an object held only in a struct assoc KEY at a NONZERO offset survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { int i; Cell c; } k_t;
            int  keyed[k_t];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                k_t k;
                for (int i = 0; i < 4; i++) begin
                    k.i      = i;
                    k.c      = new;
                    k.c.v    = base + i;
                    k.c.tag  = "key-agg-nz";
                    keyed[k] = (base + i) * 2;
                end
                k.c = null;
            endfunction
            function automatic int walk();
                k_t k;
                int s = 0;
                if (keyed.first(k)) begin
                    s = s + k.c.v + keyed[k];
                    while (keyed.next(k)) s = s + k.c.v + keyed[k];
                end
                return s;
            endfunction
            // The leading int orders the span, so first / last name the i==0 and i==3
            // entries specifically: each end of the table's offset walk is checked by
            // dereferencing the handle it recovered, not by a sum that a single
            // surviving object could carry.
            function automatic int end_v(input bit want_last);
                k_t k;
                if (want_last) begin
                    if (keyed.last(k)) return k.c.v;
                end else if (keyed.first(k)) return k.c.v;
                return -1;
            endfunction
            function automatic string first_tag();
                k_t k;
                if (keyed.first(k)) return k.c.tag;
                return "none";
            endfunction
            initial begin
                install(71);
                repeat (6) @(posedge clk);
                $display("%0d %0d %0d %0d %s", keyed.num(), walk(), end_v(0), end_v(1),
                         first_tag());
            end
        endmodule
    )";
    // Keys 71..74 (290) plus their values 142..148 (580); ends are i==0 and i==3.
    const std::string expected = "4 870 71 74 key-agg-nz\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    CHECK(st.objects_allocated >= 512u);
}

// Two handles in ONE key, at serialized offsets 0 and 12 across a 20-byte span. A
// table that stops after its first entry keeps four objects and frees four, so the
// `b` half of every sum reads junk. The second offset is also where the storage
// layout diverges hardest: `Cell b` is at storage offset 16, past the padding after
// the `int i`, so a storage-offset walk reads 4 bytes of `b` and 4 bytes of nothing.
TEST_CASE("gc: several objects held only in the SAME struct assoc KEY survive") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { Cell a; int i; Cell b; } k_t;
            int  keyed[k_t];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                k_t k;
                for (int i = 0; i < 4; i++) begin
                    k.a      = new;
                    k.a.v    = base + i;
                    k.a.tag  = "key-a";
                    k.i      = i;
                    k.b      = new;
                    k.b.v    = base + 100 + i;
                    k.b.tag  = "key-b";
                    keyed[k] = i;
                end
                k.a = null;
                k.b = null;
            endfunction
            // Order-independent again: `a` leads the span (7.8.3). Both handles are
            // dereferenced per entry, so losing either half is a wrong sum or an ASan
            // report, never a silent pass.
            function automatic int walk();
                k_t k;
                int s = 0;
                if (keyed.first(k)) begin
                    s = s + k.a.v + k.b.v + k.i + keyed[k];
                    while (keyed.next(k)) s = s + k.a.v + k.b.v + k.i + keyed[k];
                end
                return s;
            endfunction
            function automatic string tag_of(input bit second);
                k_t k;
                if (!keyed.first(k)) return "none";
                if (second) return k.b.tag;
                return k.a.tag;
            endfunction
            initial begin
                install(81);
                repeat (6) @(posedge clk);
                $display("%0d %0d %s %s", keyed.num(), walk(), tag_of(0), tag_of(1));
            end
        endmodule
    )";
    // a: 81..84 (330); b: 181..184 (730); `i` leaves and values both 0..3 (6 each).
    const std::string expected = "4 1072 key-a key-b\n";
    check_cadences(src, expected);
    // Every collection full, so the count below is of the whole heap whichever
    // collection came last.
    const rt_gc_stats st = run_stats(src, expected, cadence_stress, nursery_bytes_small, 1);
    CHECK(st.collections > 0u);
    CHECK(st.objects_allocated >= 512u);
    // Eight key-only objects, not four: a table truncated to one entry would keep
    // exactly half of them, and this is the count that says so.
    CHECK(st.objects_live >= 8u);
}

// Depth-first leaf order, through a fixed unpacked ARRAY and then a nested STRUCT:
// the span is pre[0], pre[1], pre[2], in.c, in.tail, so the handle is at serialized
// offset 3. Nothing about that offset is guessable from the type's shape -- it is
// three `byte` leaves of an array, which the shape walk has to enter and stride
// through at 1 byte per element (key_shape, ir/llvm/GcEmit.cpp).
// Storage puts `pre` in bytes 0..2 and then aligns `in` to 8, so a storage-offset
// walk starts on byte 8 of a 15-byte span -- inside it, past the handle, and running
// one byte off the end.
TEST_CASE("gc: a handle nested under an array and a struct inside an assoc KEY survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { Cell c; int tail; } in_t;
            typedef struct { byte pre[3]; in_t in; } k_t;
            int  keyed[k_t];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                k_t k;
                for (int i = 0; i < 4; i++) begin
                    k.pre[0]   = i;
                    k.pre[1]   = i + 10;
                    k.pre[2]   = i + 20;
                    k.in.c     = new;
                    k.in.c.v   = base + i;
                    k.in.c.tag = "nested-a";
                    k.in.tail  = i * 2;
                    keyed[k]   = base + i;
                end
                k.in.c = null;
            endfunction
            function automatic int walk();
                k_t k;
                int s = 0;
                if (keyed.first(k)) begin
                    s = s + k.in.c.v + k.in.tail + keyed[k];
                    while (keyed.next(k)) s = s + k.in.c.v + k.in.tail + keyed[k];
                end
                return s;
            endfunction
            // pre[0] leads the span, so the order is deterministic and `first` is the
            // i==0 entry. Reading pre[2] back as well pins that the leaves BEHIND the
            // handle still round-trip through denormalize_agg_key: an offset walk that
            // is right about the handle but wrong about the span length would be
            // marking bytes that belong to a different leaf.
            function automatic int first_pre2();
                k_t k;
                if (keyed.first(k)) return k.pre[2];
                return -1;
            endfunction
            function automatic int first_v();
                k_t k;
                if (keyed.first(k)) return k.in.c.v;
                return -1;
            endfunction
            function automatic string first_tag();
                k_t k;
                if (keyed.first(k)) return k.in.c.tag;
                return "none";
            endfunction
            initial begin
                install(111);
                repeat (6) @(posedge clk);
                $display("%0d %0d %0d %0d %s", keyed.num(), walk(), first_v(),
                         first_pre2(), first_tag());
            end
        endmodule
    )";
    // Keys 111..114 (450), tails 0/2/4/6 (12), values 111..114 (450); first is i==0.
    const std::string expected = "4 912 111 20 nested-a\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    CHECK(st.objects_allocated >= 512u);
}

// The other nesting direction: a fixed unpacked array OF HANDLES, inside a nested
// struct, behind an int. The span is lead, in.pair[0], in.pair[1], in.tag_id, so the
// shape has two handles at 4 and 12 and the walk has to stride the array by 8
// (key_shape, ir/llvm/GcEmit.cpp) rather than by the element's
// storage size. Storage would say 8 and 16.
TEST_CASE("gc: an assoc KEY holding a fixed array of handles keeps every element") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { Cell pair[2]; int tag_id; } pr_t;
            typedef struct { int lead; pr_t in; } k_t;
            int  keyed[k_t];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                k_t k;
                for (int i = 0; i < 4; i++) begin
                    k.lead            = i;
                    k.in.pair[0]      = new;
                    k.in.pair[0].v    = base + i;
                    k.in.pair[0].tag  = "pair-a";
                    k.in.pair[1]      = new;
                    k.in.pair[1].v    = base + 50 + i;
                    k.in.pair[1].tag  = "pair-b";
                    k.in.tag_id       = i * 3;
                    keyed[k]          = i;
                end
                k.in.pair[0] = null;
                k.in.pair[1] = null;
            endfunction
            function automatic int walk();
                k_t k;
                int s = 0;
                if (keyed.first(k)) begin
                    s = s + k.in.pair[0].v + k.in.pair[1].v + k.in.tag_id + keyed[k];
                    while (keyed.next(k))
                        s = s + k.in.pair[0].v + k.in.pair[1].v + k.in.tag_id + keyed[k];
                end
                return s;
            endfunction
            function automatic int first_v();
                k_t k;
                if (keyed.first(k)) return k.in.pair[0].v;
                return -1;
            endfunction
            // The SECOND array element specifically: a walk that enters the array but
            // does not stride it emits one offset and frees four objects, all of them
            // pair[1], which is the only leaf this reads.
            function automatic string second_tag();
                k_t k;
                if (keyed.first(k)) return k.in.pair[1].tag;
                return "none";
            endfunction
            initial begin
                install(91);
                repeat (6) @(posedge clk);
                $display("%0d %0d %0d %s", keyed.num(), walk(), first_v(), second_tag());
            end
        endmodule
    )";
    // pair[0]: 91..94 (370); pair[1]: 141..144 (570); tag_ids 0/3/6/9 (18); values 6.
    const std::string expected = "4 964 91 pair-b\n";
    check_cadences(src, expected);
    // Every collection full, as above.
    const rt_gc_stats st = run_stats(src, expected, cadence_stress, nursery_bytes_small, 1);
    CHECK(st.collections > 0u);
    CHECK(st.objects_allocated >= 512u);
    CHECK(st.objects_live >= 8u);
}

// The case that separates a SERIALIZED offset walk from a STORAGE one, and the only
// case in the set that a walk passing all of the above can still fail. Three integral
// leaves of different widths sit ahead of the handle:
//
//   leaf          width   serialized bytes   serialized offset   storage offset
//   byte b          8            1                   0                 0
//   shortint s     16            2                   1                 2
//   bit [12:0] w   13            2                   3                 4
//   Cell c         64            8                   5                 8
//
// `ceil(W/8)` per leaf with no padding (containers.md) puts the handle at 5; the
// LLVM struct layout agg_member GEPs (ir/llvm/Aggregates.cpp) puts the member at 8,
// three bytes later, because `shortint` is 2-aligned and the handle is 8-aligned.
// A walk reusing the storage offsets reads bytes 8..15 of a 13-byte span: the tail of
// the handle plus three bytes off the end, which marks nothing and frees the object.
TEST_CASE("gc: an assoc KEY handle behind mixed-width leaves uses SERIALIZED offsets") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { byte b; shortint s; bit [12:0] w; Cell c; } k_t;
            int  keyed[k_t];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void install(input int base);
                k_t k;
                for (int i = 0; i < 4; i++) begin
                    k.b      = i;
                    k.s      = 1000 + i;
                    k.w      = 13'h1000 + i;
                    k.c      = new;
                    k.c.v    = base + i;
                    k.c.tag  = "mixed-width";
                    keyed[k] = base + i;
                end
                k.c = null;
            endfunction
            function automatic int walk();
                k_t k;
                int s = 0;
                if (keyed.first(k)) begin
                    s = s + k.c.v + keyed[k];
                    while (keyed.next(k)) s = s + k.c.v + keyed[k];
                end
                return s;
            endfunction
            // `b` leads, so `first` is the i==0 entry. Its narrow leaves are read back
            // too: they are the ones whose serialized widths place the handle, so a
            // wrong `s` or `w` here says the span itself was laid out differently than
            // the offsets in the table assume, which is the same bug seen upstream.
            function automatic int first_of(input int which);
                k_t k;
                if (!keyed.first(k)) return -1;
                if (which == 0) return k.c.v;
                if (which == 1) return k.s;
                return k.w;
            endfunction
            function automatic string first_tag();
                k_t k;
                if (keyed.first(k)) return k.c.tag;
                return "none";
            endfunction
            initial begin
                install(101);
                repeat (6) @(posedge clk);
                $display("%0d %0d %0d %0d %0d %s", keyed.num(), walk(), first_of(0),
                         first_of(1), first_of(2), first_tag());
            end
        endmodule
    )";
    // Keys 101..104 (410) plus values 101..104 (410); first is b==0, s==1000, w==4096.
    const std::string expected = "4 820 101 1000 4096 mixed-width\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    CHECK(st.objects_allocated >= 512u);
}

// -- 4. Cycles are collected --------------------------------------------------
//
// The case reference counting cannot handle, and the reason the design doc rejects it:
// verilator#4651 records exactly this shape leaking forever under intrusive
// refcounting. Asserting the printed output is not enough here -- the design
// cannot see reclamation -- so these two assert on the collector's own counters.
// `finalized` counts only finalizers run by a COLLECTION, so it is a direct
// count of objects reclaimed while the design was running.

// A two-object cycle per iteration, built in a plain FUNCTION so both handles
// die with the native stack frame and the pair is genuinely unreachable at the
// next safepoint. 60 pairs are dropped; a collector that traces from roots
// reclaims all but the newest, a refcounting one reclaims none.
TEST_CASE("gc: a dropped parent-child cycle is reclaimed") {
    constexpr std::string_view src = R"(
        module m;
            class Node; int v; string tag; Node peer; endclass
            int built = 0;
            function automatic void make_cycle(input int i);
                Node a, b;
                a = new; a.v =  i; a.tag = "parent";
                b = new; b.v = -i; b.tag = "child";
                a.peer = b;
                b.peer = a;
                built  = built + 1;
            endfunction
            initial begin
                for (int i = 0; i < 60; i++) begin
                    make_cycle(i);
                    #1;
                end
                $display("built %0d", built);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "built 60\n", cadence_stress);
    // Negative space first: with no collection every bound below is vacuous.
    CHECK(st.collections >= 1u);
    CHECK(st.objects_allocated >= 120u);
    // 120 objects built, all garbage the instant make_cycle returns. The margin
    // covers the newest pair (live when the last collection ran) and any pair a
    // stale conservative frame slot still designates.
    CHECK(st.finalized >= 100u);
    CHECK(st.objects_live <= 24u);
}

// The UVM shape: a component holds its children and every child holds its
// parent, so the whole subtree is one strongly-connected component with a second
// path to `leaf_b` for good measure ("Assuming each and every component
// references its children and parent, currently no uvm_components will ever be
// freed" -- verilator#4651, quoted in garbage-collection.md). Dropping the
// root must reclaim all four, not three.
TEST_CASE("gc: a dropped UVM-shaped component subtree is reclaimed") {
    constexpr std::string_view src = R"(
        module m;
            class Component;
                string    name;
                Component parent;
                Component child_a;
                Component child_b;
            endclass
            int built = 0;
            function automatic void build_env();
                Component root, agent, driver, monitor;
                root    = new; root.name    = "root";
                agent   = new; agent.name   = "agent";
                driver  = new; driver.name  = "driver";
                monitor = new; monitor.name = "monitor";
                root.child_a   = agent;   agent.parent   = root;
                agent.child_a  = driver;  driver.parent  = agent;
                agent.child_b  = monitor; monitor.parent = agent;
                root.child_b   = monitor;
                built = built + 4;
            endfunction
            initial begin
                for (int i = 0; i < 30; i++) begin
                    build_env();
                    #1;
                end
                $display("built %0d", built);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "built 120\n", cadence_stress);
    CHECK(st.collections >= 1u);
    CHECK(st.objects_allocated >= 120u);
    CHECK(st.finalized >= 100u);
    CHECK(st.objects_live <= 24u);
}

// -- 5. Steady state ----------------------------------------------------------
//
// The `churn` shape from garbage-collection.md: N allocated per cycle, M
// kept live. This is what P1's acceptance criterion means by "reaches
// steady-state RSS instead of growing linearly", measured on the
// collector's own live count rather than on process RSS -- RSS is not a usable
// in-test signal here, because a sanitizer build's quarantine holds freed
// memory and would report growth for a heap that is being reclaimed correctly.

// 16 allocated per cycle for 200 cycles with a 4-deep shift register of
// survivors. Under stress a collection runs at every cycle, so the live count is
// the shift register plus whatever one cycle's garbage a conservative frame slot
// still designates -- two orders of magnitude below the 3200 allocated. A
// collector that reclaims nothing reports objects_live == objects_allocated.
TEST_CASE("gc: a churn loop with a bounded live set does not grow without bound") {
    constexpr std::string_view src = R"(
        module m;
            class Item; int v; string tag; endclass
            Item live0, live1, live2, live3;
            function automatic void one_cycle(input int c);
                Item fresh;
                for (int i = 0; i < 16; i++) begin
                    fresh = new;
                    fresh.v   = c * 16 + i;
                    fresh.tag = "churn";
                end
                live3 = live2;
                live2 = live1;
                live1 = live0;
                live0 = fresh;
            endfunction
            initial begin
                for (int c = 0; c < 200; c++) begin
                    one_cycle(c);
                    #1;
                end
                $display("%0d %0d %0d %0d", live0.v, live1.v, live2.v, live3.v);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "3199 3183 3167 3151\n", cadence_stress);
    CHECK(st.collections >= 100u);
    CHECK(st.objects_allocated >= 3200u);
    // 4 kept live, so 64 is a 16x margin and still 50x below the allocation
    // count. bytes_live is the same statement in the unit the design doc phrases it in.
    CHECK(st.objects_live <= 64u);
    CHECK(st.bytes_live <= 64u * 1024u);
}

// The same design under the ordinary cadence, which is what every run gets
// without `--gc-stress`: collection is due only when the nursery budget is spent,
// so the bound is looser by construction -- one budget of garbage may accumulate
// between collections. What this case adds over the stress one is that the BUDGET
// path fires at all. With the 8 MiB default it would not, which is what
// nursery_bytes_small exists for.
TEST_CASE("gc: the nursery budget path bounds the live set") {
    constexpr std::string_view src = R"(
        module m;
            class Item; int v; string tag; endclass
            Item live0, live1, live2, live3;
            function automatic void one_cycle(input int c);
                Item fresh;
                for (int i = 0; i < 16; i++) begin
                    fresh = new;
                    fresh.v   = c * 16 + i;
                    fresh.tag = "churn";
                end
                live3 = live2;
                live2 = live1;
                live1 = live0;
                live0 = fresh;
            endfunction
            initial begin
                for (int c = 0; c < 400; c++) begin
                    one_cycle(c);
                    #1;
                end
                $display("%0d %0d %0d %0d", live0.v, live1.v, live2.v, live3.v);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "6399 6383 6367 6351\n", cadence_ordinary);
    CHECK(st.collections >= 3u);
    CHECK(st.objects_allocated >= 6400u);
    // A 32 KiB budget holds well under a thousand of these objects, so a live
    // count near the 6400 allocated means nothing is being reclaimed.
    CHECK(st.objects_live <= 2048u);
}

// -- 6. Finalization frees managed properties ---------------------------------

// The documented second-order leak: because a class body is never freed today,
// every string, queue, dynamic array and associative array INSIDE an object
// leaks its own heap too -- emit_class_body_init (ir/llvm/Aggregates.cpp) has
// no matching emit_agg_deinit call anywhere (garbage-collection.md). The fix
// is the per-class finalizer at Gc.h:91, which is that same deinit walk run at
// sweep, and `finalized` counts the objects it ran for.
//
// Each Rec owns two independent managed buffers (a string too long for any
// small-string optimisation, and a 32-element queue), so 800 uncounted objects
// here would be 1600 leaked buffers. The counter is the portable oracle; the
// end-to-end one is LeakSanitizer with the ASAN_OPTIONS=detect_leaks=0 override
// at data_model_test.cpp:701-705 deleted, which is P1's own acceptance criterion
// and a suite-level change, not something this case can assert.
TEST_CASE("gc: finalizers run for the managed properties of collected objects") {
    constexpr std::string_view src = R"(
        module m;
            class Rec;
                string name;
                int    log[$];
            endclass
            int made = 0;
            function automatic void churn(input int c);
                Rec r;
                for (int i = 0; i < 8; i++) begin
                    r = new;
                    r.name = "a-name-far-too-long-to-live-anywhere-but-its-own-heap-buffer";
                    for (int k = 0; k < 32; k++) r.log.push_back(c * 32 + k);
                    made = made + 1;
                end
            endfunction
            initial begin
                for (int c = 0; c < 100; c++) begin
                    churn(c);
                    #1;
                end
                $display("made %0d", made);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "made 800\n", cadence_stress);
    CHECK(st.collections >= 50u);
    CHECK(st.objects_allocated >= 800u);
    // Every Rec is garbage the moment churn() returns; only the final cycle's
    // eight can still be live when the last collection runs.
    CHECK(st.finalized >= 700u);
    CHECK(st.objects_live <= 32u);
}

// -- 7. Generational collection -----------------------------------------------
//
// garbage-collection.md. A young collection marks from the roots plus the
// remembered set and treats an OLD object as live WITHOUT tracing into it
// (Gc.h:359-363). That stop is the point of the phase, and it is also the one way
// a collector can lose a live object with every root correctly registered: the
// old -> young edge is invisible to a young mark, and the inlined write barrier
// (Gc.h:98-108) is the only thing that reports one.
//
// Two devices on top of the filler and `string` property:
//
//   - `remembered > 0`, in every retention case here. A young collection that
//     reached the object through a root retains it with the barrier deleted, so
//     without this pair the case stops testing what it names -- the same argument
//     as the `conservative_pins` assertion the frame cases carry (:427-432).
//   - `full_every_never`, which pins the collection KINDS. The first collection is
//     unconditionally full (nothing is OLD yet, so it costs what a young one
//     costs, and it is what first derives the old population), so a young-only run
//     reports `full_collections == 1`. Asserting exactly 1 is the load-bearing
//     part: it says no full collection ran after the store under test, and a full
//     one there would trace the owner and mask a missing barrier entirely. That is
//     also why stress is the wrong cadence for a barrier claim -- it
//     alternates young and full by design (the last case below), so the very next
//     collection after any store traces the whole heap.

// The barrier, in the smallest shape that needs it. `owner` is a module-scope
// handle, so it is a precise root scanned at every collection, young or full, and
// it is OLD from the first collection onwards. `attach` then stores a FRESH object
// into its `leaf` property and drops the only other reference, so from that
// instant the fresh object is designated by exactly one word in the entire
// process -- a property slot inside a promoted object -- and a young collection
// that does not consult the remembered set never looks at that word.
//
// The store is inside a FUNCTION for the same reason the other cases put one there: a
// handle in the calling process's coroutine frame is conservatively pinned,
// which would keep the fresh object alive through any number of young
// collections and let this case pass with the barrier deleted. `attach`'s locals
// live on the machine stack of a call that has already returned by the time the
// process next reaches a region boundary, so nothing pins them.
//
// Failure mode without the barrier: the young collection frees the fresh object
// while `owner.leaf` still points at it, the filler is handed the line straight
// back, and the $display prints 1515870810 junk instead of 4242 fresh-into-old.
TEST_CASE("gc: a fresh object stored into a promoted object survives a young collection") {
    constexpr std::string_view src = R"(
        module m;
            class Leaf; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Node; int id; string name; Leaf leaf; endclass
            Node owner;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 96; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 128; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void attach(input Node o, input int v);
                Leaf f;
                f = new;
                f.v    = v;
                f.tag  = "fresh-into-old";
                o.leaf = f;
                f      = null;
            endfunction
            initial begin
                owner      = new;
                owner.id   = 7;
                owner.name = "long-lived-owner";
                repeat (16) @(posedge clk);
                attach(owner, 4242);
                repeat (16) @(posedge clk);
                $display("%0d %0d %s", owner.id, owner.leaf.v, owner.leaf.tag);
            end
        endmodule
    )";
    const std::string expected = "7 4242 fresh-into-old\n";
    check_cadences(src, expected);
    // Young-only: after the mandatory first collection nothing traces `owner`
    // again, so the remembered set is the sole path to the fresh object.
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    // `owner` was already OLD when attach stored into it -- otherwise a young
    // collection would have traced it as an ordinary young object and the
    // retention above would say nothing about the barrier.
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
    // And under stress, where the barrier runs against a collection at every
    // region boundary rather than one per spent nursery.
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    // `remembered` is not asserted here: with a collection at every allocation the owner
    // is found on the stack and re-logged by the collector before the store, so the
    // barrier finds it logged. The young-only leg above is the barrier's own test.
}

// The same edge through a QUEUE property, which is the shape UVM has: a component
// holding a queue of transactions it was handed. The queue's payload is malloc'd
// rather than GC-heap memory, so there is no GC object at the store's
// destination to log at all -- what has to be remembered is the OWNER, and the
// young collection then re-walks its leaf table (Gc.h:122-126) to find the
// element. A barrier keyed on the destination address, which is the natural
// reading of "a store into a heap object", logs nothing here.
//
// Failure mode: the pushed object is reachable only from a malloc'd ring that no
// young root path visits; the next young collection frees it, the filler poisons
// the line, and the element reads back 1515870810 junk.
TEST_CASE("gc: a fresh object pushed into a queue property of a promoted object survives") {
    constexpr std::string_view src = R"(
        module m;
            class Item; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Bag;  string name; Item q[$]; endclass
            Bag  bag;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 96; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 128; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void stash(input Bag b, input int base);
                Item a;
                for (int i = 0; i < 3; i++) begin
                    a     = new;
                    a.v   = base + i;
                    a.tag = "queued-into-old";
                    b.q.push_back(a);
                end
                a = null;
            endfunction
            function automatic int total();
                int s = 0;
                foreach (bag.q[i]) s = s + bag.q[i].v;
                return s;
            endfunction
            initial begin
                bag      = new;
                bag.name = "long-lived-bag";
                repeat (16) @(posedge clk);
                stash(bag, 300);
                repeat (16) @(posedge clk);
                $display("%0d %0d %s %s", bag.q.size(), total(), bag.name, bag.q[2].tag);
            end
        endmodule
    )";
    const std::string expected = "3 903 long-lived-bag queued-into-old\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    // No `remembered` assertion under stress; see the first of these cases.
}

// And through an ASSOCIATIVE ARRAY property -- the config-DB shape, and the one
// the queue walker cannot be reused for: an entry's payload is its own slot-vector
// block and the map moves those as it grows, so the walk goes through
// rt_assoc_visit (Runtime.h:939-941) rather than over a contiguous span (:793-798).
// Runtime.h:874-877 licenses element relocation by raw memcpy with no descriptor
// involvement at all, which is why the design doc's card-marking sketch preferred
// a range mark over an owner identity. An owner-remembering barrier is sound
// against that only because the owner is re-walked from scratch at the young
// collection; nothing about where the handle was stored is retained.
//
// Failure mode: as the queue case, plus the one specific to growth -- anything
// remembered by destination address rather than by owner aims into a released
// slot block by the time the collection reads it.
TEST_CASE("gc: a fresh object mapped into an assoc property of a promoted object survives") {
    constexpr std::string_view src = R"(
        module m;
            class Item; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Bag;  string name; Item m[int]; endclass
            Bag  bag;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 96; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 128; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            // Twelve entries rather than one, for two reasons: the map grows
            // several times over that range, so the payloads the collection must
            // reach are not the ones the stores wrote into; and only the FIRST
            // store finds the barrier's inline test true, because it sets LOGGED
            // (Gc.h:98-108). The other eleven objects are reachable only because
            // the one remembered owner is re-walked in full, which is the property
            // an owner-remembering barrier stands or falls on.
            function automatic void stash(input Bag b, input int base);
                Item c;
                for (int k = 0; k < 12; k++) begin
                    c        = new;
                    c.v      = base + k;
                    c.tag    = "mapped-into-old";
                    b.m[k*7] = c;
                end
                c = null;
            endfunction
            // Indexed rather than `foreach`: the keys are known, so this reads
            // every entry the collector had to keep without depending on the
            // iteration order of a map property.
            function automatic int total();
                int s = 0;
                for (int k = 0; k < 12; k++) s = s + bag.m[k*7].v;
                return s;
            endfunction
            initial begin
                bag      = new;
                bag.name = "long-lived-bag";
                repeat (16) @(posedge clk);
                stash(bag, 500);
                repeat (16) @(posedge clk);
                $display("%0d %0d %s %s", bag.m.num(), total(), bag.m[0].tag, bag.m[77].tag);
            end
        endmodule
    )";
    // 12 entries, values 500..511: 12*500 + (0+..+11).
    const std::string expected = "12 6066 mapped-into-old mapped-into-old\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    // No `remembered` assertion under stress; see the first of these cases.
}

// The container shape where the value path proves nothing: an assoc PROPERTY whose
// KEY is a class handle and whose value is a plain int (the bare handle-key case is
// the same map in design state). The four fresh objects exist nowhere but in the
// normalized key bytes of entries inside a promoted object, so a young collection
// reaches them only by remembering the owner and then walking the key shape
// -- here in its one-word form, `{ handle }` (Runtime.h, rt_key_*) --
// during its leaf walk. This case pins that walk, not the key's own barrier: the
// int value store logs the owner as every store through one does, so the barrier
// beside the key write is pinned by the string-valued case at the end of this file.
//
// Failure mode: all four keys are freed while the map still holds them; the filler
// recycles the lines, and the first/next readback either sums 0x5A5A5A5A values or
// dereferences a freed `string` under ASan.
TEST_CASE("gc: an object held only as an assoc KEY inside a promoted object survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Bag;  string name; int keyed[Cell]; endclass
            Bag  bag;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 96; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 128; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void stash(input Bag b, input int base);
                Cell c;
                for (int i = 0; i < 4; i++) begin
                    c          = new;
                    c.v        = base + i;
                    c.tag      = "key-into-old";
                    b.keyed[c] = (base + i) * 2;
                end
                c = null;
            endfunction
            // Order-independent, as :1224-1225: 7.8.3 leaves handle-key traversal
            // order arbitrary, so this sums every entry rather than a sequence.
            function automatic int walk();
                Cell k;
                int  s = 0;
                if (bag.keyed.first(k)) begin
                    s = s + k.v + bag.keyed[k];
                    while (bag.keyed.next(k)) s = s + k.v + bag.keyed[k];
                end
                return s;
            endfunction
            function automatic string first_tag();
                Cell k;
                if (bag.keyed.first(k)) return k.tag;
                return "none";
            endfunction
            initial begin
                bag      = new;
                bag.name = "long-lived-bag";
                repeat (16) @(posedge clk);
                stash(bag, 61);
                repeat (16) @(posedge clk);
                $display("%0d %0d %s", bag.keyed.num(), walk(), first_tag());
            end
        endmodule
    )";
    // Keys 61..64 (250) plus their values 122..128 (500).
    const std::string expected = "4 750 key-into-old\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    // No `remembered` assertion under stress; see the first of these cases.
}

// The generational case for the key TABLE rather than for its one-entry form: the
// promoted-owner shape directly above, but the key is an unpacked struct whose handle
// sits at serialized offset 4 instead of a bare handle at 0. Both halves have to work
// at once, and each fails differently. The owner has to be logged at an assignment
// that writes no handle anywhere -- one is HASHED into the key span -- and then the
// young collection's re-walk of that single remembered owner has to decode the handle
// back out of the span at the offset the shape names. A walk that reads
// offset 0 (the flag-bit shape) or offset 8 (the member's storage offset) marks
// nothing, because the `int i` bytes name no object and neither does the
// past-the-end read. The int value store logs the owner here, so the barrier
// beside the key write (ir/llvm/AssocArrays.cpp, assoc_elem_lvalue) is pinned by
// the string-valued case at the end of this file instead.
//
// full_every_never is what makes this a statement about the YOUNG path: under a run
// with full collections in it, a full trace reaches the map from the root a safepoint
// or two after the store and would mask both failures at once.
TEST_CASE("gc: a struct assoc KEY holding a handle inside a promoted object survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { int i; Cell c; } k_t;
            class Bag;  string name; int keyed[k_t]; endclass
            Bag  bag;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 96; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 128; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void stash(input Bag b, input int base);
                k_t k;
                for (int i = 0; i < 4; i++) begin
                    k.i        = i;
                    k.c        = new;
                    k.c.v      = base + i;
                    k.c.tag    = "key-agg-old";
                    b.keyed[k] = (base + i) * 2;
                end
                k.c = null;
            endfunction
            function automatic int walk();
                k_t k;
                int s = 0;
                if (bag.keyed.first(k)) begin
                    s = s + k.c.v + bag.keyed[k];
                    while (bag.keyed.next(k)) s = s + k.c.v + bag.keyed[k];
                end
                return s;
            endfunction
            // The leading int orders the span, so unlike the bare handle-key case
            // above this one can name the object it recovered: `first` is i==0.
            function automatic int first_v();
                k_t k;
                if (bag.keyed.first(k)) return k.c.v;
                return -1;
            endfunction
            function automatic string first_tag();
                k_t k;
                if (bag.keyed.first(k)) return k.c.tag;
                return "none";
            endfunction
            initial begin
                bag      = new;
                bag.name = "long-lived-bag";
                repeat (16) @(posedge clk);
                stash(bag, 61);
                repeat (16) @(posedge clk);
                $display("%0d %0d %0d %s", bag.keyed.num(), walk(), first_v(),
                         first_tag());
            end
        endmodule
    )";
    // Keys 61..64 (250) plus their values 122..128 (500); first is i==0.
    const std::string expected = "4 750 61 key-agg-old\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    // The narrow one: `b.keyed[k] = int` stores no handle and `bag.name` is written
    // once before any promotion, so the only barrier emission that can log this owner
    // is the entry-creating put_ptr's (ir/llvm/AssocArrays.cpp, assoc_elem_lvalue).
    CHECK(yg.remembered > 0u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    // No `remembered` assertion under stress; see the first of these cases.
}

// The store site that is not a store: `first(k)` WRITES the found key into `k`
// through denormalize_assoc_key, which reaches lower_store directly and never
// passes through the ordinary handle-store path (src/ir/llvm/). So when
// the readback target is a class PROPERTY -- a cursor that is a class member, which
// is what UVM writes -- a class handle lands inside a possibly-promoted object
// through a path the barrier has to be taught about separately.
//
// Isolating that site takes some care, because a barrier is only load-bearing while
// the object it protects is still YOUNG. The source map therefore lives in a
// second, YOUNG Bag built inside the function: storing into it logs nothing (the
// inline test wants OLD), and the map dies with it at return, so after `carry`
// returns the one key object is designated by `bag.cursor` and by nothing else in
// the process. `dst.id = ok` is an int store and emits no barrier, so no other
// store in this design can log `bag` -- which makes `remembered > 0` here the
// narrowest assertion in the section: it names exactly one emission site.
//
// One entry, not four: LRM 7.8.3 leaves handle-key traversal order arbitrary, so
// with several entries the case could not say WHICH object it carried.
//
// `cursor` must stay declared as `Cell`: the member selection keeps the owner only
// for a member whose type transitively reaches a class handle (agg_member,
// ir/llvm/Aggregates.cpp, is_leaf_type), so a cursor "simplified" to an int or a string clears the
// owner and the barrier can never fire however OLD `bag` is. The value check is
// what covers that -- a vacuous version of this case fails on the $display rather
// than passing quietly -- but this is the line not to touch.
//
// Failure mode: the next young collection frees the carried key while
// `bag.cursor` points at it, the filler recycles the line, and the $display reads
// 1515870810 junk instead of 4242 carried-key.
TEST_CASE("gc: a key read back into a property of a promoted object survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Bag;
                string name;
                int    id;
                Cell   cursor;
                int    keyed[Cell];
            endclass
            Bag  bag;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 96; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 128; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic void carry(input Bag dst, input int v);
                Bag  src;
                Cell c;
                int  ok;
                src = new;
                src.name = "young-source-that-dies";
                c     = new;
                c.v   = v;
                c.tag = "carried-key";
                src.keyed[c] = v * 2;
                c   = null;
                ok  = src.keyed.first(dst.cursor);
                dst.id = ok;
                src = null;
            endfunction
            initial begin
                bag      = new;
                bag.name = "long-lived-bag";
                repeat (16) @(posedge clk);
                carry(bag, 4242);
                repeat (16) @(posedge clk);
                $display("%0d %0d %s", bag.id, bag.cursor.v, bag.cursor.tag);
            end
        endmodule
    )";
    const std::string expected = "1 4242 carried-key\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    // No `remembered` assertion under stress; see the first of these cases.
}

// The owner not being present at the store site at all. `ref Cell r[$]` bound to
// `bag.q` is a raw interior pointer into the object body (:591-597), and the push
// happens on the far side of a `#20` -- so the collection that ran during the delay
// has already drained the remembered set and cleared LOGGED, and at the push
// nothing syntactically names `bag`.
//
// Two mechanisms can retain the pushed object and this case cannot tell them apart,
// which is why it asserts survival and not `remembered`: the barrier at the push,
// if the owner is recovered from the interior ref; or the conservative scan of the
// suspended task frame, which resolves that interior pointer to the owner
// (rt_gc_find_object) and lets the collector re-log it -- and a collector-side
// re-log is deliberately NOT counted in `remembered` (Gc.cpp:1679-1682), which is
// the counter's whole point. So `remembered > 0` would be asserting the wrong of
// the two. The honest statement is the one at :605-609: the case fails loudly if
// NEITHER mechanism holds.
//
// Failure mode: the fresh Cell is pushed into a malloc'd ring owned by an object
// that no young collection revisits, the next young collection frees it, and the
// readback prints 1515870810 junk.
TEST_CASE("gc: a handle pushed through a ref into a promoted object's queue survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Bag;  string name; Cell q[$]; endclass
            Bag  bag;
            Junk sink;
            int  observed = 0;
            // The push is AFTER the suspension on purpose: before it, the call site
            // and the store sit in one activation and any barrier at either covers
            // both. After it, they are separated by a collection.
            task automatic stash_later(ref Cell r[$], input int v);
                Cell f;
                #20;
                f        = new;
                f.v      = v;
                f.tag    = "pushed-after-suspend";
                r.push_back(f);
                f        = null;
                observed = r.size();
            endtask
            initial begin
                for (int i = 0; i < 80; i++) begin
                    #1;
                    for (int k = 0; k < 128; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial begin
                bag      = new;
                bag.name = "long-lived-bag";
                #20;
                stash_later(bag.q, 4242);
                #20;
                $display("%0d %0d %s", observed, bag.q[0].v, bag.q[0].tag);
            end
        endmodule
    )";
    const std::string expected = "1 4242 pushed-after-suspend\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    // `bag` was promoted before the call, so the push really did cross the old
    // boundary rather than landing in a young object.
    CHECK(yg.promoted > 0u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
}

// The variant of the case above where the frame scan cannot help, which is the one
// that needed new code rather than a new test. `ref Cell slot` bound to `bag.q[3]`
// is an interior pointer into the QUEUE'S malloc'd payload, not into the object
// body: rt_gc_find_object rejects it (it is not in a block at all), so the
// conservative scan of the suspended frame resolves nothing and the owner is never
// re-logged. The barrier at the call site logs `bag`, but the collection that runs
// during the `#20` drains that entry, and the assignment lands after it.
//
// What carries it is the ROOT path, not the barrier: the call registers the OUTER
// container -- `bag.q`, whose handle sits at a fixed address in the object body --
// as a dynamically-scoped container root for the call's duration, and removes it on
// every completion and resume path. The outer one and not the element, because an
// element address moves when the ring grows and the collector would then read freed
// memory: the same wild read the registration exists to remove. The same
// registration covers a `ref` to a NESTED container (`bag.qq[3]`), whose elements
// the collector reaches from the outer handle anyway (Gc.cpp:1266-1271).
//
// `remembered` is deliberately NOT asserted, and asserting it would be worse than
// useless: the barrier does fire at the call site, so the counter moves whether or
// not the registration exists, and the case would keep passing if the registration
// regressed. `container_roots` is not usable either -- Gc.h:424-428 defines it as
// the containers consulted in the LAST collection, and by then the call has
// returned and the registration is gone. So the value check is the oracle here.
//
// Failure mode: the fresh Cell is reachable only from a ring slot inside an object
// no young collection revisits. In a build with assertions the collector's
// old-edge verification catches it as an un-remembered OLD object holding a young
// reference; without them, the filler recycles the line and the readback prints
// 1515870810 junk.
TEST_CASE("gc: a handle assigned through a ref to a queue ELEMENT of a promoted object survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Bag;  string name; Cell q[$]; endclass
            Bag  bag;
            Junk sink;
            int  observed = 0;
            function automatic void install();
                Cell ph;
                bag      = new;
                bag.name = "long-lived-bag";
                for (int i = 0; i < 4; i++) begin
                    ph     = new;
                    ph.v   = 100 + i;
                    ph.tag = "placeholder";
                    bag.q.push_back(ph);
                end
            endfunction
            task automatic replace_later(ref Cell slot, input int v);
                Cell f;
                #20;
                f        = new;
                f.v      = v;
                f.tag    = "assigned-after-suspend";
                slot     = f;
                f        = null;
                observed = v;
            endtask
            initial begin
                for (int i = 0; i < 80; i++) begin
                    #1;
                    for (int k = 0; k < 128; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial begin
                install();
                #20;
                replace_later(bag.q[3], 4242);
                #20;
                $display("%0d %0d %s %0d %s", observed, bag.q[3].v, bag.q[3].tag,
                         bag.q.size(), bag.q[0].tag);
            end
        endmodule
    )";
    const std::string expected = "4242 4242 assigned-after-suspend 4 placeholder\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    // The owner and the three surviving placeholders were all promoted before the
    // call, so the assignment really did cross the old boundary.
    CHECK(yg.promoted >= 5u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
}

// Two refs into the SAME container, live at once. The registration above is keyed on
// the outer container handle's ADDRESS, which for a heap container belongs to the
// owner rather than to the activation -- so two ref actuals aiming into `bag.q`
// register the same address twice and both must stay registered until the last
// holder is done with it. A registry that enforces one registration per address is
// correct for a frame-local container, whose address is a per-activation alloca,
// and wrong here: the first removal deregisters a container the other ref is still
// aimed into, and the collector then frees what that ref wrote.
//
// Both refs belong to one suspended activation rather than two forked processes,
// which is the same registry path with less scheduling in the way: two adds before
// the call, two removes at the single completion block.
//
// Failure mode, in the two builds: with assertions live a one-shot registry trips
// its own duplicate-registration assertion at the second add, before any collection
// happens; without them, one of the two fresh objects is freed while a queue slot
// still points at it and the readback prints 1515870810 junk for whichever slot lost.
TEST_CASE("gc: two refs into one container of a promoted object both stay registered") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Bag;  string name; Cell q[$]; endclass
            Bag  bag;
            Junk sink;
            int  observed = 0;
            function automatic void install();
                Cell ph;
                bag      = new;
                bag.name = "long-lived-bag";
                for (int i = 0; i < 5; i++) begin
                    ph     = new;
                    ph.v   = 100 + i;
                    ph.tag = "placeholder";
                    bag.q.push_back(ph);
                end
            endfunction
            task automatic fill_two(ref Cell a, ref Cell b, input int v);
                Cell f;
                Cell g;
                #20;
                f        = new;
                f.v      = v;
                f.tag    = "first-slot";
                g        = new;
                g.v      = v + 1;
                g.tag    = "second-slot";
                a        = f;
                b        = g;
                f        = null;
                g        = null;
                observed = v;
            endtask
            initial begin
                for (int i = 0; i < 80; i++) begin
                    #1;
                    for (int k = 0; k < 128; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial begin
                install();
                #20;
                fill_two(bag.q[3], bag.q[4], 4242);
                #20;
                $display("%0d %0d %s %0d %s %0d %s", observed, bag.q[3].v, bag.q[3].tag,
                         bag.q[4].v, bag.q[4].tag, bag.q.size(), bag.q[0].tag);
            end
        endmodule
    )";
    const std::string expected =
        "4242 4242 first-slot 4243 second-slot 5 placeholder\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    // The owner plus five placeholders, all live at the first collection.
    CHECK(yg.promoted >= 6u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
}

// The callee's barrier: a handle stored through a `ref` is
// recorded by the callee, from the address, at the store. A record made at the call
// is consumed by any collection that runs before the store, so every case below suspends
// first, with young-only collections running meanwhile, and stores after.

// A `ref` to a handle PROPERTY of a promoted object. The task suspends across the
// collections that promote `box`, then stores a fresh object through the ref, so the
// fresh object is held by one word in an old object that nothing else logged.
TEST_CASE("gc: a handle stored through a ref into a property of a promoted object after a suspend survives") {
    constexpr std::string_view src      = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Box;  string name; Cell leaf; endclass
            Box  box;
            Junk sink;
            int  observed = 0;
            function automatic void install();
                box      = new;
                box.name = "long-lived-box";
            endfunction
            task automatic fill(ref Cell slot, input int v);
                Cell f;
                #20;
                f        = new;
                f.v      = v;
                f.tag    = "stored-through-ref";
                slot     = f;
                f        = null;
                observed = v;
            endtask
            initial begin
                for (int i = 0; i < 80; i++) begin
                    #1;
                    for (int k = 0; k < 128; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial begin
                install();
                #20;
                fill(box.leaf, 4242);
                #20;
                $display("%0d %0d %s", observed, box.leaf.v, box.leaf.tag);
            end
        endmodule
    )";
    const std::string          expected = "4242 4242 stored-through-ref\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
}

// An OUTPUT formal of struct type bound to a property of a promoted object. The callee
// copies its formal out to a temporary of the caller, and the caller assigns the temporary
// to the property when the task returns, after the collections that ran while the task was
// suspended: the store that puts the fresh object in the old one is the caller's.
TEST_CASE("gc: a struct copied out through an output formal into a promoted object after a suspend survives") {
    constexpr std::string_view src      = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { Cell c; int n; } pair_t;
            class Box; string name; pair_t p; endclass
            Box  box;
            Junk sink;
            function automatic void install();
                box      = new;
                box.name = "long-lived-box";
            endfunction
            task automatic make(output pair_t r, input int v);
                Cell f;
                #20;
                f        = new;
                f.v      = v;
                f.tag    = "copied-out";
                r.c      = f;
                r.n      = v;
                f        = null;
            endtask
            initial begin
                for (int i = 0; i < 80; i++) begin
                    #1;
                    for (int k = 0; k < 128; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial begin
                install();
                #20;
                make(box.p, 777);
                #20;
                $display("%0d %0d %s", box.p.n, box.p.c.v, box.p.c.tag);
            end
        endmodule
    )";
    const std::string          expected = "777 777 copied-out\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
}

// The same, with the actual an element of a queue the promoted object owns: a place with no
// address a callee could be handed, since the queue is resized while the task is suspended.
TEST_CASE("gc: a struct copied out through an output formal into a promoted object's queue element survives") {
    constexpr std::string_view src      = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { Cell c; int n; } pair_t;
            class Box; string name; pair_t q[$]; endclass
            Box  box;
            Junk sink;
            function automatic void install();
                pair_t none;
                box      = new;
                box.name = "long-lived-box";
                box.q.push_back(none);
            endfunction
            task automatic make(output pair_t r, input int v);
                Cell f;
                #20;
                f        = new;
                f.v      = v;
                f.tag    = "copied-out";
                r.c      = f;
                r.n      = v;
                f        = null;
            endtask
            initial begin
                pair_t none;
                for (int i = 0; i < 80; i++) begin
                    #1;
                    if (i >= 20 && i < 40) box.q.push_back(none);
                    for (int k = 0; k < 128; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial begin
                install();
                #20;
                make(box.q[0], 777);
                #20;
                $display("%0d %0d %0d %s", box.q.size(), box.q[0].n, box.q[0].c.v, box.q[0].c.tag);
            end
        endmodule
    )";
    const std::string          expected = "21 777 777 copied-out\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
}

// `Holder` is allocated, and its property initializer allocates a `Leaf` before the store
// that puts the leaf in the holder. Under stress the allocation runs a collection with
// the holder live only in a register: the collection promotes it, and the store lands in
// an old object. Nothing logged it, since the barrier on a store through a handle that came
// straight out of `new` was once left out on the ground that the object is young. The
// holder is then held by design state only, so a young collection reads it as old and
// never looks at its `leaf`, and `held.l` is freed while the holder points at it.
TEST_CASE("gc: a property initializer's object survives the collection that promotes its holder") {
    constexpr std::string_view src      = R"(
        module m;
            class Leaf;   int v; string tag; endclass
            class Junk;   int v; string tag; endclass
            class Holder; Leaf l = new; int n; endclass
            Holder held[8];
            Junk   sink;
            initial begin
                for (int i = 0; i < 8; i++) begin
                    held[i]       = new;
                    held[i].l.v   = 100 + i;
                    held[i].l.tag = "initializer-object";
                end
                for (int i = 0; i < 40; i++) begin
                    #1;
                    for (int k = 0; k < 64; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
                $display("%0d %0d %s", held[0].l.v, held[7].l.v, held[3].l.tag);
            end
        endmodule
    )";
    const std::string          expected = "100 107 initializer-object\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_stress, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
}

// The claim the phase exists for (P3 acceptance): a young collection's
// cost is independent of the stable set's size. 500 nodes in a chain hung off one
// module-scope handle, plus eight objects allocated and dropped per cycle for 100
// cycles under stress.
//
// The stable set is a chain and not a design-state queue on purpose. A queue of
// 500 handles is a container ROOT, so its elements are visited at every
// collection whether or not they are OLD and stopping at OLD saves one load per
// element: nothing worth measuring. Behind a single root handle the young
// collection examines exactly one word, finds OLD, and never sees the other 499
// nodes -- which is the mechanism the design doc calls "young-collection cost independent of
// stable-set size".
//
// What the counters can express, exactly: after a young collection objects_live
// and bytes_live hold what THAT collection marked, and an un-remembered OLD
// object is neither marked nor counted -- not even one a precise root names
// directly. So a young-only run must report a live count of the same order as one
// cycle's churn, and a run of the same design where every collection is full must
// report at least the 500. A regression that lets the young mark walk through an
// OLD object shows up as the first number jumping to >= 500.
//
// What they cannot express: the cost itself. Nothing in rt_gc_stats counts
// objects visited, lines scanned or blocks skipped, so "the young collection did
// not touch the stable set" is asserted through what it counted as live, not
// through work done; `promoted` cannot substitute, because OLD is a one-time
// transition and a young collection that wrongly traced through OLD objects
// reports exactly the same `promoted` as one that stopped at them.
TEST_CASE("gc: a young collection does not mark the stable population") {
    constexpr std::string_view src = R"(
        module m;
            class Node; int v; string tag; Node next; endclass
            Node head;
            Node keep;
            int  made = 0;
            function automatic void build();
                Node n;
                for (int i = 0; i < 500; i++) begin
                    n      = new;
                    n.v    = i;
                    n.tag  = "stable";
                    n.next = head;
                    head   = n;
                end
            endfunction
            function automatic void churn(input int c);
                Node n;
                for (int i = 0; i < 8; i++) begin
                    n     = new;
                    n.v   = c * 8 + i;
                    n.tag = "churn";
                    made  = made + 1;
                end
                keep = n;
            endfunction
            // Bounded and null-guarded rather than `while (n != null)`: a chain
            // broken by a wrong collection must show up as a wrong sum here, not
            // as a null-handle fatal that takes the test binary with it.
            function automatic int walk();
                Node n;
                int  s = 0;
                n = head;
                for (int i = 0; i < 500; i++) begin
                    if (n != null) begin
                        s = s + n.v;
                        n = n.next;
                    end
                end
                return s;
            endfunction
            initial begin
                build();
                for (int c = 0; c < 100; c++) begin
                    churn(c);
                    #1;
                end
                $display("%0d %0d %s %0d", walk(), made, head.tag, keep.v);
            end
        endmodule
    )";
    // 0 + 1 + ... + 499, the 800 churned, and the last churn object's value.
    const std::string expected = "124750 800 stable 799\n";
    check_cadences(src, expected);

    // An explicit full_every wins over stress, so this is "collect at every
    // region boundary, and after the first one always young".
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_stress, nursery_bytes_small, full_every_never);
    CHECK(yg.collections >= 50u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections >= 49u);
    // The first (full) collection promoted the whole chain, which is what makes
    // the bound below a statement about OLD objects rather than about young ones.
    CHECK(yg.promoted >= 500u);
    // Eight allocated per cycle with one kept, so the young survivors are single
    // digits plus whatever a frame word still designates. 64 is a wide margin and
    // still an order of magnitude under the 500 a whole-heap mark would report.
    CHECK(yg.objects_live <= 64u);
    CHECK(yg.bytes_live <= 64u * 1024u);

    // The contrast, same design and same allocation: when every collection walks
    // everything, the same counter reports the whole live set. Without this half
    // the bound above would also pass on a collector whose live count is broken.
    const rt_gc_stats fl =
        run_stats(src, expected, cadence_stress, nursery_bytes_small, 1u);
    CHECK(fl.collections >= 50u);
    CHECK(fl.full_collections == fl.collections);
    CHECK(fl.young_collections == 0u);
    CHECK(fl.objects_live >= 500u);
}

// The generational trade, stated as a test: old garbage is NOT reclaimed by a
// young collection, and IS reclaimed by a full one. 200 records with a `string`
// property are built, promoted by the first collection, and then dropped by
// clearing the design-state queue that held them; from that point they are
// unreachable OLD objects and every remaining collection in the young-only run is
// a young one.
//
// `finalized` is the oracle because it counts finalizers run BY A COLLECTION
// (Gc.h:401-404) and only `Rec` has one: `Churn`, the filler, holds no managed
// property, so its class map carries no finalize function and its reclamation
// contributes nothing to this counter. So `finalized == 0` here means precisely
// "no young collection reclaimed any of the 200", and it is paired with
// `collections`, `young_collections` and `promoted` so that it cannot pass on a
// run that never collected or never promoted.
//
// Failure mode in the young-only direction: a collector that sweeps an unmarked
// OLD object -- the second and third hazards named at Gc.h:87-93, the finalizer
// sweep and the large-object sweep -- reclaims live old data in every young
// collection, and this design finalizes 200 objects that are merely unmarked. In
// the full direction, a collector that never clears OLD leaks the old generation
// forever, which no value check can show.
TEST_CASE("gc: old garbage survives young collections and is reclaimed by a full one") {
    constexpr std::string_view src = R"(
        module m;
            class Churn; int a; int b; endclass
            class Rec;   int v; string name; endclass
            Rec   keep[$];
            Churn sink;
            bit   clk;
            int   dropped = 0;
            initial begin
                clk = 0;
                for (int i = 0; i < 160; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 128; i++) begin
                    sink   = new;
                    sink.a = 32'h5A5A5A5A;
                    sink.b = 32'h5A5A5A5A;
                end
            end
            function automatic void build();
                Rec r;
                for (int i = 0; i < 200; i++) begin
                    r      = new;
                    r.v    = i;
                    r.name = "an-old-record-with-a-heap-buffer-of-its-own";
                    keep.push_back(r);
                end
            endfunction
            initial begin
                build();
                repeat (16) @(posedge clk);
                dropped = keep.size();
                keep.delete();
                repeat (48) @(posedge clk);
                $display("dropped %0d", dropped);
            end
        endmodule
    )";
    const std::string expected = "dropped 200\n";
    check_cadences(src, expected);

    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted >= 200u);
    CHECK(yg.finalized == 0u);

    // The same design with every collection full. The 200 are garbage from the
    // delete() onwards and there are collections either side of it, so all but at
    // most a handful must be finalized; the margin is one collection of lag.
    const rt_gc_stats fl = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, 1u);
    CHECK(fl.collections > 1u);
    CHECK(fl.full_collections == fl.collections);
    CHECK(fl.young_collections == 0u);
    CHECK(fl.promoted >= 200u);
    CHECK(fl.finalized >= 190u);
}

// Promotion is per object and so is reclamation, at the 16-byte granule: `Tiny` is a
// vptr and an int, one granule. So the keeper sits between objects that die
// immediately, four same-shaped neighbours on each side, and every granule around
// it is freed and handed out again while it lives.
//
// A young collection does not mark the promoted keeper again. The mark it already
// carries is all that keeps the sweep from freeing it with its neighbours, and all
// that keeps the allocator off its granule: a collector that swept an old object in
// a young collection hands the granule to the filler, which writes 0x5A5A5A5A over
// the keeper's own field -- 1515870810 instead of 42, at the same address, with no
// allocator misbehaviour anywhere.
//
// No `string` property here, deliberately: one granule is the whole point of the
// case. That costs the ASan half of the filler device, so this case's only signal is the
// value.
TEST_CASE("gc: a promoted object between dead young objects survives") {
    constexpr std::string_view src = R"(
        module m;
            class Tiny; int v; endclass
            class Junk; int v; endclass
            Tiny keeper;
            Junk sink;
            bit  clk;
            initial begin
                clk = 0;
                for (int i = 0; i < 96; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 256; i++) begin
                    sink   = new;
                    sink.v = 32'h5A5A5A5A;
                end
            end
            function automatic void place();
                Junk pad;
                for (int i = 0; i < 4; i++) begin
                    pad   = new;
                    pad.v = 32'h5A5A5A5A;
                end
                keeper   = new;
                keeper.v = 42;
                for (int i = 0; i < 4; i++) begin
                    pad   = new;
                    pad.v = 32'h5A5A5A5A;
                end
                pad = null;
            endfunction
            initial begin
                place();
                repeat (24) @(posedge clk);
                $display("%0d", keeper.v);
            end
        endmodule
    )";
    const std::string expected = "42\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
        run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    // Without this the case would pass on a collector that never promotes: the
    // keeper would be an ordinary marked young object and its line marked with it.
    CHECK(yg.promoted > 0u);
    // Non-vacuity for the poison device rather than a claim about recycling: the
    // filler allocates 256 objects of the keeper's own size class per negedge, and
    // if it did not run at all no freed line is ever handed back out and the value
    // check cannot fail however the collector behaves.
    CHECK(yg.objects_allocated >= 8u * 256u);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    CHECK(st.promoted > 0u);
}

// `--gc-stress` must stay the strongest correctness cadence -- with no uncollected
// run left to compare against, it is the only differential partner the ordinary
// cadence has -- and generational collection splits the collector into two paths
// that can fail independently: a stress cadence that only ever ran one of them
// would leave the other tested by the budget path alone. So stress with no
// explicit `full_every` alternates -- full, young, full, young -- and this case
// pins that, both counters advancing at roughly half the collections rather than
// merely being nonzero.
//
// It also pins the accounting identity Gc.h:408-409 states: young + full is
// exactly `collections`, so no collection is of a third kind and none is counted
// twice. Failure mode: a stress cadence that never selects one kind, or a `reason`
// and `kind` argument transposed at a call site, which would show up here as one
// counter at zero while the sum still held.
TEST_CASE("gc: --gc-stress alternates young and full collections") {
    constexpr std::string_view src = R"(
        module m;
            class Item; int v; string tag; endclass
            Item keep;
            Item owner;
            int  made = 0;
            function automatic void one_cycle(input int c);
                Item fresh;
                for (int i = 0; i < 8; i++) begin
                    fresh     = new;
                    fresh.v   = c * 8 + i;
                    fresh.tag = "churn";
                    made      = made + 1;
                end
                keep = fresh;
            endfunction
            initial begin
                owner     = new;
                owner.v   = 1;
                owner.tag = "stress-owner";
                for (int c = 0; c < 60; c++) begin
                    one_cycle(c);
                    #1;
                end
                $display("%0d %0d %s", made, keep.v, owner.tag);
            end
        endmodule
    )";
    const std::string expected = "480 479 stress-owner\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_stress);
    CHECK(st.collections >= 30u);
    CHECK(st.young_collections + st.full_collections == st.collections);
    // Alternation, not just "both happened": one kind per collection, so each
    // count is within one of half. The full one rounds up (the first collection).
    CHECK(st.full_collections >= st.collections / 2u);
    CHECK(st.young_collections >= st.collections / 2u - 1u);
    CHECK(st.promoted > 0u);
}

// -- 7b. Which kind of collection runs ---------------------------------------
//
// A full collection runs when the old generation has grown by a
// fixed factor since the last one. What the old generation holds is the bytes of the
// objects a collection has marked and of the buffers they own, so what the rule compares
// is a function of what survived, and the young budget is not in it. Three claims, one
// case each: a small live set never gets a second full collection; a live set that
// grows gets one each time it doubles; garbage that was promoted is reclaimed once there
// is enough of it. Every case runs with `full_every` 0, which is the policy and nothing
// else, and with the cadence that collects when the nursery budget is spent.

// One object is live at any time and the design allocates 96 MB, so with the shipped
// budget there are a dozen collections, and the first is the only one that is full. The
// committed heap is past 4 MiB throughout, which is why this case tells the rule that
// read the heap (every collection is full) from the one that reads the old generation
// (a few objects promoted since the first collection).
TEST_CASE("gc: a design with a small live set takes young collections after the first") {
    constexpr std::string_view src = R"(
        module m;
            class Item; int v; int pad[14]; endclass
            Item keep;
            int  n = 0;
            function automatic void step();
                for (int i = 0; i < 25000; i++) begin
                    keep   = new;
                    keep.v = n;
                    n      = n + 1;
                end
            endfunction
            initial begin
                for (int s = 0; s < 48; s++) begin
                    step();
                    #1;
                end
                $display("%0d %0d", n, keep.v);
            end
        endmodule
    )";
    // Under the matrix's gc_stress variant, 1.2 million allocations each meet a
    // collection; the case is about the policy's cadence, which that variant replaces.
    const test::config_matrix::WithoutVariant without(
      "gc_stress=true", "a collection-policy case that allocates 1.2 million objects (gc_test)");
    const rt_gc_stats st = run_stats(src, "1200000 1199999\n", cadence_ordinary, nursery_bytes_default);
    CHECK(st.collections >= 8u);
    CHECK(st.full_collections == 1u);
    CHECK(st.young_collections == st.collections - 1u);
    // What a collection retains is `keep` and at most a stale word of a frame, so the
    // old generation is a few objects after a dozen of them.
    CHECK(st.promoted <= 8u * st.collections);
}

// 300 objects of 64 KiB are kept, one per time step, in a queue in design state. The old
// generation is as large as the live set, so the rule says full when it passes the 4 MiB
// floor, at about 64 objects, and then each time it has doubled: 8 MiB, 16 MiB. Four
// full collections including the first, and the bound has room for the one that the
// collection before a threshold shifts. A rule that never takes one reports a single
// full collection, and one that takes one at every collection reports about 300.
TEST_CASE("gc: a growing live set takes a full collection each time the old generation doubles") {
    constexpr std::string_view src = R"(
        module m;
            class Big; int v; string tag; int pad[16384]; endclass
            Big held[$];
            int sum = 0;
            initial begin
                for (int i = 0; i < 300; i++) begin
                    Big b;
                    b     = new;
                    b.v   = i;
                    b.tag = "kept";
                    held.push_back(b);
                    #1;
                end
                for (int i = 0; i < held.size(); i++) sum = sum + held[i].v;
                $display("%0d %0d", held.size(), sum);
            end
        endmodule
    )";
    const rt_gc_stats          st  = run_stats(src, "300 44850\n", cadence_ordinary);
    CHECK(st.collections >= 250u);
    CHECK(st.full_collections >= 3u);
    CHECK(st.full_collections <= 6u);
}

// One object of 64 KiB is live at a time, in a handle in design state, and replaced at
// every time step. A collection finds the current one reachable and promotes it, so each
// is garbage in the old generation from the step after, which a young collection never
// reclaims. The old generation passes the floor after about 64 collections and the full
// collection that follows finalizes what it holds: the 44-character string is what gives
// the class a finalizer, and `finalized` counts it for a collection only. A rule that
// never takes a full collection after the first reports none finalized.
TEST_CASE("gc: promoted garbage is reclaimed by the full collection its growth calls for") {
    constexpr std::string_view src = R"(
        module m;
            class Big; int v; string tag; int pad[16384]; endclass
            Big cur;
            initial begin
                for (int i = 0; i < 300; i++) begin
                    cur     = new;
                    cur.v   = i;
                    cur.tag = "an-old-record-with-a-heap-buffer-of-its-own";
                    #1;
                end
                $display("%0d", cur.v);
            end
        endmodule
    )";
    const rt_gc_stats          st  = run_stats(src, "299\n", cadence_ordinary);
    CHECK(st.collections >= 250u);
    CHECK(st.full_collections >= 4u);
    CHECK(st.finalized >= 200u);
    CHECK(st.young_collections > st.full_collections);
}

// An object whose only root is an INTERFACE-class handle (LRM 8.26). The declared
// type of a handle says nothing about tracing -- it is a class handle either way,
// and the object's own trace map is reached through its descriptor -- but the
// interface regions of that descriptor sit BELOW the trace-map pointer, so this is
// the case that would break if their placement ever moved the map's offset. The
// `string` property turns a wrongly-freed object into a sanitizer
// heap-use-after-free rather than a stale read (see check_cadences).
TEST_CASE("gc: an object rooted only by an interface-class handle survives") {
    constexpr std::string_view src = R"(
        interface class Named;
            pure virtual function int id();
            pure virtual function string label();
        endclass
        class Item implements Named;
            int    v;
            string tag;
            virtual function int id(); return v; endfunction
            virtual function string label(); return tag; endfunction
        endclass
        module m;
            Named held;
            int   made = 0;
            function automatic void churn(input int c);
                Item fresh;
                for (int i = 0; i < 8; i++) begin
                    fresh     = new;
                    fresh.v   = c * 8 + i;
                    fresh.tag = "churn";
                    made      = made + 1;
                end
                // The concrete handle dies here; only the interface-typed root keeps
                // the last object alive.
                held = fresh;
            endfunction
            initial begin
                for (int c = 0; c < 40; c++) begin
                    churn(c);
                    #1;
                end
                $display("%0d %0d %s", made, held.id(), held.label());
            end
        endmodule
    )";
    check_cadences(src, "320 319 churn\n");
}

// -- 8. Built-in handle kinds: the `process` object ------------------------------
//
// Every built-in handle kind is a collected object
// with a finalizer for any native resource it owns. A `process` object (LRM 9.7) is a
// handle onto a thread's control block, a native record the collector never scans; the
// object is the collected half, and its finalizer drops the reference it holds on the
// block and clears the block's weak memo of it (docs/design/processes.md).
//
// The object used to be allocated outside the heap yet typed as a class handle, so the
// first collection that found one in design state, a class property or a container was
// a fatal ("a precise GC root does not name a class object"), and nothing ever released
// a block. Each location below holds the object through a window in which the collector
// runs, with `Junk` recycling and poisoning every line a wrong collection frees.

// One process handle per kind of location a collector walks: design state, a class
// property, a queue element and an associative-array value. Each handle is the only
// reference to a distinct fork child's object, and the child has finished, so the control
// block is kept alive by the object alone: a status that still reads FINISHED afterwards
// shows the object, the block it names and the memo all survived.
TEST_CASE("gc: a process handle held only by design state, a class property, a queue or an assoc survives") {
    constexpr std::string_view src = R"(
        module m;
            class Holder; process p; endclass
            class Junk; int v; string tag; endclass
            process pmod;
            Holder  h;
            process q[$];
            process byname[string];
            Junk    sink;
            bit     clk;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            initial begin
                h = new;
                fork
                    pmod = process::self();
                    h.p = process::self();
                    q.push_back(process::self());
                    byname["k"] = process::self();
                join
                repeat (6) @(posedge clk);
                $display("%0d %0d %0d %0d", pmod.status(), h.p.status(), q[0].status(),
                         byname["k"].status());
                $display("%0d", pmod != h.p && pmod != q[0] && pmod != byname["k"] &&
                                h.p != q[0] && h.p != byname["k"] && q[0] != byname["k"]);
            end
        endmodule
    )";
    check_cadences(src, "0 0 0 0\n1\n");
    const rt_gc_stats st = run_stats(src, "0 0 0 0\n1\n", cadence_stress);
    CHECK(st.collections > 0);
}

// A process handle in the automatic local of a blocking task, the conservative frame-root
// path: a process body's own locals are design state, so it takes a task's coroutine frame
// to put the handle where only the frame scan sees it. `self()` must also keep naming the
// same object for as long as a handle exists: the block's memo is weak, so a collection
// that cleared it while `me` was live would make the second `self()` mint a new object,
// and the comparison would read 0.
TEST_CASE("gc: a process handle in a suspended task frame survives and stays the thread's identity") {
    constexpr std::string_view src = R"(
        module m;
            class Junk; int v; string tag; endclass
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            task automatic hold();
                automatic process me = process::self();
                repeat (3) @(posedge clk);
                $display("%0d %0d", me.status(), process::self() == me);
            endtask
            always @(posedge clk) hold();
        endmodule
    )";
    const std::string expected = "1 1\n1 1\n1 1\n1 1\n";
    check_cadences(src, expected);
    // Negative space: nothing precise designates the object, so a run that reports no
    // conservative pin did not reach it through the frame registry and this case has
    // stopped testing what it names.
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0);
    CHECK(st.conservative_pins > 0);
}

// A handle captured by a fork child that outlives the frame it was declared in. The
// capture lives in a heap box, a class body whose trace map names the handle field, so
// this is the "a class field names a process object" shape with the parent gone.
TEST_CASE("gc: a process handle captured by a fork child outliving its frame survives") {
    constexpr std::string_view src = R"(
        module m;
            class Junk; int v; string tag; endclass
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            task automatic spawn();
                automatic process me = process::self();
                fork
                    begin
                        repeat (4) @(posedge clk);
                        $display("box %0d", me.status());
                    end
                join_none
            endtask
            initial spawn();
        endmodule
    )";
    check_cadences(src, "box 0\n");
}

// The leak: every fork child that asked for its handle took a control block and an
// object, and neither was ever released (~176 B per child, linear). With the object
// collected, its finalizer returns the block to the pool, so the pool's high-water mark
// tracks the children outstanding between two collections instead of the children ever
// spawned. 12000 children against bounds of ~2000 (a 32 KiB nursery holds ~1000 of these
// objects) and ~500 (stress collects every time step, and 100 children run in each).
TEST_CASE("gc: the control blocks of fork children are released with their process objects") {
    constexpr std::string_view src = R"(
        module m;
            int done;
            initial begin
                for (int i = 0; i < 12000; i++) begin
                    fork
                        begin
                            automatic process p = process::self();
                            automatic int s = p.status();
                            if (s == 1) done++;
                        end
                    join_none
                    if (i % 100 == 99) #1;
                end
                #1;
                $display("done=%0d", done);
            end
        endmodule
    )";
    const rt_gc_stats ordinary = run_stats(src, "done=12000\n", cadence_ordinary);
    CHECK(ordinary.collections >= 5u);
    CHECK(ordinary.objects_allocated >= 12000u);
    CHECK(ordinary.finalized >= 8000u);
    CHECK(rt_proc_pool_blocks() <= 2048u);

    const rt_gc_stats stress = run_stats(src, "done=12000\n", cadence_stress);
    CHECK(stress.finalized >= 11000u);
    CHECK(rt_proc_pool_blocks() <= 512u);
}

// A chain of processes that each fork the next and end holds no block for an ended one that
// has no `process` object, and releases the others once their objects are collected.
TEST_CASE("gc: a chain of processes that each fork the next and end keeps few blocks") {
    const auto chain = [](bool named) {
        return std::string(R"(
            module m;
                int n;
                task automatic link();
            )") + (named ? "automatic process p = process::self();" : "") + R"(
                    if (n % 100 == 99) #1;
                    if (++n < 12000)
                        fork link(); join_none
                endtask
                initial begin
                    automatic process p = process::self();
                    link();
                    #200 $display("n=%0d", n);
                end
            endmodule
        )";
    };
    run_stats(chain(false), "n=12000\n", cadence_ordinary);
    CHECK(rt_proc_pool_blocks() <= 64u);
    run_stats(chain(true), "n=12000\n", cadence_ordinary);
    CHECK(rt_proc_pool_blocks() <= 4096u);
}

// Collecting the object of an ended process leaves what it forked running, outside what
// `wait fork` waits for and within what `disable fork` ends (LRM 9.6.1, 9.6.3).
TEST_CASE("gc: the descendants of an ended process outlive its process object") {
    constexpr std::string_view src = R"(
        module m;
            task automatic link();
                automatic process p = process::self();
                fork #50 $display("never"); join_none
            endtask
            initial begin
                fork link(); join_none
                repeat (20) #1;
                wait fork;
                $display("wf %0d", $time);
                disable fork;
                #100 $display("end");
            end
        endmodule
    )";
    run_stats(src, "wf 20\nend\n", cadence_ordinary);
    run_stats(src, "wf 20\nend\n", cadence_stress);
}

// -- 9. Staging images are roots --------------------------------------------------
//
// `s <= #5 t` samples the right-hand side now and commits `s` five time units later
// (LRM 9.4.5). Between the two, the pending record is native memory that no root table
// describes, and the program is free to drop every other reference to what it carries:
// here `t.h = null` leaves the staged handle as the ONLY reference to its object. Each
// design lets collections run while the record is in flight and then reads the object
// back through the committed destination; the `Junk` filler recycles and poisons every
// line a wrong collection frees, and `conservative_pins` proves the record's range is
// what held the object, not a frame word.

// A struct with a handle field: one record per leaf, the handle leaf's byte image in the
// record's payload.
TEST_CASE("gc: a handle staged by a delayed nonblocking struct assignment survives") {
    constexpr std::string_view src = R"(
        module top;
            class H; int x; static function H make(); H h = new; h.x = 42; return h; endfunction endclass
            class Junk; int x; endclass
            typedef struct { int a; H h; } S_t;
            S_t s, t;
            Junk keep;
            initial begin
                t.a = 7;
                t.h = H::make();
                s <= #5 t;
                t.h = null;
                repeat (4) begin
                    for (int i = 0; i < 300; i++) begin keep = new; keep.x = 32'h5A5A5A5A; end
                    #1;
                end
                #3;
                $display("a=%0d h.x=%0d", s.a, s.h.x);
            end
        endmodule
    )";
    check_cadences(src, "a=7 h.x=42\n");
    const rt_gc_stats st = run_stats(src, "a=7 h.x=42\n", cadence_stress);
    CHECK(st.collections > 0);
    CHECK(st.conservative_pins > 0);
}

// An unpacked array of handles: one record per element, the handle in the record's value
// word.
TEST_CASE("gc: handles staged by a delayed nonblocking array assignment survive") {
    constexpr std::string_view src = R"(
        module top;
            class H; int x; static function H make(); H h = new; h.x = 42; return h; endfunction endclass
            class Junk; int x; endclass
            H arr[2], src[2];
            Junk keep;
            initial begin
                src[0] = H::make();
                src[1] = H::make();
                src[1].x = 43;
                arr <= #5 src;
                src[0] = null;
                src[1] = null;
                repeat (4) begin
                    for (int i = 0; i < 300; i++) begin keep = new; keep.x = 32'h5A5A5A5A; end
                    #1;
                end
                #3;
                $display("%0d %0d", arr[0].x, arr[1].x);
            end
        endmodule
    )";
    check_cadences(src, "42 43\n");
    const rt_gc_stats st = run_stats(src, "42 43\n", cadence_stress);
    CHECK(st.collections > 0);
    CHECK(st.conservative_pins > 0);
}

// The event-controlled form parks the record on a trigger list instead of the wheel; the
// trigger is not met until after the collections, so the record is in flight throughout.
TEST_CASE("gc: handles staged by an event-controlled nonblocking assignment survive") {
    constexpr std::string_view src = R"(
        module top;
            class H; int x; static function H make(); H h = new; h.x = 42; return h; endfunction endclass
            class Junk; int x; endclass
            typedef struct { int a; H h; } S_t;
            S_t s, t;
            H arr[2], src[2];
            Junk keep;
            bit clk;
            initial begin
                clk = 0;
                t.a = 9;
                t.h = H::make();
                src[1] = H::make();
                src[1].x = 44;
                s   <= @(posedge clk) t;
                arr <= @(posedge clk) src;
                t.h = null;
                src[1] = null;
                repeat (4) begin
                    for (int i = 0; i < 300; i++) begin keep = new; keep.x = 32'h5A5A5A5A; end
                    #1;
                end
                clk = 1;
                #1;
                $display("a=%0d h.x=%0d arr1.x=%0d", s.a, s.h.x, arr[1].x);
            end
        endmodule
    )";
    check_cadences(src, "a=9 h.x=42 arr1.x=44\n");
    const rt_gc_stats st = run_stats(src, "a=9 h.x=42 arr1.x=44\n", cadence_stress);
    CHECK(st.collections > 0);
    CHECK(st.conservative_pins > 0);
}

// A plain nonblocking write executed after a delayed one fired commits after it, and
// copies itself onto the site's ready list to do so (docs/LRM_NOTES.md, note 51). That copy
// is a record like the others of a site whose records stage a handle: it comes from the
// rooted allocation and goes back through the rooted release, which asserts that every
// record it drops was registered. The design runs the delayed record through its flight
// with collections, fires it, writes the same struct plainly, and reads the plain value
// back.
TEST_CASE("gc: a plain nonblocking write after a delayed struct assignment fired") {
    constexpr std::string_view src = R"(
        module top;
            class H; int x; static function H make(int v); H h = new; h.x = v; return h; endfunction endclass
            class Junk; int x; endclass
            typedef struct { int a; H h; } S_t;
            S_t s, t, u;
            Junk keep;
            initial begin
                t.a = 7;
                t.h = H::make(42);
                u.a = 9;
                u.h = H::make(43);
                s <= #5 t;
                t.h = null;
                repeat (4) begin
                    for (int i = 0; i < 300; i++) begin keep = new; keep.x = 32'h5A5A5A5A; end
                    #1;
                end
                #1;
                s <= u;
                u.h = null;
                repeat (2) begin
                    for (int i = 0; i < 300; i++) begin keep = new; keep.x = 32'h5A5A5A5A; end
                    #1;
                end
                $display("a=%0d h.x=%0d", s.a, s.h.x);
            end
        endmodule
    )";
    check_cadences(src, "a=9 h.x=43\n");
    const rt_gc_stats st = run_stats(src, "a=9 h.x=43\n", cadence_stress);
    CHECK(st.collections > 0);
}

// -- Collection from inside an allocation, and the buffers objects own ----------
//
// Both memory-growth holes the design doc names. A design that allocates
// in a loop that never suspends reaches no region boundary, and a design whose objects
// own large strings is charged only for the objects.

// A delay-free loop of 200,000 32-byte objects is 6.4 MB against a 32 KiB nursery.
// Before allocation could collect, the whole run was one collection at the end and the
// heap held every object. Now it collects from inside the loop, so the heap stays near
// the budget times the emergency factor, one 4 MiB chunk here.
TEST_CASE("gc: a delay-free allocation loop is collected from inside the loop") {
    constexpr std::string_view src = R"(
        module m;
            class C; int a; int b; int c; int d; endclass
            C keep;
            initial begin
                for (int i = 0; i < 200000; i++) keep = new;
                $display("done");
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "done\n", cadence_ordinary);
    CHECK(st.emergency_collections > 10u);
    CHECK(st.blocks_total <= 128u);
}

// What an emergency collection must find without a frame to look in: a list head held
// only by a function's local, in a register or on the native stack, while thousands of
// poisoned filler objects recycle every line the collector frees. A root the stack scan
// missed reads back as 0x5A5A5A5A or faults.
TEST_CASE("gc: a list held only by a function's locals survives collection inside the loop") {
    const std::string design = R"(
        module m;
            class Node; int v; string tag; Node next; endclass
            class Junk; int v; string tag; endclass
            Junk sink;
            function automatic int build_and_sum(int n);
                Node head = null;
                int  sum  = 0;
                for (int i = 0; i < n; i++) begin
                    Node x = new;
                    x.v    = i;
                    x.tag  = "node";
                    x.next = head;
                    head   = x;
                    sink   = new;
                    sink.v = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
                for (Node p = head; p != null; p = p.next) sum += p.v;
                return sum;
            endfunction
            initial $display("%0d", build_and_sum(@N@));
        endmodule
    )";
    const rt_gc_stats st     = run_stats(with_count(design, "@N@", 20000), "199990000\n", cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    const rt_gc_stats ss = run_stats(with_count(design, "@N@", 1000), "499500\n", cadence_stress);
    CHECK(ss.emergency_collections > 0u);
    CHECK(ss.owned_bytes == 0u);
}

// Dead objects that own megabyte strings. Each object costs the nursery budget 48
// bytes, so before buffers were charged nothing ever ran out and every string stayed
// until exit. The strings are 1 MiB each and the run is 64 of them, one per time step:
// with the buffers charged, collections run and most are freed before the end.
TEST_CASE("gc: dead objects owning large strings are collected by the budget") {
    constexpr std::string_view src = R"(
        module m;
            class S;
                string s;
                function new();
                    s = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
                    repeat (14) s = {s, s};
                endfunction
            endclass
            S o;
            initial begin
                for (int i = 0; i < 64; i++) begin
                    o = new();
                    #1;
                end
                $display("%0d", o.s.len());
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "1048576\n", cadence_ordinary);
    CHECK(st.collections > 4u);
    CHECK(st.finalized > 32u);
    CHECK(st.owned_bytes == 0u);
}

// The same, without a time step: the collection that frees the strings has to run from
// inside the allocation, since nothing else is coming.
TEST_CASE("gc: dead objects owning large strings are collected inside a delay-free loop") {
    constexpr std::string_view src = R"(
        module m;
            class S;
                string s;
                function new();
                    s = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
                    repeat (14) s = {s, s};
                endfunction
            endclass
            S o;
            initial begin
                for (int i = 0; i < 64; i++) o = new();
                $display("%0d", o.s.len());
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "1048576\n", cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    CHECK(st.finalized > 16u);
    CHECK(st.owned_bytes == 0u);
}

// Dead objects that own large associative arrays. An entry's element slot is 4 bytes here
// and its key is about 45, so the budget sees a small part of what each array holds unless
// the key strings, the hash buckets and the key index are charged too. 48 objects of
// 20,000 entries are under 4 MiB of slots against an 8 MiB budget: only the rest of the
// storage can make a collection run.
TEST_CASE("gc: dead objects owning large string-keyed associative arrays are collected by the budget") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int m[string];
                function new();
                    for (int i = 0; i < 20000; i++)
                        m[$sformatf("a-long-key-string-padding-padding-padding-%0d", i)] = i;
                endfunction
            endclass
            A o;
            initial begin
                for (int i = 0; i < 48; i++) begin
                    o = new();
                    #1;
                end
                $display("%0d", o.m.num());
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "20000\n", cadence_ordinary, uint64_t{ 8 } << 20);
    CHECK(st.collections > 4u);
    CHECK(st.finalized > 24u);
    CHECK(st.owned_bytes == 0u);
}

// The same for wide integral keys, whose normalized bytes are the key string, with an
// ordered traversal of every array so each builds its sorted key index too.
TEST_CASE("gc: dead objects owning large wide-keyed associative arrays are collected by the budget") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int m[bit [127:0]];
                longint sum;
                function new();
                    for (int i = 0; i < 20000; i++) m[{96'd7, i[31:0]}] = i;
                    foreach (m[k]) sum += m[k];
                endfunction
            endclass
            A o;
            initial begin
                for (int i = 0; i < 48; i++) begin
                    o = new();
                    #1;
                end
                $display("%0d", o.sum);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "199990000\n", cadence_ordinary, uint64_t{ 8 } << 20);
    CHECK(st.collections > 4u);
    CHECK(st.finalized > 24u);
    CHECK(st.owned_bytes == 0u);
}

// What an array charges it credits back: filling a design variable's array and deleting
// it 200 times holds one fill (a fraction of a MiB) at a time, so a delete that leaves its
// storage charged adds up past the 8 MiB budget and collects. What is still held at the
// end is the last fill, freed at teardown.
TEST_CASE("gc: an associative array's storage is credited back by delete and by teardown") {
    constexpr std::string_view src = R"(
        module m;
            int a[string];
            longint n;
            initial begin
                for (int r = 0; r < 200; r++) begin
                    for (int i = 0; i < 2000; i++) a[$sformatf("key-%0d-padding-padding", i)] = i;
                    foreach (a[k]) n += a[k];
                    a.delete();
                end
                for (int i = 0; i < 2000; i++) a[$sformatf("last-%0d", i)] = i;
                $display("%0d", n);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "399800000\n", cadence_ordinary, uint64_t{ 8 } << 20);
    CHECK(st.collections == 0u);
    CHECK(st.owned_bytes == 0u);
}

// A subroutine tests its string locals and temporaries together when it leaves and
// releases them only when one owns a buffer. Which of them do depends on `k`
// here, across a plain return, an early return and a task that suspends, so a
// string left out of the test or of the release shows up as bytes still held.
TEST_CASE("gc: a subroutine's strings give their buffers back at every exit") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int pick(int k);
                string a, b, c;
                if (k[0]) a = "0123456789012345678901234567890123456789";
                if (k[1]) b = {a, "0123456789012345678901234567890123456789"};
                c = $sformatf("%0d", k);
                if (k == 5) return a.len() + b.len();
                return a.len() + b.len() + c.len();
            endfunction
            task automatic wait_pick(int k, output int n);
                string held;
                if (k[0]) held = {"0123456789012345678901234567890123456789", "x"};
                #1;
                n = held.len();
            endtask
            int total, n;
            initial begin
                for (int k = 0; k < 8; k++) total += pick(k);
                for (int k = 0; k < 4; k++) begin
                    wait_pick(k, n);
                    total += n;
                end
                $display("%0d", total);
            end
        endmodule
    )";
    const rt_gc_stats st = run_stats(src, "489\n", cadence_ordinary);
    CHECK(st.owned_bytes == 0u);
}

// An OLD object that dies beside a survivor is freed by the next full collection and
// stays freed: a full collection clears every mark before it marks, so nothing is
// read as live on the strength of a mark an earlier collection left.
//
// The cadence is pinned at three FULL collections after the death, which is what a
// stale mark needs to be read again: `drop` and `keep` are allocated side by side,
// both survive the first full collection, `drop` dies, and each later full collection
// must count `keep` without it. An extra-asserts build checks that count against a
// walk of the heap ("the heap walk disagrees on live objects"); a release build has
// no walk, so there it checks the output and the collection counts.
TEST_CASE("gc: a dead object beside a survivor is not read as live later") {
    constexpr std::string_view src = R"(
        module t;
          class C; int v; endclass
          class Junk; int v; endclass
          C keep, drop;
          Junk sink;
          task automatic churn();
            for (int i = 0; i < 2000; i++) begin sink = new; sink.v = 7; end
          endtask
          initial begin
            drop = new; keep = new;
            drop.v = 1; keep.v = 2;
            churn(); #1;
            drop = null;
            repeat (6) begin churn(); #1; end
            $display("keep %0d", keep.v);
          end
        endmodule
    )";
    const rt_gc_stats st =
      run_stats(src, "keep 2\n", cadence_ordinary, nursery_bytes_small, /*full_every=*/1);
    CHECK(st.full_collections >= 4u);
    CHECK(st.young_collections == 0u);
}

// Staging and commit of a nonblocking assignment were never separated by a collection
// while the only collection was a region boundary, after the NBA commit. A collection
// from inside an allocation can fall between them, so every place a staged handle
// lives must be a root: the shadow a scalar or struct-member target stages into, the
// records of an array element, the copy a whole-container assignment makes, and the
// records of a delayed (`<= #d`) assignment. Each handle here is held ONLY by its staging
// until the commit, and a delay-free loop of poisoned filler objects runs between the
// two, so a staged handle that is not a root reads back as 0x5A5A5A5A or another object.
TEST_CASE("gc: a handle staged by a nonblocking assignment survives a collection before the commit") {
    constexpr std::string_view src = R"(
        module m;
          class C; int v; string tag; endclass
          class Junk; int v; string tag; endclass
          typedef struct { int a; C h; } S_t;
          C sig;
          S_t s, t;
          C arr[3];
          C q[$];
          C src[$];
          Junk sink;
          function automatic C make(int v); C c = new; c.v = v; c.tag = "kept"; return c; endfunction
          task automatic churn();
            for (int i = 0; i < 3000; i++) begin
              sink = new; sink.v = 32'h5A5A5A5A; sink.tag = "junk";
            end
          endtask
          initial begin
            sig <= make(1);
            s.a <= 5;
            s.h <= make(2);
            arr[1] <= make(3);
            src.push_back(make(4)); src.push_back(make(5));
            q <= src;
            src.delete();
            t.h = make(6);
            t.a = 7;
            s <= #2 t;
            t.h = null;
            churn();
            #1;
            churn();
            #2;
            churn();
            $display("%0d %s | %0d %s | %0d %s | %0d %0d %s", sig.v, sig.tag, s.h.v, s.h.tag,
                     arr[1].v, arr[1].tag, q.size(), q[1].v, q[1].tag);
          end
        endmodule
    )";
    // `s <= #2 t` lands last and carries h = 6, so that is what s.h reads at the end.
    const std::string expected = "1 kept | 6 kept | 3 kept | 2 5 kept\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    const rt_gc_stats ss = run_stats(src, expected, cadence_stress);
    CHECK(ss.emergency_collections > 0u);
}

// The previous case stages through constant indices, where a stale copy of the handle
// left in a register or a frame slot can keep the object alive by accident. These stage
// through runtime indices in a loop, so the only reference to each handle is the record
// the nonblocking assignment queued (rt_nba_log): an array element, an aggregate leaf
// reached through a runtime index (the record pads its payload to a word boundary so the
// scan sees it), and a whole queue (a container image in the record, walked through its
// element descriptor). None of them is a root unless the queue is registered with the
// collector. Before it was, the ordinary cadence read every handle back as 0x5A5A5A5A or
// another object, and the nursery and stress cadences died on an assertion or on
// "a precise GC root does not name a class object".
TEST_CASE("gc: handles staged in an NBA record queue survive a collection before the commit") {
    constexpr std::string_view src      = R"(
        module m;
          class C; int v; string tag; endclass
          class Junk; int v; string tag; endclass
          typedef struct { int a; C h; } S_t;
          C arr[4000]; // more than one chunk of the log
          S_t sa[8];
          C q[$];
          C src[$];
          Junk sink;
          function automatic C make(int v); C c = new; c.v = v; c.tag = $sformatf("kept%0d", v); return c; endfunction
          task automatic churn();
            for (int i = 0; i < 3000; i++) begin
              sink = new; sink.v = 32'h5A5A5A5A; sink.tag = "junk";
            end
          endtask
          task automatic stage();
            foreach (arr[i]) arr[i] <= make(i);
            foreach (sa[i]) sa[i].h <= make(100 + i);
            for (int i = 0; i < 8; i++) src.push_back(make(200 + i));
            q <= src;
            src.delete();
          endtask
          initial begin
            int bad_a, bad_s, bad_q;
            bad_a = 0; bad_s = 0; bad_q = 0;
            stage();
            churn();
            #1;
            churn();
            foreach (arr[i]) if (arr[i] == null || arr[i].v != i || arr[i].tag != $sformatf("kept%0d", i)) bad_a++;
            foreach (sa[i]) if (sa[i].h == null || sa[i].h.v != 100 + i || sa[i].h.tag != $sformatf("kept%0d", 100 + i)) bad_s++;
            if (q.size() != 8) bad_q = 100;
            else foreach (q[i]) if (q[i] == null || q[i].v != 200 + i || q[i].tag != $sformatf("kept%0d", 200 + i)) bad_q++;
            $display("array %0d struct %0d queue %0d", bad_a, bad_s, bad_q);
          end
        endmodule
    )";
    const std::string expected = "array 0 struct 0 queue 0\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    const rt_gc_stats ss = run_stats(src, expected, cadence_stress);
    CHECK(ss.emergency_collections > 0u);
}

// A virtual interface write stages in the same queue: the destination is whichever
// instance the handle names, so the record carries the pointer, and the handle it carries
// is the only reference to its object until the commit. The interface instances are twins
// of one definition, so the design also checks that every one of them receives its own.
TEST_CASE("gc: a handle staged by a nonblocking assignment through a virtual interface survives") {
    constexpr std::string_view src = R"(
        module m;
          class C; int v; string tag; endclass
          class Junk; int v; string tag; endclass
          interface bus_if; C h; endinterface
          virtual bus_if vifs[4];
          for (genvar g = 0; g < 4; g++) begin : gen
            bus_if bi();
            initial vifs[g] = bi;
          end
          Junk sink;
          function automatic C make(int v); C c = new; c.v = v; c.tag = $sformatf("kept%0d", v); return c; endfunction
          task automatic churn();
            for (int i = 0; i < 3000; i++) begin
              sink = new; sink.v = 32'h5A5A5A5A; sink.tag = "junk";
            end
          endtask
          initial begin
            int bad;
            bad = 0;
            #1;
            foreach (vifs[i]) vifs[i].h <= make(i);
            churn();
            #1;
            churn();
            foreach (vifs[i]) if (vifs[i].h == null || vifs[i].h.v != i || vifs[i].h.tag != $sformatf("kept%0d", i)) bad++;
            $display("vif %0d", bad);
          end
        endmodule
    )";
    const std::string expected = "vif 0\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    const rt_gc_stats ss = run_stats(src, expected, cadence_stress);
    CHECK(ss.emergency_collections > 0u);
}

// A handle in a struct member and a whole queue of handles, both written through a virtual
// interface to twin instances: the aggregate record (with its pad and instance pointer) and
// the container record are both queues the collector reads.
TEST_CASE("gc: handles staged through a virtual interface in a struct member and a queue survive") {
    constexpr std::string_view src = R"(
        module m;
          class C; int v; string tag; endclass
          class Junk; int v; string tag; endclass
          typedef struct { int a; C h; } S_t;
          interface bus_if; S_t s; C q[$]; endinterface
          virtual bus_if vifs[4];
          for (genvar g = 0; g < 4; g++) begin : gen
            bus_if bi();
            initial vifs[g] = bi;
          end
          Junk sink;
          function automatic C make(int v); C c = new; c.v = v; c.tag = $sformatf("kept%0d", v); return c; endfunction
          task automatic churn();
            for (int i = 0; i < 3000; i++) begin
              sink = new; sink.v = 32'h5A5A5A5A; sink.tag = "junk";
            end
          endtask
          task automatic stage();
            C src[$];
            foreach (vifs[i]) begin
              vifs[i].s.h <= make(i);
              src.delete();
              src.push_back(make(20 + i));
              vifs[i].q <= src;
            end
          endtask
          initial begin
            int bad;
            bad = 0;
            #1;
            stage();
            churn();
            #1;
            churn();
            foreach (vifs[i]) begin
              if (vifs[i].s.h == null || vifs[i].s.h.v != i || vifs[i].s.h.tag != $sformatf("kept%0d", i)) bad++;
              if (vifs[i].q.size() != 1 || vifs[i].q[0].v != 20 + i || vifs[i].q[0].tag != $sformatf("kept%0d", 20 + i)) bad++;
            end
            $display("vif agg %0d", bad);
          end
        endmodule
    )";
    const std::string expected = "vif agg 0\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    const rt_gc_stats ss = run_stats(src, expected, cadence_stress);
    CHECK(ss.emergency_collections > 0u);
}

// A class handle driven through a clocking block (LRM 14.16) is held by the block's pending
// drive state from the drive to the clocking event, and an input sample holds one after the
// source variable has been cleared. Both live in compiler-made design signals, which are
// precise roots; this pins that, for a module block and for one reached through a handle.
TEST_CASE("gc: handles held by a clocking block's drive and sample state survive") {
    constexpr std::string_view src = R"(
        module m;
          class C; int v; string tag; endclass
          class Junk; int v; string tag; endclass
          interface cb_if(input bit clk);
            C h; C hin;
            clocking cb @(posedge clk); output h; input hin; endclocking
          endinterface
          bit clk;
          cb_if ifc(clk);
          virtual cb_if vif;
          C mh, min;
          clocking mcb @(posedge clk); output mh; input min; endclocking
          Junk sink;
          function automatic C make(int v); C c = new; c.v = v; c.tag = $sformatf("kept%0d", v); return c; endfunction
          task automatic churn();
            for (int i = 0; i < 6000; i++) begin
              sink = new; sink.v = 32'h5A5A5A5A; sink.tag = "junk";
            end
          endtask
          initial begin
            int bad;
            bad = 0;
            vif = ifc;
            ifc.hin = make(5);
            min = make(6);
            #1;
            vif.cb.h <= make(1);
            mcb.mh <= make(2);
            churn();
            #1;
            clk = 1;
            #0;
            ifc.hin = null;
            min = null;
            churn();
            #1;
            churn();
            if (ifc.h == null || ifc.h.v != 1 || ifc.h.tag != "kept1") bad++;
            if (mh == null || mh.v != 2 || mh.tag != "kept2") bad++;
            if (vif.cb.hin == null || vif.cb.hin.v != 5 || vif.cb.hin.tag != "kept5") bad++;
            if (mcb.min == null || mcb.min.v != 6 || mcb.min.tag != "kept6") bad++;
            $display("clocking %0d", bad);
          end
        endmodule
    )";
    const std::string expected = "clocking 0\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    const rt_gc_stats ss = run_stats(src, expected, cadence_stress);
    CHECK(ss.emergency_collections > 0u);
}

// $strobe and $monitor evaluate their arguments in the Postponed region, here across
// emergency collections: each argument calls a function that allocates a handle and then
// churns, so the handle is held only by the evaluation in flight (a register or a stack
// slot) while the collector runs. The pended body's frame is a registered frame.
TEST_CASE("gc: $strobe and $monitor arguments evaluated across emergency collections") {
    constexpr std::string_view src = R"(
        module m;
          class C; int v; string tag; endclass
          class Junk; int v; endclass
          int cnt;
          function automatic C make(int v); C c = new; c.v = v; c.tag = $sformatf("kept%0d", v); return c; endfunction
          function automatic int churnf();
            Junk j;
            for (int i = 0; i < 3000; i++) begin j = new; j.v = 32'h5A5A5A5A; end
            return 1;
          endfunction
          function automatic int sum2(C a, int b); return a.v + b; endfunction
          function automatic string tag2(C a, int b); return a.tag; endfunction
          initial begin
            $strobe("strobe %0d %s", sum2(make(41), churnf()), tag2(make(7), churnf()));
            $monitor("monitor %0d %s", sum2(make(cnt), churnf()), tag2(make(cnt + 100), churnf()));
            repeat (2) begin #1; cnt++; end
          end
        endmodule
    )";
    const std::string expected =
      "strobe 42 kept7\nmonitor 1 kept100\nmonitor 2 kept101\nmonitor 3 kept102\n";
    const rt_gc_stats st = run_stats(src, expected, cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    const rt_gc_stats ss = run_stats(src, expected, cadence_stress);
    CHECK(ss.emergency_collections > 0u);
}

// -- Event objects (LRM 15.5.5.2) ----------------------------------------------
//
// An event object is collected like a class object, and the cases above already
// cover what the two have in common: design state, class bodies, containers and
// frames name an event through the same tables. What is particular to an event is
// that the RUNTIME names it too, in records no table describes -- the node of a
// parked waiter, the NBA pending chain, a `->> #d e` timer, a `->> @(x) e`
// subscription -- and each of those later STORES into the object: an unlink, a
// pend, a trigger stamp. So these cases drop every handle a design can hold, let
// the collector run, and then make that store happen.
//
// The device is the usual filler, sized for the purpose: `Junk` is exactly as large as
// an event object, every one `fill` allocates is kept in `held`, and `check` reads
// all of them back. An event freed too early gives its bytes to one of them, and
// the store that follows lands in a field `check` compares. A line is only handed
// back when everything in it is dead, and a line holds two of these objects, so
// each case allocates the event between two calls of `drop`, whose object nothing
// keeps.
//
// The filler's values are chosen field by field, because the code under test READS
// the object before it writes it, and a filler that reads as a pending event or as
// a list would make that code skip its store or walk a pattern as a pointer.
// `a` lies over the trigger tick, which every trigger stamps. `c`, `d` and `e` lie
// over the pending-chain link, the dump index, the trigger id and the pending
// flag, and are zero: an event at the end of the chain, not dumped, no control,
// not pending. `b` lies over the waiter-list head, so it is zero for a case that
// triggers (an empty list) and the pattern for a case that unlinks a waiter
// (which stores the head).
enum class EventStore { Trigger, Unlink };

static std::string event_design(EventStore store, std::string_view body) {
    std::string src = R"(
        module m;
            class Junk; longint a, b, c, d, e; endclass
            Junk held[$];
            int  bad;
            function automatic Junk junk();
                Junk j;
                j   = new;
                j.a = 64'h5A5A5A5A5A5A5A5A;
                j.b = @B@;
                return j;
            endfunction
            function automatic void fill(input int n);
                for (int i = 0; i < n; i++) held.push_back(junk());
            endfunction
            function automatic void drop();
                Junk j;
                j = junk();
            endfunction
            function automatic void check();
                foreach (held[i]) begin
                    if (held[i].a != 64'h5A5A5A5A5A5A5A5A || held[i].b != @B@ ||
                        held[i].c != 0 || held[i].d != 0 || held[i].e != 0) begin
                        bad++;
                    end
                end
            endfunction
    )";
    const std::string_view head = store == EventStore::Unlink ? "64'h5A5A5A5A5A5A5A5A" : "64'h0";
    src                         = with_token(std::move(src), "@B@", head);
    src += body;
    src += "\n        endmodule\n";
    return src;
}

// Reclamation itself. Each call binds a new object to its automatic `event`, and
// nothing names it once the call returns, so the live count the last collection
// measured stays far below the number allocated.
TEST_CASE("gc: an event object no handle names is reclaimed") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int once(input int i);
                event e;
                -> e;
                return e.triggered ? i : -1;
            endfunction
            initial begin
                longint s;
                s = 0;
                for (int i = 0; i < 4000; i++) begin
                    #1;
                    s += once(i);
                end
                $display("%0d", s);
            end
        endmodule
    )";
    const std::string expected = "7998000\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary);
    CHECK(st.collections > 0u);
    CHECK(st.objects_allocated >= 4000u);
    CHECK(st.objects_live < 64u);
    CHECK(run_capture(src, gc_cfg(cadence_stress)) == expected);
}

// A process suspended on `@(e)` must keep `e` alive: the block's local and the node
// it parked are both words of its frame, and nothing else names the object. The
// `disable` then unlinks that node, which is a store into the object's list head.
TEST_CASE("gc: an event named only by a parked waiter's frame survives until the waiter leaves") {
    const std::string src = event_design(EventStore::Unlink, R"(
            initial begin : waiter
                drop();
                begin
                    automatic event e;
                    drop();
                    @(e);
                end
            end
            initial begin
                repeat (4) begin
                    #1;
                    fill(600);
                end
                disable waiter;
                #1;
                check();
                $display("bad=%0d held=%0d", bad, held.size());
            end
    )");
    const std::string expected = "bad=0 held=2400\n";
    check_cadences(src, expected);
    // Negative space, as for a class object in a frame: nothing precise names the
    // event, so a run with no conservative pin never reached it.
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    CHECK(st.conservative_pins > 0u);
}

// The same for a DECLARED event whose variable is assigned away while the waiter
// is parked. No live value of the body is the handle: the node's record of the
// object it is linked onto is the only reference, and the frame has to be one
// the collector scans for it.
TEST_CASE("gc: a declared event its variable no longer names survives while a waiter is parked on it") {
    const std::string src = event_design(EventStore::Unlink, R"(
            event a;
            initial begin : waiter
                @(a);
            end
            initial begin
                drop();
                #1;
                a = null;
                repeat (4) begin
                    #1;
                    fill(600);
                end
                disable waiter;
                #1;
                check();
                $display("bad=%0d held=%0d", bad, held.size());
            end
    )");
    const std::string expected = "bad=0 held=2400\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
    CHECK(st.conservative_pins > 0u);
}

// `->> e` leaves the object on the NBA pending chain, and the process that pended
// it has ended, so the chain is all that names it. The collections run inside
// `fill`, in another process and in the same time step (`#0`), before the NBA
// region stamps and clears it. Another process, because the one that pended it
// would still have the handle in a register.
TEST_CASE("gc: an event awaiting its nonblocking trigger survives a collection before the NBA region") {
    const std::string src = event_design(EventStore::Trigger, R"(
            task automatic pend();
                event e;
                ->> e;
            endtask
            initial begin
                #1;
                drop();
                pend();
                drop();
            end
            initial begin
                #1;
                #0;
                fill(4000);
                #1;
                check();
                $display("bad=%0d held=%0d", bad, held.size());
            end
    )");
    const std::string expected = "bad=0 held=4000\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary);
    CHECK(st.emergency_collections > 0u);
    const rt_gc_stats ss = run_stats(src, expected, cadence_stress);
    CHECK(ss.emergency_collections > 0u);
}

// `->> #d e`: from the statement until the delay expires only the timer names the
// object, and the expiry pends and then triggers it.
TEST_CASE("gc: an event named only by its delayed nonblocking trigger survives until it fires") {
    const std::string src = event_design(EventStore::Trigger, R"(
            task automatic arm();
                event e;
                ->> #3 e;
            endtask
            initial begin
                drop();
                arm();
                drop();
                repeat (2) begin
                    #1;
                    fill(1000);
                end
                #5;
                check();
                $display("bad=%0d held=%0d", bad, held.size());
            end
    )");
    const std::string expected = "bad=0 held=2000\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_ordinary);
    CHECK(st.collections > 0u);
}

// The collector wakes a process that waits for a weak reference to be cleared by pending an
// event, on the chain that also holds the events `->>` triggers. Only its own may fire
// before the NBA region: `->> #3 e` executed at 1 triggers e in the NBA region of time 4
// (LRM 15.5.1), after the active and inactive regions of that time.
TEST_CASE("gc: a collection does not trigger the events that wait for the NBA region") {
    constexpr std::string_view src = R"(
        module m;
            class C; int x; endclass
            C                   s;
            weak_reference #(C) w;
            event               e;
            bit                 cleared;
            initial begin
                s = new;
                w = new(s);
                fork
                    begin
                        wait (w.get() == null);
                        cleared = 1;
                    end
                join_none
                #1 ->> #3 e;
                s = null;
                #3 $display("%0t active %b", $time, e.triggered);
                #0 $display("%0t inactive %b", $time, e.triggered);
            end
            always @(e) $display("%0t triggered", $time);
        endmodule
    )";
    check_cadences(src, "4 active 0\n4 inactive 0\n4 triggered\n");
    const rt_gc_stats st = run_stats(src, "4 active 0\n4 inactive 0\n4 triggered\n", cadence_stress);
    CHECK(st.weak_cleared > 0u);
}

// `->> @(posedge clk) e`: the subscription record names the object until the edge
// comes, which pends it for that instant's NBA region.
TEST_CASE("gc: an event named only by a detached subscription survives until its edge") {
    const std::string src = event_design(EventStore::Trigger, R"(
            bit clk;
            task automatic subscribe();
                event e;
                ->> @(posedge clk) e;
            endtask
            initial begin
                drop();
                subscribe();
                drop();
                repeat (2) begin
                    #1;
                    fill(1000);
                end
                clk = 1;
                #1;
                check();
                $display("bad=%0d held=%0d", bad, held.size());
            end
    )");
    const std::string expected = "bad=0 held=2000\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_ordinary);
    CHECK(st.collections > 0u);
}

// The write barrier, for an event stored into a class property: `h` is old by the
// time it takes the only reference to a young object, and the run is young-only,
// so nothing but the remembered set reaches that object afterwards. The store is
// inside a function for the same reason as above: a handle in the calling process's frame would
// be pinned and keep the object without any barrier.
TEST_CASE("gc: a young event stored into an old object survives young collections") {
    const std::string src = event_design(EventStore::Trigger, R"(
            class Holder; int n; event e; endclass
            Holder h;
            function automatic void attach(input Holder o);
                event f;
                o.e = f;
            endfunction
            initial begin
                h = new;
                repeat (3) begin
                    #1;
                    fill(600);
                end
                drop();
                attach(h);
                drop();
                repeat (3) begin
                    #1;
                    fill(600);
                end
                -> h.e;
                check();
                $display("bad=%0d held=%0d triggered=%0d", bad, held.size(), h.e.triggered);
            end
    )");
    const std::string expected = "bad=0 held=3600 triggered=1\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
      run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
}

// Events as container elements and as an associative-array key: each is the only
// reference to its object, held in a buffer the collector reaches through the
// container's element descriptor.
TEST_CASE("gc: events held only as container elements and as an associative key survive") {
    const std::string src = event_design(EventStore::Trigger, R"(
            event q[$];
            event d[];
            int   keyed[event];
            function automatic event fresh();
                event f;
                return f;
            endfunction
            initial begin
                event k;
                int   n;
                drop();
                for (int i = 0; i < 8; i++) q.push_back(fresh());
                d = new[8];
                keyed[fresh()] = 7;
                drop();
                repeat (3) begin
                    #1;
                    fill(600);
                end
                n = 0;
                foreach (q[i]) begin
                    -> q[i];
                    n += q[i].triggered;
                end
                foreach (d[i]) begin
                    -> d[i];
                    n += d[i].triggered;
                end
                if (keyed.first(k)) begin
                    -> k;
                    n += k.triggered + keyed[k];
                end
                check();
                $display("bad=%0d held=%0d n=%0d", bad, held.size(), n);
            end
    )");
    const std::string expected = "bad=0 held=1800 n=24\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
}

// Making a container's event elements allocates, so it can collect with some of them made
// and the rest not. Each container here is old and gets enough events in one operation for
// a collection to run partway (four budgets with no safepoint). Those made before it are
// held only by the buffer being filled, and those made after it are young objects in an
// old container, so the store has to be recorded after the last of them.
// `@N@` in an argument stands for the number of events.
// `find` runs after the array has been through more collections, before its elements are read.
static void check_events_built(std::string_view decls,
                               std::string_view build,
                               std::string_view element,
                               std::string_view find = "") {
    std::string src  = event_design(EventStore::Trigger, R"(
            @DECLS@
            function automatic void age();
                fill(@FILL@);
            endfunction
            initial begin
                int n;
                n = 0;
                repeat (3) begin
                    #1;
                    age();
                end
                @BUILD@
                repeat (3) begin
                    #1;
                    age();
                end
                @FIND@
                for (int i = 0; i < @N@; i++) begin
                    -> @ELEMENT@;
                    n += @ELEMENT@.triggered;
                end
                check();
                $display("bad=%0d n=%0d", bad, n);
            end
    )");
    src              = with_token(std::move(src), "@DECLS@", decls);
    src              = with_token(std::move(src), "@BUILD@", build);
    src              = with_token(std::move(src), "@FIND@", find);
    src              = with_token(std::move(src), "@ELEMENT@", element);
    const auto sized = [&](int events, int filler) {
        return with_count(with_count(src, "@N@", events), "@FILL@", filler);
    };
    const std::string full     = sized(4000, 600);
    const std::string expected = "bad=0 n=4000\n";
    check_cadences(full, expected, sized(200, 50), "bad=0 n=200\n");
    const rt_gc_stats yg = run_stats(full, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.emergency_collections > 0u);
    CHECK(yg.full_collections <= 1u);
}

TEST_CASE("gc: events survive a collection in the middle of the operation that makes them") {
    SUBCASE("new[n] of a state array") {
        check_events_built("event d[];", "d = new[@N@];", "d[i]");
    }
    SUBCASE("new[n] of a property of an old object") {
        check_events_built("class Holder; event d[]; endclass Holder h = new;", "h.d = new[@N@];", "h.d[i]");
    }
    SUBCASE("the elements new[n](src) adds to a copy") {
        check_events_built("event d[];", "d = new[2]; d = new[@N@](d);", "d[i]");
    }
    SUBCASE("a new associative array entry") {
        // The member written is no event, so only making the entry records the array.
        check_events_built(
          "typedef struct { int x; event e[@N@]; } batch_t; batch_t m[int];", "m[5].x = 1;", "m[5].e[i]");
    }
    // The entry's key names an object that nothing else does while the element is built.
    SUBCASE("a new entry under a class handle only its key names") {
        check_events_built(R"(
            typedef event batch_t[@N@];
            class Key; int v; endclass
            batch_t m[Key];
            event   one;
            Key     k;
            function automatic Key fresh();
                Key f;
                f   = new;
                f.v = 41;
                return f;
            endfunction)",
                           "m[fresh()][0] = one;",
                           "m[k][i]",
                           "void'(m.first(k)); if (k.v != 41) bad++;");
    }
    SUBCASE("a new entry under a variable-length key that holds an event") {
        check_events_built(R"(
            typedef event batch_t[@N@];
            typedef struct { event e; string s; } key_t;
            batch_t m[key_t];
            event   one;
            event   found[@N@];
            key_t   k;
            function automatic event fresh();
                event e;
                return e;
            endfunction)",
                           "m['{fresh(), \"x\"}][0] = one;",
                           "found[i]",
                           "void'(m.first(k)); found = m[k]; -> k.e; if (!k.e.triggered) bad++;");
    }
}

TEST_CASE("gc: event arrays built and dropped without time passing do not grow the heap") {
    constexpr std::string_view src = R"(
        module m;
            initial begin
                for (int i = 0; i < 200; i++) begin
                    automatic event ev[];
                    ev = new[2000];
                end
                $display("done");
            end
        endmodule
    )";
    const rt_gc_stats          st  = run_stats(src, "done\n", cadence_ordinary);
    CHECK(st.objects_allocated >= 400000u);
    CHECK(st.emergency_collections > 0u);
    CHECK(st.heap_bytes <= 2ull * RT_GC_CHUNK_BYTES);
}

// An object has to be findable from the moment it exists, which is before its body
// is initialized: binding an event property allocates, an allocation can collect,
// and the object's only reference at that point is a register of the code that is
// constructing it. Here every `new` collects (stress) while the previous `Big` is
// garbage, and a `Big` fills a line, so an object the collection cannot recognize
// has its line handed to the event that is being allocated for it.
TEST_CASE("gc: an object survives the collection that binding its event property runs") {
    constexpr std::string_view src = R"(
        module m;
            class Big; longint pad[13]; event e; endclass
            Big h;
            int bad;
            initial begin
                for (int i = 0; i < 200; i++) begin
                    h = new;
                    foreach (h.pad[k]) h.pad[k] = 64'h5A5A5A5A5A5A5A5A;
                    -> h.e;
                    if (!h.e.triggered) bad++;
                    foreach (h.pad[k]) if (h.pad[k] != 64'h5A5A5A5A5A5A5A5A) bad++;
                end
                $display("bad=%0d", bad);
            end
        endmodule
    )";
    const std::string expected = "bad=0\n";
    const rt_gc_stats ss       = run_stats(src, expected, cadence_stress);
    CHECK(ss.emergency_collections > 0u);
    CHECK(run_capture(src, gc_cfg(cadence_ordinary)) == expected);
}

// -- Handles inside variable-length associative keys ---------------------------
//
// A key that holds a string or a container has no fixed layout, so the collector
// cannot find its handles by offset: it walks the key bytes by a shape the backend
// emits (Runtime.h, rt_key_*; ir/llvm/GcEmit.cpp, key_shape), the way the
// serializer wrote them. Every case below holds its objects ONLY in key bytes, runs
// the filler, and reads the objects back through `first` / `next`, which decode the
// key into a variable and dereference what comes out. Each also looks every key up
// again and deletes it, since a key that survives has to stay a findable key.
//
// `types` declares `k_t`; `build` fills `k` for entry `i` from `mk(v)`, which makes
// a cell holding `v`; `read` adds what entry `k` holds to `s`.
static std::string key_design(std::string_view types, std::string_view build, std::string_view read) {
    std::string src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            @TYPES@
            int  keyed[k_t];
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic Cell mk(input int v);
                Cell c;
                c     = new;
                c.v   = v;
                c.tag = "key-var";
                return c;
            endfunction
            function automatic event fresh();
                event e;
                return e;
            endfunction
            function automatic string pad(input int n);
                string s;
                s = "";
                repeat (n) s = {s, "x"};
                return s;
            endfunction
            function automatic int cell_v(input Cell c);
                return c.tag == "key-var" ? c.v : 1000000;
            endfunction
            function automatic void install(input int base);
                for (int i = 0; i < 4; i++) begin
                    k_t k;
                    @BUILD@
                    keyed[k] = (base + i) * 2;
                end
            endfunction
            function automatic int walk();
                k_t k;
                int s;
                s = 0;
                if (keyed.first(k)) begin
                    do begin
                        @READ@
                        if (!keyed.exists(k)) s = s + 1000000;
                        s = s + keyed[k];
                    end while (keyed.next(k));
                end
                return s;
            endfunction
            function automatic int drain();
                k_t k;
                while (keyed.first(k)) keyed.delete(k);
                return keyed.num();
            endfunction
            initial begin
                install(61);
                repeat (6) @(posedge clk);
                $display("%0d %0d %0d", keyed.num(), walk(), drain());
            end
        endmodule
    )";
    src             = with_token(std::move(src), "@TYPES@", types);
    src             = with_token(std::move(src), "@BUILD@", build);
    return with_token(std::move(src), "@READ@", read);
}

// One case in design state: both cadences print the same thing, and the stress
// cadence collected at all.
static void check_key_case(const std::string& src, const std::string& expected) {
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
}

// A handle beside a string, on either side of it. Behind the string the handle's
// offset depends on the string's length, which differs per entry here.
TEST_CASE("gc: an object held only in a key with a string member survives") {
    constexpr std::string_view build = "k.h = mk(base + i); k.s = pad(i + 1);";
    constexpr std::string_view read  = "s = s + cell_v(k.h) + k.s.len();";
    SUBCASE("the handle before the string") {
        check_key_case(key_design("typedef struct { Cell h; string s; } k_t;", build, read), "4 760 0\n");
    }
    SUBCASE("the handle behind the string") {
        check_key_case(key_design("typedef struct { string s; Cell h; } k_t;", build, read), "4 760 0\n");
    }
    SUBCASE("a fixed array of handles behind the string") {
        check_key_case(key_design("typedef struct { string s; Cell a[2]; } k_t;",
                                  "k.a[0] = mk(base + i); k.a[1] = mk(base + i + 100); k.s = pad(i + 1);",
                                  "s = s + cell_v(k.a[0]) + cell_v(k.a[1]) + k.s.len();"),
                       "4 1410 0\n");
    }
}

// The key IS a container of handles: a count, then that many handles. Each entry
// has a different count.
TEST_CASE("gc: objects held only in a queue or dynamic array key survive") {
    constexpr std::string_view read = "foreach (k[j]) s = s + cell_v(k[j]);";
    SUBCASE("a queue of handles") {
        check_key_case(key_design("typedef Cell k_t[$];",
                                  "k.delete(); for (int j = 0; j <= i; j++) k.push_back(mk(base + i + 10 * j));",
                                  read),
                       "4 1230 0\n");
    }
    SUBCASE("a dynamic array of handles") {
        check_key_case(key_design("typedef Cell k_t[];",
                                  "k = new[i + 1]; foreach (k[j]) k[j] = mk(base + i + 10 * j);", read),
                       "4 1230 0\n");
    }
    SUBCASE("a queue of structs, each a string and a handle") {
        check_key_case(
          key_design("typedef struct { string s; Cell h; } e_t; typedef e_t k_t[$];",
                     "k.delete(); for (int j = 0; j <= i; j++) begin e_t e; e.s = pad(j + 1); "
                     "e.h = mk(base + i + 10 * j); k.push_back(e); end",
                     "foreach (k[j]) s = s + cell_v(k[j].h) + k[j].s.len();"),
          "4 1250 0\n");
    }
    SUBCASE("a queue of queues of handles") {
        check_key_case(
          key_design("typedef Cell row_t[$]; typedef row_t k_t[$];",
                     "k.delete(); for (int j = 0; j <= i; j++) begin row_t r; r.delete(); "
                     "r.push_back(mk(base + i + 10 * j)); r.push_back(mk(base + i + 10 * j + 1000)); "
                     "k.push_back(r); end",
                     "foreach (k[j]) foreach (k[j][x]) s = s + cell_v(k[j][x]);"),
          "4 11960 0\n");
    }
}

// The key is an associative array. Its entries are serialized as a key length, the
// nested array's own key bytes and the value, so a handle can be in the nested key,
// in the nested value, or in a nested key that is itself variable.
TEST_CASE("gc: objects held only in an associative array used as a key survive") {
    SUBCASE("the nested key is a handle") {
        check_key_case(
          key_design("typedef int k_t[Cell];",
                     "k.delete(); for (int j = 0; j <= i; j++) k[mk(base + i + 10 * j)] = j;",
                     "begin Cell c; if (k.first(c)) do s = s + cell_v(c) + k[c]; while (k.next(c)); end"),
          "4 1240 0\n");
    }
    SUBCASE("the nested value is a handle and the nested key a string") {
        check_key_case(
          key_design("typedef Cell k_t[string];",
                     "k.delete(); for (int j = 0; j <= i; j++) k[pad(j + 1)] = mk(base + i + 10 * j);",
                     "begin string n; if (k.first(n)) do s = s + cell_v(k[n]) + n.len(); while (k.next(n)); end"),
          "4 1250 0\n");
    }
    SUBCASE("the nested key is a struct of a string and a handle") {
        check_key_case(
          key_design("typedef struct { string s; Cell h; } nk_t; typedef int k_t[nk_t];",
                     "k.delete(); for (int j = 0; j <= i; j++) begin nk_t n; n.s = pad(j + 1); "
                     "n.h = mk(base + i + 10 * j); k[n] = j; end",
                     "begin nk_t n; if (k.first(n)) do s = s + cell_v(n.h) + n.s.len() + k[n]; "
                     "while (k.next(n)); end"),
          "4 1260 0\n");
    }
}

// The same walk finds an event handle. An event has no value to read back, so the
// readback triggers it: on a reclaimed object that reads a waiter list out of
// whatever took its place.
TEST_CASE("gc: events held only in a variable-length key survive") {
    SUBCASE("an event beside a string") {
        check_key_case(key_design("typedef struct { string s; event e; } k_t;",
                                  "k.e = fresh(); k.s = pad(i + 1);",
                                  "-> k.e; s = s + k.e.triggered + k.s.len();"),
                       "4 514 0\n");
    }
    SUBCASE("a queue of events") {
        check_key_case(key_design("typedef event k_t[$];",
                                  "k.delete(); for (int j = 0; j <= i; j++) k.push_back(fresh());",
                                  "foreach (k[j]) begin -> k[j]; s = s + k[j].triggered; end"),
                       "4 510 0\n");
    }
}

// The array is a property of an object that is old by the time the keys go in, in
// a young-only run. Creating an entry puts handles into the owner's key storage
// without storing a handle anywhere, so the write barrier has to fire where the key
// is written. The VALUE is a string so that nothing else can remember the owner: a
// store of any other value through the owner logs it too, which would let this
// pass with the key's barrier gone.
TEST_CASE("gc: a key created in an old object's array survives young collections") {
    std::string src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            @TYPES@
            class Bag;  string name; string keyed[k_t]; endclass
            Bag  bag;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 96; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 128; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic Cell mk(input int v);
                Cell c;
                c     = new;
                c.v   = v;
                c.tag = "key-into-old";
                return c;
            endfunction
            function automatic void stash(input Bag b, input int base);
                string pad;
                pad = "";
                for (int i = 0; i < 4; i++) begin
                    k_t k;
                    pad = {pad, "x"};
                    @BUILD@
                    b.keyed[k] = pad;
                end
            endfunction
            function automatic int walk();
                k_t k;
                int s;
                s = 0;
                if (bag.keyed.first(k)) begin
                    do begin
                        Cell c;
                        @READ@
                        s = s + (c.tag == "key-into-old" ? c.v : 1000000) + bag.keyed[k].len();
                    end while (bag.keyed.next(k));
                end
                return s;
            endfunction
            initial begin
                bag      = new;
                bag.name = "long-lived-bag";
                repeat (16) @(posedge clk);
                stash(bag, 61);
                repeat (16) @(posedge clk);
                $display("%0d %0d", bag.keyed.num(), walk());
            end
        endmodule
    )";
    const auto  put = [&](std::string_view token, std::string_view text) {
        src = with_token(std::move(src), token, text);
    };
    SUBCASE("the key is a handle") {
        put("@TYPES@", "typedef Cell k_t;");
        put("@BUILD@", "k = mk(base + i);");
        put("@READ@", "c = k;");
    }
    SUBCASE("the key is a string and a handle") {
        put("@TYPES@", "typedef struct { string s; Cell h; } k_t;");
        put("@BUILD@", "k.s = pad; k.h = mk(base + i);");
        put("@READ@", "c = k.h;");
    }
    // Cells 61..64 (250) plus value lengths 1..4 (10).
    const std::string expected = "4 260\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
      run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.collections > 1u);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
    CHECK(yg.remembered > 0u);
}

// The array is local to a task that is suspended while the collector runs, so it
// is reached as a registered container of that activation, not through a root
// table or an object's map.
TEST_CASE("gc: a variable-length key in an array local to a suspended task survives") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            typedef struct { string s; Cell h; } k_t;
            bit  clk;
            Junk sink;
            initial begin
                clk = 0;
                for (int i = 0; i < 32; i++) #5 clk = ~clk;
            end
            always @(negedge clk) begin
                for (int i = 0; i < 64; i++) begin
                    sink = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
            function automatic Cell mk(input int v);
                Cell c;
                c     = new;
                c.v   = v;
                c.tag = "key-local";
                return c;
            endfunction
            task automatic hold();
                int keyed[k_t];
                k_t k;
                int s;
                for (int i = 0; i < 4; i++) begin
                    k.h = mk(61 + i);
                    k.s = {k.s, "x"};
                    keyed[k] = (61 + i) * 2;
                end
                k.h = null;
                repeat (6) @(posedge clk);
                s = 0;
                if (keyed.first(k)) begin
                    do s = s + (k.h.tag == "key-local" ? k.h.v : 1000000) + k.s.len() + keyed[k];
                    while (keyed.next(k));
                end
                $display("%0d %0d", keyed.num(), s);
            endtask
            initial hold();
        endmodule
    )";
    const std::string expected = "4 760\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    // `container_roots` cannot witness the registration: it counts the last
    // collection's, and by then the task has returned. The values are the oracle.
    CHECK(st.collections > 0u);
}

// -- What waits on an event object ----------------------------------------------
//
// `x <= @(e) v` stages `v` in a record and `->> @(e) f` records `f`, both until `e`
// is triggered. Nothing but `e` can release either, so each is reachable exactly
// while `e` is (RuntimeInternal.h, event_gc_waiting): held while something can still
// trigger `e`, and reclaimed with `e` otherwise, including when the staged value is
// what names `e`.
//
// The targets `s` and `arr` take records that stage a handle. `stage` runs in a
// task so that the record is the only thing naming the object once it returns, and
// `churn` allocates what takes over a line a collection freed.
static std::string waiting_design(std::string_view body) {
    std::string src = R"(
        module m;
            class H; int x; string tag; endclass
            class Junk; int x; string tag; endclass
            typedef struct { int a; H h; } S_t;
            S_t  s;
            H    arr[2];
            Junk keep;
            bit  clk;
            event e, e2;
            function automatic H mk(input int v);
                H h;
                h     = new;
                h.x   = v;
                h.tag = "staged";
                return h;
            endfunction
            function automatic S_t pack(input int v);
                S_t t;
                t.a = v;
                t.h = mk(v);
                return t;
            endfunction
            task automatic churn();
                repeat (4) begin
                    for (int i = 0; i < 300; i++) begin
                        keep     = new;
                        keep.x   = 32'h5A5A5A5A;
                        keep.tag = "junk";
                    end
                    #1;
                end
            endtask
            function automatic string show();
                return $sformatf("%0d %0d %s", s.a, s.h.x, s.h.tag);
            endfunction
    )";
    src += body;
    src += "\n        endmodule\n";
    return src;
}

TEST_CASE("gc: a value staged until an event survives while the event can be triggered") {
    std::string body;
    SUBCASE("one event") {
        body = R"(
            task automatic stage(); s <= @(e) pack(7); endtask
            initial begin stage(); churn(); -> e; #1; $display("%s", show()); end
        )";
    }
    SUBCASE("either of two events") {
        body = R"(
            task automatic stage(); s <= @(e or e2) pack(7); endtask
            initial begin stage(); churn(); -> e2; #1; $display("%s", show()); end
        )";
    }
    SUBCASE("the second occurrence of an event") {
        body = R"(
            task automatic stage(); s <= repeat (2) @(e) pack(7); endtask
            initial begin stage(); churn(); -> e; #1; churn(); -> e; #1; $display("%s", show()); end
        )";
    }
    SUBCASE("an event or a signal edge") {
        body = R"(
            task automatic stage(); s <= @(e or posedge clk) pack(7); endtask
            initial begin stage(); churn(); clk = 1; #1; $display("%s", show()); end
        )";
    }
    // The control of a nonblocking assignment cannot be an automatic variable, so an
    // event goes out of reach by its variable taking another object.
    SUBCASE("an event that is gone, or one that is not") {
        body = R"(
            event gone;
            task automatic stage();
                event other;
                s <= @(gone or e) pack(7);
                gone = other;
            endtask
            initial begin stage(); churn(); -> e; #1; $display("%s", show()); end
        )";
    }
    SUBCASE("a whole array") {
        body = R"(
            task automatic stage();
                H tmp[2];
                tmp[1] = mk(7);
                arr <= @(e) tmp;
            endtask
            initial begin
                stage(); churn(); -> e; #1;
                $display("7 %0d %s", arr[1].x, arr[1].tag);
            end
        )";
    }
    const std::string src      = waiting_design(body);
    const std::string expected = "7 7 staged\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
}

// The control is old and the value young, in a young-only run: a young collection
// has no opinion about an old event, which has to read as "reachable" both for
// tracing what waits on it and for not dropping it.
TEST_CASE("gc: a value staged until an old event survives young collections") {
    const std::string src = waiting_design(R"(
            event f;
            task automatic stage(); s <= @(e) pack(7); endtask
            task automatic subscribe();
                event other;
                ->> @(e) f;
                s.a <= @(f) 9;
                f = other;
            endtask
            initial begin
                churn(); churn();
                stage(); subscribe();
                churn(); churn();
                -> e;
                #1;
                $display("%s", show());
            end
    )");
    // The object `f` named is held by its subscription alone once `f` takes another.
    // Triggered through the subscription, it releases the assignment of 9 one region
    // after the staged struct lands.
    const std::string expected = "9 7 staged\n";
    check_cadences(src, expected);
    const rt_gc_stats yg =
      run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 1u);
}

// An event named only by a subscription on another event, two deep: reaching `a`
// reaches the first object, and only then is the second known to be reachable, so
// one pass over the subscriptions is not enough. Triggering `a` runs the chain,
// which ends in an assignment to `seen`, and each trigger stamps its object --
// which is a filler object's field if the event was freed.
TEST_CASE("gc: events chained through subscriptions survive while the first can be triggered") {
    const std::string src = event_design(EventStore::Trigger, R"(
            event a, e1, e2;
            int   seen;
            task automatic chain();
                event n1, n2;
                e1 = n1;
                e2 = n2;
                ->> @(e1) e2;
                ->> @(a) e1;
                seen <= @(e2) 1;
                e1 = null;
                e2 = null;
            endtask
            initial begin
                drop();
                chain();
                drop();
                repeat (2) begin
                    #1;
                    fill(1000);
                end
                -> a;
                #1;
                check();
                $display("bad=%0d held=%0d seen=%0d", bad, held.size(), seen);
            end
    )");
    const std::string expected = "bad=0 held=2000 seen=1\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_ordinary);
    CHECK(st.collections > 0u);
}

// Reclamation. Every pass puts a new object in the control's variable, with
// something waiting on it, so the object of the pass before is named by nothing.
// The live count the last collection measured and the number of events still
// holding a trigger id both stay far below the pass count.
TEST_CASE("gc: what waits on an event nothing names is reclaimed with it") {
    std::string body;
    SUBCASE("a subscription") {
        body = R"(
            event a, f;
            task automatic once(input int i);
                event na, nf;
                a = na;
                f = nf;
                ->> @(a) f;
            endtask
        )";
    }
    SUBCASE("a staged value") {
        body = R"(
            event a;
            task automatic once(input int i);
                event na;
                a = na;
                s <= @(a) pack(i);
            endtask
        )";
    }
    SUBCASE("a staged value waiting on two such events") {
        body = R"(
            event a, b;
            task automatic once(input int i);
                event na, nb;
                a = na;
                b = nb;
                s <= @(a or b) pack(i);
            endtask
        )";
    }
    SUBCASE("a staged value that names the event it waits on") {
        body = R"(
            typedef struct { int a; event ev; H h; } E_t;
            E_t   es;
            event ctl;
            task automatic once(input int i);
                E_t   t;
                event n;
                t.a  = i;
                t.ev = n;
                t.h  = mk(i);
                ctl  = n;
                es <= @(ctl) t;
            endtask
        )";
    }
    body += R"(
            initial begin
                for (int i = 0; i < 3000; i++) begin
                    once(i);
                    #1;
                end
                $display("done");
            end
    )";
    const std::string src      = waiting_design(body);
    const std::string expected = "done\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary);
    CHECK(st.collections > 1u);
    CHECK(st.objects_allocated >= 3000u);
    CHECK(st.objects_live < 256u);
    // An id is given back by a collection, so the passes since the last one hold theirs.
    CHECK(rt_event_control_count() < 1000u);
    CHECK(run_capture(src, gc_cfg(cadence_stress)) == expected);
}

// A trigger id goes back when its event is reclaimed, and the next event to become
// a control takes it. What waited on the first event must be gone by then: a record
// left on the id would be released by the second event's trigger and write `y`.
TEST_CASE("gc: an event takes a reclaimed event's trigger id without what waited on it") {
    constexpr std::string_view src = R"(
        module m;
            int   x, y;
            event a, b;
            task automatic once(input int i);
                event n;
                a = n;
                y <= @(a) i + 1;
            endtask
            task automatic last();
                x <= @(b) 777;
                -> b;
            endtask
            initial begin
                for (int i = 0; i < 3000; i++) begin
                    once(i);
                    #1;
                end
                last();
                #1;
                $display("%0d %0d", x, y);
            end
        endmodule
    )";
    const std::string expected = "777 0\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_ordinary);
    CHECK(st.collections > 1u);
    CHECK(rt_event_control_count() < 1000u);
}

// -- Identity numbers -----------------------------------------------------------
//
// A handle is a key, and is formatted, as its object's identity number (Gc.h,
// rt_gc_identity). The number is kept in a table beside the heap that names the
// object by its address, so an entry must go when its object does: left behind, it
// would hand the dead object's number to whatever is allocated at that address
// next. Every pass numbers a new object by formatting it and drops it. The numbers
// must keep rising, which they do not once an address is reused under a stale
// entry, and the table must stay far below the pass count.
TEST_CASE("gc: an identity number is forgotten with its object") {
    std::string src = R"(
        module m;
            class C; int v; string tag; endclass
            C   held[$];
            int bad, last;
            function automatic void once(input int i);
                C      c;
                string s;
                int    id;
                c     = new;
                c.v   = i;
                c.tag = "numbered";
                $sformat(s, "%0d", c);
                id = s.atoi();
                if (id <= last) bad++;
                last = id;
                held.push_back(c);
                if (held.size() > @HELD@) void'(held.pop_front());
            endfunction
            initial begin
                for (int i = 0; i < 3000; i++) begin
                    once(i);
                    #1;
                end
                $display("bad=%0d last=%0d", bad, last);
            end
        endmodule
    )";
    const auto hold = [&](std::string_view n) { src.replace(src.find("@HELD@"), 6, n); };
    const std::string expected = "bad=0 last=3000\n";
    SUBCASE("with full collections") {
        hold("0");
        const rt_gc_stats st = run_stats(src, expected, cadence_ordinary);
        CHECK(st.collections > 1u);
        CHECK(st.identities < 1000u);
    }
    // After the first collection every object here dies young, so its number is
    // found through the list of objects numbered since the last collection.
    SUBCASE("with young collections only") {
        hold("0");
        const rt_gc_stats st =
          run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
        CHECK(st.full_collections == 1u);
        CHECK(st.young_collections > 1u);
        CHECK(st.identities < 1000u);
    }
    // Held for 300 passes, an object is old by the time it is dropped, and only a
    // full collection, reading the whole table, can find its number. Every second
    // collection is full: left to its policy, this small heap never grows enough
    // to ask for one, and what is old and dead then keeps its number as it keeps
    // its memory.
    SUBCASE("objects that grow old before they die") {
        hold("300");
        const rt_gc_stats st = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, 2);
        CHECK(st.full_collections > 1u);
        CHECK(st.promoted > 300u);
        CHECK(st.identities < 1000u);
    }
    SUBCASE("collecting at every allocation") {
        hold("300");
        CHECK(run_capture(src, gc_cfg(cadence_stress)) == expected);
    }
}

// An object keeps its number across collections for as long as it lives, old or
// young, and a key holds its object by that number alone: the collector resolves
// the number to reach the object, and traversal resolves it to hand the handle back.
TEST_CASE("gc: an object keeps its identity number across collections") {
    constexpr std::string_view src = R"(
        module m;
            class C; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            int  keyed[C];
            C    kept;
            Junk sink;
            function automatic string number(input C c);
                return $sformatf("%0d", c);
            endfunction
            function automatic void install();
                for (int i = 0; i < 4; i++) begin
                    C c;
                    c        = new;
                    c.v      = 10 + i;
                    c.tag    = "keyed";
                    keyed[c] = i;
                    if (i == 2) kept = c;
                end
            endfunction
            task automatic churn();
                repeat (4) begin
                    for (int i = 0; i < 300; i++) begin
                        sink     = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                    #1;
                end
            endtask
            initial begin
                string first;
                install();
                first = number(kept);
                churn();
                $write("%s %s:", first, number(kept));
                foreach (keyed[k]) $write(" %0d-%s", k.v, number(k));
                $display;
            end
        endmodule
    )";
    const std::string expected = "3 3: 10-1 11-2 12-3 13-4\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_stress);
    CHECK(st.collections > 0u);
}

// An object too large for a block has a mapping of its own (Gc.h). Generated code
// allocates one through the runtime rather than inline, a dead one's mapping is kept
// for the next object of its size, and its finalizer runs when the object dies, not
// when the mapping goes. So: a kept object's first and last words survive a churn of
// objects of the same class and of another large size, an object put where a dead
// one was starts zeroed, and each churned object's string is freed. That a mapping
// is reused is checked at the C interface (gc_model_test.cpp); a run cannot see it.
TEST_CASE("gc: objects larger than a block survive while held and start zeroed") {
    constexpr std::string_view src = R"(
        module m;
            class Big;   int v; int pad[10000]; string tag; endclass
            class Other; int v; int pad[13000]; endclass
            Big   kept, sink;
            Other other;
            task automatic churn();
                repeat (6) begin
                    for (int i = 0; i < 40; i++) begin
                        sink           = new;
                        sink.v         = 32'h5A5A5A5A;
                        sink.pad[9999] = 32'h5A5A5A5A;
                        sink.tag       = "junk";
                        other          = new;
                        other.pad[0]   = 32'h5A5A5A5A;
                    end
                    #1;
                end
            endtask
            initial begin
                int bad;
                bad            = 0;
                kept           = new;
                kept.v         = 42;
                kept.pad[9999] = 43;
                kept.tag       = "kept";
                churn();
                if (kept.v != 42 || kept.pad[9999] != 43 || kept.tag != "kept") bad++;
                if (kept.pad[0] != 0 || kept.pad[5000] != 0) bad++;
                sink  = new;
                if (sink.v != 0 || sink.pad[9999] != 0 || sink.tag != "") bad++;
                $display("big %0d", bad);
            end
        endmodule
    )";
    const std::string expected = "big 0\n";
    check_cadences(src, expected);
    const rt_gc_stats st = run_stats(src, expected, cadence_ordinary);
    CHECK(st.collections > 10u);
    CHECK(st.owned_bytes == 0u);
}

// -- 9. Design state is read by the cards stored to (docs/design/garbage-collection.md) --
//
// A young collection reads the handle slots of the cards a store to design state logged since the
// last collection, and no others. Each case below puts one young object into a state slot by the
// writer under test, after the first (full) collection and with young collections only, and holds it
// by that slot alone while junk is allocated over whatever is freed. Where two slots are involved, a
// pad of state between them keeps them in different cards, so a store logged for one cannot stand for
// the other.

namespace {

// A design whose process stores a young object into design state at time 20, after the first
// collection, and prints what the slot holds at 60. Junk of the same shape is allocated for the
// whole window, so a freed object comes back overwritten with 0x5A5A5A5A.
std::string state_store_design(std::string_view decls, std::string_view store, std::string_view show) {
    std::string src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
    )";
    src += decls;
    src += R"(
            Junk sink;
            initial begin
                for (int i = 0; i < 80; i++) begin
                    #1;
                    for (int k = 0; k < 128; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial begin
                #20;
    )";
    src += store;
    src += R"(
                #40;
    )";
    src += show;
    src += R"(
            end
        endmodule
    )";
    return src;
}

// The young-only run every case below makes: one full collection, then young ones, with the barrier
// having logged a card.
void check_state_store(const std::string& src, const std::string& expected) {
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.state_cards_logged > 0u);
}

} // namespace

TEST_CASE("gc: a young object stored into a scalar state slot survives young collections") {
    check_state_store(state_store_design("Cell slot;",
                                         "slot = new; slot.v = 4242; slot.tag = \"stored\";",
                                         "$display(\"%0d %s\", slot.v, slot.tag);"),
                      "4242 stored\n");
}

TEST_CASE("gc: a young object stored into a state array element by a run-time index survives") {
    check_state_store(state_store_design("Cell arr[64]; int i;",
                                         "i = 37; arr[i] = new; arr[i].v = 4242; arr[i].tag = \"stored\";",
                                         "$display(\"%0d %s %0d\", arr[37].v, arr[37].tag, arr[0] == null);"),
                      "4242 stored 1\n");
}

TEST_CASE("gc: a young object stored into a state struct member survives") {
    check_state_store(state_store_design("typedef struct { int n; Cell c; } S_t; S_t s;",
                                         "s.c = new; s.c.v = 4242; s.c.tag = \"stored\";",
                                         "$display(\"%0d %s\", s.c.v, s.c.tag);"),
                      "4242 stored\n");
}

TEST_CASE("gc: a young object committed to a state slot by a nonblocking assignment survives") {
    check_state_store(state_store_design("Cell slot;",
                                         "begin Cell t = new; slot <= t; end #1; slot.v = 4242; slot.tag = \"stored\";",
                                         "$display(\"%0d %s\", slot.v, slot.tag);"),
                      "4242 stored\n");
}

TEST_CASE("gc: a young object delayed into a state array by a nonblocking assignment survives") {
    check_state_store(state_store_design("Cell arr[2]; int pad[300]; Cell src[2];",
                                         "src[1] = new; src[1].v = 4242; src[1].tag = \"stored\"; "
                                         "arr <= #5 src; src[1] = null; #10;",
                                         "$display(\"%0d %s\", arr[1].v, arr[1].tag);"),
                      "4242 stored\n");
}

TEST_CASE("gc: a young object $cast into a state slot survives") {
    check_state_store(state_store_design(R"(
            class Base; int v; string tag; endclass
            class Derived extends Base; endclass
            Base b;
            int pad[300];
            Derived d;
            int ok;)",
                                         "begin Derived t; t = new; t.v = 4242; t.tag = \"stored\"; b = t; "
                                         "ok = $cast(d, b); b = null; end",
                                         "$display(\"%0d %0d %s\", ok, d.v, d.tag);"),
                      "1 4242 stored\n");
}

TEST_CASE("gc: a young object copied into a state struct by an aggregate copy survives") {
    check_state_store(state_store_design(R"(
            typedef struct { int n; Cell c; } S_t;
            S_t s1;
            int pad[300];
            S_t s2;)",
                                         "s2.c = new; s2.c.v = 4242; s2.c.tag = \"stored\"; s1 = s2; s2.c = null;",
                                         "$display(\"%0d %s\", s1.c.v, s1.c.tag);"),
                      "4242 stored\n");
}

TEST_CASE("gc: a young mailbox stored into a state slot survives") {
    check_state_store(state_store_design("mailbox #(int) mb; int got;",
                                         "mb = new; mb.put(4242);",
                                         "mb.get(got); $display(\"%0d\", got);"),
                      "4242\n");
}

TEST_CASE("gc: a young object stored through a ref into a state slot after a suspend survives") {
    check_state_store(state_store_design(R"(
            Cell slot;
            task automatic fill(ref Cell c);
                #10;
                c = new; c.v = 4242; c.tag = "stored";
            endtask)",
                                         "fill(slot);",
                                         "$display(\"%0d %s\", slot.v, slot.tag);"),
                      "4242 stored\n");
}

TEST_CASE("gc: a young object copied out through an output formal into a state slot survives") {
    check_state_store(state_store_design(R"(
            Cell slot;
            task automatic get(output Cell c);
                #10;
                c = new; c.v = 4242; c.tag = "stored";
            endtask)",
                                         "get(slot);",
                                         "$display(\"%0d %s\", slot.v, slot.tag);"),
                      "4242 stored\n");
}

// What the cards are for: a young collection reads the slots of the cards stored to and not the others.
// Twenty thousand slots hold objects that nothing stores to again, beside a churn; no collection after
// the first reads more than the few cards the design stores to.
TEST_CASE("gc: a young collection reads no state slot nothing stored to") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; endclass
            Cell slots[20000];
            Cell keep;
            int  n;
            initial begin
                foreach (slots[i]) slots[i] = new;
                repeat (60) begin
                    repeat (200) begin keep = new; keep.v = n; n++; end
                    #1;
                end
                $display("%0d", n);
            end
        endmodule
    )";
    const rt_gc_stats          yg  = run_stats(src, "12000\n", cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 1u);
    // The last collection was young: the slot `keep` is in one card, which the churn stored to.
    CHECK(yg.state_slots_read <= 4u * (RT_GC_CARD_BYTES / 8u));
    const rt_gc_stats full = run_stats(src, "12000\n", cadence_ordinary, nursery_bytes_small, 1);
    CHECK(full.state_slots_read >= 20000u);
}

// A queue of handles copied out through an output formal into an element of a queue
// that a promoted object owns, after the task was suspended across young
// collections. The copy-out is an assignment the caller makes when the task
// returns, with the barrier of any store into the object's container; the callee
// used to write through the element's address, which names no owner to log.
TEST_CASE("gc: a queue copied out through an output formal into a promoted object's container survives") {
    constexpr std::string_view src      = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            class Box;  string name; Cell qq[$][$]; endclass
            Box  box;
            Junk sink;
            function automatic void install();
                Cell none[$];
                box      = new;
                box.name = "long-lived-box";
                box.qq.push_back(none);
            endfunction
            task automatic make(output Cell r[$], input int v);
                Cell f;
                #20;
                f     = new;
                f.v   = v;
                f.tag = "copied-out";
                r.push_back(f);
                f     = null;
            endtask
            initial begin
                for (int i = 0; i < 80; i++) begin
                    #1;
                    for (int k = 0; k < 128; k++) begin
                        sink = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            end
            initial begin
                install();
                #20;
                make(box.qq[0], 777);
                #20;
                $display("%0d %0d %s", box.qq[0].size(), box.qq[0][0].v, box.qq[0][0].tag);
            end
        endmodule
    )";
    const std::string          expected = "1 777 copied-out\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.promoted > 0u);
}

// -- 10. Containers of design state are walked by the ones mutated (docs/design/garbage-collection.md) --
//
// A young collection walks the containers of design state that a mutation logged since the last collection
// and no others. Each case puts one young object into a container by the writer under test, after the first
// (full) collection and with young collections only, and holds it by that container alone while junk is
// allocated over whatever is freed. Where an operation must log by itself, a pause before it lets a
// collection clear whatever an earlier operation logged; where it copies from another container, nothing
// pauses between, so the copy is not of an object a collection has already made old.

namespace {

void check_container_store(const std::string& src, const std::string& expected) {
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 0u);
    CHECK(yg.state_containers_logged > 0u);
}

constexpr std::string_view make_cell = "Cell c; c = new; c.v = 4242; c.tag = \"stored\"; ";

} // namespace

TEST_CASE("gc: a young object pushed onto a state queue survives young collections") {
    check_container_store(
      state_store_design("Cell q[$];",
                         std::string("begin ") + std::string(make_cell) + "q.push_back(c); c = null; end",
                         "$display(\"%0d %s\", q[0].v, q[0].tag);"),
      "4242 stored\n");
}

TEST_CASE("gc: a young object stored into an element of a state queue survives") {
    check_container_store(state_store_design("Cell q[$];",
                                             std::string("q.push_back(null); q.push_back(null); #10; begin ") +
                                               std::string(make_cell) + "q[1] = c; c = null; end",
                                             "$display(\"%0d %s %0d\", q[1].v, q[1].tag, q[0] == null);"),
                          "4242 stored 1\n");
}

TEST_CASE("gc: a state queue assigned a queue of young objects survives") {
    check_container_store(state_store_design("Cell q[$]; Cell src[$];",
                                             std::string("begin ") + std::string(make_cell) +
                                               "src.push_back(c); c = null; q = src; src.delete(); end",
                                             "$display(\"%0d %s\", q[0].v, q[0].tag);"),
                          "4242 stored\n");
}

TEST_CASE("gc: a state dynamic array made by new[n](old) from young objects survives") {
    check_container_store(state_store_design("Cell d[]; Cell s[];",
                                             std::string("begin ") + std::string(make_cell) +
                                               "s = new[1]; s[0] = c; c = null; d = new[1](s); s.delete(); end",
                                             "$display(\"%0d %s\", d[0].v, d[0].tag);"),
                          "4242 stored\n");
}

TEST_CASE("gc: a young object inserted into a state associative array as a value survives") {
    check_container_store(state_store_design("Cell a[int];",
                                             std::string("begin ") + std::string(make_cell) + "a[7] = c; c = null; end",
                                             "$display(\"%0d %s\", a[7].v, a[7].tag);"),
                          "4242 stored\n");
}

TEST_CASE("gc: a young object inserted into a state associative array as a key survives") {
    check_container_store(state_store_design("int k[Cell];",
                                             std::string("begin ") + std::string(make_cell) + "k[c] = 1; c = null; end",
                                             "foreach (k[x]) $display(\"%0d %s\", x.v, x.tag);"),
                          "4242 stored\n");
}

TEST_CASE("gc: a young object pushed onto a queue nested in a state queue survives") {
    check_container_store(state_store_design("Cell qq[$][$]; Cell row[$];",
                                             std::string("qq.push_back(row); #10; begin ") + std::string(make_cell) +
                                               "qq[0].push_back(c); c = null; end",
                                             "$display(\"%0d %s\", qq[0][0].v, qq[0][0].tag);"),
                          "4242 stored\n");
}

// What the flags are for: a young collection walks the containers mutated and not the others. A queue of
// twenty thousand objects that nothing mutates again sits beside the slot a churn stores to, in the same
// card, and no collection after the first walks it.
TEST_CASE("gc: a young collection walks no state container nothing mutated") {
    constexpr std::string_view src = R"(
        module m;
            class Cell; int v; endclass
            Cell q[$];
            Cell keep;
            int  n;
            initial begin
                repeat (20000) begin keep = new; q.push_back(keep); end
                repeat (60) begin
                    repeat (200) begin keep = new; keep.v = n; n++; end
                    #1;
                end
                $display("%0d %0d", q.size(), n);
            end
        endmodule
    )";
    const rt_gc_stats yg = run_stats(src, "20000 12000\n", cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections > 1u);
    CHECK(yg.state_containers_read == 0u);
    const rt_gc_stats full = run_stats(src, "20000 12000\n", cadence_ordinary, nursery_bytes_small, 1);
    CHECK(full.state_containers_read == 1u);
}

// An event made by the initializer of a class body is stored into the body after it was made. The
// allocation can collect with the body held only by the code making it, which promotes the body, and
// the store then lands in an old object nothing logged: the event must be logged by the initializer.
// Collecting at every allocation is what reaches it; the event is waited on and triggered after a churn.
TEST_CASE("gc: an event made by a class body's initializer survives in a body a collection promoted") {
    constexpr std::string_view src      = R"(
        module m;
            class Holder; event ev; int v; endclass
            class Junk; int v; string tag; endclass
            Holder h;
            Junk   sink;
            int    hits;
            initial begin
                h   = new;
                h.v = 7;
                for (int i = 0; i < 400; i++) begin
                    sink     = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
                fork begin @(h.ev); hits++; end join_none
                #1;
                -> h.ev;
                #1;
                $display("%0d %0d", hits, h.v);
            end
        endmodule
    )";
    const std::string          expected = "1 7\n";
    check_cadences(src, expected);
    CHECK(run_capture(src, gc_cfg(cadence_stress, nursery_bytes_small, full_every_never)) == expected);
}

// -- Frames that ran ----------------------------------------------------------------------
//
// A young collection reads the coroutine frames that ran since a collection at a safepoint retired
// them, and the frames of callers parked in a call that handed out a pointer into them. Every other
// parked frame was read by a collection that left what it holds old, and nothing stores into it
// until its coroutine resumes (Gc.h, rt_gc_frame). The cases below hold an object ONLY in such a
// frame, let young collections run beside it, and read the object back. They run young-only
// (`full_every_never`) where they can: under stress a full collection reads every frame and would
// mask a frame the young one missed.
//
// Oracle: LRM 8.4 gives an object no destructor, so a program cannot see reclamation. A frame the
// collector wrongly skipped turns into a read of the junk that took the object's granule (the
// filler writes 32'h5A5A5A5A into every object it makes) and a different line of output.

// A module with the two classes and `churn`, which allocates 128 junk objects in each of `n` time
// steps: a collection every few steps, all of them young after the first. `body` is the rest.
static std::string frames_design(std::string_view body) {
    std::string src = R"(
        module m;
            class Cell; int v; string tag; endclass
            class Junk; int v; string tag; endclass
            Junk sink;
            task automatic churn(input int n);
                for (int i = 0; i < n; i++) begin
                    #1;
                    for (int k = 0; k < 128; k++) begin
                        sink     = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                end
            endtask
    )";
    src += body;
    src += "\n        endmodule\n";
    return src;
}

// Two tasks each hold an object in a local across 1000 time steps, 120 of which churn. The first
// collection reads their frames and retires them; the young ones after it never read them again,
// and a full one must.
TEST_CASE("gc frames: an object held only by a long-suspended frame survives young and full collections") {
    const std::string src      = frames_design(R"(
            int sum, lens;
            task automatic hold(input int k);
                Cell c;
                c      = new;
                c.v    = k;
                c.tag  = "held";
                #1000;
                sum    = sum + c.v;
                lens   = lens + c.tag.len();
            endtask
            initial begin fork hold(7); hold(9); join_none end
            initial churn(120);
            initial begin #2000; $display("%0d %0d", sum, lens); end
    )");
    const std::string expected = "16 8\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections >= 10u);
    const rt_gc_stats fl = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, 3);
    CHECK(fl.full_collections >= 4u);
}

// A task replaces the object its local holds, 30 times, and parks for four time steps after each,
// while collections run. The object it holds at each park is new since the last collection, and
// the frame has resumed since the one before: a young collection must read it again.
TEST_CASE("gc frames: a frame that resumes, allocates and suspends is read again") {
    const std::string src      = frames_design(R"(
            int total;
            task automatic walker();
                Cell c;
                for (int i = 0; i < 30; i++) begin
                    c      = new;
                    c.v    = i;
                    c.tag  = "step";
                    #4;
                    total  = total + c.v + c.tag.len();
                end
            endtask
            initial walker();
            initial churn(130);
            initial begin #200; $display("%0d", total); end
    )");
    const std::string expected = "555\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections >= 10u);
    const rt_gc_stats ys = run_stats(src, expected, cadence_stress, nursery_bytes_small, full_every_never);
    CHECK(ys.young_collections >= 100u);
}

// The caller parks in a call that handed its callee a pointer into its frame: a `ref` formal
// bound to its automatic variable. The callee suspends across collections, which retire every
// other frame, stores a fresh object through the pointer, and suspends across more of them
// before it returns. The object is held only by the caller's frame throughout, and the caller does
// not resume until the call has returned.
TEST_CASE("gc frames: a fresh object stored through a ref into a parked caller's variable survives") {
    std::string src;
    SUBCASE("a task stores through its ref formal") {
        src = frames_design(R"(
            task automatic fill(ref Cell slot, input int v);
                Cell f;
                #20;
                f       = new;
                f.v     = v;
                f.tag   = "through-ref";
                slot    = f;
                f       = null;
                #20;
            endtask
            task automatic body();
                Cell mine;
                fill(mine, 4242);
                $display("%0d %s", mine.v, mine.tag);
            endtask
            initial body();
            initial churn(60);
        )");
    }
    SUBCASE("a task forwards its ref formal to another task, which stores through it") {
        src = frames_design(R"(
            task automatic inner(ref Cell slot, input int v);
                Cell f;
                #20;
                f       = new;
                f.v     = v;
                f.tag   = "through-ref";
                slot    = f;
                f       = null;
                #20;
            endtask
            task automatic outer(ref Cell slot, input int v);
                #5;
                inner(slot, v);
                #5;
            endtask
            task automatic body();
                Cell mine;
                outer(mine, 4242);
                $display("%0d %s", mine.v, mine.tag);
            endtask
            initial body();
            initial churn(70);
        )");
    }
    const std::string expected = "4242 through-ref\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections >= 5u);
}

// The same for an output formal, which the callee copies out through a pointer into the caller's
// frame at completion. The callee fires an event as its last statement, which queues a process that
// allocates enough to collect from inside its activation; the callee's completion then copies the
// object out and queues the caller behind that process. So the collection that must find the object
// is one that runs after the copy-out and before the caller can run its resume hook.
TEST_CASE("gc frames: a fresh object copied out into a parked caller's variable survives") {
    const std::string design   = frames_design(R"(
            event go;
            task automatic get(output Cell c);
                Cell f;
                #20;
                f       = new;
                f.v     = 777;
                f.tag   = "copied-out";
                c       = f;
                f       = null;
                -> go;
            endtask
            task automatic body();
                Cell mine;
                get(mine);
                $display("%0d %s", mine.v, mine.tag);
            endtask
            initial body();
            initial churn(40);
            initial begin
                @(go);
                for (int k = 0; k < @N@; k++) begin
                    sink     = new;
                    sink.v   = 32'h5A5A5A5A;
                    sink.tag = "junk";
                end
            end
    )");
    const std::string src      = with_count(design, "@N@", 20000);
    const std::string stressed = with_count(design, "@N@", 1000);
    const std::string expected = "777 copied-out\n";
    check_cadences(src, expected, stressed, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.emergency_collections > 0u);
    const rt_gc_stats ys = run_stats(stressed, expected, cadence_stress, nursery_bytes_small, full_every_never);
    CHECK(ys.emergency_collections > 0u);
}

// The shape testbenches have: a task blocks in `mailbox.get(msg)` and then works with the message
// across time. The wait is expanded into the task's own coroutine (the mailbox's blocking methods
// are not task calls), so the frame is retired by the collections that run while it waits, and
// the message is popped into `msg` by the task itself after it resumes. The message is held only
// by `msg` from then on, across twenty more steps of collections.
TEST_CASE("gc frames: a message received by a task that waited for it is held by the task's frame") {
    const std::string src      = frames_design(R"(
            mailbox #(Cell) mb;
            function automatic Cell make(input int v);
                Cell c = new;
                c.v    = v;
                c.tag  = "mail";
                return c;
            endfunction
            task automatic consumer();
                Cell msg;
                mb.get(msg);
                #20;
                $display("%0d %s", msg.v, msg.tag);
            endtask
            initial begin mb = new; consumer(); end
            initial begin
                #20;
                mb.put(make(31));
            end
            initial churn(60);
    )");
    const std::string expected = "31 mail\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections >= 5u);
}

// A collection from inside an allocation interrupts a task that goes on storing into its frame
// without passing the resume hook, so it must leave the frame among those a young collection
// reads. The task allocates enough to be interrupted in each of four rounds, stores a fresh
// object, and parks across collections.
TEST_CASE("gc frames: a frame interrupted by a collection inside an allocation stays read") {
    const std::string src      = frames_design(R"(
            int total;
            task automatic grind();
                Cell c;
                for (int round = 0; round < 4; round++) begin
                    for (int k = 0; k < 5000; k++) begin
                        sink     = new;
                        sink.v   = 32'h5A5A5A5A;
                        sink.tag = "junk";
                    end
                    c      = new;
                    c.v    = round;
                    c.tag  = "grind";
                    #16;
                    total  = total + c.v + c.tag.len();
                end
            endtask
            initial grind();
            initial churn(70);
            initial begin #200; $display("%0d", total); end
    )");
    const std::string expected = "26\n";
    check_cadences(src, expected);
    const rt_gc_stats yg = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.emergency_collections >= 4u);
    CHECK(yg.young_collections >= 8u);
}

// What the scheme is for: a young collection reads the frames that ran, not the frames parked. 300
// tasks each hold an object and wait on an event that never fires, beside a task that churns; no
// collection after the first reads a frame it did not need to. A full collection reads them all.
TEST_CASE("gc frames: a young collection reads the frames that ran and not the frames parked") {
    const std::string src      = frames_design(R"(
            event never;
            int   sum;
            task automatic park(input int k);
                Cell h;
                h      = new;
                h.v    = k;
                @(never);
                sum    = sum + h.v;
            endtask
            initial begin
                for (int i = 0; i < 300; i++) begin fork park(i); join_none end
                churn(200);
                $display("done");
            end
    )");
    const std::string expected = "done\n";
    const rt_gc_stats yg       = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(yg.full_collections == 1u);
    CHECK(yg.young_collections >= 10u);
    // The last collection was young: only the task that churns ran since the one before.
    CHECK(yg.frames_read == 1u);
    const rt_gc_stats fl = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, 1);
    CHECK(fl.young_collections == 0u);
    CHECK(fl.frames_read >= 300u);
}

// The clause of a sort runs once per element while the keys made so far and the elements are
// only in containers (docs/design/containers.md, "Sorting").
TEST_CASE("a sort whose clause allocates objects survives collection") {
    constexpr std::string_view src = R"(
        module m;
            class node;
                int id;
                function new(int i); id = i; endfunction
                function string name();
                    node other = new(400 - id);
                    return $sformatf("a name on the heap %03d", other.id);
                endfunction
            endclass
            node q[$];
            node n;
            initial begin
                for (int i = 0; i < 200; i++) begin n = new(i); q.push_back(n); end
                q.sort() with (item.name());
                $display("%s, %s, %0d", q[0].name(), q[199].name(), q.size());
            end
        endmodule
    )";
    check_cadences(src, "a name on the heap 201, a name on the heap 400, 200\n");
    CHECK(run_stats(src, "a name on the heap 201, a name on the heap 400, 200\n", cadence_stress).collections > 0);
}

// A timed or nonblocking update of a queue, a dynamic array or an aggregate owns a copy (LRM
// 9.4.5, 10.4.2), so the objects its elements name stay reachable while it waits: for a delay,
// for a signal's edge, or for an event object alone, which the collector reaches it from.
TEST_CASE("gc: objects held only by pending updates of containers survive") {
    constexpr std::string_view src = R"(
        module m;
            class C; int v; function new(int x); v = x; endfunction endclass
            class Junk; int v; endclass
            typedef struct { C one; C many[$]; } rec_t;
            Junk sink;
            C by_delay[$], by_edge[], by_event[$], src[$];
            C by_key[int], keyed[int];
            event evs[$], fresh_evs[$];
            rec_t rec, from;
            logic clk = 0;
            event ev;
            function automatic void make(int base);
                src = {};
                for (int i = 0; i < 3; i++) begin
                    C c = new(base + i);
                    src.push_back(c);
                end
                from.one = src[0];
                from.many = src;
                keyed.delete();
                keyed[base] = src[1];
            endfunction
            task churn();
                for (int i = 0; i < 8; i++) begin sink = new; sink.v = 32'h5a5a5a5a; end
                #1;
            endtask
            initial begin
                make(10); by_delay <= #5 src;
                make(20); by_edge <= @(posedge clk) src;
                make(30); by_event <= @ev src;
                make(40); rec <= #5 from;
                make(50); by_key <= #5 keyed;
                begin
                    automatic event e;
                    fresh_evs.push_back(e);
                end
                evs <= #5 fresh_evs;
                fresh_evs = {};
                keyed.delete();
                src = {};
                from.one = null;
                from.many = {};
                repeat (6) churn();
                clk = 1;
                -> ev;
                churn();
                $display("%0d %0d %0d %0d %0d %0d", by_delay[2].v, by_edge[2].v, by_event[2].v,
                         rec.one.v, rec.many[2].v, by_key[50].v);
                fork
                    begin @(evs[0]); $display("woken"); end
                    #1 -> evs[0];
                join
            end
        endmodule
    )";
    check_cadences(src, "12 22 32 40 42 51\nwoken\n");
}

// Every end of an update that is never performed frees the string or container it owns: the
// run's end, with it in the log or still waiting, and the collection of the last event it waits
// for.
TEST_CASE("gc: a pending update that is never performed frees what it owns") {
    constexpr std::string_view src = R"(
        module m;
            class Junk; int v; endclass
            Junk sink;
            string s, t = "0123456789012345678901234567890123456789";
            int q[$], r[$] = '{1, 2};
            int aa[string], ab[string] = '{"0123456789012345678901234567890123456789": 1};
            event dead, never;
            initial begin
                for (int i = 0; i < 20; i++) begin
                    automatic event fresh;
                    dead = fresh;
                    s <= @dead t;
                    q <= @dead r;
                    sink = new;
                    #1;
                end
                s <= @never t;
                aa <= repeat (2) @never ab;
                s <= #100 t;
                q <= #100 r;
                aa <= #100 ab;
                s <= t;
                q <= r;
                aa <= ab;
                $display("done");
                $finish;
            end
        endmodule
    )";
    CHECK(run_stats(src, "done\n", cadence_ordinary).owned_bytes == 0u);
    const rt_gc_stats ss = run_stats(src, "done\n", cadence_stress);
    CHECK(ss.collections > 0u);
    CHECK(ss.owned_bytes == 0u);
}

// A store through a virtual interface into a connected queue, associative array or class handle
// (LRM 23.3.3, 25.9) is logged for the variable of the instance the handle names, through which
// alone the stored object is held.
TEST_CASE("gc: a store through a virtual interface into a connected variable is logged") {
    constexpr std::string_view src = R"(
        class item;
            int v;
        endclass
        interface bus(ref item q [$], ref item m [int], ref item h);
        endinterface
        module top;
            item q0 [$], q1 [$];
            item m0 [int], m1 [int];
            item h0, h1;
            // Ones around the queues: a barrier that takes its flag from another place
            // finds it set and logs nothing.
            logic [4095:0] fill = '1;
            bit [7:0] after [4096];
            bus i0(q1, m1, h1);
            bus i1(q0, m0, h0);
            virtual bus v;
            function automatic item make(input int n);
                automatic item o = new;
                o.v = n;
                return o;
            endfunction
            function automatic void put(input int n);
                v.q.push_back(make(n));
                v.m[n] = make(n);
                v.h = make(n);
            endfunction
            initial begin
                automatic int bad = 0;
                foreach (after[i]) after[i] = '1;
                v = i1;
                for (int n = 0; n < 300; n++) begin
                    put(n);
                    repeat (200) void'(make(-1));
                    if (h0.v != n) bad++;
                end
                foreach (q0[n]) if (q0[n].v != n) bad++;
                foreach (m0[n]) if (m0[n].v != n) bad++;
                $display("%0d %0d %0d %0d %0d", q0.size(), m0.num(), bad, fill[0], after[7]);
            end
        endmodule
    )";
    const std::string expected = "300 300 0 1 255\n";
    const rt_gc_stats st       = run_stats(src, expected, cadence_ordinary, nursery_bytes_small, full_every_never);
    CHECK(st.young_collections > 0u);
}
