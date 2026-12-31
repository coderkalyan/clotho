#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"

using namespace clotho;
using test::run_capture;

namespace {

std::string prog(std::string_view decls, std::string_view body) {
    return "module m;\n" + std::string(decls) + "\n initial begin\n" + std::string(body) +
           "\n $finish;\n end\nendmodule\n";
}

} // namespace

// -- $bits ------------------------------------------------------------------

// $bits of an operand whose size is only known at run time (LRM 20.6.2, 6.24.3): the
// bits of its stream as it is now, and 0 for a dynamically sized operand that is
// empty. A queue, dynamic array or
// associative array is its element count times the element size, a sum over its
// elements when those have none of their own (a string, a queue); a struct is the
// sum over its members. iverilog 13 answers 1 for every such
// operand, so the expectations are worked out from the clauses: 32 bits per int,
// 8 per byte, 8 per character.
TEST_CASE("$bits of a dynamically sized operand") {
    const std::string out = run_capture(prog(
      "int q[$]; byte d[]; int aa[string]; string sq[$]; string sa[3]; int qq[$][2]; int qd[$][$]; int t[$];"
      "string sm[int]; logic [11:0] hx;"
      "typedef struct { int a; string s; int q[$]; } st_t; st_t st;"
      "",
      "$display(\"%0d %0d %0d %0d\", $bits(q), $bits(d), $bits(aa), $bits(sq));"
      "q.push_back(1); q.push_back(2); d = new[3]; aa[\"x\"] = 1; aa[\"y\"] = 2; aa[\"z\"] = 3;"
      "sq.push_back(\"ab\"); sq.push_back(\"cde\");"
      "$display(\"%0d %0d %0d %0d\", $bits(q), $bits(d), $bits(aa), $bits(sq));"
      "sa[0] = \"a\"; sa[1] = \"bc\"; sa[2] = \"def\";"
      "$display(\"%0d\", $bits(sa));"
      "qq.push_back('{1, 2}); qq.push_back('{3, 4});"
      "t = '{1, 2}; qd.push_back(t); t = '{3}; qd.push_back(t);"
      "$display(\"%0d %0d\", $bits(qq), $bits(qd));"
      "sm[1] = \"abc\"; sm[2] = \"de\";"
      "$display(\"%0d\", $bits(sm));"
      "st.s = \"hi\"; st.q = '{1, 2, 3};"
      "$display(\"%0d\", $bits(st));"
      "$display(\"%0d\", $bits(m.hx));"));
    CHECK(out == "0 0 0 0\n64 24 96 40\n48\n128 96\n40\n144\n12\n");
}

// LRM 20.6.2: "It shall be an error to enclose a function that returns a dynamically sized
// data type".
TEST_CASE("$bits of a call that returns a dynamically sized type is rejected") {
    for (const char* operand : { "f()", "(f())", "g()" }) {
        CAPTURE(operand);
        const LowerResult r = lower_text(prog("typedef int q_t[$]; q_t q;"
                                              "function automatic q_t f(); return q; endfunction "
                                              "function automatic string g(); return \"ab\"; endfunction",
                                              "$display(\"%0d\", $bits(" + std::string(operand) + "));"));
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("$bits") != std::string::npos, r.diagnostic_text());
    }
}

// LRM 6.16.9: the conversion takes leading digits and underscores, no sign, and what does not
// fit an `integer` is truncated; `atoreal` reads no `inf`, `nan` or hexadecimal real (LRM_NOTES
// 89). A constant expression has the value the run has.
TEST_CASE("the string conversions have one value in constants and at run time") {
    const std::string out   = run_capture(prog(
      "localparam string N = \"-5\", B = \"4294967301\", I = \"inf\";"
      "localparam integer K = N.atoi(), L = B.atoi();"
      "localparam integer H = B.atohex(), O = B.atooct(), Z = B.atobin();"
      "localparam real R = I.atoreal();"
      "string n = N, b = B, i = I;",
      "$display(\"%0d %0d %0d %0d %0d %g\", K, L, H, O, Z, R);"
      "$display(\"%0d %0d %0d %0d %0d %g\", n.atoi(), b.atoi(), b.atohex(), b.atooct(), b.atobin(), i.atoreal());"));
    const std::string first = out.substr(0, out.find('\n') + 1);
    CHECK(out == first + first);
    CHECK(first.starts_with("0 5 "));
}

