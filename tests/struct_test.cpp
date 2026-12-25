#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Subprocess.h"

using namespace clotho;
using test::run_capture;

// Packed struct member access (LRM 7.2.1). Field lowering itself (the IR
// Type::Kind::Struct, its field table, and the frontend-only guards) is
// covered in ir_test.cpp / lower_test.cpp; these are end-to-end JIT-run tests
// since the one real bug found here (a field narrower than the struct's own
// forced-4-state domain producing a mismatched LLVM type) only surfaced at
// LLVM verification, not in the IR.

TEST_CASE("nonblocking write to a struct field") {
    CHECK(run_capture(R"(
        module m;
            typedef struct packed {
                logic [3:0] a;
                bit [7:0] b;
            } s_t;
            s_t x;
            logic clk;
            initial begin
                clk = 0;
                x.b = 8'h00;
                #1 clk = 1;
                #1; // let the NBA region commit before reading
                $display("b=%h", x.b);
            end
            always @(posedge clk) x.b <= x.b + 8'd1;
        endmodule
    )") == "b=01\n");
}

TEST_CASE("compound assignment to a struct field") {
    CHECK(run_capture(R"(
        module m;
            typedef struct packed {
                logic [3:0] a;
                bit [7:0] b;
            } s_t;
            s_t x;
            initial begin
                x.b = 8'd10;
                x.b += 8'd5;
                $display("b=%h", x.b);
            end
        endmodule
    )") == "b=0f\n");
}

TEST_CASE("packed tagged union: narrow member gap is x for 4-state, run==param") {
    // A member narrower than the widest leaves a gap between payload and tag. For
    // a 4-state union that gap is x (the type's power-on default), matching
    // slang's own const-eval — so a runtime setter and a folded parameter of the
    // same expression produce identical bits.
    CHECK(run_capture(R"(
        module m;
            typedef union tagged packed { logic [7:0] narrow; logic [31:0] wide; } u_t;
            localparam u_t P = tagged narrow (8'hAB);
            u_t x;
            initial begin
                x = tagged narrow (8'hAB);
                $display("%b", x);
                $display("%b", P);
            end
        endmodule
    )") == "0xxxxxxxxxxxxxxxxxxxxxxxx10101011\n"
           "0xxxxxxxxxxxxxxxxxxxxxxxx10101011\n");
}

TEST_CASE("tagged union: a member write does not retag; it checks the tag (LRM 11.9)") {
    // LRM 11.9: "the value read or assigned shall be consistent with the current
    // tag ... An attempt to read or assign a value whose type is inconsistent with
    // the tag results in a run-time error", and its own example calls
    // `i1.Add = '{19, 4, 3};` legal "only if the instruction variable i1 currently
    // has tag Add". So a member write never moves the tag — only a whole-value
    // `tagged` expression does (LRM 7.3.2).
    const std::string src = "module m;\n"
                            "    typedef union tagged packed { void Invalid; int Valid; } opt_t;\n"
                            "    opt_t a;\n"
                            "    initial begin\n"
                            "        a = tagged Invalid;\n"
                            "        $display(\"before\");\n"
                            "        a.Valid = 7;\n"
                            "        $display(\"after\");\n"
                            "    end\n"
                            "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    // The store never happens, and nothing after it runs.
    CHECK(run.out == "before\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: assignment to tagged-union member `Valid`") != std::string::npos);
    CHECK(run.err.find("the tag selects `Invalid`") != std::string::npos);
    CHECK(run.err.find("source:7:9") != std::string::npos);
    CHECK(run.err.find("7 |         a.Valid = 7;\n") != std::string::npos);
}

TEST_CASE("tagged union: reading a member the tag does not select is a fatal (LRM 11.9)") {
    const std::string src = "module m;\n"
                            "    typedef union tagged packed { void Invalid; int Valid; } opt_t;\n"
                            "    opt_t a;\n"
                            "    initial begin\n"
                            "        a = tagged Invalid;\n"
                            "        $display(\"%0d\", a.Valid);\n"
                            "    end\n"
                            "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out.empty());
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: read of tagged-union member `Valid`") != std::string::npos);
    CHECK(run.err.find("(LRM 11.9)") != std::string::npos);
}

TEST_CASE("tagged union: a compound or concat member write is checked too (LRM 11.9)") {
    // Both reach the member lvalue through paths that used to skip the tag entirely
    // (lower_compound_assign / write_target), so both silently wrote a payload under
    // a stale tag before the guard moved into lower_member_lvalue.
    const std::string compound = "module m;\n"
                                 "    typedef union tagged packed { void Invalid; int Valid; } opt_t;\n"
                                 "    opt_t a;\n"
                                 "    initial begin a = tagged Invalid; a.Valid += 1; end\n"
                                 "endmodule\n";
    const test::DesignRun cr = test::run_design_captured(compound);
    CHECK(test::design_exit_code(cr) != 0);
    CHECK(cr.err.find("fatal: assignment to tagged-union member `Valid`") != std::string::npos);

    const std::string concat = "module m;\n"
                               "    typedef union tagged packed { void Invalid; int Valid; } opt_t;\n"
                               "    opt_t a;\n"
                               "    logic z;\n"
                               "    initial begin a = tagged Invalid; {a.Valid, z} = 33'h1234; end\n"
                               "endmodule\n";
    const test::DesignRun kr = test::run_design_captured(concat);
    CHECK(test::design_exit_code(kr) != 0);
    CHECK(kr.err.find("fatal: assignment to tagged-union member `Valid`") != std::string::npos);
}

TEST_CASE("tagged union: an x tag selects no member and names itself as undefined") {
    // LRM 11.9: "An uninitialized variable of tagged union type shall be undefined.
    // This includes the tag bits." An x tag equals no member's index, so any member
    // access reports — and the report cannot name a member for it.
    const std::string src = "module m;\n"
                            "    typedef union tagged packed { void Invalid; logic [31:0] Valid; } opt_t;\n"
                            "    opt_t a;\n"
                            "    initial $display(\"%0d\", a.Valid);\n"
                            "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("the tag selects undefined (x)") != std::string::npos);
}

TEST_CASE("$cast into a packed tagged union succeeds only for a tag that names a member (LRM 6.24.2, 7.3.2)") {
    // Oracle: LRM-derived (docs/LRM_NOTES.md note 76); iverilog 13 does not parse tagged
    // unions. Three has three members, so two tag bits and tag 3 names none. Outer's
    // member X is a tagged union too, checked only while the outer tag selects X. A
    // failed function-form $cast answers 0 and leaves the destination as it was.
    CHECK(run_capture(R"(
        module m;
            typedef union tagged packed { bit [7:0] A; bit [3:0] B; void C; } Three;
            typedef union tagged packed { bit [1:0] P; bit [1:0] Q; void R; } Inner;
            typedef union tagged packed { Inner X; bit [3:0] Y; } Outer;
            typedef struct packed { bit [1:0] pad; Three t; } Wrap;
            typedef union tagged packed { logic [3:0] L; void N; } Four;
            Three t; Outer o; Wrap w; Four f; int ok;
            initial begin
                t = tagged A 8'h11;
                ok = $cast(t, 10'b01_0000_0101); $display("tag B: %0d %b", ok, t);
                ok = $cast(t, 10'b11_0000_0001); $display("tag 3: %0d %b", ok, t);
                ok = $cast(t, 10'b10_1111_1111); $display("tag C: %0d %b", ok, t);
                o = tagged Y 4'h3;
                ok = $cast(o, 5'b0_11_01); $display("inner tag 3: %0d %b", ok, o);
                ok = $cast(o, 5'b1_11_01); $display("Y, inner bits unchecked: %0d %b", ok, o);
                ok = $cast(o, 5'b0_10_01); $display("inner R: %0d %b", ok, o);
                w = '0;
                ok = $cast(w, 12'b11_11_00000000); $display("struct bad: %0d %b", ok, w);
                ok = $cast(w, 12'b11_00_00000001); $display("struct ok: %0d %b", ok, w);
                f = tagged N;
                ok = $cast(f, 5'b0_0001); $display("one tag bit L: %0d %b", ok, f);
                ok = $cast(f, 5'b1_0001); $display("one tag bit N: %0d %b", ok, f);
                ok = $cast(f, 5'bx_0001); $display("x tag: %0d %b", ok, f);
                ok = $cast(f, 5'bz_0001); $display("z tag: %0d %b", ok, f);
                $cast(t, 10'b01_0000_0111); $display("task ok: %b", t);
            end
        endmodule
    )") == "tag B: 1 0100000101\n"
           "tag 3: 0 0100000101\n"
           "tag C: 1 1011111111\n"
           "inner tag 3: 0 10011\n"
           "Y, inner bits unchecked: 1 11101\n"
           "inner R: 1 01001\n"
           "struct bad: 0 000000000000\n"
           "struct ok: 1 110000000001\n"
           "one tag bit L: 1 00001\n"
           "one tag bit N: 1 10001\n"
           "x tag: 0 10001\n"
           "z tag: 0 10001\n"
           "task ok: 0100000111\n");
}

TEST_CASE("$cast task form into a packed tagged union with a tag that names no member is a run-time error") {
    // Oracle: LRM-derived (6.24.2: "a run-time error occurs, and the destination variable
    // is left unchanged").
    const std::string src = "module m;\n"
                            "    typedef union tagged packed { bit [7:0] A; bit [3:0] B; void C; } Three;\n"
                            "    Three t;\n"
                            "    initial begin\n"
                            "        t = tagged A 8'h11;\n"
                            "        $cast(t, 10'b11_0000_0000);\n"
                            "        $display(\"after\");\n"
                            "    end\n"
                            "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out.empty());
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("$cast: the source is not assignment compatible with the destination") != std::string::npos);
}

TEST_CASE("$cast into a packed structure checks its enum parts (LRM 6.24.2, docs/LRM_NOTES.md note 76)") {
    // Oracle: LRM-derived. A packed struct's enum part holds a member or nothing (6.24.2 asks
    // whether the value lies within the enumeration values). The check reaches a nested struct and
    // an array element, and an x bit of an enum part is no member. A 4-state struct does not make
    // a 2-state enum part accept an x bit.
    CHECK(run_capture(R"(
        module m;
            typedef enum logic [1:0] {A = 0, B = 1} e_t;
            typedef enum bit [1:0] {X = 2, Y = 3} b_t;
            typedef struct packed { logic [3:0] v; e_t e; } s_t;
            typedef struct packed { s_t inner; logic [1:0] p; } nest_t;
            typedef struct packed { e_t [1:0] a; logic [3:0] pad; } arr_t;
            typedef struct packed { logic pad; b_t t; } four_t;
            s_t s; nest_t n; arr_t ar; four_t f; int ok;
            initial begin
                s = '0;
                ok = $cast(s, 6'b111111); $display("e 11: %0d %b", ok, s);
                ok = $cast(s, 6'b110001); $display("e 01: %0d %b", ok, s);
                ok = $cast(s, 6'bxxxx01); $display("x in v: %0d %b", ok, s);
                ok = $cast(s, 6'bxxxx0x); $display("x in e: %0d %b", ok, s);
                n = '0;
                ok = $cast(n, 8'b0000_1100); $display("nested 11: %0d %b", ok, n);
                ok = $cast(n, 8'b0000_0100); $display("nested 01: %0d %b", ok, n);
                ar = '0;
                ok = $cast(ar, 8'b11_00_0000); $display("element 1 11: %0d %b", ok, ar);
                ok = $cast(ar, 8'b01_01_0000); $display("element 01 01: %0d %b", ok, ar);
                ok = $cast(ar, 8'b01_10_0000); $display("element 0 10: %0d %b", ok, ar);
                f = '0;
                ok = $cast(f, 3'b0x1); $display("4-state struct, x in 2-state enum: %0d %b", ok, f);
                ok = $cast(f, 3'bx11); $display("4-state struct, Y: %0d %b", ok, f);
                ok = $cast(f, 3'b001); $display("4-state struct, not a member: %0d %b", ok, f);
            end
        endmodule
    )") == "e 11: 0 000000\n"
           "e 01: 1 110001\n"
           "x in v: 1 xxxx01\n"
           "x in e: 0 xxxx01\n"
           "nested 11: 0 00000000\n"
           "nested 01: 1 00000100\n"
           "element 1 11: 0 00000000\n"
           "element 01 01: 1 01010000\n"
           "element 0 10: 0 01010000\n"
           "4-state struct, x in 2-state enum: 0 000\n"
           "4-state struct, Y: 1 x11\n"
           "4-state struct, not a member: 0 x11\n");
}

TEST_CASE("unpacked union overlays members at the LSB (flat value, LRM 7.3)") {
    // An unpacked union lowers to a flat plane value sized to the widest member,
    // every member overlaying the low bits. A narrower member write leaves the
    // high bits untouched. Byte-identical to verilator (iverilog has no unpacked
    // union / struct support).
    CHECK(run_capture(R"(
        module m;
            typedef union {
                logic [31:0] word;
                struct packed { logic [15:0] hi; logic [15:0] lo; } halves;
                byte b;
            } u_t;
            u_t u;
            initial begin
                u.word = 32'hDEAD_BEEF;
                $display("word=%h hi=%h lo=%h", u.word, u.halves.hi, u.halves.lo);
                u.halves.hi = 16'h1234;
                $display("word=%h", u.word);
                u.b = 8'h77;
                $display("word=%h b=%h", u.word, u.b);
            end
        endmodule
    )") == "word=deadbeef hi=dead lo=beef\nword=1234beef\nword=1234be77 b=77\n");
}

TEST_CASE("unpacked union: whole-union copy and nesting in an unpacked struct") {
    CHECK(run_capture(R"(
        module m;
            typedef union { logic [31:0] w; logic [7:0] b; } u_t;
            typedef struct { logic [7:0] tag; u_t payload; } wrap_t;
            u_t u1, u2;
            wrap_t wr;
            initial begin
                u1.w = 32'h10;
                u2   = u1;
                $display("u2.w=%h u2.b=%h", u2.w, u2.b);
                wr.tag       = 8'hA5;
                wr.payload.w = 32'h0000_FFFF;
                $display("tag=%h w=%h b=%h", wr.tag, wr.payload.w, wr.payload.b);
            end
        endmodule
    )") == "u2.w=00000010 u2.b=10\ntag=a5 w=0000ffff b=ff\n");
}

TEST_CASE("unpacked union member must be integral") {
    const LowerResult r = lower_text(R"(
        module m;
            union { logic [31:0] w; real r; } u;
            initial u.w = 1;
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("unpacked union member must be an integral type") != std::string::npos);
}

TEST_CASE("tagged union with a non-integral member is rejected loudly (Phase 3 gap)") {
    // A non-integral member of an unpacked tagged union (here a `real` payload)
    // has no flat-bit overlay — the P1 flat-value representation cannot hold it,
    // so it fails loudly per PRINCIPLES.md.
    const LowerResult r = lower_text(R"(
        module m;
            union tagged { void none; real r; } u;
            initial u = tagged r (1.5);
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("unpacked union member must be an integral type") != std::string::npos);
}

TEST_CASE("%p of a tagged union prints '{tag:value} (LRM 21.2.1.6)") {
    // LRM 21.2.1.6: "For unions, only the first declared elements shall be printed.
    // In the case of a tagged union, it shall print "tag:value" along with the
    // currently valid element." Which member that is only the run-time tag knows,
    // so this is the one %p shape rendered in the runtime. A `void` member has no
    // element, so its tag prints alone. The payload renders at the MEMBER's own
    // width, not the union's payload region, so the gap bits never leak in, and at
    // the member's own signedness (`byte b` of 8'hAB is -85).
    CHECK(run_capture(R"(
        module m;
            typedef union tagged packed { void Invalid; int Valid; } opt_t;
            typedef union tagged { void none; byte b; int w; } up_t;
            opt_t a, i;
            up_t  u;
            initial begin
                a = tagged Valid (42);
                i = tagged Invalid;
                $display("%p %p", a, i);
                u = tagged b (8'hAB);
                $display("%p", u);
                u = tagged w (32'hDEADBEEF);
                $display("%p", u);
                u = tagged none;
                $display("%p", u);
            end
        endmodule
    )") == "'{Valid:42} '{Invalid}\n'{b:-85}\n'{w:-559038737}\n'{none}\n");
}

TEST_CASE("%p of a tagged union whose tag is x falls back to the flat value") {
    // An uninitialized tagged union has undefined tag bits (LRM 11.9), so no member
    // is valid and there is no `tag:value` to print. LRM 21.2.1.6 does not cover
    // that, so the whole flat value renders as one integral leaf — all-x under the
    // decimal leaf rule, rather than inventing a member name (docs/LRM_NOTES.md, note 32).
    CHECK(run_capture(R"(
        module m;
            typedef union tagged packed { void Invalid; logic [15:0] Valid; } opt_t;
            opt_t a;
            initial $display("%p", a);
        endmodule
    )") == "'{x}\n");
}

TEST_CASE("%p of a tagged union is a legal assignment pattern (sv-tests 7.3.2)") {
    // The whole `%p` output "shall be a legal interpretation of the assignment
    // pattern syntax" (LRM 21.2.1.6), so the `tag:value` pair is bracketed. This is
    // the shape sv-tests chapter-7/unions/tagged/basic.sv asserts.
    // The assert text embeds `)"`, so the raw string needs its own delimiter.
    CHECK(run_capture(R"SV(
        module m;
            union tagged { void invalid; bit [3:0] valid; } un;
            initial begin
                un = tagged valid (10);
                $display(":assert: ('%p' == ''{valid:10}')", un);
            end
        endmodule
    )SV") == ":assert: (''{valid:10}' == ''{valid:10}')\n");
}

TEST_CASE("%p of a nested tagged union / packed struct / enum (LRM 21.2.1.6)") {
    // Each element of an aggregate is printed under the clause's per-element rules,
    // so a tagged union, a packed struct, and an enum nested inside an unpacked
    // struct each render in their own form rather than as a bare integer. This is
    // what needs the slang type threaded through the %p expansion: `ir::Type` cannot
    // tell a tagged union from a plain packed union.
    CHECK(run_capture(R"(
        module m;
            typedef union tagged packed { void Invalid; int Valid; } opt_t;
            typedef enum logic [1:0] { RED, GREEN } c_t;
            typedef struct packed { byte hi; byte lo; } ps_t;
            typedef struct { opt_t o; c_t c; ps_t p; int n; } outer_t;
            opt_t arr [0:1];
            outer_t x;
            initial begin
                x.o = tagged Valid (7);
                x.c = GREEN;
                x.p = '{8'h11, 8'h22};
                x.n = 5;
                $display("%p", x);
                arr[0] = tagged Valid (1);
                arr[1] = tagged Invalid;
                $display("%p", arr);
            end
        endmodule
    )") == "'{o:'{Valid:7}, c:GREEN, p:'{hi:17, lo:34}, n:5}\n"
           "'{'{Valid:1}, '{Invalid}}\n");
}

TEST_CASE("%p of a packed struct, a plain union, and an enum (LRM 21.2.1.6)") {
    // Three more `shall` clauses that the aggregate-ABI dispatch used to miss, all
    // rendering as a bare decimal before: "A packed structure data type shall print
    // its value as an assignment pattern with named elements", "All other singular data
    // types shall print their values as they would unformatted", which covers a packed
    // union (6.4, unsigned by default, 7.3.1), and "An enumerated data type shall
    // print its value as an enumeration name if the value is valid for that type.
    // Otherwise the value shall print according to the base type" — so a value
    // matching no member of a `byte`-based enum prints as a signed decimal (the
    // clause names the base type, and `byte` is signed).
    CHECK(run_capture(R"(
        module m;
            typedef struct packed { byte a; byte b; } ps_t;
            typedef union packed { byte a; byte b; } pu_t;
            typedef enum logic [1:0] { RED, GREEN, BLUE } c_t;
            typedef enum byte { LOW = 8'sh01 } sb_t;
            ps_t s;
            pu_t u;
            c_t  c;
            sb_t sb;
            initial begin
                s = '{8'hAB, 8'h2A};
                u.a = 8'hAB;
                $display("%p %p", s, u);
                c = GREEN;
                $display("%p", c);
                c = c_t'(2'd3);
                $display("%p", c);
                sb = sb_t'(8'hF7);
                $display("%p", sb);
            end
        endmodule
    )") == "'{a:-85, b:42} 171\nGREEN\n3\n-9\n");
}

TEST_CASE("%p of a queue of tagged unions names the tag") {
    // LRM 21.2.1.6 requires `tag:value` for a tagged union, in a container as anywhere.
    CHECK(run_capture(R"(
        module m;
            typedef union tagged packed { void Invalid; int Valid; } opt_t;
            opt_t q[$];
            initial begin
                q.push_back(tagged Valid (1));
                q.push_back(tagged Invalid);
                $display("%p", q);
            end
        endmodule
    )") == "'{'{Valid:1}, '{Invalid}}\n");
}

// -- Struct member default initializers (LRM 7.2's struct_union_member
// list_of_variable_decl_assignments, mirroring a class property default,
// LRM 8.8): a field's own `= expr` applies when a variable of the struct
// type is declared with no initializer of its own. iverilog has no unpacked
// struct support.

// LRM 7.2.2: "packet1 p1; // initialization defined by the typedef" -- a struct type's member
// defaults apply to a variable of the type declared with no initializer of its own. Clotho reads that
// as covering each element of an array of the type and a class property of it, static or not (the
// clause says nothing of either). No oracle: iverilog 13 does not support unpacked structs; the
// expected values follow from 7.2.2 (the member with no default keeps its type's default,
// Table 6-7: 0 for an int).
TEST_CASE("struct member defaults apply to array elements and class properties") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a = 5; logic [3:0] b = 4'h9; int c; } s_t;
            class C;
                static s_t ss;
                s_t s;
                s_t arr [2];
            endclass
            s_t marr [1:0];
            initial begin
                static C o = new;
                $display("marr %0d %0d %h", marr[0].a, marr[1].a, marr[1].b);
                $display("static %0d %h %0d", C::ss.a, C::ss.b, C::ss.c);
                $display("prop %0d %h %0d", o.s.a, o.s.b, o.s.c);
                $display("arr %0d %h", o.arr[1].a, o.arr[0].b);
            end
        endmodule
    )") == "marr 5 5 9\nstatic 5 9 0\nprop 5 9 0\narr 5 9\n");
}

// Case equality (===/!==) over an unpacked struct / queue / dynamic array
// (LRM 11.4.5, Table 11-1) used to fall through past the == / != aggregate
// reduction entirely: the frontend only special-cased Equality/Inequality,
// so === on an aggregate/container operand reached the generic bitstream-
// cast lowering, which tries to LOAD the whole aggregate as a scalar. For a
// struct that miscompiled silently; for a queue/dynamic-array (no plane
// value at all) the backend's defense-in-depth check caught it and aborted
// with an unlocated "plane load of a container handle" -- found via UVM's
// `uvm_field_queue_string` field-automation macro. Reusing the X-propagating
// == walk for === is exact whenever no leaf can ever carry x/z (a string
// leaf never does, LRM 6.16.9): case equality's only behavioral difference
// from logical equality is how x/z compare, so with no x/z possible the two
// operators agree by construction.
TEST_CASE("unpacked struct case-equality with a string member reuses the "
          "X-propagating walk (LRM 11.4.5)") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { string s; bit [3:0] b; } s_t;
            s_t x, y;
            initial begin
                x.s = "hi"; x.b = 4'h2;
                y.s = "hi"; y.b = 4'h2;
                $display("ceq=%b cne=%b", x === y, x !== y);
                y.s = "ho";
                $display("ceq=%b cne=%b", x === y, x !== y);
            end
        endmodule
    )") == "ceq=1 cne=0\nceq=0 cne=1\n");
}

// A real / string ELEMENT of a fixed array is fine under the same ambiguous
// conditional, because the element-by-element merge compares each element with
// the tag for its own value kind (FEq for a real) instead of going through AggEq.
TEST_CASE("ambiguous conditional over an array of reals or strings") {
    SUBCASE("real elements") {
        CHECK(run_capture(R"(
            module m;
                typedef real ra [0:1];
                initial begin
                    ra p, q, r;
                    logic c;
                    c = 1'bx;
                    p = '{1.5, 2.5};
                    q = '{1.5, 9.5};
                    r = c ? p : q;
                    $display("%p", r);
                end
            endmodule
        )") == "'{1.5, 0}\n");
    }
    SUBCASE("string elements") {
        CHECK(run_capture(R"(
            module m;
                typedef string sa [0:1];
                initial begin
                    sa p, q, r;
                    logic c;
                    c = 1'bx;
                    p = '{"a", "b"};
                    q = '{"a", "z"};
                    r = c ? p : q;
                    $display("%p", r);
                end
            endmodule
        )") == "'{\"a\", \"\"}\n");
    }
}

// --- Unpacked struct nonblocking assignment (per-member aggregate shadow) ---
// A struct member commits from its own shadow slot; a whole-struct `<=`
// decomposes to per-member NBA.

TEST_CASE("nonblocking write to unpacked struct members, one cycle latency") {
    // Two clock edges: member NBA reads the pre-edge value and commits after, so
    // after edge 1 a==11 (10+1), and the comb read settles to the committed value.
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; bit [3:0] b; } s_t;
            s_t x;
            logic clk;
            initial begin
                clk = 0;
                x.a = 8'd10; x.b = 4'd2;
                #1 clk = 1; #1 clk = 0;
                #1 clk = 1; #1 clk = 0; #1;
                $display("a=%0d b=%0d", x.a, x.b);
            end
            always @(posedge clk) begin
                x.a <= x.a + 8'd1;
                x.b <= x.b + 4'd1;
            end
        endmodule
    )") == "a=12 b=4\n");
}

TEST_CASE("whole unpacked struct nonblocking copy has NBA sampling") {
    // y <= x samples x in the active region, so y trails x by one clock.
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; bit [3:0] b; } s_t;
            s_t x, y;
            logic clk;
            initial begin
                clk = 0;
                x.a = 8'd1; x.b = 4'd0;
                #1 clk = 1; #1 clk = 0;   // x <= 2, y <= 1 (old x)
                #1 clk = 1; #1 clk = 0; #1;
                $display("x=%0d y=%0d", x.a, y.a);
            end
            always @(posedge clk) x.a <= x.a + 8'd1;
            always @(posedge clk) y <= x;
        endmodule
    )") == "x=3 y=2\n");
}

TEST_CASE("combinational reader re-evaluates after a struct-member NBA commit") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; bit [3:0] b; } s_t;
            s_t x;
            logic clk;
            logic [7:0] sum;
            always_comb sum = x.a + {4'd0, x.b};
            always @(posedge clk) begin x.a <= 8'd20; x.b <= 4'd5; end
            initial begin
                clk = 0; x.a = 8'd0; x.b = 4'd0;
                #1 clk = 1; #1;
                $display("sum=%0d", sum);
            end
        endmodule
    )") == "sum=25\n");
}

// LRM 4.6 b), 10.4.2: updates are performed in the order the assignments were executed, whether
// each writes the whole member or some of its bits, at a constant or a run-time position. The
// position is evaluated with the assignment, not with the update (10.4.2).
TEST_CASE("nonblocking writes to a member and to bits of it are performed in order") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] f; } s_t;
            logic [7:0] v;
            s_t s, r;
            int i = 1, j = 3;
            initial begin
                v[0]   <= 1'b1; v   <= 8'h00; v[2]   <= 1'b1;
                s.f[0] <= 1'b1; s.f <= 8'h00; s.f[2] <= 1'b1;
                r.f[i] <= 1'b1; r.f <= 8'h00; r.f[j] <= 1'b1;
                #1 $display("%h %h %h", v, s.f, r.f);
                s.f[7:4]    <= 4'hf; s.f <= 8'h00; s.f[6:5]    <= 2'b11;
                r.f[i +: 4] <= 4'hf; r.f <= 8'h00; r.f[j +: 2] <= 2'b11;
                i = 0; j = 0;
                #1 $display("%h %h", s.f, r.f);
            end
        endmodule
    )") == "04 04 08\n60 18\n");
}

// The writers are in two modules and a task, which runs in line (LRM 13.3, 23.6).
TEST_CASE("nonblocking writes to a struct member from two scopes are performed in order") {
    CHECK(run_capture(R"(
        module sub;
            typedef struct { logic [7:0] f; } s_t;
            s_t s;
            task clr; s.f <= 8'h00; endtask
        endmodule
        module top;
            sub u();
            initial begin
                u.s.f[0] <= 1'b1;
                u.clr();
                u.s.f[1] <= 1'b1;
                #1 $display("%h", u.s.f);
            end
        endmodule
    )") == "02\n");
}

TEST_CASE("nonblocking writes to a struct and to bits of its members are performed in order") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] f; logic [7:0] g; } s_t;
            s_t s, t;
            initial begin
                t.f = 8'h00; t.g = 8'h00;
                s.f[0] <= 1'b1;
                s      <= t;
                s.g[0] <= 1'b1;
                #1 $display("%h %h", s.f, s.g);
            end
        endmodule
    )") == "00 01\n");
}

// The order is that of execution, not of the source: the `#0` resumes after the process the
// event woke (LRM 4.4.2.3).
TEST_CASE("nonblocking writes to a struct member from two processes are performed in order") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] f; } s_t;
            s_t s;
            event e;
            initial @(e) s.f <= 8'h00;
            initial begin
                #1 s.f[0] <= 1'b1;
                -> e;
                #0 s.f[1] <= 1'b1;
                #1 $display("%h", s.f);
            end
        endmodule
    )") == "02\n");
}

// LRM 7.2, 10.4.2. The members after a queue of structs, one written whole and one in part.
TEST_CASE("nonblocking writes to members beside a queue of structs") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } p_t;
            typedef struct { p_t q [$]; logic [7:0] f; int g; } s_t;
            s_t s;
            initial begin
                s.q.push_back('{1, 2}); s.f = 8'h00; s.g = 0;
                s.f[0] <= 1'b1; s.f <= 8'h00; s.f[2] <= 1'b1;
                s.g    <= 7;
                #1 $display("%h %0d %0d %0d", s.f, s.g, s.q[0].a, s.q[0].b);
            end
        endmodule
    )") == "04 7 1 2\n");
}

TEST_CASE("partial NBA preserves x in the unwritten bits of a 4-state leaf") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; } s_t;
            s_t x;
            logic clk;
            initial begin
                clk = 0; x.a = 8'hxA;
                #1 clk = 1; #1 clk = 0; #1;
                $display("%h", x.a);
            end
            always @(posedge clk) x.a[3:0] <= 4'h7;
        endmodule
    )") == "x7\n");
}

TEST_CASE("partial NBA through a runtime array index into a struct member") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; } s_t;
            s_t arr [0:3];
            logic [1:0] p, q, n;
            initial begin
                for (int k = 0; k < 4; k++) arr[k].a = 8'hAA;
                p = 2'd0; q = 2'd1; n = 2'd2;
                arr[0].a      <= 8'h55; arr[p].a[3:0] <= 4'h6;
                arr[q].a[3:0] <= 4'h9;  arr[1].a      <= 8'h77;
                arr[n].a[3:0] <= 4'h3;
                #1 $display("%h %h %h %h", arr[0].a, arr[1].a, arr[2].a, arr[3].a);
            end
        endmodule
    )") == "56 77 a3 aa\n");
}

// --- Recursive aggregates: arbitrary nesting (array-of-struct, nested struct,
// struct-with-array-member). Reads + blocking writes. ---

TEST_CASE("nested struct member nonblocking assignment") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; } inner_t;
            typedef struct { inner_t inr; logic [7:0] tag; } outer_t;
            outer_t o;
            logic clk;
            initial begin
                clk = 0; o.inr.a = 8'd5; o.tag = 8'd9;
                #1 clk = 1; #1 clk = 0; #1;
                $display("a=%0d tag=%0d", o.inr.a, o.tag);
            end
            always @(posedge clk) begin o.inr.a <= o.inr.a + 8'd1; o.tag <= 8'd42; end
        endmodule
    )") == "a=6 tag=42\n");
}

TEST_CASE("combinational reader wakes on a struct-array-member NBA commit") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] mem [0:3]; } s_t;
            s_t w; logic clk; logic [7:0] y;
            always_comb y = w.mem[2];
            initial begin
                clk = 0; w.mem[2] = 8'h55;
                #1 $display("%h", y);
                clk = 1;
                #1 $display("%h", y);
            end
            always @(posedge clk) w.mem[2] <= 8'h66;
        endmodule
    )") == "55\n66\n");
}

// --- Deferred nonblocking assignment through a runtime array index into an
// aggregate (arr[i].f <= v, arr[i] <= s, x.mem[i] <= v). ---

TEST_CASE("runtime-indexed register file of structs (deferred NBA)") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; logic [7:0] b; } s_t;
            s_t rf [0:3];
            logic clk; logic [1:0] wa;
            initial begin
                clk = 0; wa = 2'd0;
                for (int i = 0; i < 4; i++) begin rf[i].a = 8'd0; rf[i].b = 8'd0; end
                wa = 2'd2; #1 clk = 1; #1 clk = 0;
                wa = 2'd1; #1 clk = 1; #1 clk = 0; #1;
                $display("%0d %0d %0d %0d", rf[0].a, rf[1].a, rf[2].a, rf[3].a);
            end
            always @(posedge clk) rf[wa].a <= rf[wa].a + 8'd7;
        endmodule
    )") == "0 7 7 0\n");
}

