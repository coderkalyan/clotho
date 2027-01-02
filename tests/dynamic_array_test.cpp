#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Subprocess.h"

using namespace clotho;
using test::run_capture;

// foreach iterates 0..size-1 (LRM 12.7.3).
TEST_CASE("dynamic array foreach") {
    constexpr std::string_view src = R"(
        module m;
            int a[];
            int sum;
            initial begin
                a = new[4];
                foreach (a[i]) a[i] = i * i;
                sum = 0;
                foreach (a[i]) sum = sum + a[i];
                $display("%0d %0d %0d %0d sum=%0d", a[0], a[1], a[2], a[3], sum);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 1 4 9 sum=14\n");
}

// A ref dynamic-array argument aliases the caller's handle: the callee's new[]
// and element writes affect the caller directly, with no copy (LRM 13.5.2).
TEST_CASE("dynamic array as a ref argument") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int grow(ref int a[], input int n);
                a = new[n];
                foreach (a[i]) a[i] = i;
                return 0;
            endfunction
            int q[];
            int d;
            initial begin
                d = grow(q, 4);
                $display("%0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "4 0 1 2 3\n");
}

// A dynamic-array return value used directly (not via an assignment): its
// result handle backs .size() / element access.
TEST_CASE("dynamic array return value used inline") {
    constexpr std::string_view src = R"(
        module m;
            typedef int iarr[];
            function iarr seq(int n);
                iarr t;
                t = new[n];
                foreach (t[i]) t[i] = i + 1;
                return t;
            endfunction
            initial $display("%0d %0d", seq(5).size(), seq(3)[2]);
        endmodule
    )";
    CHECK(run_capture(src) == "5 3\n");
}