// `$bits` of an operand that is, or holds, a class handle counts what a bit-stream cast of it takes
// (LRM_NOTES 59): the members that the class of the handle has, or nothing for a null handle.
TEST_CASE("$bits of a class handle is refused where it would run a call or an assignment (LRM 20.6.2)") {
    const auto bits = [](std::string_view operand) {
        return lower_text(R"(
            module t;
                class C; byte q [$]; endclass
                C one, arr [4], q [$];
                int i, n;
                function int f(); return i++; endfunction
                initial n = $bits()" +
                          std::string(operand) + R"();
            endmodule
        )");
    };
    for (const std::string_view operand : { "arr[i++]", "arr[f()]", "arr[(i = 2)]", "q[$urandom]" }) {
        CAPTURE(operand);
        CHECK(
          clotho::test::check_error(bits(operand), clotho::ErrorReason::Unsupported, "$bits of a class handle").code ==
          "E0301");
    }
    for (const std::string_view operand : { "one", "arr", "arr[i + 1]", "q[q.size() - 1]" }) {
        CAPTURE(operand);
        CHECK(bits(operand).ok);
    }
}

TEST_CASE("$bits of an operand that holds a class handle counts the members of the objects") {
    const std::string decls = "class B; int a; endclass\n class D extends B; int b; string t; endclass\n"
                              "typedef struct { int x; B h; } s_t;\n"
                              "B h, arr[2], q[$], aa[string]; D d; s_t s, sa[2];\n";
    const std::string setup = "d = new; h = d; d.t = \"ab\"; s.h = d; q = '{h, null, h}; aa[\"k\"] = d; ";
    const std::pair<std::string, std::string> cases[] = {
        { "h", "32" }, { "d", "80" },  { "s", "64" },   { "sa", "64" },    { "arr", "0" },
        { "q", "64" }, { "aa", "32" }, { "s.h", "32" }, { "arr[1]", "0" },
    };
    for (const auto& [operand, bits] : cases) {
        CAPTURE(operand);
        CHECK(run_capture(prog(decls, setup + "$display(\"%0d\", $bits(" + operand + "));")) == bits + "\n");
    }
}

// A class data type has a size too, which is slang's -- the bits of the
// class's properties, the base class's first -- and an integral property read through a
// handle. LRM 20.6.2 defines `$bits(data_type)` and 6.24.3 lists classes among the bit-stream
// types, but `$bits` of a class name is illegal (docs/lrm/27.md). Until #814 is fixed, Clotho
// keeps slang's value: 32 for B and 96 for D, in a statement and as an elaboration-time
// constant. iverilog 13 rejects the class data type ("Invalid data type for
// $bits()"), so there is no oracle.
TEST_CASE("$bits of a class data type is the bits of its properties, base class first") {
    SUBCASE("in a statement, and of an integral property") {
        const std::string out = run_capture(prog("class B; int a; endclass class D extends B; int b, c; endclass B h;",
                                                 "h = new; $display(\"%0d %0d %0d\", $bits(B), $bits(D), $bits(h.a));"));
        CHECK(out == "32 96 32\n");
    }
    SUBCASE("as an elaboration-time constant") {
        const std::string out = run_capture(prog(
          "class B; int a; endclass class D extends B; int b, c; endclass\n"
          "localparam int NB = $bits(B), ND = $bits(D);\n"
          "logic [$bits(D)-1:0] v; typedef bit [$bits(B):1] bits_t;",
          "$display(\"%0d %0d %0d %0d\", NB, ND, $bits(v), $bits(bits_t));"));
        CHECK(out == "32 96 96 32\n");
    }
}

// -- $typename --------------------------------------------------------------