TEST_CASE("whole struct-array element nonblocking assignment") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; bit [3:0] b; } s_t;
            s_t arr [0:2]; s_t src;
            logic clk;
            initial begin
                clk = 0; src.a = 8'hDD; src.b = 4'h6; arr[1].a = 8'h11; arr[1].b = 4'h1;
                #1 clk = 1; #1 clk = 0; #1;
                $display("%h %h", arr[1].a, arr[1].b);
            end
            always @(posedge clk) arr[1] <= src;
        endmodule
    )") == "dd 6\n");
}

TEST_CASE("runtime-indexed nonblocking write into a struct array member") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] mem [0:3]; logic [7:0] tag; } s_t;
            s_t w;
            logic clk; logic [1:0] idx;
            initial begin
                clk = 0; idx = 2'd0;
                for (int i = 0; i < 4; i++) w.mem[i] = 8'd0;
                w.tag = 8'd9;
                idx = 2'd3; #1 clk = 1; #1 clk = 0; #1;
                $display("%0d %0d %0d", w.mem[3], w.mem[0], w.tag);
            end
            always @(posedge clk) w.mem[idx] <= 8'd88;
        endmodule
    )") == "88 0 9\n");
}

// --- Whole-object blocking copy via a single llvm.memcpy (string-free
// aggregate); the per-leaf path is kept only for string-containing ones. ---