// Whole-dynamic-array nonblocking assignment from a `'{...}` literal or a
// `new[n]` expression (LRM 10.4.2, 7.5): neither RHS is a copyable handle --
// a pattern literal fills element-by-element and `new[n]` allocates -- so the
// Active region builds it into a fresh temp handle and the NBA region moves
// that temp into the target, the same nonblocking copy the plain dynamic-array
// / queue / associative-array variable case already used. `d.delete()`
// between the `<=` and the `#1` shows the NBA commit overwrites whatever the
// target held at NBA-region time, not what it held when the RHS was
// evaluated -- mirrors "nonblocking whole-queue assignment" (queue_test.cpp).
TEST_CASE("nonblocking dynamic array assignment from a literal or another dynamic array") {
    constexpr std::string_view src = R"(
        module m;
            int d[];
            int e[];
            int f[];
            initial begin
                d = '{9, 8};
                d <= '{5, 5, 5};
                d.delete();
                $display("dimm=%0d", d.size());
                #1;
                $display("dpost=%0d %0d %0d %0d", d.size(), d[0], d[1], d[2]);
                e = new[2];
                e[0] = 1; e[1] = 2;
                f = new[4];
                e <= f;
                $display("eimm=%0d %0d %0d", e.size(), e[0], e[1]);
                #1;
                $display("epost=%0d %0d %0d %0d %0d", e.size(), e[0], e[1], e[2], e[3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "dimm=0\n"
          "dpost=3 5 5 5\n"
          "eimm=2 1 2\n"
          "epost=4 0 0 0 0\n");
}

// LRM 7.5.1, Syntax 10-2, Syntax 10-3: class_new and dynamic_array_new are only valid in
// variable declaration initializers and untimed blocking procedural assignment statements.
TEST_CASE("new and new[] are rejected outside declarations and untimed blocking assignments") {
    for (const char* stmt : { "h <= new;",
                              "h <= Base'(new);",
                              "h <= (Base'(new));",
                              "h <= Base'((new));",
                              "d <= new[2];",
                              "d <= new[2](src);",
                              "g = #5 new;",
                              "g = #5 Base'(new);",
                              "g = #5 (Base'(new));",
                              "g = #5 Base'((new));",
                              "h = (Base'(new));",
                              "d = #5 new[3];",
                              "h = (new);",
                              "d = (new[2]);",
                              "h <= new g;",
                              "h <= Base'(new g);",
                              "cg <= new;",
                              "cg = #5 new;",
                              "cg = (new);",
                              "if ((h = new) != null) ;",
                              "f = (d = new[3]);" }) {
        CAPTURE(stmt);
        const LowerResult r = lower_text(std::string(R"(
            class Base; endclass
            class C extends Base; endclass
            covergroup CG; option.per_instance = 1; endgroup
            module t;
                Base h, g;
                CG cg;
                int d[], src[], f[];
                initial begin )") + stmt +
                                         " end\nendmodule");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("untimed blocking procedural assignment") != std::string::npos,
                      r.diagnostic_text());
    }
    CHECK_FALSE(lower_text("module t; int d[]; assign d = new[3]; endmodule").ok);
    CHECK_FALSE(lower_text("module t; class C; endclass C h; assign h = new; endmodule").ok);
    CHECK(lower_text(R"(
        class Base; endclass
        covergroup CG; option.per_instance = 1; endgroup
        module t;
            Base b = Base'(new);
            CG c = new;
            initial begin
                b = Base'(new);
                c = new;
            end
        endmodule
    )").ok);
    CHECK(run_capture(R"(
        module t;
            class C; int v = 7; endclass
            C h = new;
            C g;
            int d[] = new[2];
            int e[];
            initial begin
                g = new;
                e = new[3](d);
                $display("%0d %0d %0d %0d", h.v, g.v, d.size(), e.size());
            end
        endmodule
    )") == "7 7 2 3\n");
}

// A clocked dynamic-array register `d <= '{...}` samples the pattern literal
// each posedge (LRM 10.4.2). Confirmed against a real design: UVM 1.2's
// `uvm_id_register` (reg_dut.sv) nonblocking-assigns an assignment-pattern
// literal straight into a `int id_register_value[];` dynamic array inside
// `always @(posedge PCLK)` -- this was refused outright before (docs/TODO.md's
// "NBA to a dynamic array" entry): the literal builds its value in place
// rather than deep-copying a handle the commit can move, so it could not
// stage into a nonblocking copy without first materializing a temp handle.
TEST_CASE("nonblocking dynamic array register clocked from a pattern literal (LRM 10.4.2)") {
    constexpr std::string_view src = R"(
        module m;
            logic clk = 0;
            int cnt = 0;
            int d[];
            always #5 clk = ~clk;
            always @(posedge clk) d <= '{cnt, cnt + 1, cnt + 2};
            initial begin
                @(posedge clk); #1;
                $display("c1 %0d %0d %0d %0d", d.size(), d[0], d[1], d[2]);
                cnt = 10;
                @(posedge clk); #1;
                $display("c2 %0d %0d %0d %0d", d.size(), d[0], d[1], d[2]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "c1 3 0 1 2\n"
          "c2 3 10 11 12\n");
}

// LRM 7.5.1 sizes a dynamic array with an `int`, and gives no meaning to a
// negative one. The count used to cross the runtime ABI zero-extended, so
// `new[-1]` asked for 4294967295 elements and the element-count-times-stride
// product then wrapped: a small buffer the constructor loop immediately ran off
// the end of. The count is signed at the ABI now, so the runtime sees the
// negative the design wrote and refuses it with a located fatal. Out of process
// because the fatal exits.
TEST_CASE("new[] with a negative size is a located fatal") {
    constexpr std::string_view src = "module m;\n"
                                     "    int arr[];\n"
                                     "    int n;\n"
                                     "    initial begin\n"
                                     "        n = -1;\n"
                                     "        arr = new[n];\n"
                                     "        $display(\"unreachable\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out.empty());
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("invalid negative size for this dynamic array: -1") != std::string::npos);
    // The site record is what makes the report point at the design rather than
    // at the runtime.
    CHECK(run.err.find("source:6:9") != std::string::npos);
    CHECK(run.err.find("6 |         arr = new[n];\n") != std::string::npos);
}

// The same all-ones bit pattern that is -1 in a signed `int` is 4294967295 in an
// unsigned `bit [31:0]`, and must reach the runtime zero-extended.
//
// The element is a megabit wide so the request is 4 PiB: past the address space
// of any host, so the answer is a refusal naming the byte count rather than
// something whose outcome varies per machine. That byte count IS the assertion —
// 4294967295 * 1 MiB is reachable only from a zero-extended count, where a
// sign-extended one would have tripped the negative check.
//
// The size matters for a second reason: an oversized request Linux happens to
// grant (its default overcommit heuristic is lenient) used to be filled element
// by element, which paged in the whole array and got the test runner — and
// whatever else the machine was doing — killed by the OOM killer. A zero-image
// element is calloc'd now, so even a granted request costs nothing until it is
// written. Keep both properties when touching this test.
//
// `allocator_may_return_null=1` for the same reason as the refused-allocation
// case below: AddressSanitizer's allocator aborts on a request this size before
// the runtime's own null check can report it. A build without ASAN ignores it.
TEST_CASE("new[] with an unsigned count is not read as negative") {
    constexpr std::string_view src = "module m;\n"
                                     "    bit [8388607:0] arr[];\n"
                                     "    bit [31:0] n;\n"
                                     "    initial begin\n"
                                     "        n = 32'hFFFF_FFFF;\n"
                                     "        arr = new[n];\n"
                                     "        $display(\"allocated\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run =
      test::run_design_captured(src, "ASAN_OPTIONS=detect_leaks=0:allocator_may_return_null=1 ");

    CHECK(run.err.find("negative size") == std::string::npos);
    if (run.err.find("out of memory") != std::string::npos) {
        CHECK(run.err.find("the system refused 4503599626321920 bytes") != std::string::npos);
    } else {
        // A host whose address space could hold the mapping: nothing is touched,
        // so it succeeds and the count is proven by the array existing at all.
        CHECK(run.out.find("allocated") != std::string::npos);
    }
}

// The element count times the element stride is a checked multiply. Wrapped, it
// sized a buffer from the low 64 bits of the product and the constructor loop
// then wrote `n` elements into it.
TEST_CASE("new[] whose element count times stride overflows is a located fatal") {
    constexpr std::string_view src = "module m;\n"
                                     "    longint unsigned big[];\n"
                                     "    longint unsigned n;\n"
                                     "    initial begin\n"
                                     "        n = 64'h4000_0000_0000_0001;\n"
                                     "        big = new[n];\n"
                                     "        $display(\"unreachable\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("size for this dynamic array overflows") != std::string::npos);
    CHECK(run.err.find("source:6:9") != std::string::npos);
}

// A size the machine cannot satisfy is a diagnosed failure, not a null buffer
// the caller writes through. 1 EiB of `int` is past the address space of any
// host — 400 GB, what this asked for before, is not: x86-64 maps 128 TiB, Linux
// grants the mapping, and the array then filled itself page by page until the
// OOM killer took the test runner down with it. It stays well inside size_t, so
// it still exercises the malloc-returned-null arm rather than the overflow arm.
// The child needs `allocator_may_return_null=1` because AddressSanitizer's
// allocator otherwise aborts on an oversized request before the runtime's own
// null check can run; a build without ASAN ignores the variable.
TEST_CASE("an allocation the system refuses is a located fatal") {
    constexpr std::string_view src = "module m;\n"
                                     "    int a[];\n"
                                     "    longint unsigned n;\n"
                                     "    initial begin\n"
                                     "        n = 64'd300_000_000_000_000_000;\n"
                                     "        a = new[n];\n"
                                     "        $display(\"unreachable\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run =
      test::run_design_captured(src, "ASAN_OPTIONS=detect_leaks=0:allocator_may_return_null=1 ");

    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("out of memory for this dynamic array") != std::string::npos);
    CHECK(run.err.find("source:6:9") != std::string::npos);
}