// The aggregate and container kinds, which Clotho used to refuse rather than name.
// A named type carries its declaring scope, exactly as LRM 20.6.1's own `A::bit[9:1]`
// example does; an enum spells its members with their sized values; a specialization
// carries its arguments (`P#(byte)`), which is the form UVM's `uvm_typename(T)` needs.
TEST_CASE("$typename names the aggregate and container kinds") {
    const std::string out = run_capture(prog(
      "typedef enum {A,B} e; e x;"
      " typedef struct packed {logic a;} sp; sp y;"
      " typedef union {int i; byte b;} un; un u;"
      " class C; int n; endclass class P #(type T = int); T v; endclass"
      " typedef int qt[$]; qt q; typedef int dt[]; dt d; typedef int at[string]; at aa;"
      " C k; P#(byte) pk; chandle ch; event ev;",
      "$write(\"%s|%s|%s|\", $typename(x), $typename(y), $typename(u));"
      "$write(\"%s|%s|\", $typename(k), $typename(pk));"
      "$display(\"%s|%s|%s|%s|%s\", $typename(q), $typename(d), $typename(aa),"
      " $typename(ch), $typename(ev));"));
    CHECK(out == "enum{A=32'sd0,B=32'sd1}m.e|struct packed{logic a;}m.sp|union{int i;byte b;}m.un|"
                 "m.C|m.P#(byte)|"
                 "int$[$]|int$[]|int$[string]|chandle|event\n");
}

// 20.6.1 gives an anonymous type an implementation-generated name, and the clause is
// only usable because those names are UNIQUE: $typename strings are specified to match
// for equivalent types, so two identically-shaped anonymous structs -- distinct types --
// must not collide. That uniqueness is the reason for pinning the printer to
// `SystemName` over the friendlier structural spelling.
TEST_CASE("$typename gives distinct anonymous types distinct names") {
    const std::string out =
      run_capture(prog("struct {int a;} p; struct {int a;} q;",
                       "$display(\"%s|%s\", $typename(p), $typename(q));"));
    CHECK(out == "struct{int a;}m.s$1|struct{int a;}m.s$2\n");
}

// LRM 6.11.2 and 6.12: reg denotes logic and realtime denotes real, so $typename spells
// them so, through a typedef, in an array, and in an elaboration-time constant, which
// must match the run-time string.
TEST_CASE("$typename spells reg and realtime as logic and real") {
    const std::string out =
      run_capture(prog("typedef reg rr; rr x; reg r; logic l; realtime t; realtime a[2]; reg [3:0] v;"
                       " localparam string K = $typename(r);",
                       "$display(\"%s|%s|%s|%s|%s|%s|%0d\", $typename(r), $typename(x), $typename(t),"
                       " $typename(a), $typename(v), K, $typename(r) == $typename(l));"));
    CHECK(out == "logic|logic|real|real$[0:1]|logic[3:0]|logic|1\n");
}

// LRM 20.6.1 f: a class name carries the package or class that defines it, or the module
// it is declared in. A class of $unit has no prefix.
TEST_CASE("$typename prefixes a class with the scope that defines it") {
    const std::string out = run_capture("package p; class C; endclass class G #(type T = int); endclass"
                                        " class O; class I; endclass endclass endpackage\n"
                                        "class U; endclass\n" +
                                        prog("class M; endclass p::C c; p::G #(byte) g; p::O::I i; U u; M mm;",
                                             "$display(\"%s|%s|%s|%s|%s\", $typename(c), $typename(g), $typename(i),"
                                             " $typename(u), $typename(mm));"));
    CHECK(out == "p::C|p::G#(byte)|p::O::I|U|m.M\n");
}

// LRM 20.6.1 a: a typedef of a typedef resolves to the type it names, so an anonymous
// struct or enum takes the name of its innermost typedef.
TEST_CASE("$typename names an anonymous struct or enum by its innermost typedef") {
    const std::string out =
      run_capture(prog("typedef struct {int x;} pair_t; typedef pair_t pair_again; pair_again h; pair_t a;"
                       " typedef enum {A, B} e_t; typedef e_t e_again; e_again q;",
                       "$display(\"%s|%s|%0d\", $typename(h), $typename(q), $typename(h) == $typename(a));"));
    CHECK(out == "struct{int x;}m.pair_t|enum{A=32'sd0,B=32'sd1}m.e_t|1\n");
}

// LRM 6.22.1: the declarators of one anonymous struct, union or enum declaration match one
// another and no other type, so they share one $typename. Another declaration does not.
TEST_CASE("$typename gives the declarators of one anonymous type one name") {
    const std::string out = run_capture(prog("struct {int a;} x, y; struct {int a;} z; union {int a;} ux, uy;"
                                             " union packed {int a;} px, py; enum {A, B} ex, ey;",
                                             "$display(\"%0d|%0d|%0d|%0d|%0d|%0d\", $typename(x) == $typename(y),"
                                             " $typename(x) == $typename(z), $typename(ux) == $typename(uy),"
                                             " $typename(px) == $typename(py), $typename(x) == $typename(px),"
                                             " $typename(ex) == $typename(ey));"));
    CHECK(out == "1|0|1|1|0|1\n");
}