TEST_CASE("nonblocking whole-object copy over an array member commits deferred") {
    // A struct with an unpacked-array member: `y <= x` decomposes to per-leaf
    // StoreNb (each array element rides the deferred array-NBA queue), so y
    // reads x's OLD value at the NBA commit -- the classic swap idiom leaves y
    // holding x's pre-edge contents. Verified vs verilator (iverilog rejects
    // whole-array NBA).
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] mem [0:3]; logic v; } s_t;
            s_t x, y;
            logic clk = 0;
            int i;
            always #5 clk = ~clk;
            always @(posedge clk) begin
                y <= x;
                x.mem[0] <= x.mem[0] + 8'd1;
            end
            initial begin
                for (i = 0; i < 4; i++) x.mem[i] = i[7:0] + 8'd10;
                x.v = 1;
                @(posedge clk); #1;
                $display("%0d %0d %0d %0d %0d", y.mem[0], y.mem[1], y.mem[2], y.mem[3], y.v);
                $finish;
            end
        endmodule
    )") == "10 11 12 13 1\n");
}

// A whole blocking copy of a plain (string-free) unpacked array shares the
// AggCopy / memcpy path with aggregates.

TEST_CASE("unpacked struct passed by value to a function") {
    // The actual passes by pointer; the callee copies it into its frame, so a
    // mutation of the formal does not touch the caller (LRM 13.5.1 copy-in).
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; logic [7:0] b; } s_t;
            s_t x;
            int s, mret;
            function automatic int sum(s_t v); return v.a + v.b; endfunction
            function automatic int mutate(s_t v); v.a = 999; return v.a; endfunction
            initial begin
                x.a = 5; x.b = 8'd7;
                s = sum(x);
                mret = mutate(x);
                $display("sum=%0d mret=%0d xa=%0d", s, mret, x.a);
            end
        endmodule
    )") == "sum=12 mret=999 xa=5\n");
}