// -- new[] as a declaration initializer (LRM 6.21, 7.5, 7.5.1) -----------------
//
// `T x = new[N]` / `new[N](src)` used to be refused wherever it initialized a
// declaration rather than an assignment statement -- automatic and static
// locals, module-scope variables, and class properties all hit
// "queue / dynamic array member assignment from a non-variable value" (a class
// property hit the more primitive "unsupported expression kind=NewArray").
// `emit_dyn_array_new_expr` now does the sizing / truncate / default-fill
// construction once, shared by the statement form (`arr = new[N]`,
// lower_dyn_array_assign) and every declaration-initializer form
// (emit_handle_member_copy / emit_class_property_inits). Cross-checked against
// verilator 5.050 on every case below; iverilog 13 corroborates the ones its
// parser accepts (noted per test) and is not a full oracle here (no `static`
// lifetime override, no class array-property indexing, no unpacked-struct
// `$bits` operand).

// An AUTOMATIC declaration initializer runs on every entry to its block (LRM
// 6.21): three calls each get a freshly new[]'d array, so a mutation in one
// call is never visible to the next.
TEST_CASE("dynamic array automatic decl initializer new[] re-runs on every call (LRM 6.21)") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int f();
                int a[] = new[3];
                int prior;
                prior = a[0];
                a[0] = 77;
                return prior;
            endfunction
            initial $display("%0d %0d %0d", f(), f(), f());
        endmodule
    )";
    // Cross-checked against iverilog 13 and verilator 5.050 (both agree).
    CHECK(run_capture(src) == "0 0 0\n");
}

// A STATIC local's declaration initializer runs exactly once (LRM 6.21,
// 13.4.2): the SAME array persists and accumulates the mutation across all
// three calls, unlike the automatic case above.
TEST_CASE("dynamic array static-local decl initializer new[] runs once, storage persists (LRM 6.21)") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int g();
                static int a[] = new[3];
                a[0] = a[0] + 1;
                return a[0];
            endfunction
            initial $display("%0d %0d %0d", g(), g(), g());
        endmodule
    )";
    // iverilog 13 cannot override the default variable lifetime ("Overriding
    // the default variable lifetime is not yet supported") -- verilator 5.050 only.
    CHECK(run_capture(src) == "1 2 3\n");
}