// LRM 20.6.1 f, 6.22: each instance creates its own types, so a type of a module is prefixed
// with the path of the instance that holds it.
TEST_CASE("$typename prefixes a module's type with the instance path") {
    const std::string out =
      run_capture("module sub; typedef struct {int a;} t; t v; string s; initial s = $typename(v); endmodule\n"
                  "module top; sub u0(); sub u1(); sub ua [2] ();\n"
                  "initial begin #1; $display(\"%s|%s|%s\", u0.s, u1.s, ua[1].s); end endmodule\n");
    CHECK(out == "struct{int a;}top.u0.t|struct{int a;}top.u1.t|struct{int a;}top.ua[1].t\n");
}

// LRM 20.6.1: enum labels declared inside a struct or union are members of its scope,
// not fields of the type.
TEST_CASE("$typename skips non-field members of a struct or union") {
    const std::string out = run_capture(prog("struct {enum {A, B} e;} s; struct packed {enum {C, D} e;} ps;"
                                             " union {enum {E, F} e;} u; union packed {enum {G, H} e;} pu;"
                                             " struct {struct {enum {I, J} e;} inner;} ns; struct {int a;} plain;",
                                             "$display(\"%s\", $typename(s));"
                                             "$display(\"%s\", $typename(ps));"
                                             "$display(\"%s\", $typename(u));"
                                             "$display(\"%s\", $typename(pu));"
                                             "$display(\"%s\", $typename(ns));"
                                             "$display(\"%s\", $typename(plain));"));
    CHECK(out.find("struct{enum{A=32'sd0,B=32'sd1}") != std::string::npos);
    CHECK(out.find("struct packed{enum{C=32'sd0,D=32'sd1}") != std::string::npos);
    CHECK(out.find("union{enum{E=32'sd0,F=32'sd1}") != std::string::npos);
    CHECK(out.find("union packed{enum{G=32'sd0,H=32'sd1}") != std::string::npos);
    CHECK(out.find("struct{struct{enum{I=32'sd0,J=32'sd1}") != std::string::npos);
    CHECK(out.find("struct{int a;}m.s$") != std::string::npos);
}