TEST_CASE("unpacked struct returned by value from a function") {
    // The callee writes the result into a caller-provided temp; the assignment
    // copies the temp into the target.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; logic [7:0] b; } s_t;
            s_t q;
            function automatic s_t mk(int a, logic [7:0] b);
                s_t r; r.a = a; r.b = b; return r;
            endfunction
            initial begin
                q = mk(5, 8'd7);
                $display("qa=%0d qb=%0d", q.a, q.b);
            end
        endmodule
    )") == "qa=5 qb=7\n");
}

TEST_CASE("nested unpacked struct passed and returned by value") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; logic [7:0] b; } pair_t;
            typedef struct { pair_t p; int c; } nest_t;
            pair_t q;
            nest_t z;
            function automatic nest_t mknest(pair_t p, int c);
                nest_t n; n.p = p; n.c = c; return n;
            endfunction
            initial begin
                q.a = 5; q.b = 8'd7;
                z = mknest(q, 42);
                $display("%0d %0d %0d", z.p.a, z.p.b, z.c);
            end
        endmodule
    )") == "5 7 42\n");
}

TEST_CASE("array of unpacked struct passed by value (recursive copy-in)") {
    // The whole array-of-struct actual passes by pointer; the callee's frame copy
    // is mutated without touching the caller.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; logic [7:0] b; } pair_t;
            pair_t pa [0:1];
            int s;
            function automatic int sum_arr(pair_t v [0:1]);
                v[0].a = -1;
                return v[0].a + v[1].a + v[0].b + v[1].b;
            endfunction
            initial begin
                pa[0].a = 3; pa[0].b = 8'd4;
                pa[1].a = 5; pa[1].b = 8'd6;
                s = sum_arr(pa);
                $display("s=%0d pa0a=%0d", s, pa[0].a);
            end
        endmodule
    )") == "s=14 pa0a=3\n");
}

TEST_CASE("unpacked struct with an array member returned by value") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int m [0:2]; int c; } arrm_t;
            arrm_t z;
            function automatic arrm_t mk(int base);
                arrm_t r;
                r.m[0] = base; r.m[1] = base+1; r.m[2] = base+2;
                r.c = base*10;
                return r;
            endfunction
            initial begin
                z = mk(7);
                $display("%0d %0d %0d c=%0d", z.m[0], z.m[1], z.m[2], z.c);
            end
        endmodule
    )") == "7 8 9 c=70\n");
}

TEST_CASE("unpacked aggregate task arguments pass by value (LRM 13.5.1)") {
    // A task takes the same one-storage-pointer ABI a function does: the caller
    // passes the actual's storage (a canonical temp for a flat array), the task
    // prologue copies it into its frame Local, and the completion epilogue copies an
    // output / inout Local back. So an input mutation stays local, and an output /
    // inout lands in the caller.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; logic [7:0] b; } s_t;
            typedef int arr_t [0:2];
            s_t   s, s2;
            arr_t q, q2;
            task automatic t_in(s_t v);
                v.a = -1; // the frame copy only
                $display("in a=%0d b=%0d", v.a, v.b);
            endtask
            task automatic t_out(output s_t v);      v.a = 3; v.b = 8'h22; endtask
            task automatic t_inout(inout s_t v);     v.a = v.a * 2; endtask
            task automatic t_arr_in(arr_t v);        $display("arr %0d %0d %0d", v[0], v[1], v[2]); endtask
            task automatic t_arr_out(output arr_t v); v[0] = 1; v[1] = 2; v[2] = 3; endtask
            task automatic t_arr_inout(inout arr_t v); v[2] = v[2] + 100; endtask
            initial begin
                s = '{5, 8'hBB};
                t_in(s);
                $display("kept a=%0d", s.a);
                t_out(s2);   $display("out a=%0d b=%0h", s2.a, s2.b);
                t_inout(s);  $display("inout a=%0d", s.a);
                q = '{4, 5, 6};
                t_arr_in(q);
                t_arr_out(q2);   $display("arr_out %0d %0d %0d", q2[0], q2[1], q2[2]);
                t_arr_inout(q);  $display("arr_inout %0d %0d %0d", q[0], q[1], q[2]);
            end
        endmodule
    )") == "in a=-1 b=187\n"
           "kept a=5\n"
           "out a=3 b=22\n"
           "inout a=10\n"
           "arr 4 5 6\n"
           "arr_out 1 2 3\n"
           "arr_inout 4 5 106\n");
}

TEST_CASE("an aggregate task argument copies out when the task returns, not earlier") {
    // A task may consume time, and 13.5.1 copies output / inout arguments back on
    // return. The copy-out rides the coroutine's completion epilogue, so the caller
    // observes the write only after the task's last delay — and the caller's temp /
    // storage stays live across the suspend. `@0` before, `@5` after.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; } s_t;
            typedef int arr_t [0:1];
            s_t   s;
            arr_t q;
            task automatic t_slow(inout s_t v, inout arr_t w);
                #5;
                v.a  = v.a + 1000;
                w[1] = w[1] + 1000;
            endtask
            initial begin
                s = '{7};
                q = '{1, 2};
                $display("before a=%0d w1=%0d @%0t", s.a, q[1], $time);
                t_slow(s, q);
                $display("after  a=%0d w1=%0d @%0t", s.a, q[1], $time);
            end
        endmodule
    )") == "before a=7 w1=2 @0\n"
           "after  a=1007 w1=1002 @5\n");
}

TEST_CASE("aggregate task arguments nest, recurse, and run concurrently") {
    // One frame per call: a task handing its own inout formal to another task, a
    // recursive call, and two concurrent fork branches each keep their own copies.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int x; } s_t;
            s_t o, r, f1, f2;
            task automatic t_inner(inout s_t v);  v.x = v.x + 1; endtask
            task automatic t_outer(inout s_t v);  #1 t_inner(v); t_inner(v); endtask
            task automatic t_rec(input int n, inout s_t v);
                v.x = v.x + n;
                if (n > 1) t_rec(n - 1, v);
            endtask
            task automatic t_fork(inout s_t v, input int d); #(d) v.x = v.x + d; endtask
            initial begin
                o = '{7};
                t_outer(o);  $display("outer x=%0d @%0t", o.x, $time);
                r = '{0};
                t_rec(4, r); $display("rec x=%0d", r.x);
                f1 = '{10}; f2 = '{20};
                fork
                    t_fork(f1, 5);
                    t_fork(f2, 2);
                join
                $display("fork %0d %0d @%0t", f1.x, f2.x, $time);
            end
        endmodule
    )") == "outer x=9 @1\n"
           "rec x=10\n"
           "fork 15 22 @6\n");
}