// A chandle element (LRM 6.14): a plain 64-bit POD word, admitted by the same
// guard_container_element gate a class handle uses. libc malloc/free is the
// no-.so probe (no way to make a non-null chandle otherwise).
TEST_CASE("dynamic array of chandles") {
    constexpr std::string_view src = R"(
        module m;
            import "DPI-C" function chandle malloc(input longint size);
            import "DPI-C" function void    free(input chandle p);
            chandle d[];
            chandle h;
            initial begin
                d = new[2];
                $display("null0=%0b null1=%0b", d[0] == null, d[1] == null);
                h = malloc(8);
                d[0] = h;
                d[1] = d[0];
                $display("n=%0d same=%0b", d.size(), d[0] == d[1]);
                free(h);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "null0=1 null1=1\n"
                              "n=2 same=1\n");
}

// LRM 13.4: a user function whose first argument is a dynamic array and that
// returns one is an ordinary call, not a built-in array method: as an assignment
// source, as a receiver (`f(a).size()`) and as a statement.
TEST_CASE("a user function taking and returning a dynamic array is a user call") {
    constexpr std::string_view src = R"(
        module m;
            typedef int da_t[];
            int calls;
            function da_t grow(da_t a, int n);
                da_t r;
                r = new[a.size() + n];
                calls++;
                return r;
            endfunction
            initial begin
                da_t a, b;
                a = new[2];
                b = grow(a, 1);
                grow(a, 0);
                $display("%0d %0d %0d", b.size(), grow(a, 2).size(), calls);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 4 3\n");
}

// The size operand of new[] is a longint (LRM 7.5.1), so an arithmetic size is computed at 64 bits:
// a carry past the operands' 4 bits counts. Covers the statement, initializer and new[n](...) forms.
TEST_CASE("new[] size is computed at longint width (LRM 7.5.1)") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] a = 15, b = 2;
            int d[];
            initial begin
                int e[] = new[a + b];
                d = new[a + b];
                $display("%0d", d.size());
                $display("%0d", e.size());
                d = new[a + b]('{1, 2});
                $display("%0d %0d", d.size(), d[1]);
                d = new[a];
                $display("%0d", d.size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "17\n"
                              "17\n"
                              "17 2\n"
                              "15\n");
}

// The size is a longint, so an unsigned difference below zero is the negative longint -1 (LRM 7.5.1:
// "It shall be an error if the value of this operand is negative"), not a 4-bit wraparound to 15.
TEST_CASE("new[] of an unsigned difference below zero is a negative size (LRM 7.5.1)") {
    constexpr std::string_view src = "module m;\n"
                                     "    int arr[];\n"
                                     "    logic [3:0] a = 2, b = 3;\n"
                                     "    initial begin\n"
                                     "        arr = new[a - b];\n"
                                     "        $display(\"unreachable\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out.empty());
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("invalid negative size for this dynamic array: -1") != std::string::npos);
}

// LRM 7.5.1, 7.10.2.2, 7.10.2.3, 6.12.1: new[] size is longint and queue insert/delete index is
// integer, so real operands round half away from zero; string operands are still rejected.
TEST_CASE("new[] size and queue insert/delete index accept real and reject string") {
    constexpr std::string_view src = R"(
        module m;
            int d[];
            int q[$] = {10, 20, 30};
            real r;
            shortreal sr;
            initial begin
                r = 2.5;
                d = new[r];
                $display("d1=%0d", d.size());
                sr = 3.2;
                d = new[sr];
                $display("d2=%0d", d.size());
                q.insert(1.6, 25);
                $display("q1=%0d: %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
                q.delete(1.4);
                $display("q2=%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "d1=3\n"
                              "d2=3\n"
                              "q1=4: 10 20 25 30\n"
                              "q2=3: 10 25 30\n");

    const test::DesignRun bad_new = test::run_design_captured(R"(
        module m;
            int d[];
            string s = "3";
            initial d = new[s];
        endmodule
    )");
    CHECK(test::design_exit_code(bad_new) != 0);
    CHECK(bad_new.err.find("is not integral") != std::string::npos);

    const test::DesignRun bad_ins = test::run_design_captured(R"(
        module m;
            int q[$] = {10};
            string s = "0";
            initial q.insert(s, 5);
        endmodule
    )");
    CHECK(test::design_exit_code(bad_ins) != 0);
    CHECK(bad_ins.err.find("no implicit conversion") != std::string::npos);
}

// LRM 7.6: a queue or a fixed-size array is assignment compatible with a dynamic array, also
// where the dynamic array is an element of another container.
TEST_CASE("a queue or fixed-size array becomes a dynamic-array element") {
    CHECK(run_capture(R"(
        module t;
            typedef int D [];
            int q [$] = '{1, 2};
            int f [2] = '{3, 4};
            D dd [$];
            initial begin
                dd.push_back(q);
                dd.push_back(f);
                dd.insert(1, q);
                $display("%p", dd);
            end
        endmodule
    )") == "'{'{1, 2}, '{1, 2}, '{3, 4}}\n");
}