// LRM 20.6.1: a type inside a parameterized class prints the class's parameters with
// typenameStyle (reg as logic, realtime as real, package-qualified class names).
TEST_CASE("$typename prints parameterized class scope arguments in typename style") {
    const std::string out = run_capture(R"(
        package p;
          class D; endclass
          class C #(type T = int);
            typedef struct { T x; } s_t;
          endclass
          class Outer #(type T = int);
            class Inner #(type U = int);
              typedef struct { T a; U b; } t_t;
            endclass
          endclass
          class Nested #(type T = int);
            struct { struct { T a; } inner; } x;
          endclass
        endpackage
        module top;
          p::C#(reg)::s_t b;
          p::C#(p::D)::s_t d;
          p::Outer#(reg)::Inner#(realtime)::t_t o;
          p::Nested#(reg) n;
          initial begin
            $display("%s", $typename(p::C#(reg)));
            $display("%s", $typename(b));
            $display("%s", $typename(p::C#(p::D)));
            $display("%s", $typename(d));
            $display("%s", $typename(o));
            $display("%s", $typename(n.x));
          end
        endmodule
    )");
    CHECK(out.find("p::C#(logic)\n"
                   "struct{logic x;}p::C#(logic)::s_t\n"
                   "p::C#(p::D)\n"
                   "struct{p::D x;}p::C#(p::D)::s_t\n"
                   "struct{logic a;real b;}p::Outer#(logic)::Inner#(real)::t_t\n") == 0);
    CHECK(out.find("p::Nested#(logic).s$") != std::string::npos);
    CHECK(out.find("p::Nested#(reg)") == std::string::npos);
}

// -- $random(seed) / $dist_* / $urandom (LRM 20.15, 18.13) ------------------
//
// The $dist_* routines and seeded $random are the IEEE reference algorithm
// (mandated verbatim), so the expected values below are byte-identical to
// iverilog (cross-checked). $urandom is a per-process xoshiro256++ whose stream
// is intentionally NOT iverilog-identical, since the LRM leaves it unspecified
// (docs/lrm/25.md); it is pinned to its own deterministic output and its
// LRM-required properties (range bounds, per-process independence, reseed).

TEST_CASE("$urandom_range stays within [min,max] and swaps min>max") {
    const std::string out = run_capture(prog(
      "int a,i,ok; ",
      "ok=1; for(i=0;i<20000;i=i+1) begin a=$urandom_range(50,10);"
      "  if (a<10||a>50) ok=0; end $display(\"lo %0d\", ok);"
      "ok=1; for(i=0;i<20000;i=i+1) begin a=$urandom_range(10,50);"  // swapped args
      "  if (a<10||a>50) ok=0; end $display(\"sw %0d\", ok);"
      "$display(\"one %0d\", $urandom_range(7,7));"));
    CHECK(out == "lo 1\nsw 1\none 7\n");
}

TEST_CASE("$urandom is a deterministic per-process stream (pinned)") {
    // A single process's first draws — deterministic across runs (seeded from
    // the process index). Pins the xoshiro256++ stream so a lowering change that
    // perturbs it is caught.
    const std::string out = run_capture(prog(
      "int i;",
      "for(i=0;i<4;i=i+1) $display(\"%0d\", $urandom);"));
    CHECK(out == "1394040161\n1641705277\n1544544145\n49201036\n");
}

TEST_CASE("$urandom(seed) reseeds reproducibly") {
    const std::string out = run_capture(prog(
      "int a,b;",
      "a=$urandom(42); b=$urandom(42); $display(\"eq %0d\", a==b);"));
    CHECK(out == "eq 1\n");
}

TEST_CASE("two processes each get an independent $urandom stream") {
    // Distinct per-process frame RNGs: the two processes' first draws differ.
    // Written to module vars at t0, compared by a later process (robust to the
    // t0 process order and to the exact draw values).
    const std::string out = run_capture(
      "module m;\n"
      " int va, vb;\n"
      " initial va = $urandom;\n"
      " initial vb = $urandom;\n"
      " initial #1 begin $display(\"indep %0d\", va != vb); $finish; end\n"
      "endmodule\n");
    CHECK(out == "indep 1\n");
}

// The RNG is per THREAD, not per body (LRM 18.14.1): a function or task runs in
// its caller's process, so the backend threads the caller's state through the
// call ABI and a draw inside one continues the calling process's stream. Pinned
// against a reseed rather than against literal draws, so these test the sharing
// and not the (deliberately unspecified) stream.
TEST_CASE("$urandom inside a function draws and advances the caller's stream") {
    const std::string out = run_capture(
      "module m;\n"
      " function automatic int r(); return $urandom; endfunction\n"
      " int x, y, a, b;\n"
      " initial begin\n"
      "  x = $urandom(7); y = $urandom;\n"   // the pair the stream gives after seed 7
      "  a = $urandom(7); b = r();\n"        // the same pair, second draw via a call
      "  $display(\"share %0d\", x == a && y == b);\n"
      "  $finish;\n"
      " end\n"
      "endmodule\n");
    CHECK(out == "share 1\n");
}

TEST_CASE("$urandom inside a task draws and advances the caller's stream") {
    const std::string out = run_capture(
      "module m;\n"
      " task automatic t(output int o); o = $urandom; endtask\n"
      " int x, y, a, b;\n"
      " initial begin\n"
      "  x = $urandom(7); y = $urandom;\n"
      "  a = $urandom(7); t(b);\n"
      "  $display(\"share %0d\", x == a && y == b);\n"
      "  $finish;\n"
      " end\n"
      "endmodule\n");
    CHECK(out == "share 1\n");
}

TEST_CASE("two processes calling one $urandom function keep independent streams") {
    // The state is the caller's, so one shared function body still yields two
    // streams -- the property 18.14.1 requires and a body-local state would break.
    const std::string out = run_capture(
      "module m;\n"
      " function automatic int r(); return $urandom; endfunction\n"
      " int va, vb;\n"
      " initial va = r();\n"
      " initial vb = r();\n"
      " initial #1 begin $display(\"indep %0d\", va != vb); $finish; end\n"
      "endmodule\n");
    CHECK(out == "indep 1\n");
}

TEST_CASE("a process reaching $urandom only through a call keeps its state across activations") {
    // Such a process cannot be coroutine-elided: a thunk has no frame to hold the
    // xoshiro state in, so its stream would restart on every activation and both
    // draws below would be equal (compute_fusion_groups excludes it for that).
    const std::string out = run_capture(
      "module m;\n"
      " function automatic int r(); return $urandom; endfunction\n"
      " reg clk; int a, b, n;\n"
      " always @(posedge clk) begin n = n + 1; if (n == 1) a = r(); else b = r(); end\n"
      " initial begin\n"
      "  clk = 0; n = 0;\n"
      "  #1 clk = 1; #1 clk = 0; #1 clk = 1;\n"
      "  #1 $display(\"adv %0d\", a != b); $finish;\n"
      " end\n"
      "endmodule\n");
    CHECK(out == "adv 1\n");
}

TEST_CASE("each fork child gets its own stream, seeded from the parent's") {
    // LRM 18.14.1 gives a spawned process its own generator, seeded from its
    // parent's -- so the two children differ from each other and from the parent's
    // next draw. A child sharing the parent's state pointer would also be a
    // dangling one under join_none, which is why it owns a state at all.
    const std::string out = run_capture(
      "module m;\n"
      " int a, b, c;\n"
      " initial begin\n"
      "  fork\n"
      "   a = $urandom;\n"
      "   b = $urandom;\n"
      "  join\n"
      "  c = $urandom;\n"
      "  $display(\"kids %0d\", a != b && a != c && b != c);\n"
      "  $finish;\n"
      " end\n"
      "endmodule\n");
    CHECK(out == "kids 1\n");
}

// LRM 13.4.1: a function call may be a statement, and a void cast discards its value.
TEST_CASE("a system function whose result is discarded lowers and runs") {
    const std::string out = run_capture(prog("", "  void'($clog2(10));\n  $urandom;\n  $display(\"ok\");"));
    CHECK(out == "ok\n");
}

// LRM 20.9: a bit query counts the stream of its operand, which is the bit-stream type's bits
// (LRM 6.24.3): the bits of every element of a container, of every field of a struct, and of
// every character of a string, with an empty queue contributing nothing.
TEST_CASE("bit queries count the stream of an aggregate or a string operand") {
    const std::string out = run_capture(R"(
module top;
  bit [7:0] q[$] = '{3, 5};
  bit [7:0] d[] = '{3, 5, 6};
  bit [7:0] fa[3] = '{1, 2, 4};
  bit [7:0] eq[$];
  logic [7:0] lq[$] = '{8'h01, 8'hx0};
  bit [7:0] one[$] = '{8'h00, 8'h10};
  bit [7:0] two[$] = '{8'h03};
  string s = "ab";
  typedef struct { bit [3:0] a; bit [3:0] b; } us_t;
  us_t us = '{4'h1, 4'h3};
  bit [127:0] wq[$] = '{128'hffffffffffffffffffffffffffffffff, 128'h1};
  bit [3:0] m[2][2] = '{'{4'hf, 4'h0}, '{4'h1, 4'h3}};
  initial begin
    $display("%0d %0d %0d %0d", $countones(q), $countones(d), $countones(fa), $countones(eq));
    $display("%0d %0d %0d", $countbits(q, '1), $countbits(q, '0), $countbits(q, '1, '0));
    $display("%0d %0d %0d", $onehot(eq), $onehot0(eq), $onehot(one));
    $display("%0d %0d %0d", $onehot(two), $onehot0(one), $onehot(lq));
    $display("%0d %0d %0d", $isunknown(lq), $countbits(lq, 'x), $isunknown(q));
    $display("%0d %0d", $countones(s), $countbits(s, '0));
    $display("%0d %0d %0d", $countones(us), $countones(wq), $countones(m));
  end
endmodule
)");
    CHECK(out == "4 6 3 0\n4 12 16\n0 1 1\n0 1 1\n1 4 0\n6 10\n3 129 7\n");
}

// LRM 20.9, 6.24.3: the operand can be any bit-stream type at any depth, and a cast, a call or a
// slice that gives one. A block that reads it wakes when an element changes (LRM 9.2.2.2.1).
TEST_CASE("bit queries count nested and computed operands and wake on their elements") {
    const std::string out = run_capture(R"(
module top;
  typedef bit [7:0] Q [$];
  typedef logic [7:0] L [$];
  typedef struct { logic [3:0] a; string s; byte q [$]; int aa [string]; } S;
  S st;
  string names [$];
  byte jagged [][$];
  logic [15:0] v = 16'b10xz_0000_1111_0001;
  int n;
  bit one;
  always_comb n = $countones(jagged) + $countones(st);
  assign one = $onehot(jagged);
  function automatic Q two(); return {8'd7, 8'd1}; endfunction
  initial begin
    #1 $display("%0d %b %b", n, one, $isunknown(st));
    jagged = new[2];
    jagged[1] = '{8'h10};
    st = '{a: 4'b01xz, s: "a", q: '{1}, aa: '{"k": -1}};
    #1 $display("%0d %b %b", n, one, $isunknown(st));
    jagged[1].push_back(3);
    st.aa["j"] = 1;
    #1 $display("%0d %b", n, one);
    names = '{"a", "", "ab"};
    $display("%0d %0d", $countones(names), $countbits(st, 'x, 'z));
    $display("%0d %0d %0d %0d", $countones(two()), $countones(jagged[1][0:0]), $countones(Q'(v)),
             $countbits(L'(v), 'x, 'z));
  end
endmodule
)");
    // "a" and "b" are 8'h61 and 8'h62, with 3 ones each.
    CHECK(out == "0 0 1\n"
                 "38 1 1\n"
                 "41 0\n"
                 "9 2\n"
                 "4 1 6 2\n");
}

// LRM 20.6.3: $isunbounded accepts a hierarchical_parameter_identifier.
TEST_CASE("$isunbounded accepts hierarchical parameter references") {
    constexpr std::string_view src = R"(
        module leaf #(parameter int P = 5, parameter Q = 1);
        endmodule
        module top;
            leaf u0();
            leaf #(.P($), .Q($)) u1();
            leaf arr[2]();
            localparam bit LP0 = $isunbounded(u0.P);
            localparam bit LP1 = $isunbounded(u1.P);
            initial $display("%b %b %b %b %b %b %b",
                $isunbounded(u0.P), $isunbounded(u1.P),
                $isunbounded(u0.Q), $isunbounded(u1.Q),
                $isunbounded(arr[0].P), LP0, LP1);
        endmodule
    )";
    CHECK(run_capture(src) == "0 1 0 1 0 0 1\n");

    const LowerResult bad = lower_text(R"(
        module leaf; int v; endmodule
        module top;
            leaf u0();
            initial $display("%b", $isunbounded(u0.v));
        endmodule
    )");
    CHECK(!bad.ok);
    CHECK(bad.diagnostic_text().find("parameter") != std::string::npos);
}

// LRM 11.2.1, 20.4.1: $timeunit and $timeprecision are constant system functions.
TEST_CASE("$timeunit and $timeprecision evaluate in constant expressions") {
    constexpr std::string_view src = R"(
        `timescale 100us / 10ps
        module sub;
            localparam int SU = $timeunit;
            localparam int SP = $timeprecision;
        endmodule
        `timescale 1ns / 1ps
        module top;
            sub u();
            localparam int U = $timeunit;
            localparam int P = $timeprecision;
            localparam int UU = $timeunit(u);
            localparam int UP = $timeprecision(u);
            initial $display("%0d %0d %0d %0d", U, P, UU, UP);
        endmodule
    )";
    CHECK(run_capture(src) == "-9 -12 -4 -11\n");

    const LowerResult bad_arg = lower_text(R"(
        module top;
            int x;
            localparam int U = $timeunit(x);
        endmodule
    )");
    CHECK(!bad_arg.ok);
    CHECK(bad_arg.diagnostic_text().find("module") != std::string::npos);

    const LowerResult bad_time = lower_text(R"(
        module top;
            localparam int T = $time;
        endmodule
    )");
    CHECK(!bad_time.ok);
    CHECK(bad_time.diagnostic_text().find("not allowed in a constant context") != std::string::npos);
}