TEST_CASE("aggregate task argument shapes: struct-with-array, array-of-struct, 2-D, slice") {
    // Every unpacked shape rides the same recursive storage copy, and a slice actual
    // is a legal whole-array actual (its element count matches the formal).
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; logic [3:0] f [0:1]; } witharr_t;
            typedef struct { int x; } small_t;
            typedef small_t sarr_t [0:1];
            typedef int m2_t [0:1][0:1];
            witharr_t wa;
            sarr_t    sa;
            m2_t      m2;
            int       big [0:4];
            task automatic t_witharr(inout witharr_t v); v.a = v.a + 1; v.f[0] = v.f[0] + 4'h2; endtask
            task automatic t_sarr(inout sarr_t v);       v[0].x = v[0].x * 10; v[1].x = v[1].x * 100; endtask
            task automatic t_m2(inout m2_t v);           v[0][1] = 77; endtask
            task automatic t_slice3(input int v [0:2]);   $display("slice %0d %0d %0d", v[0], v[1], v[2]); endtask
            initial begin
                wa = '{5, '{4'h1, 4'h2}};
                t_witharr(wa); $display("witharr a=%0d f0=%0h f1=%0h", wa.a, wa.f[0], wa.f[1]);
                sa = '{'{2}, '{3}};
                t_sarr(sa);    $display("sarr %0d %0d", sa[0].x, sa[1].x);
                m2 = '{'{1, 2}, '{3, 4}};
                t_m2(m2);      $display("m2 %0d %0d %0d %0d", m2[0][0], m2[0][1], m2[1][0], m2[1][1]);
                big = '{10, 11, 12, 13, 14};
                t_slice3(big[1:3]);
            end
        endmodule
    )") == "witharr a=6 f0=3 f1=2\n"
           "sarr 20 300\n"
           "m2 1 77 3 4\n"
           "slice 11 12 13\n");
}

TEST_CASE("a class method task takes an inout unpacked struct") {
    // The `this` handle is spliced as formal 0 and stays a scalar; the aggregate
    // formal keeps its own storage pointer beside it.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int x; } s_t;
            class C;
                int tag;
                task automatic bump(inout s_t v); v.x = v.x + tag; endtask
            endclass
            C   c;
            s_t v;
            initial begin
                c = new; c.tag = 9;
                v = '{1};
                c.bump(v);
                $display("bump x=%0d", v.x);
            end
        endmodule
    )") == "bump x=10\n");
}

TEST_CASE("an aggregate output argument's copy-out wakes the actual's waiters") {
    // The copy-out has to reach the actual through the ordinary store path, or the
    // signal's wait queue goes unserviced and `always @(s.a)` never runs. So an
    // output / inout aggregate actual always goes through a caller temp: the callee
    // memcpies the temp, and emit_call_copyouts copies the temp into the actual.
    // (Before this, a struct-bearing formal handed the callee the actual's own
    // storage and the wake was silently lost — for functions as well as tasks.)
    // Each shape wakes its waiter once per call.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; } s_t;
            typedef int a2_t [0:1];
            s_t  s;
            a2_t q;
            int  seen_s = 0, seen_q = 0;
            task automatic t_s(output s_t v);  v.a = 42; endtask
            function automatic void f_q(output a2_t v); v[0] = 7; v[1] = 8; endfunction
            always @(s.a)  begin seen_s = seen_s + 1; $display("wake_s a=%0d @%0t", s.a, $time); end
            always @(q[0]) begin seen_q = seen_q + 1; $display("wake_q q0=%0d @%0t", q[0], $time); end
            initial begin
                #1 t_s(s);
                #1 f_q(q);
                #1 $display("seen_s=%0d seen_q=%0d", seen_s, seen_q);
            end
        endmodule
    )") == "wake_s a=42 @1\n"
           "wake_q q0=7 @2\n"
           "seen_s=1 seen_q=1\n");
}

// LRM 13.5, 4.9.7, 9.4.2: the copy-out at the return is an assignment, and nothing makes it depend
// on what the function returns.
TEST_CASE("the copy-out of an output argument wakes its waiters for every kind of result") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } s_t;
            typedef int a2_t [0:1];
            typedef int q_t[$];
            int d[]; int q[$];
            int i; string str, s; s_t r1, r2, r3; a2_t ra; q_t rq;
            function automatic void   fv(output int o[]); o = new[1]; endfunction
            function automatic int    fi(output int o[]); o = new[2]; return 0; endfunction
            function automatic string ft(output int o[]); o = new[3]; return "x"; endfunction
            function automatic s_t    fs(output int o[]); o = new[4]; return '{1, 2}; endfunction
            function automatic a2_t   fa(output int o[]); o = new[5]; return '{3, 4}; endfunction
            function automatic q_t    fq(output int o[]); q_t x; o = new[6]; x.push_back(7); return x; endfunction
            function automatic s_t    gs(inout int io[$]); io.push_back(9); return '{5, 6}; endfunction
            function automatic s_t    hs(output string o); o = "go"; return '{8, 9}; endfunction
            always @(d.size()) $display("d %0d @%0t", d.size(), $time);
            always @(q.size()) $display("q %0d @%0t", q.size(), $time);
            always @(s) $display("s %s @%0t", s, $time);
            initial begin
                #1 fv(d);
                #1 i = fi(d);
                #1 str = ft(d);
                #1 r1 = fs(d);
                #1 ra = fa(d);
                #1 rq = fq(d);
                #1 r2 = gs(q);
                #1 r3 = hs(s);
                #1 $display("%0d %s %0d %0d", i, str, r1.a, r1.b);
                $display("%0d %0d %0d %0d", ra[0], ra[1], rq.size(), rq[0]);
                $display("%0d %0d %0d %0d", r2.a, r2.b, r3.a, r3.b);
            end
        endmodule
    )") == "d 1 @1\n"
           "d 2 @2\n"
           "d 3 @3\n"
           "d 4 @4\n"
           "d 5 @5\n"
           "d 6 @6\n"
           "q 1 @7\n"
           "s go @8\n"
           "0 x 1 2\n"
           "3 4 1 7\n"
           "5 6 8 9\n");
}

TEST_CASE("the copy-out of a virtual method's output argument wakes its waiters") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } s_t;
            class B;
                virtual function s_t g(output int o[]); o = new[1]; return '{1, 2}; endfunction
            endclass
            class D extends B;
                virtual function s_t g(output int o[]); o = new[2]; return '{3, 4}; endfunction
            endclass
            int d[]; s_t s; B b; D x;
            always @(d.size()) $display("d %0d @%0t", d.size(), $time);
            initial begin
                b = new; x = new;
                #1 void'(b.g(d));
                b = x;
                #1 s = b.g(d);
                #1 $display("%0d %0d", s.a, s.b);
            end
        endmodule
    )") == "d 1 @1\n"
           "d 2 @2\n"
           "3 4\n");
}

// LRM 13.5.2: a ref formal is its actual, so an assignment to it is one to the actual.
TEST_CASE("an output argument whose actual is a ref formal wakes the waiters of what that refers to") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } s_t;
            class H;
                int q[$];
            endclass
            int q[$]; s_t s; H h;
            function automatic void fo(output int o[$]); o = {1, 2, 3}; endfunction
            function automatic s_t  fs(output int o[$]); o = {1, 2, 3, 4}; return '{5, 6}; endfunction
            task automatic          to(output int o[$]); #1 o = {1, 2, 3, 4, 5}; endtask
            function automatic void via_fo(ref int o[$]); fo(o); endfunction
            function automatic s_t  via_fs(ref int o[$]); return fs(o); endfunction
            task automatic          via_to(ref int o[$]); to(o); endtask
            always @(q.size()) $display("q %0d @%0t", q.size(), $time);
            initial begin
                h = new;
                forever @(h.q.size()) $display("h.q %0d @%0t", h.q.size(), $time);
            end
            initial begin
                #1 via_fo(q);
                #1 s = via_fs(q);
                #1 via_to(q);
                #1 $display("%0d %0d", s.a, s.b);
                #1 via_fo(h.q);
                #1 s = via_fs(h.q);
                #1 via_to(h.q);
            end
        endmodule
    )") == "q 3 @1\n"
           "q 4 @2\n"
           "q 5 @4\n"
           "5 6\n"
           "h.q 3 @6\n"
           "h.q 4 @7\n"
           "h.q 5 @9\n");
}

// A string-bearing aggregate now passes by value: the copy is per leaf, so the
// callee's copy is independent of the caller's and neither frees the other's heap.
TEST_CASE("string-bearing aggregate passes to a task by value") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { string s; int x; } sv_t;
            sv_t v;
            task automatic t(sv_t a);
                a.s = "callee";
                $display("%0d [%s]", a.x, a.s);
            endtask
            initial begin
                v.s = "caller";
                v.x = 3;
                t(v);
                $display("[%s]", v.s);
            end
        endmodule
    )") == "3 [callee]\n[caller]\n");
}

// LRM 13.5: "If an argument in the subroutine is declared as an input, then the
// corresponding expression in the subroutine call can be any expression" — a
// non-lvalue actual is materialized in a caller-side temp (13.5.1 copies it into
// the subroutine area anyway). iverilog has no unpacked-struct support at all,
// so every expected value here is cross-checked against verilator 5.050 only.
TEST_CASE("non-lvalue aggregate actuals bound to an input formal") {
    // A positional pattern, a named pattern, a `'{default:}` pattern, a call
    // result, a call chain, a ternary of an lvalue and a pattern, and a task
    // actual (the task ABI shares build_call_args with functions).
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } s_t;
            function automatic s_t h(); h.a = 1; h.b = 2; endfunction
            function automatic s_t g(s_t i); g.a = i.a + 2; g.b = i.b + 2; endfunction
            function automatic int f(s_t v); return v.a * 10 + v.b; endfunction
            task automatic tk(s_t v); $display("task %0d", v.a); endtask
            s_t x;
            bit c;
            initial begin
                x = '{1, 2};
                c = 0;
                $display("pat %0d", f('{3, 4}));
                $display("named %0d", f('{b:4, a:3}));
                $display("dflt %0d", f('{default:5}));
                $display("call %0d", f(h()));
                $display("chain %0d", f(g(h())));
                $display("tern %0d", f(c ? x : '{3, 4}));
                tk('{11, 0});
            end
        endmodule
    )") == "pat 34\n"
           "named 34\n"
           "dflt 55\n"
           "call 12\n"
           "chain 34\n"
           "tern 34\n"
           "task 11\n");
}

TEST_CASE("a materialized input actual is a copy, evaluated once") {
    // 13.5.1: "If the arguments are changed within the subroutine, the changes
    // are not visible outside" — the callee clobbers its formal and the
    // pattern-element source variable must not move. 13.5's "any expression" is
    // evaluated exactly once: the side-effecting g() feeds one call, and a
    // ternary actual keeps its arms conditional (11.4.11 evaluates only the
    // chosen arm), so the unchosen g() arm bumps nothing.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } s_t;
            int n = 0;
            int src = 3;
            function automatic s_t g(); n = n + 1; g.a = 3; g.b = 4; endfunction
            function automatic int f(s_t v); v.a = v.a + 100; return v.a + v.b; endfunction
            s_t x;
            initial begin
                x = '{1, 2};
                $display("pat %0d src=%0d", f('{src, 4}), src);
                $display("call %0d n=%0d", f(g()), n);
                $display("tern %0d n=%0d", f(1 ? x : g()), n);
            end
        endmodule
    )") == "pat 107 src=3\n"
           "call 107 n=1\n"
           "tern 103 n=1\n");
}

TEST_CASE("two materialized actuals in one expression do not alias") {
    // Each call site gets its own canonical temp (a fresh frame Local / module
    // signal per make_canonical_agg_temp call), so two live temps in one
    // expression hold distinct values, and a recursive callee whose actual is a
    // pattern over its own formal gets a fresh temp per frame.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } s_t;
            typedef struct { int a; } r_t;
            function automatic int f(s_t v); return v.a * 10 + v.b; endfunction
            function automatic int fr(r_t v);
                if (v.a <= 0) return 0;
                return v.a + fr('{v.a - 1});
            endfunction
            initial begin
                $display("sum %0d", f('{1, 2}) + f('{3, 4}));
                $display("rec %0d", fr('{4}));
            end
        endmodule
    )") == "sum 46\n"
           "rec 10\n");
}

TEST_CASE("a pattern actual with managed leaves deep-copies per leaf") {
    // A string and a queue member cross the by-value boundary as real copies
    // (emit_agg_store builds the temp per leaf; the callee's copy-in deep-copies
    // the managed leaves), so the callee's push_back cannot grow the caller's
    // queue through the temp.
    CHECK(run_capture(R"(
        module m;
            typedef struct { string s; int q[$]; int a; } sv_t;
            int qq[$];
            function automatic int f(sv_t v);
                v.q.push_back(9);
                $display("in s=%s qs=%0d", v.s, v.q.size());
                return v.a;
            endfunction
            initial begin
                qq.push_back(1); qq.push_back(2);
                $display("r=%0d caller_qs=%0d", f('{"hi", qq, 7}), qq.size());
            end
        endmodule
    )") == "in s=hi qs=3\n"
           "r=7 caller_qs=2\n");
}

TEST_CASE("aggregate subroutine arguments Clotho still refuses loudly") {
    // The non-input directions require an assignable / lvalue actual (LRM 13.5,
    // 13.5.2), and slang rejects those upstream — pinned here so a future guard
    // change cannot let one through. The struct-bearing slice is clotho's own
    // wall: the backend has no aggregate-element slice copy.
    SUBCASE("an assignment-pattern actual on an output formal (slang, LRM 13.5)") {
        const LowerResult r = lower_text(R"(
            module m;
                typedef struct { int x; } s_t;
                function automatic int f(output s_t v); v.x = 1; return 0; endfunction
                int o;
                initial o = f('{9});
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("expression is not assignable") != std::string::npos);
    }
    SUBCASE("a call-result actual on a ref formal (slang, LRM 13.5.2)") {
        // Verilator 5.050 accepts this, but 13.5.2 passes "a reference to the
        // original argument" and a function result is not an lvalue home.
        const LowerResult r = lower_text(R"(
            module m;
                typedef struct { int x; } s_t;
                function automatic s_t g(); g.x = 5; endfunction
                function automatic int f(ref s_t v); return v.x; endfunction
                int o;
                initial o = f(g());
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("invalid expression for pass by reference") != std::string::npos);
    }
    SUBCASE("a slice of a struct-bearing array actual") {
        const LowerResult r = lower_text(R"(
            module m;
                typedef struct { int x; } s_t;
                typedef s_t sa_t [0:1];
                s_t big [0:3];
                function automatic int f(sa_t v); return v[0].x; endfunction
                int o;
                initial o = f(big[1:2]);
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("a slice of a struct-bearing array argument is not supported") !=
              std::string::npos);
    }
}

TEST_CASE("chained continuous copy of a struct wakes downstream readers") {
    // A whole-object copy (AggCopy memcpy) into a signal must service its Any-edge
    // waiters, so a second `assign` sensitive to the first's target re-evaluates.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; logic [7:0] b; } p_t;
            p_t x, mid, y;
            assign mid = x;
            assign y = mid;
            initial begin
                x.a = 5; x.b = 8'd9;
                #1 $display("mid=%0d y=%0d %0d", mid.a, y.a, y.b);
            end
        endmodule
    )") == "mid=5 y=5 9\n");
}

TEST_CASE("unpacked struct passed through module ports") {
    // Input and output struct ports lower to whole-object continuous copies.
    CHECK(run_capture(R"(
        typedef struct { int a; logic [7:0] b; } p_t;
        module passthru(input p_t i, output p_t o);
            assign o = i;
        endmodule
        module m;
            p_t x, y;
            passthru u(.i(x), .o(y));
            initial begin
                x.a = 5; x.b = 8'd9;
                #1 $display("y=%0d %0d", y.a, y.b);
                x.a = 7;
                #1 $display("y=%0d", y.a);
            end
        endmodule
    )") == "y=5 9\ny=7\n");
}

TEST_CASE("nested unpacked struct through a module port") {
    CHECK(run_capture(R"(
        typedef struct { int a; logic [7:0] b; } p_t;
        typedef struct { p_t p; int c; } n_t;
        module sub(input n_t i, output int suma);
            assign suma = i.p.a + i.c;
        endmodule
        module m;
            n_t z;
            int s;
            sub v(.i(z), .suma(s));
            initial begin
                z.p.a = 10; z.p.b = 8'd1; z.c = 20;
                #1 $display("s=%0d", s);
            end
        endmodule
    )") == "s=30\n");
}

TEST_CASE("unpacked struct net declaration continuous assignment") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] a; logic [7:0] b; } p_t;
            p_t x;
            wire p_t n = x;
            initial begin
                x.a = 8'd5; x.b = 8'd9;
                #1 $display("n=%0d %0d", n.a, n.b);
                x.a = 8'd7;
                #1 $display("n=%0d", n.a);
            end
        endmodule
    )") == "n=5 9\nn=7\n");
}

// Member select of an elaboration-constant struct (localparam / parameter,
// LRM 11.2.1). The outermost MemberAccess has no signal to load; it must fold
// via constant evaluation like its ElementSelect/RangeSelect siblings. A
// trailing bit/part select (`P.a[3]`) already folded through those paths — the
// gap was the bare and nested member form.
TEST_CASE("member select of a constant packed struct folds") {
    CHECK(run_capture(R"(
        module m;
            typedef struct packed { logic [7:0] a; logic [7:0] b; } pair_t;
            localparam pair_t P = '{a: 8'hAB, b: 8'hCD};
            initial $display("%h %h", P.a, P.b);
        endmodule
    )") == "ab cd\n");
}

TEST_CASE("member select of a constant unpacked struct folds") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } pair_t;
            localparam pair_t P = '{a: 1, b: 2};
            initial $display("%0d %0d", P.a, P.b);
        endmodule
    )") == "1 2\n");
}

TEST_CASE("nested member select of a constant struct folds") {
    CHECK(run_capture(R"(
        module m;
            typedef struct packed { logic [7:0] a; logic [7:0] b; } inner_t;
            typedef struct packed { inner_t x; logic [3:0] y; } outer_t;
            localparam outer_t P = '{x: '{a: 8'h11, b: 8'h22}, y: 4'h3};
            initial $display("%h %h %h", P.x.a, P.x.b, P.y);
        endmodule
    )") == "11 22 3\n");
}

// -- Narrow-slot (2-state / real) aggregate leaves --
//
// A 2-state or real member takes the genuine single-iW leaf slot inside an
// aggregate; every consumer (load/store, NBA shadow + commit, deferred array
// records, copies) must dispatch on the narrow shape. Values hand-checkable.

TEST_CASE("NBA to a 2-state member commits through the narrow shadow") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int i; logic [7:0] l; } t;
            t s;
            logic clk = 0;
            always @(posedge clk) begin
                s.i <= 41 + 1;
                s.l <= 8'hCD;
            end
            initial begin
                #1 clk = 1;
                #1 $display("%0d %h", s.i, s.l);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "42 cd\n");
}

TEST_CASE("NBA to a narrow leaf under an array index uses the deferred record") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int i; logic [7:0] l; } t;
            t arr [2];
            logic clk = 0;
            always @(posedge clk) begin
                arr[1].i <= 7;
                arr[1].l <= 8'h3C;
            end
            initial begin
                #1 clk = 1;
                #1 $display("%0d %h %0d", arr[1].i, arr[1].l, arr[0].i);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7 3c 0\n");
}

// Selecting out of an aggregate function result -- `f().m`, `f()[i]` -- used to be
// refused with an assignment-target message ("unsupported assignment target
// kind=Call") for what is a pure read. `f().m` in particular is an everyday
// SystemVerilog idiom. The select's base is the caller-side out-param temp the
// callee wrote through, and the call is lowered once for the whole select chain, so
// a side-effecting callee runs exactly once per select.
TEST_CASE("member and element selects on an aggregate function result") {
    SUBCASE("struct member select") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; int b; } st;
                function automatic st g(); st s; s.a = 1; s.b = 2; return s; endfunction
                initial $display("%0d %0d", g().a, g().b);
            endmodule
        )") == "1 2\n");
    }
    SUBCASE("array element select") {
        CHECK(run_capture(R"(
            module m;
                typedef int ai [0:2];
                function automatic ai ga(); ai r; r[0] = 7; r[1] = 8; r[2] = 9; return r; endfunction
                initial $display("%0d %0d", ga()[1], ga()[2]);
            endmodule
        )") == "8 9\n");
    }
    SUBCASE("a nested select reaches through both") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int v; } inner_t;
                typedef inner_t nest_t [0:1];
                function automatic nest_t gn(); nest_t r; r[0].v = 4; r[1].v = 5; return r; endfunction
                initial $display("%0d", gn()[1].v);
            endmodule
        )") == "5\n");
    }
    SUBCASE("the selected call runs exactly once") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; } st;
                int calls = 0;
                function automatic st bump(); calls = calls + 1; return '{calls}; endfunction
                initial begin
                    $display("sel %0d", bump().a);
                    $display("calls %0d", calls);
                end
            endmodule
        )") == "sel 1\ncalls 1\n");
    }
}

// LRM 11.4.11's conditional operator over an aggregate operand. The clause's
// last legality rule puts an unpacked struct / fixed unpacked array here ("For
// all other cases, the type of the first expression and second expression shall
// be equivalent"), and its ambiguous-condition rule is what makes the aggregate
// case differ from the integral one: an array merges element by element, while
// everything else -- a struct included -- takes its whole Table 7-1 default.
//
// Neither simulator serves for the ambiguous half: Verilator returns the
// false arm instead of the clause's default, and iverilog cannot compile an
// unpacked struct at all. So these expectations come from the clause text, not
// from a cross-check (see docs/TODO.md).
TEST_CASE("conditional operator over an unpacked struct") {
    SUBCASE("a definite condition evaluates only its own arm") {
        // "If cond_predicate is true, the operator returns the value of the first
        // expression without evaluating the second expression; if false, it
        // returns the value of the second expression without evaluating the
        // first expression." The counters are the observable half of that.
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } st;
                int nt = 0, nf = 0;
                function automatic st ft(); nt++; return '{a:1, b:2}; endfunction
                function automatic st ff(); nf++; return '{a:3, b:4}; endfunction
                initial begin
                    st v;
                    bit c;
                    c = 1;
                    v = c ? ft() : ff();
                    $display("%p nt=%0d nf=%0d", v, nt, nf);
                    c = 0;
                    v = c ? ft() : ff();
                    $display("%p nt=%0d nf=%0d", v, nt, nf);
                end
            endmodule
        )") == "'{a:1, b:2} nt=1 nf=0\n'{a:3, b:4} nt=1 nf=1\n");
    }
    SUBCASE("declaration initializer and return operand positions") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } st;
                function automatic st pick(bit c, st x, st y); return c ? x : y; endfunction
                initial begin
                    static st x = '{a:1, b:2};
                    static st y = '{a:3, b:4};
                    bit c;
                    c = 0;
                    begin
                        st d = c ? x : y;
                        $display("%p", d);
                    end
                    $display("%p %p", pick(1, x, y), pick(0, x, y));
                end
            endmodule
        )") == "'{a:3, b:4}\n'{a:1, b:2} '{a:3, b:4}\n");
    }
    SUBCASE("an ambiguous condition with differing arms is the Table 7-1 default") {
        // "For all other data types, the value specified in Table 7-1 for the
        // resulting type as defined previously shall be returned." Both members
        // are 2-state, so Table 7-1 gives '0 for each -- NOT the false arm, which
        // is what Verilator returns here.
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } st;
                initial begin
                    static st x = '{a:1, b:2};
                    static st y = '{a:3, b:4};
                    st v;
                    logic c;
                    c = 1'bx;
                    v = c ? x : y;
                    $display("x %p", v);
                    c = 1'bz;
                    v = c ? x : y;
                    $display("z %p", v);
                end
            endmodule
        )") == "x '{a:0, b:0}\nz '{a:0, b:0}\n");
    }
    SUBCASE("an ambiguous condition with equal arms returns that value") {
        // "compared for logical equivalence as described in 11.4.5. If that
        // comparison is true (1), the operator shall return either the first or
        // second expression."
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } st;
                initial begin
                    static st x = '{a:1, b:2};
                    st v;
                    logic c;
                    c = 1'bx;
                    v = c ? x : x;
                    $display("%p", v);
                end
            endmodule
        )") == "'{a:1, b:2}\n");
    }
    SUBCASE("an ambiguous condition evaluates BOTH arms") {
        // "then both the first expression and the second expression shall be
        // evaluated" -- unlike a definite condition, this one is required to run
        // each arm exactly once.
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; } st;
                int nt = 0, nf = 0;
                function automatic st ft(); nt++; return '{a:5}; endfunction
                function automatic st ff(); nf++; return '{a:5}; endfunction
                initial begin
                    st v;
                    logic c;
                    c = 1'bx;
                    v = c ? ft() : ff();
                    $display("%p nt=%0d nf=%0d", v, nt, nf);
                end
            endmodule
        )") == "'{a:5} nt=1 nf=1\n");
    }
    SUBCASE("a 4-state member defaults to x, a 2-state one to 0") {
        // Table 7-1 is applied per member: "4-state integral type" -> 'x,
        // "2-state integral type" -> '0.
        CHECK(run_capture(R"(
            module m;
                typedef struct { logic [7:0] w; int a; } st;
                initial begin
                    static st x = '{w:8'hAA, a:1};
                    static st y = '{w:8'h55, a:2};
                    st v;
                    logic c;
                    c = 1'bx;
                    v = c ? x : y;
                    $display("%p", v);
                end
            endmodule
        )") == "'{w:x, a:0}\n");
    }
    SUBCASE("a member with a declaration initializer keeps that value") {
        // Table 7-1, unpacked struct: "each of whose members has the value
        // specified in this table for that member's type, UNLESS the member has an
        // initial assignment as part of its declaration (see 7.2.2), in which case
        // the member's value shall be as given by its initial assignment".
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; int b = 7; string s = "keep"; } st;
                initial begin
                    static st x = '{a:1, b:1, s:"x"};
                    static st y = '{a:2, b:2, s:"y"};
                    st v;
                    logic c;
                    c = 1'bx;
                    v = c ? x : y;
                    $display("%p", v);
                end
            endmodule
        )") == "'{a:0, b:7, s:\"keep\"}\n");
    }
    SUBCASE("the UVM shape: a class handle plus a string") {
        // uvm_factory.svh:2318, which is what this construct was implemented for:
        // `match_original_type ? override.orig : override.ovrd` over
        // `struct { uvm_object_wrapper m_type; string m_type_name; }`. The
        // condition is a `bit`, so no ambiguity machinery is emitted at all.
        CHECK(run_capture(R"(
            module m;
                class wrapper;
                    int id;
                    function new(int i); id = i; endfunction
                endclass
                typedef struct { wrapper m_type; string m_type_name; } pair_t;
                typedef struct { pair_t orig, ovrd; } ovr_t;
                initial begin
                    ovr_t o;
                    pair_t got;
                    bit match;
                    o.orig.m_type = new(1); o.orig.m_type_name = "orig";
                    o.ovrd.m_type = new(2); o.ovrd.m_type_name = "ovrd";
                    match = 1;
                    got = match ? o.orig : o.ovrd;
                    $display("%0d %s", got.m_type.id, got.m_type_name);
                    match = 0;
                    got = match ? o.orig : o.ovrd;
                    $display("%0d %s", got.m_type.id, got.m_type_name);
                end
            endmodule
        )") == "1 orig\n2 ovrd\n");
    }
    SUBCASE("nested rvalue positions") {
        // A conditional in a position that structurally needs an lvalue: a member
        // select of it, a %p operand, an aggregate equality operand. Each stages
        // the result in a canonical aggregate temp (lower_lvalue).
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } st;
                initial begin
                    static st x = '{a:1, b:2};
                    static st y = '{a:3, b:4};
                    bit c;
                    c = 0;
                    $display("%0d", (c ? x : y).a);
                    $display("%p", c ? x : y);
                    $display("%0d %0d", (c ? x : y) == y, (c ? x : y) == x);
                end
            endmodule
        )") == "3\n'{a:3, b:4}\n1 0\n");
    }
    SUBCASE("a nested conditional chain") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; } st;
                initial begin
                    static st x = '{a:1};
                    static st y = '{a:2};
                    static st z = '{a:3};
                    bit c1, c2;
                    c1 = 0; c2 = 1;
                    $display("%p %0d", c1 ? x : (c2 ? y : z), (c1 ? x : (c2 ? y : z)).a);
                end
            endmodule
        )") == "'{a:2} 2\n");
    }
    SUBCASE("a 2-state condition works even over container members") {
        // A consequence of proving ambiguity impossible for a 2-state condition:
        // no 11.4.5 compare is emitted, so a member shape the compare cannot
        // handle (an associative array) is still assignable this way.
        CHECK(run_capture(R"(
            module m;
                typedef struct { int m[string]; int a; } st;
                initial begin
                    st x, y, v;
                    bit c;
                    c = 1;
                    x.a = 1; x.m["k"] = 11;
                    y.a = 2; y.m["k"] = 22;
                    v = c ? x : y;
                    $display("%0d %0d", v.a, v.m["k"]);
                end
            endmodule
        )") == "1 11\n");
    }
    SUBCASE("an ambiguous condition over an associative member compares the maps") {
        // Oracle: LRM 11.4.11 + Table 7-1. The arms differ, so the whole struct is
        // its default: a == 0 and an empty map. Equal arms return the arm.
        CHECK(run_capture(R"(
            module m;
                typedef struct { int m[string]; int a; } st;
                initial begin
                    st x, y, v;
                    logic c;
                    c = 1'bx;
                    x.a = 1; x.m["k"] = 11;
                    y.a = 1; y.m["k"] = 22;
                    v = c ? x : y;
                    $display("%0d %0d", v.a, v.m.num());
                    y.m["k"] = 11;
                    v = c ? x : y;
                    $display("%0d %0d", v.a, v.m["k"]);
                end
            endmodule
        )") == "0 0\n1 11\n");
    }
    SUBCASE("a conditional over a whole queue is refused") {
        const LowerResult r = lower_text(R"(
            module m;
                initial begin
                    int p[$], q[$], v[$];
                    bit c;
                    c = 1;
                    v = c ? p : q;
                end
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("not supported") != std::string::npos);
    }
    SUBCASE("an ambiguous condition over an unpacked-union member is refused") {
        // Table 7-1 returns the union's FIRST member's value, and clotho's flat
        // unpacked-union blob cannot represent that: its domain is the union of
        // every member's, so the fill wrote all-x here and `v.u.w` read back `xx`
        // where the first member (`int`) is 2-state and the table requires '0.
        const LowerResult r = lower_text(R"(
            module m;
                typedef union { int i; logic [7:0] w; } u_t;
                typedef struct { u_t u; int a; } su;
                initial begin
                    su x, y, v;
                    logic c;
                    c = 1'bx;
                    v = c ? x : y;
                end
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("Table 7-1 default for an unpacked union is not supported") !=
              std::string::npos);
    }
    SUBCASE("a 2-state condition over an unpacked-union member still works") {
        // The refusal above is scoped to the Table 7-1 fill, so a condition that
        // cannot be ambiguous never reaches it.
        CHECK(run_capture(R"(
            module m;
                typedef union { int i; logic [7:0] w; } u_t;
                typedef struct { u_t u; int a; } su;
                initial begin
                    su x, y, v;
                    bit c;
                    c = 1;
                    x.u.i = 7; x.a = 1;
                    y.u.i = 9; y.a = 2;
                    v = c ? x : y;
                    $display("%0d %0d", v.u.i, v.a);
                end
            endmodule
        )") == "7 1\n");
    }
}

// The array half of LRM 11.4.11's ambiguous-condition rule, which is where the
// aggregate case splits: an array merges element by element and keeps the
// elements that match, while a struct (above) defaults as a whole.
TEST_CASE("conditional operator over a fixed unpacked array") {
    SUBCASE("a definite condition selects one arm, unevaluated other arm") {
        CHECK(run_capture(R"(
            module m;
                typedef int ai [0:2];
                int nt = 0, nf = 0;
                function automatic ai ft(); nt++; return '{1, 2, 3}; endfunction
                function automatic ai ff(); nf++; return '{4, 5, 6}; endfunction
                initial begin
                    ai v;
                    bit c;
                    c = 1;
                    v = c ? ft() : ff();
                    $display("%p nt=%0d nf=%0d", v, nt, nf);
                    c = 0;
                    v = c ? ft() : ff();
                    $display("%p nt=%0d nf=%0d", v, nt, nf);
                end
            endmodule
        )") == "'{1, 2, 3} nt=1 nf=0\n'{4, 5, 6} nt=1 nf=1\n");
    }
    SUBCASE("an ambiguous condition merges element by element") {
        // "For aggregate array data types, except associative arrays, where both
        // expressions contain the same number of elements their results shall be
        // combined element by element. If the elements match, the element shall be
        // returned. If they do not match, then the value specified in Table 7-1
        // for that element's type shall be returned." Positions 0 and 2 match and
        // survive; position 1 differs and takes int's '0.
        CHECK(run_capture(R"(
            module m;
                typedef int ai [0:2];
                initial begin
                    ai p, q, r;
                    logic c;
                    c = 1'bx;
                    p = '{1, 2, 3};
                    q = '{1, 9, 3};
                    r = c ? p : q;
                    $display("%p", r);
                end
            endmodule
        )") == "'{1, 0, 3}\n");
    }
    SUBCASE("a mismatching aggregate element defaults whole") {
        // The clause names "the value specified in Table 7-1 for that element's
        // type", so a struct element that differs in one member defaults ENTIRELY
        // rather than merging member-wise -- the merge is one level deep.
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } st;
                typedef st sa [0:1];
                initial begin
                    sa p, q, r;
                    logic c;
                    c = 1'bx;
                    p = '{'{a:1, b:2}, '{a:5, b:6}};
                    q = '{'{a:1, b:2}, '{a:5, b:9}};
                    r = c ? p : q;
                    $display("%p", r);
                end
            endmodule
        )") == "'{'{a:1, b:2}, '{a:0, b:0}}\n");
    }
    SUBCASE("an ambiguous condition with equal arms returns that value") {
        CHECK(run_capture(R"(
            module m;
                typedef int ai [0:2];
                initial begin
                    ai p, r;
                    logic c;
                    c = 1'bx;
                    p = '{1, 2, 3};
                    r = c ? p : p;
                    $display("%p", r);
                end
            endmodule
        )") == "'{1, 2, 3}\n");
    }
}

TEST_CASE("aggregate equality composes: associative array of structs with 4-state fields") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [3:0] f; } s_t;
            s_t a[int], b[int];
            initial begin
                a[1].f = 4'b0000; b[1].f = 4'bx;
                $display("%b", a === b);
                a[1].f = 4'bx;
                $display("%b", a === b);
                b[1].f = 4'bz;
                $display("%b %b", a === b, a !== b);
            end
        endmodule
    )") == "0\n1\n0 1\n");
    const LowerResult r = lower_text(R"(
        module m;
            typedef struct { logic [3:0] f; } s_t;
            s_t a[int], b[int];
            initial $display("%b", a == b);
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("4-state-capable value element") != std::string::npos);
}

// LRM 9.4.2: a copy is an event for `@(expression)` where the value of the expression changes. The
// members that own memory have their own notion of a change: characters for a string (6.16), and
// contents for a container.
TEST_CASE("a whole struct copy wakes the waiters of the members it changed, and no others") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int x; string s; int q[$]; logic [7:0] w[2]; } st_t;
            class C;
                st_t p; int n;
                task run(); forever begin @(p.x); n++; end endtask
            endclass
            st_t a, b, qs[$], es[int];
            C    c = new;
            int  nx, ns, nq, nw, ne;
            always @(a.x) nx++;
            always @(a.s) ns++;
            always @(a.q.size()) nq++;
            always @(a.w[1]) nw++;
            always @(es[1].x) ne++;
            function automatic void set(ref st_t r, input st_t v); r = v; endfunction
            task show(string what);
                #1 $display("%s %0d %0d %0d %0d", what, nx, ns, nq, nw);
                nx = 0; ns = 0; nq = 0; nw = 0;
            endtask
            initial begin
                fork c.run(); join_none
                b.w[1] = 0; a = b; #1 nx = 0; ns = 0; nq = 0; nw = 0;
                b.x = 1; a = b; show("x");
                a = b; show("same");
                b.s = "k"; a = b; show("s");
                b.q.push_back(4); a = b; show("q");
                b.w[1] = 9; a = b; show("w");
                b.x = 2; b.s = "z"; set(a, b); show("ref");
                a = qs[7]; show("default");
                c.p = b; #1 b.s = "y"; c.p = b; #1 b.x = 3; c.p = b; #1 $display("class %0d", c.n);
                es[1] = b; #1 es[1] = b; #1 $display("entry %0d", ne);
                $finish(0);
            end
        endmodule
    )") == "x 1 0 0 0\nsame 0 0 0 0\ns 0 1 0 0\nq 0 0 1 0\nw 0 0 0 1\nref 1 1 0 0\ndefault 1 1 1 1\n"
           "class 2\nentry 1\n");
}

// LRM 11.4.11, 12.6: the pattern after `tagged member_identifier` is optional, so `?`
// terminates the conditional predicate instead of starting a pattern.
TEST_CASE("matches tagged with omitted pattern before ?: (LRM 12.6)") {
    CHECK(run_capture(R"(
        typedef union tagged { void I; int V; } U;
        module m;
            U u, v;
            int r;
            initial begin
                u = tagged V 5;
                v = tagged I;
                r = u matches tagged I ? 1 : 2;
                $display("v_miss=%0d", r);
                r = v matches tagged I ? 1 : 2;
                $display("i_hit=%0d", r);
                r = u matches tagged V 5 &&& v matches tagged I ? 10 : 20;
                $display("chain=%0d", r);
                r = v matches tagged I ? (u matches tagged I ? 3 : 4) : 5;
                $display("nested=%0d", r);
                r = u matches tagged V .x ? x : 0;
                $display("bind=%0d", r);
                r = u matches tagged V (5) ? 7 : 8;
                $display("paren=%0d", r);
                u = tagged V -1;
                r = u matches tagged V -1 ? 9 : 10;
                $display("neg=%0d", r);
                if (v matches tagged I)
                    $display("if_ok");
                case (v) matches
                    tagged I: $display("case_ok");
                    default:  $display("case_bad");
                endcase
            end
        endmodule
    )") == "v_miss=2\ni_hit=1\nchain=10\nnested=4\nbind=5\nparen=7\nneg=9\nif_ok\ncase_ok\n");
}

// LRM 12.6, 13.4.3: tagged patterns over packed tagged unions work in constant
// functions and match the run-time result for tag checks, payloads, and nested patterns.
TEST_CASE("packed tagged union pattern in a constant function matches run time (LRM 12.6)") {
    constexpr std::string_view src = R"(
        module m;
            typedef union tagged packed { void N; bit [7:0] B; bit signed [7:0] S; } u_t;
            typedef union tagged packed { logic [7:0] L; bit [7:0] B; } u4_t;
            typedef union tagged packed { bit [7:0] Only; } u1_t;
            typedef struct packed { bit [3:0] hi; bit [3:0] lo; } st_t;
            typedef union tagged packed { void N; st_t P; } ust_t;
            typedef union tagged { void N; int X; } uu_t;

            function automatic int f_void(); u_t v = tagged N; if (v matches tagged N) return 1; return 0; endfunction
            function automatic int f_hit(); u_t v = tagged B 8'd20; if (v matches tagged B .y) return y + 1; return 0; endfunction
            function automatic int f_miss(); u_t v = tagged N; if (v matches tagged B .y) return y; return 99; endfunction
            function automatic int f_signed(); u_t v = tagged S -8'sd5; if (v matches tagged S .y) return y; return 0; endfunction
            function automatic int f_case(); u_t v = tagged B 8'd42; case (v) matches tagged N: return 1; tagged B .y: return y; default: return -1; endcase endfunction
            function automatic int f_nested_const(); u_t v = tagged B 8'h10; if (v matches tagged B 8'h1x) return 1; return 0; endfunction
            function automatic int f_nested_struct(); ust_t v = tagged P '{4'h3, 4'h7}; if (v matches tagged P '{hi: .h, lo: .l}) return h * 16 + l; return 0; endfunction
            function automatic int f_single(); u1_t v = u1_t'(8'd77); if (v matches tagged Only .y) return y; return 0; endfunction
            function automatic int f_4state(); u4_t v = tagged L 8'b1010_xxxx; if (v matches tagged L 8'b1010_xxxx) return 1; return 0; endfunction
            function automatic int f_tag_x(); u4_t v = 9'bx_1010_0101; case (v) matches tagged L .y: return 1; tagged B .y: return 2; default: return 3; endcase endfunction
            function automatic int f_tag_x_casex(); u4_t v = 9'bx_1010_0101; casex (v) matches tagged L .y: return 1; tagged B .y: return 2; default: return 3; endcase endfunction
            function automatic int f_tag_z_casez(); u4_t v = 9'bz_1010_0101; casez (v) matches tagged L .y: return 1; tagged B .y: return 2; default: return 3; endcase endfunction
            function automatic int f_unpacked(); uu_t v = tagged X 123; if (v matches tagged X .y) return y; return 0; endfunction

            localparam int C1 = f_void(), C2 = f_hit(), C3 = f_miss(), C4 = f_signed(), C5 = f_case();
            localparam int C6 = f_nested_const(), C7 = f_nested_struct(), C8 = f_single(), C9 = f_4state();
            localparam int C10 = f_tag_x(), C11 = f_tag_x_casex(), C12 = f_tag_z_casez(), C13 = f_unpacked();
            initial begin
                $display("c=%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
                         C1, C2, C3, C4, C5, C6, C7, C8, C9, C10, C11, C12, C13);
                $display("r=%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
                         f_void(), f_hit(), f_miss(), f_signed(), f_case(),
                         f_nested_const(), f_nested_struct(), f_single(), f_4state(),
                         f_tag_x(), f_tag_x_casex(), f_tag_z_casez(), f_unpacked());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "c=1 21 99 -5 42 0 55 77 1 3 1 1 123\n"
                              "r=1 21 99 -5 42 0 55 77 1 3 1 1 123\n");
}

// LRM 7.2.2: constant evaluation initializes variables of an unpacked struct type with
// each member's default value, including nested structs, unpacked arrays, and implicit
// return variables. Explicit initializers override defaults, and out-of-range array
// reads keep Table 7-1 defaults (LRM 7.4.5).
TEST_CASE("constant function applies unpacked struct member defaults (LRM 7.2.2)") {
    CHECK(run_capture(R"(
        module t;
            localparam int BASE = 10;
            typedef struct {
                int a = 1;
                int b;
                int c = BASE + 2;
            } inner_t;
            typedef struct {
                inner_t x;
                int y = 5;
            } outer_t;

            function automatic int f_local();
                inner_t v;
                return v.a * 100 + v.b * 10 + v.c;
            endfunction

            function automatic int f_nested();
                outer_t o;
                return o.x.a * 100 + o.x.c + o.y;
            endfunction

            function automatic int f_array();
                inner_t arr[2];
                return arr[0].a + arr[1].c;
            endfunction

            function automatic int f_explicit();
                inner_t v = '{a: 3, b: 4, c: 7};
                return v.a * 100 + v.b * 10 + v.c;
            endfunction

            function automatic inner_t f_ret();
                f_ret.b = 9;
            endfunction

            function automatic int f_oob();
                inner_t arr[2];
                return arr[5].a;
            endfunction

            localparam int P_LOCAL    = f_local();
            localparam int P_NESTED   = f_nested();
            localparam int P_ARRAY    = f_array();
            localparam int P_EXPLICIT = f_explicit();
            localparam inner_t P_RET  = f_ret();
            localparam int P_OOB      = f_oob();

            initial begin
                $display("%0d %0d", P_LOCAL, f_local());
                $display("%0d %0d", P_NESTED, f_nested());
                $display("%0d %0d", P_ARRAY, f_array());
                $display("%0d %0d", P_EXPLICIT, f_explicit());
                // Runtime implicit return variable defaults are tracked separately (#272).
                $display("%0d", P_RET.a * 100 + P_RET.b * 10 + P_RET.c);
                $display("%0d %0d", P_OOB, f_oob());
            end
        endmodule
    )") == "112 112\n117 117\n13 13\n347 347\n202\n0 0\n");
}
