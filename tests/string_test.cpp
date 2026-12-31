#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Refusal.h"
#include "Subprocess.h"

using namespace clotho;
using test::check_rejected;
using test::run_capture;

// -- Dynamic string objects (LRM 6.16) --
//
// Expectations cross-checked vs iverilog where it supports the construct;
// iverilog lacks compare/icompare/toupper/tolower/putc and misreports
// arr[i].len() (returns a wrong length) and prints a spurious space for an
// unassigned string array element, so those cases follow the LRM directly.

TEST_CASE("$cast between an integral type and a string needs a string of the type's width") {
    // Oracle: LRM-derived. A string is a dynamic array of bytes, so it converts to an integral type
    // of 8 * length bits, and a size mismatch is not a valid assignment (LRM 6.24.3, 6.24.2). An
    // integral value converts to a string of any width (LRM 6.16). The failed casts leave the
    // destination as it was.
    CHECK(run_capture(R"(
        module m;
            string s;
            int i, ok;
            byte b;
            bit [15:0] h;
            longint l;
            initial begin
                i = 7; s = "ABCD"; ok = $cast(i, s); $display("ABCD: %0d %h", ok, i);
                i = 7; s = "AB"; ok = $cast(i, s); $display("AB: %0d %h", ok, i);
                i = 7; s = "ABCDE"; ok = $cast(i, s); $display("ABCDE: %0d %h", ok, i);
                i = 7; s = ""; ok = $cast(i, s); $display("empty: %0d %h", ok, i);
                b = 0; s = "A"; ok = $cast(b, s); $display("A: %0d %h", ok, b);
                h = 0; s = "A"; ok = $cast(h, s); $display("A to 16 bits: %0d %h", ok, h);
                h = 0; s = "AB"; ok = $cast(h, s); $display("AB to 16 bits: %0d %h", ok, h);
                l = 0; s = "ABCD"; ok = $cast(l, s); $display("ABCD to 64 bits: %0d %h", ok, l);
                ok = $cast(s, 32'h45464748); $display("to string: %0d %s", ok, s);
                ok = $cast(s, 24'h414243); $display("24-bit to string: %0d %s", ok, s);
            end
        endmodule
    )") == "ABCD: 1 41424344\n"
           "AB: 0 00000007\n"
           "ABCDE: 0 00000007\n"
           "empty: 0 00000007\n"
           "A: 1 41\n"
           "A to 16 bits: 0 0000\n"
           "AB to 16 bits: 1 4142\n"
           "ABCD to 64 bits: 0 0000000000000000\n"
           "to string: 1 EFGH\n"
           "24-bit to string: 1 ABC\n");
}

TEST_CASE("$cast of a string to an enum fails, even when its bits are a member (LRM 6.22.5, 6.24.2)") {
    // Oracle: LRM-derived. No casting rule converts a string to an enum, so the types are cast
    // incompatible (6.22.5) and the function-form $cast answers 0. The string's bits are the member
    // P, and the destination keeps Q.
    CHECK(run_capture(R"(
        module m;
            typedef enum bit [31:0] {P = 32'h41424344, Q = 32'h1} pe_t;
            pe_t pe;
            string s;
            int ok;
            initial begin
                pe = Q;
                s = "ABCD";
                ok = $cast(pe, s);
                $display("%0d %h", ok, pe);
            end
        endmodule
    )") == "0 00000001\n");
}

TEST_CASE("string concatenation and replication, including self-append") {
    constexpr std::string_view src = R"(
        module m;
            string s, t;
            initial begin
                s = "ab";
                s = {s, s, "c"};
                $display("[%s]", s);
                t = {3{"xy"}};
                $display("[%s]", t);
                t = {2{""}};
                $display("%0d", t.len());
                s = {"H", ""};
                $display("[%s]", s);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[ababc]\n[xyxyxy]\n0\n[H]\n");
}

// -- Runtime (non-constant) replication multiplier, string result only --
//
// LRM 11.4.12.2: "In the case of string replication, a non-constant multiplier is
// allowed"; 6.16 Table 6-9: the multiplier is "not required to be a constant expression"
// and a zero multiplier gives the empty string. A packed result still needs a constant
// (11.4.12.1). iverilog 13 refuses the construct, Verilator 5.050 accepts it; UVM ships
// it (uvm_printer.svh:1501).

// The exact uvm_printer shape: the `dash.len() < m` guard around `{m{"-"}}`.
TEST_CASE("string replication with a runtime multiplier (the UVM guard shape)") {
    constexpr std::string_view src = R"(
        module m;
            string dash, m_space;
            int mx;
            initial begin
                dash = "";
                mx = 5;
                if (dash.len() < mx) begin
                    dash    = {mx{"-"}};
                    m_space = {mx{" "}};
                end
                $display("[%s][%s]", dash, m_space);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[-----][     ]\n");
}

// Two evaluations with different counts prove the multiplier is read at run
// time, not folded once. Zero is the clause's own blessed case ("a size of
// zero"): a runtime zero yields the empty string. (A CONSTANT zero outside a
// concatenation is refused by slang at elaboration, per the clause; no runtime
// check can apply there.)
TEST_CASE("runtime replication multiplier is read at each evaluation, zero gives empty") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            int n;
            integer k;
            initial begin
                n = 2;
                s = {n{"ab"}};
                $display("[%s]", s);
                n = 4;
                s = {n{"ab"}};
                $display("[%s]", s);
                n = 0;
                s = {n{"ab"}};
                $display("%0d[%s]", s.len(), s);
                // A DEFINITE 4-state count passes the x/z probe and replicates
                // like a 2-state one.
                k = 2;
                s = {k{"cd"}};
                $display("[%s]", s);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[abab]\n[abababab]\n0[]\n[cdcd]\n");
}

// The replication repeats the whole braced concatenation: a multi-character
// operand, a multi-piece operand, and a string VARIABLE operand with a
// constant count (the pre-deviation string shape, must not regress).
TEST_CASE("runtime replication of multi-character and multi-piece operands") {
    constexpr std::string_view src = R"(
        module m;
            string s, t;
            int n;
            initial begin
                n = 3;
                s = {n{"ab"}};
                $display("[%s]", s);
                s = {n{"a","b"}};
                $display("[%s]", s);
                t = "xy";
                s = {2{t}};
                $display("[%s]", s);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[ababab]\n[ababab]\n[xyxy]\n");
}

// A nested replication (constant and runtime inner counts) and a replication
// embedded in a larger concatenation, all with a runtime multiplier somewhere
// and a string result.
TEST_CASE("nested and embedded runtime string replication") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            int n, k;
            initial begin
                n = 2;
                s = {n{{2{"ab"}}}};
                $display("[%s]", s);
                k = 3;
                s = {n{{k{"x"}}}};
                $display("[%s]", s);
                n = 3;
                s = {"<", {n{"-"}}, ">"};
                $display("[%s]", s);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[abababab]\n[xxxxxx]\n[<--->]\n");
}

// The concat-into-store forwarding path (build_str_temps) plus the alias-aware
// in-place append in rt_string_concat. Each case cross-checked vs iverilog 13.
TEST_CASE("self-append concat grows in place, including multiple self-occurrences") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            initial begin
                s = "0123456789";
                s = {s, s};
                s = {s, s};
                $display("%0d %s", s.len(), s.substr(30, 39));
                s = {s, "X", s};
                $display("%0d %s", s.len(), s.substr(39, 41));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "40 0123456789\n81 9X0\n");
}

TEST_CASE("prepend concat (destination as a later part) keeps the scratch path") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            int i;
            initial begin
                s = "T";
                for (i = 0; i < 20; i++) s = {"ab", s};
                $display("%0d %s %s", s.len(), s.substr(0, 3), s.substr(38, 40));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "41 abab abT\n");
}

TEST_CASE("append loop crosses the inline-to-heap boundary mid-append") {
    constexpr std::string_view src = R"(
        module m;
            string s, chunk;
            int i;
            initial begin
                s = "";
                chunk = "abcd";
                for (i = 0; i < 64; i++) s = {s, chunk.substr(i % 4, i % 4)};
                $display("%0d %s %s", s.len(), s.substr(28, 35), s.substr(60, 63));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "64 abcdabcd abcd\n");
}

TEST_CASE("string append forwards for locals and stays on the temp path for array elements") {
    constexpr std::string_view src = R"(
        module m;
            string arr[2];
            function string join3(string a);
                string r;
                r = "";
                r = {r, a};
                r = {r, "-"};
                r = {r, a};
                return r;
            endfunction
            initial begin
                arr[0] = "x";
                arr[0] = {arr[0], "yz"};
                arr[1] = {arr[0], arr[0]};
                $display("%s %s %s", arr[0], arr[1], join3("ab"));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xyz xyzxyz ab-ab\n");
}

// LRM 6.16.10, with the extension of docs/LRM_NOTES.md note 89: white space, a sign and a missing
// side of the point. A character that does not fit ends the number.
TEST_CASE("atoreal reads the real number a string begins with") {
    CHECK(run_capture(R"(
module m;
  string s[17] = '{"3.14", "  -3.14", "+3.14", "-1.5", ".5", "-.5", "5.", "4.E3", "1e", "12abc",
                   "abc", "", "-", "+-5", "0x10", "inf", "-nan"};
  string t;
  initial begin
    foreach (s[k]) $display("%g", s[k].atoreal());
    t.realtoa(-1.5); $display("%g", t.atoreal());
  end
endmodule
)") == "3.14\n-3.14\n3.14\n-1.5\n0.5\n-0.5\n5\n4000\n1\n12\n0\n0\n0\n0\n0\n0\n0\n-1.5\n");
}

// LRM 5.7.2: an underscore may follow a digit and is ignored.
TEST_CASE("atoreal ignores underscores after a digit") {
    CHECK(run_capture(R"(
module m;
  string s[7] = '{"1_000.5", "1_.5", "1e3_0", "236.123_763_e-12", "_1.5", "1._5", "1e_3"};
  initial foreach (s[k]) $display("%g", s[k].atoreal());
endmodule
)") == "1000.5\n1.5\n1e+30\n2.36124e-10\n0\n1\n1\n");
}

// LRM 6.16.9: digits and underscores only, whatever else a number may hold elsewhere. atoi reads
// decimal digits only, so x and ? stop it.
TEST_CASE("atoi family stops at a character that is no digit") {
    CHECK(run_capture(R"(
module m;
  string a = "1x", b = "1?", c = "+5", d = "_12";
  initial $display("%0d %0d %0d %0d", a.atoi(), b.atoi(), c.atoi(), d.atoi());
endmodule
)") == "1 1 0 12\n");
}

// LRM 6.16.9 takes the digits of 5.7.1 for atohex, atooct and atobin, and those include x, X, z,
// Z and ? (x_digit and z_digit). Each digit is 4, 3 or 1 unknown bits in base 16, 8 or 2. The
// result keeps the low 32 bits. A constant expression has the value the run has.
TEST_CASE("atohex, atooct and atobin read x and z digits, in constants and at run time") {
    const std::string line = "0000001x 0000001z 0000001z 00000x1f 0000000x "
                             "0000000000000000000000000000001x 00000000000000000000000000111xxx\n";
    CHECK(run_capture(R"(
module m;
  localparam string L1 = "1x", L2 = "1z", L3 = "1?", L4 = "0x1F", L5 = "f00000000x";
  localparam string L6 = "1x", L7 = "7x";
  localparam integer C1 = L1.atohex(), C2 = L2.atohex(), C3 = L3.atohex(), C4 = L4.atohex();
  localparam integer C5 = L5.atohex(), C6 = L6.atobin(), C7 = L7.atooct();
  string s1 = "1x", s2 = "1z", s3 = "1?", s4 = "0x1F", s5 = "f00000000x", s6 = "1x", s7 = "7x";
  initial begin
    $display("%h %h %h %h %h %b %b", C1, C2, C3, C4, C5, C6, C7);
    $display("%h %h %h %h %h %b %b", s1.atohex(), s2.atohex(), s3.atohex(), s4.atohex(),
             s5.atohex(), s6.atobin(), s7.atooct());
  end
endmodule
)") == line + line);
}

// itoa/hextoa/octtoa/bintoa (LRM 6.16.11-6.16.14). Only itoa writes a minus sign: the other three
// write a negative value as two's complement, and x and z digits are kept (docs/lrm/1.md). Until
// #741 is fixed, all four write sign and magnitude in lowercase digits and read x/z bits as 0, and
// this pins that. Expectations cross-checked vs iverilog.
TEST_CASE("itoa family formats sign + magnitude (LRM 6.16.11-6.16.14, #741)") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            integer r;
            initial begin
                r = 123; s.itoa(r); $display("%s", s);
                r = -123; s.itoa(r); $display("%s", s);
                r = 255; s.hextoa(r); $display("%s", s);
                r = -256; s.hextoa(r); $display("%s", s);
                r = 8; s.octtoa(r); $display("%s", s);
                r = 5; s.bintoa(r); $display("%s", s);
                r = 32'h1x; s.itoa(r); $display("%s", s); // x reads as 0 -> 0x10
            end
        endmodule
    )";
    CHECK(run_capture(src) == "123\n-123\nff\n-100\n10\n101\n16\n");
}

// realtoa (LRM 6.16.15): full round-trip precision, not iverilog's 6-sig-fig
// %g truncation, a deliberate choice (docs/lrm/2.md).
TEST_CASE("realtoa formats at full round-trip precision") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            real r;
            initial begin
                r = 3.14; s.realtoa(r); $display("%s", s);
                r = 100.0; s.realtoa(r); $display("%s", s);
                r = 123456789.123; s.realtoa(r); $display("%s", s);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3.14\n100\n123456789.123\n");
}

TEST_CASE("string casts pack and unpack characters per LRM 6.16") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            typedef bit [11:0] r12_t;
            reg [31:0] r32;
            r12_t r12;
            initial begin
                s = string'(12'ha41); // LRM example: 2 chars, 0x0a 0x41
                $display("%0d", s.len());
                s = string'(16'h0041); // zero byte dropped
                $display("%0d [%s]", s.len(), s);
                s = "AB";
                r32 = int'(s); // right-justified, zero-filled left
                $display("%h", r32);
                s = "ABCDE";
                r12 = r12_t'(s); // truncated on the left
                $display("%h", r12);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2\n1 [A]\n00004142\n445\n");
}

// The cast's IR type is the vector's, so a 4-state vector gets a 4-state value (with
// no x or z in it), not the 2-state encoding the bit and int casts above take.
TEST_CASE("a string cast to a 4-state vector is a definite 4-state value") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            typedef logic [31:0] v32_t;
            typedef logic [55:0] v56_t;
            v32_t v;
            v56_t w;
            initial begin
                s = "ABCD";
                v = v32_t'(s);
                $display("%h %0d", v, v === 32'h41424344);
                s = "0123456";
                w = v56_t'(s);
                $display("%h %0d", w, w === 56'h30313233343536);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "41424344 1\n30313233343536 1\n");
}

TEST_CASE("strings pass to functions by value and return from them") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            function string exclaim(string x);
                return {x, "!"};
            endfunction
            function int len2(string x);
                x = {x, "xx"}; // mutation must stay local
                return x.len();
            endfunction
            initial begin
                $display("[%s]", exclaim("hi"));
                s = "keep";
                $display("%0d [%s]", len2(s), s);
                $display("[%s]", exclaim(exclaim(s)));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[hi!]\n6 [keep]\n[keep!!]\n");
}

TEST_CASE("strings pass to task inputs by value") {
    constexpr std::string_view src = R"(
        module m;
            string logline;
            task record(input string tag);
                logline = {logline, "<", tag, ">"};
            endtask
            initial begin
                record("a");
                record("bc");
                $display("[%s]", logline);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[<a><bc>]\n");
}

// -- `output` / `inout` string formals (LRM 13.5) --
//
// A string is Managed (docs/design/data-model.md): the formal is passed as one
// rt_string handle pointer aimed at a caller temp, the callee deep-copies in
// (`inout` only) and moves its frame slot back out at completion, and the frontend
// then copies the temp into the actual. Oracle: iverilog 13 for every TASK case
// below (each expectation is byte-identical to it). iverilog rejects an output
// formal on a FUNCTION outright ("Function arguments must be input ports"), so the
// function cases rest on LRM 13.5.1 / 13.5.3 directly, like the existing scalar
// function out / inout support.

// The direction table: an `output` formal starts EMPTY however full the actual is
// (nothing is copied in), an `inout` formal starts from the actual, and both land
// in the actual at completion.
TEST_CASE("output string starts empty and inout string starts from the actual") {
    constexpr std::string_view src = R"(
        module m;
            task automatic app(output string o, inout string u);
                o = {o, "o"};
                u = {u, "u"};
            endtask
            string a, b;
            initial begin
                a = "PRE";
                b = "PRE";
                app(a, b);
                $display("a=[%s] b=[%s]", a, b);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a=[o] b=[PREu]\n");
}

// A function's out / inout string coexists with its return value, and the callee's
// own frame copy is what it mutates.
TEST_CASE("function output and inout string arguments alongside a return value") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int bump(output string o, inout string io, input string i);
                o  = {"o<", i, ">"};
                io = {io, "+", i};
                return io.len();
            endfunction
            string a, b;
            int    r;
            initial begin
                b = "B";
                r = bump(a, b, "in");
                $display("a=[%s] b=[%s] r=%0d", a, b, r);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a=[o<in>] b=[B+in] r=4\n");
}

// The operand of `return` is evaluated where the statement executes, before the
// output / inout formals are copied back (the reading recorded at lower_ret). It
// shows for a string, whose copy-out moves it out of the callee: a function
// returning its own output or inout argument used to return "". Every exit of a
// function goes through one epilogue, so each `return` here copies out too.
// Icarus rejects output arguments on functions, so this has no oracle.
TEST_CASE("a function returns the value of its own output argument") {
    constexpr std::string_view src = R"(
        module m;
            function automatic string named(output string o, inout string io, input int k);
                o  = {"out", $sformatf("%0d", k)};
                io = {io, "+"};
                if (k == 0) return o;
                if (k == 1) return io;
                return {o, "/", io};
            endfunction
            function automatic int both(output int o);
                o = 7;
                return o + 1;
            endfunction
            string r, a, b;
            int    n, m;
            initial begin
                b = "b";
                for (int k = 0; k < 3; k++) begin
                    r = named(a, b, k);
                    $display("r=[%s] a=[%s] b=[%s]", r, a, b);
                end
                n = both(m);
                $display("%0d %0d", n, m);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "r=[out0] a=[out0] b=[b+]\nr=[b++] a=[out1] b=[b++]\nr=[out2/b+++] a=[out2] b=[b+++]\n8 7\n");
}

// Copy-out re-resolves the actual's lvalue AFTER the call, so any place a string
// store can name is a legal actual: a queue / dynamic-array / associative-array
// element, an unpacked-struct member, a fixed-array element and a class property.
// Two actuals of the same call may name elements of one container (`q[0]`, `q[1]`).
TEST_CASE("output/inout string actual can be a container element, member or property") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                string p;
            endclass
            typedef struct { string f; int n; } S;
            task automatic fill(output string o, inout string io, input string tag);
                o  = {"[", tag, "]"};
                io = {io, "+", tag};
            endtask
            string q[$];
            string d[];
            string mi[int];
            string ms[string];
            string arr[2];
            S      st;
            C      obj;
            initial begin
                q.push_back("q0");
                q.push_back("q1");
                d = new[2];
                d[0] = "d0";
                d[1] = "d1";
                mi[7]   = "m7";
                ms["k"] = "mk";
                arr[1]  = "a1";
                st.f    = "sf";
                obj     = new;
                obj.p   = "op";
                fill(q[0], q[1], "Q");
                $display("q=[%s][%s]", q[0], q[1]);
                fill(d[1], d[0], "D");
                $display("d=[%s][%s]", d[0], d[1]);
                fill(mi[7], ms["k"], "M");
                $display("m=[%s][%s]", mi[7], ms["k"]);
                fill(arr[1], st.f, "S");
                $display("s=[%s][%s]", arr[1], st.f);
                fill(obj.p, st.f, "C");
                $display("c=[%s][%s]", obj.p, st.f);
            end
        endmodule
    )";
    // The queue / dynamic-array lines are byte-identical to iverilog 13; it
    // supports neither a string-keyed associative array nor these class / struct
    // actuals, so those follow LRM 13.5 (an ordinary write to the actual's place).
    CHECK(run_capture(src) == "q=[[Q]][q1+Q]\nd=[d0+D][[D]]\nm=[[M]][mk+M]\n"
                              "s=[[S]][sf+S]\nc=[[C]][sf+S+C]\n");
}

// An out / inout formal is a private copy, not an alias (that is `ref`): the callee
// reading the caller's variable directly sees its pre-call value, and the actual
// changes only at completion.
TEST_CASE("output/inout string formals are copies, not aliases") {
    constexpr std::string_view src = R"(
        module m;
            string g;
            task automatic peek(output string o, inout string u);
                o = {"saw:", g};
                u = {"saw:", g};
                g = "callee-wrote-g";
            endtask
            string a, b;
            initial begin
                g = "G0";
                a = "A0";
                b = "B0";
                peek(a, b);
                $display("a=[%s] b=[%s] g=[%s]", a, b, g);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a=[saw:G0] b=[saw:G0] g=[callee-wrote-g]\n");
}

// A task's copy-out rides its completion epilogue, so a write before a `#delay` is
// NOT visible to a witness process mid-body — it lands when the caller resumes.
TEST_CASE("task output/inout string lands at completion, not at the write") {
    constexpr std::string_view src = R"(
        module m;
            string s, io;
            task automatic slow(output string o, inout string u);
                o = "early";
                #5;
                o = {o, "-late"};
                u = {u, "-done"};
            endtask
            initial begin
                io = "K";
                slow(s, io);
                $display("caller resumed at %0t: s=[%s] io=[%s]", $time, s, io);
            end
            initial begin
                #1 $display("witness at %0t: s=[%s] io=[%s]", $time, s, io);
                #10 $display("witness at %0t: s=[%s] io=[%s]", $time, s, io);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "witness at 1: s=[] io=[K]\n"
                              "caller resumed at 5: s=[early-late] io=[K-done]\n"
                              "witness at 11: s=[early-late] io=[K-done]\n");
}

// A `disable`d activation takes the ordinary epilogue with the CALLEE's copy-out
// skipped (LRM 9.6.2 leaves out / inout results undefined), so each actual receives
// whatever its caller temp holds: for an `output` the untouched temp (an empty
// string, a zero scalar), for an `inout` the value copied in before the call. The
// callee's frame slot is still deinit'd, so the abandoned string is freed, not
// leaked. DELIBERATE DIVERGENCE from iverilog 13, which copies out the values the
// body wrote before the abort (`k1=[pre] k2=[K2-pre] n=7`); 9.6.2 makes both
// conforming, and this is clotho's pre-existing policy for scalar out / inout args
// (the scalar `n` in this design), which a string now matches exactly rather than
// growing a second rule.
TEST_CASE("disable of a task skips its string copy-out") {
    constexpr std::string_view src = R"(
        module m;
            string k1, k2;
            int    n;
            task automatic killme(output string o, inout string io, output int cnt);
                o   = "pre";
                io  = {io, "-pre"};
                cnt = 7;
                #20;
                o   = "post";
                io  = {io, "-post"};
                cnt = 9;
            endtask
            initial begin
                k1 = "K1";
                k2 = "K2";
                n  = 3;
                killme(k1, k2, n);
                $display("resumed at %0t: k1=[%s] k2=[%s] n=%0d", $time, k1, k2, n);
            end
            initial #2 disable killme;
        endmodule
    )";
    CHECK(run_capture(src) == "resumed at 2: k1=[] k2=[K2] n=0\n");
}

// Recursion through an inout string: each activation owns its frame handle, so the
// accumulated value threads down and back up one copy per level. The loop is a
// leak smoke test — 200 iterations x 20 levels of copy-in / copy-out.
TEST_CASE("recursion through an inout string argument (leak smoke)") {
    constexpr std::string_view src = R"(
        module m;
            task automatic grow(inout string acc, input int n);
                if (n == 0) return;
                acc = {acc, "ab"};
                grow(acc, n - 1);
            endtask
            string s;
            int    i;
            initial begin
                s = "";
                grow(s, 6);
                $display("%0d [%s]", s.len(), s);
                for (i = 0; i < 200; i++) begin
                    s = "";
                    grow(s, 20);
                end
                $display("loop end %0d", s.len());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "12 [abababababab]\nloop end 40\n");
}

// A class method's out / inout string: `this` is formal 0, so the string formals
// sit at shifted parameter indices — the per-signature index table has to stride
// one pointer for each of them.
TEST_CASE("class method with output and inout string arguments") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                string p;
                task automatic mt(output string s, inout string u);
                    s = {"C:", p};
                    u = {u, "!"};
                endtask
                function automatic int mf(output string s);
                    s = {"F:", p};
                    return 1;
                endfunction
            endclass
            C      obj;
            string c;
            int    r;
            initial begin
                obj   = new;
                obj.p = "P";
                c     = "C0";
                obj.mt(obj.p, c);
                $display("p=[%s] c=[%s]", obj.p, c);
                r = obj.mf(obj.p);
                $display("p=[%s] r=%0d", obj.p, r);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "p=[C:P] c=[C0!]\np=[F:C:P] r=1\n");
}

// -- Whole-string nonblocking assignment (LRM 10.4.2, 4.9.4) --
//
// A string is Managed, so its NBA cannot stage into the plane-shaped per-signal
// shadow: `s <= t` reserves a record holding an OWNED deep copy of the RHS in the
// Active region and rt_string_move's it into the target in the NBA region (the
// same assign-at-sample / move-at-commit discipline the whole-container NBA uses;
// docs/design/containers.md). No oracle: iverilog 13 aborts on `s <= t`
// (assertion in eval_vec4.c), so these follow the LRM's region semantics, which
// the swap below is the canonical witness of.
TEST_CASE("whole-string nonblocking assignment samples in Active and commits in NBA") {
    constexpr std::string_view src = R"(
        module m;
            string a, b;
            initial begin
                a = "A";
                b = "B";
                a <= b;
                b <= a;
                $display("same instant: a=[%s] b=[%s]", a, b);
                #1 $display("after NBA: a=[%s] b=[%s]", a, b);
            end
        endmodule
    )";
    // The swap is what distinguishes sample-then-commit from a blocking store: a
    // blocking pair would leave both "B".
    CHECK(run_capture(src) == "same instant: a=[A] b=[B]\nafter NBA: a=[B] b=[A]\n");
}

// Statement-execution order decides the winner (LRM 10.4.2): records replay in push
// order, and each move frees what the target held, so the superseded values are
// released exactly once. The lengths straddle the 30-byte inline/heap boundary in
// both directions, which is where a mis-staged handle would corrupt or leak.
TEST_CASE("repeated string NBAs to one target: last write wins across inline and heap") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            initial begin
                s <= "first";
                s <= "0123456789012345678901234567890123456789";
                s <= "third";
                #1 $display("[%s] %0d", s, s.len());
                s <= "0123456789012345678901234567890123456789";
                #1 $display("[%s] %0d", s, s.len());
                s <= "tiny";
                #1 $display("[%s] %0d", s, s.len());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[third] 5\n[0123456789012345678901234567890123456789] 40\n[tiny] 4\n");
}

// The RHS is deep-copied at sample time, so a self-referencing RHS and a source
// mutated later in the same instant both see the sampled value, not the committed
// one. A task's NBA to a module string stages into the same per-signal record.
TEST_CASE("string NBA samples the RHS value, including from a task") {
    constexpr std::string_view src = R"(
        module m;
            string a, b, c;
            task automatic stage(input string v);
                c <= v;
            endtask
            initial begin
                a = "x";
                a <= {a, a, "!"};
                b = "src";
                c <= b;
                b = "mutated-after-sampling";
                #1 $display("a=[%s] c=[%s]", a, c);
                stage("from-task");
                #1 $display("c=[%s]", c);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a=[xx!] c=[src]\nc=[from-task]\n");
}

// A container element or struct member as the SOURCE of a string NBA is ordinary:
// the record stages a copy of whatever the RHS reads.
TEST_CASE("string NBA from a container element or struct member") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { string f; } S;
            string q[$];
            string mp[string];
            S      st;
            string w;
            initial begin
                q.push_back("qv");
                mp["k"] = "mv";
                st.f    = "sv";
                w <= q[0];
                #1 $display("[%s]", w);
                w <= mp["k"];
                #1 $display("[%s]", w);
                w <= st.f;
                #1 $display("[%s]", w);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[qv]\n[mv]\n[sv]\n");
}

// A string LEAF as the target: a struct member and a fixed-array element. The
// record carries the leaf's own destination pointer, so one record range per root
// signal serves every leaf of it — and the leaf swap proves each is sampled before
// any is committed. A whole-struct NBA carrying a string member decomposes into the
// same per-leaf records.
TEST_CASE("string NBA to a struct member and a fixed-array element") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { string s; int n; } SS;
            SS     a, b;
            string arr[2];
            string t;
            initial begin
                t = "T";
                a.s = "A";
                a.n = 1;
                a.s <= t;
                arr[0] <= t;
                arr[1] <= "0123456789012345678901234567890123456789";
                #1 $display("1: [%s] [%s] [%s] %0d", a.s, arr[0], arr[1], arr[1].len());
                b.s = "B";
                b.n = 9;
                a <= b;
                #1 $display("2: [%s] %0d", a.s, a.n);
                arr[0] = "x";
                arr[1] = "y";
                arr[0] <= arr[1];
                arr[1] <= arr[0];
                #1 $display("3: [%s][%s]", arr[0], arr[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1: [T] [T] [0123456789012345678901234567890123456789] 40\n"
                              "2: [B] 9\n3: [y][x]\n");
}

// One root signal taking BOTH a string-leaf NBA and a byte-image aggregate NBA in
// the same instant: the two record ranges are independent, and both commit.
TEST_CASE("string leaf and integral leaf NBA on one aggregate signal") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { string s; int n[2]; } MX;
            MX     v;
            string t;
            int    i;
            initial begin
                t = "T";
                i = 1;
                v.s    <= t;
                v.n[i] <= 42;
                v.n[0] <= 7;
                #1 $display("[%s] %0d %0d", v.s, v.n[0], v.n[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[T] 7 42\n");
}

// 4000 commits alternating heap and inline: the staged record's capacity is retained
// across instants (rt_string_move re-inits the source), so this must neither grow
// nor leak. Mirrors the "string reassignment in a loop reuses capacity" smoke test.
TEST_CASE("string NBA in a loop reuses the record's capacity (leak smoke)") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            initial begin
                for (int i = 0; i < 2000; i++) begin
                    s <= "0123456789012345678901234567890123456789012345678901234567890123";
                    #1;
                    s <= "s";
                    #1;
                end
                $display("[%s] %0d", s, s.len());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[s] 1\n");
}

// LRM 5.9: "A string literal can be assigned to an unpacked array of bytes.
// If the size differs, it is left justified." Left-justified: character 0
// lands at the array's declared left bound; a shorter string zero-pads the
// remaining elements, a longer string's tail is dropped. iverilog does not
// implement the construct at all.
TEST_CASE("string literal assigns element-wise into an unpacked byte array") {
    constexpr std::string_view src = R"(
        module m;
            byte exact [0:2] = "abc";
            byte sm [0:4] = "abcdefgh";
            byte big [0:4] = "ab";
            byte desc [4:0] = "ab";
            initial begin
                $display("%0d %0d %0d", exact[0], exact[1], exact[2]);
                $display("%0d %0d %0d %0d %0d", sm[0], sm[1], sm[2], sm[3], sm[4]);
                $display("%0d %0d %0d %0d %0d", big[0], big[1], big[2], big[3], big[4]);
                $display("%0d %0d %0d %0d %0d", desc[4], desc[3], desc[2], desc[1], desc[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "97 98 99\n97 98 99 100 101\n97 98 0 0 0\n97 98 0 0 0\n");
}

TEST_CASE("string literal assigns element-wise into an unpacked byte array via plain assignment") {
    constexpr std::string_view src = R"(
        module m;
            byte arr [0:4];
            initial begin
                arr = "hi";
                $display("%0d %0d %0d %0d %0d", arr[0], arr[1], arr[2], arr[3], arr[4]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "104 105 0 0 0\n");
}

// -- Bits of a string character (LRM 6.16.2, 6.16.3, 11.5.1) --
//
// A character has no storage of its own: a bit or part of it reads a copy of the character and
// writes back the whole character. Out-of-range characters read as 0 and take no write (6.16.2,
// 6.16.3). Expected values come from the LRM and the bits of the ASCII codes: 'A' is 8'h41, 'B' is
// 8'h42.
TEST_CASE("a bit or part of a string character reads the bits of the character") {
    constexpr std::string_view src = R"(
        module m;
            string s = "A";
            string e;
            int i = 3;
            initial begin
                $display("%b %b %h", s[0][3:0], s[0][6], s[0][7:4]);
                $display("%b %b", s[0][i], s[0][i +: 2]);
                $display("%b %0d", s[5][3:0], e[0][3:0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0001 1 4\n0 00\n0000 0\n");
}

TEST_CASE("a write to a bit or part of a string character stores the character") {
    constexpr std::string_view src = R"(
        module m;
            string s = "A";
            string t = "AB";
            task automatic set(output bit [3:0] x);
                x = 4'hf;
            endtask
            initial begin
                s[0][3:0] = 4'h5;
                s[0][3] = 1'b1;
                s[0][3:0] += 4'h1;
                t[1][7:4] = 4'h3;
                t[5][2] = 1'b1;
                t[0][7:0] = 8'h00;
                set(t[0][3:0]);
                $display("%s %s", s, t);
            end
        endmodule
    )";
    // 'A' = 41: [3:0] = 5 gives 45 ('E'), bit 3 set gives 4d ('M'), +1 in [3:0] gives 4e ('N').
    // 'B' = 42: [7:4] = 3 gives 32 ('2'). Out of range and a zero byte leave t unchanged. The
    // output actual sets [3:0] of 'A' to f, giving 4f ('O').
    CHECK(run_capture(src) == "N O2\n");
}

// A bit of a character is a target of a wait like any variable: the write that changes it wakes
// the wait, which the bits of the character (LRM 9.4.2) decide.
TEST_CASE("a change of a bit of a string character wakes a wait on it") {
    constexpr std::string_view src = R"(
        module m;
            string s = "A";
            initial begin #1 s[0][3] = 1'b1; end
            initial begin @(s[0][3]); $display("woke at %0t", $time); end
        endmodule
    )";
    CHECK(run_capture(src) == "woke at 1\n");
}

// -- Aggregates whose leaves own heap, passed BY VALUE (LRM 13.5.1, 7.4) --
//
// An unpacked array of strings (or any aggregate with a string / container leaf)
// copies per leaf rather than by memcpy: duplicating a handle's bytes would leave
// two owners of one allocation (docs/design/data-model.md, the "Aggregate,
// managed leaf" row). No oracle: iverilog supports neither unpacked-struct nor
// unpacked-array subroutine ports, so these follow the LRM.

// The defining property of by-value: the callee's mutation of its own copy is
// invisible to the caller, and the caller's strings survive the call intact (a
// memcpy copy-in would have had the callee's frame free them at its return).
TEST_CASE("string-element array passes by value") {
    constexpr std::string_view src = R"(
        module m;
            typedef string SA[2];
            function automatic int chew(SA x);
                x[0] = "mutated";
                x[1] = {x[1], x[1]};
                return x[1].len();
            endfunction
            SA a;
            int r;
            initial begin
                a[0] = "keep0";
                a[1] = "0123456789012345678901234567890123456789";
                r = chew(a);
                $display("%0d [%s] [%s] %0d", r, a[0], a[1], a[1].len());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "80 [keep0] [0123456789012345678901234567890123456789] 40\n");
}

// output / inout formals of the same shape: the callee fills its frame copy and the
// epilogue copies it back per leaf, releasing what the actual held.
TEST_CASE("string-element array as an output and inout formal") {
    constexpr std::string_view src = R"(
        module m;
            typedef string SA[2];
            task automatic fill(output SA o, inout SA io);
                o[0] = "o0";
                o[1] = "0123456789012345678901234567890123456789";
                io[0] = {io[0], "+"};
                io[1] = "replaced";
            endtask
            SA c, b;
            initial begin
                b[0] = "b0";
                b[1] = "b1";
                fill(c, b);
                $display("[%s][%s] [%s][%s]", c[0], c[1], b[0], b[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[o0][0123456789012345678901234567890123456789] [b0+][replaced]\n");
}

// By-value RETURN: the result lands in a caller-owned, body-lifetime buffer whose
// leaves the callee assigns into, so the returned strings outlive the callee's
// frame and are released at the caller's exit rather than leaked.
TEST_CASE("aggregate return with string leaves, including a nested array") {
    constexpr std::string_view src = R"(
        module m;
            typedef string SA[2];
            typedef struct { string s; SA a; int n; } SN;
            function automatic SA mk_arr();
                SA r;
                r[0] = "arr0";
                r[1] = "0123456789012345678901234567890123456789";
                return r;
            endfunction
            function automatic SN mk_rec();
                SN r;
                r.s    = "rec";
                r.a    = mk_arr();
                r.n    = 7;
                return r;
            endfunction
            SA a;
            SN n;
            initial begin
                a = mk_arr();
                $display("[%s][%s] %0d", a[0], a[1], a[1].len());
                n = mk_rec();
                $display("[%s] [%s][%s] %0d", n.s, n.a[0], n.a[1], n.n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[arr0][0123456789012345678901234567890123456789] 40\n"
                              "[rec] [arr0][0123456789012345678901234567890123456789] 7\n");
}

// A string-element array as a subroutine LOCAL: the frame's aggregate mirror
// constructs each leaf at activation and releases it at every exit, so recursion
// and repeated calls neither leak nor alias.
TEST_CASE("string-element array as a subroutine local, recursively") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int build(int depth);
                string tmp[2];
                tmp[0] = "0123456789012345678901234567890123456789";
                tmp[1] = "b";
                if (depth == 0) return tmp[0].len();
                return tmp[1].len() + build(depth - 1);
            endfunction
            initial $display("%0d", build(5));
        endmodule
    )";
    CHECK(run_capture(src) == "45\n");
}

// The by-value copy of a container leaf is a deep copy too, so a queue member of a
// passed struct is independent in the callee.
TEST_CASE("aggregate with a queue member passes by value") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int q[$]; string tag; } QS;
            function automatic int grow(QS x);
                x.q.push_back(99);
                x.tag = "callee";
                return x.q.size();
            endfunction
            QS v;
            int r;
            initial begin
                v.q.push_back(1);
                v.q.push_back(2);
                v.tag = "caller";
                r = grow(v);
                $display("%0d %0d [%s]", r, v.q.size(), v.tag);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 2 [caller]\n");
}

// -- String truthiness in conditions (docs/lrm/17.md) --
//
// A string condition is illegal (docs/lrm/17.md). Until Clotho rejects it (#504), it is true iff
// non-empty, as slang's const-eval takes it, and these tests pin that. iverilog crashes on every
// one of these forms.

TEST_CASE("if on a string tests emptiness") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            initial begin
                if (s) $display("t1"); else $display("f1");
                s = "x";
                if (s) $display("t2"); else $display("f2");
                s = "";
                if (s) $display("t3"); else $display("f3");
            end
        endmodule
    )";
    CHECK(run_capture(src) == "f1\nt2\nf3\n");
}

TEST_CASE("while on a string runs until it empties") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            integer n;
            initial begin
                s = "abcd";
                n = 0;
                while (s) begin
                    s = s.substr(1, s.len() - 1);
                    n = n + 1;
                end
                $display("%0d %0d", n, s.len());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "4 0\n");
}

TEST_CASE("for-loop string condition tests emptiness") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            integer n;
            initial begin
                n = 0;
                for (s = "ab"; s; s = s.substr(1, s.len() - 1)) n = n + 1;
                $display("%0d", n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2\n");
}

TEST_CASE("ternary with a string condition selects by emptiness") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            integer v;
            initial begin
                v = s ? 1 : 2;
                $display("%0d", v);
                s = "go";
                v = s ? 1 : 2;
                $display("%0d", v);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2\n1\n");
}

// `?:` yielding a string (LRM 11.4.11). The arms are rt_string handles, so the
// select merges pointers; the consumer (assignment, concat, argument, compare)
// copies what it keeps. Oracle: hand-derived from the LRM plus slang's own
// constant evaluator. iverilog crashes on a string ternary and verilator
// disagrees on an ambiguous condition (it takes the false arm), so neither is an
// oracle for the X case below.
TEST_CASE("ternary over strings selects an arm") {
    constexpr std::string_view src = R"(
        module m;
            string a = "yes", b = "no", r;
            reg c;
            initial begin
                c = 1'b1;
                r = c ? a : b;
                $display("[%s]", r);
                c = 1'b0;
                r = c ? a : b;
                $display("[%s]", r);
                r = c ? a : "lit";
                $display("[%s]", r);
                r = (a == "yes") ? {a, "!"} : b;
                $display("[%s]", r);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[yes]\n[no]\n[lit]\n[yes!]\n");
}

// The target appearing as an arm: rt_string_assign treats dst == src as a no-op,
// so the self-referential form neither frees nor truncates the live string.
TEST_CASE("ternary over strings assigns through its own target") {
    constexpr std::string_view src = R"(
        module m;
            string s = "keep", t = "other";
            reg c;
            initial begin
                c = 1'b1;
                s = c ? s : t;
                $display("[%s]", s);
                c = 1'b0;
                s = c ? s : t;
                $display("[%s]", s);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[keep]\n[other]\n");
}

// An arm with an observable effect takes the lazy path (a branch per arm, not a
// branchless select), so the unchosen call never runs. $sformatf and substr both
// produce a fresh temp handle inside their arm's region.
TEST_CASE("ternary over strings evaluates only the chosen call") {
    constexpr std::string_view src = R"(
        module m;
            string s = "abcd", t = "tail", r;
            integer n, calls;
            function string bump(string v);
                calls = calls + 1;
                return {v, "*"};
            endfunction
            initial begin
                n = 7;
                r = (n > 5) ? $sformatf("big %0d", n) : "small";
                $display("[%s]", r);
                r = (n < 5) ? $sformatf("big %0d", n) : "small";
                $display("[%s]", r);
                r = (n > 5) ? s.substr(0, 1) : t;
                $display("[%s]", r);
                calls = 0;
                r = (n > 5) ? bump(s) : bump(t);
                $display("[%s] %0d", r, calls);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[big 7]\n[small]\n[ab]\n[abcd*] 1\n");
}

// An ambiguous condition cannot blend two handles the way it blends bits, so it
// yields the common value when the arms are equal and the string default ""
// otherwise -- the same rule real uses with 0.0 (LRM 11.4.11 defines its
// bitwise merge for integral results only, and slang's constant evaluator falls
// back to the type's default value).
TEST_CASE("ternary over strings with an ambiguous condition") {
    constexpr std::string_view src = R"(
        module m;
            string a = "aa", b = "bb", e1 = "same", e2 = "same", r;
            reg c;
            initial begin
                c = 1'bx;
                r = c ? a : b;
                $display("[%s] %0d", r, r.len());
                r = c ? e1 : e2;
                $display("[%s]", r);
                c = 1'bz;
                r = c ? a : b;
                $display("[%s]", r);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[] 0\n[same]\n[]\n");
}

// The ?: of two string literals is a string (LRM 10.8, 11.4.11), so each arm takes the
// string type. An ambiguous condition then gives "" (Table 7-1 for a string), not the bits
// of the two literals merged. Equal arms are logically equivalent and return that value.
TEST_CASE("ternary of string literals with an ambiguous condition is a string") {
    constexpr std::string_view src = R"(
        module m;
            string sv, tv = "tt";
            logic c;
            localparam string KX = 1'bx ? "yes" : "no";
            localparam string KE = 1'bz ? "ab" : "ab";
            function automatic string f(string a); return a; endfunction
            function automatic string g(); return c ? "yes" : "no"; endfunction
            function automatic string h(logic x); return x ? "yes" : "no"; endfunction
            initial begin
                c = 1'bx;
                sv = c ? "yes" : "no";
                $display("[%s] %0d", sv, sv.len());
                sv = c ? "yes" : (c ? "bc" : "de");
                $display("[%s] %0d", sv, sv.len());
                sv = c ? tv : "no";
                $display("[%s] %0d", sv, sv.len());
                sv = f(c ? "yes" : "no");
                $display("[%s] %0d", sv, sv.len());
                sv = g();
                $display("[%s] %0d", sv, sv.len());
                sv = h(c);
                $display("[%s] %0d", sv, sv.len());
                sv = c ? "ab" : "ab";
                $display("[%s] %0d", sv, sv.len());
                c = 1'b1;
                sv = c ? "yes" : "no";
                $display("[%s] %0d", sv, sv.len());
                $display("[%s] [%s]", KX, KE);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[] 0\n[] 0\n[] 0\n[] 0\n[] 0\n[] 0\n[ab] 2\n[yes] 3\n[] [ab]\n");
}

// A string ternary in a consumer that is not an assignment: the selected handle
// is borrowed, exactly like a Load or a passed argument.
TEST_CASE("ternary over strings feeds concat, compare, argument and display") {
    constexpr std::string_view src = R"(
        module m;
            string a = "aa", b = "bb", r;
            reg c;
            function integer plen(string v);
                return v.len();
            endfunction
            initial begin
                c = 1'b1;
                $display("[%s]", c ? a : b);
                r = {(c ? a : b), "-tail"};
                $display("[%s]", r);
                $display("%0d", (c ? a : b) == "aa");
                $display("%0d", plen(c ? a : "xyz"));
                c = 1'b0;
                $display("%0d", plen(c ? a : "xyz"));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[aa]\n[aa-tail]\n1\n2\n3\n");
}

// A constant string condition (a string'() cast of a literal folds to a pooled
// string constant at lowering) takes the same truthiness, although a string condition is
// illegal (docs/lrm/17.md; accepted until #504 is fixed). A bare string literal
// in a condition is NOT a string: slang types it as a packed byte vector (LRM
// 5.9), and "" is 8'b0, so both routes agree that empty is false.
TEST_CASE("constant string conditions fold with the same truthiness") {
    constexpr std::string_view src = R"(
        module m;
            initial begin
                if (string'("")) $display("e-t"); else $display("e-f");
                if (string'("abc")) $display("n-t"); else $display("n-f");
                $display("%0d", string'("") ? 1 : 0);
                $display("%0d", string'("x") ? 1 : 0);
                if ("") $display("lit-t"); else $display("lit-f");
                if ("x") $display("litx-t"); else $display("litx-f");
            end
        endmodule
    )";
    CHECK(run_capture(src) == "e-f\nn-t\n0\n1\nlit-f\nlitx-t\n");
}

// -- Unsupported string constructs fail loudly (never silently accepted) --

// A negative runtime replication multiplier is an ILLEGAL value, not a defined
// case: LRM 11.4.12.1 blesses only zero. Clamping to zero would invent
// semantics the clause does not grant, and Verilator gives no answer to match
// either way (its generated C++ for `{-2{"ab"}}` fails to compile, make exits
// 2). So: a located fatal naming the construct and the value, the same shape
// as `new[]` with a negative size. Out of process because the fatal exits.
TEST_CASE("negative runtime replication multiplier is a located fatal") {
    constexpr std::string_view src = "module m;\n"
                                     "    string s;\n"
                                     "    int n;\n"
                                     "    initial begin\n"
                                     "        n = -2;\n"
                                     "        s = {n{\"ab\"}};\n"
                                     "        $display(\"unreachable\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out.empty());
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("invalid negative multiplier for this string replication: -2 "
                       "(LRM 11.4.12.1 requires a non-negative multiplier)") != std::string::npos);
    // The site record points the report at the design, not at the runtime.
    CHECK(run.err.find("source:6:") != std::string::npos);
    CHECK(run.err.find("s = {n{\"ab\"}};") != std::string::npos);
}

// An x/z multiplier is the clause's other illegal value. Only a 4-state count
// can hold one — the probe is emitted only for a 4-state count plane, so the
// 2-state `int` multiplier above pays nothing for this check.
TEST_CASE("x/z runtime replication multiplier is a located fatal") {
    constexpr std::string_view src = "module m;\n"
                                     "    string s;\n"
                                     "    integer n;\n"
                                     "    initial begin\n"
                                     "        n = 'x;\n"
                                     "        s = {n{\"ab\"}};\n"
                                     "        $display(\"unreachable\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out.empty());
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("invalid x/z multiplier for this string replication "
                       "(LRM 11.4.12.1 requires a non-x, non-z multiplier)") != std::string::npos);
    CHECK(run.err.find("source:6:") != std::string::npos);
}

// The deviation is ONLY for a string result: a runtime multiplier with a
// PACKED result still has a width that must be known at elaboration, so it
// stays refused. slang itself rejects the shape (the multiplier fails constant
// evaluation) before clotho's backstop in lower_expr's Replication case — the
// needle below is slang's diagnostic.
TEST_CASE("runtime replication multiplier with a packed result stays refused") {
    check_rejected(R"(
        module m;
            logic [7:0] p;
            int n;
            initial begin
                n = 4;
                p = {n{2'b01}};
            end
        endmodule
    )", "reference to non-constant variable 'n' is not allowed in a constant expression");
}

// Still refused, each for its own reason: a single CHARACTER needs a masked record
// rather than a whole handle, and a class property has no per-object shadow at all
// (whether or not the reference is qualified). A string element of a QUEUE / dynamic /
// associative array is not on the list: LRM 10.4.2 forbids a nonblocking assignment to an
// element of a dynamically sized array, so slang rejects it before lowering.
TEST_CASE("string nonblocking targets that stay refused") {
    SUBCASE("one character") {
        check_rejected(R"(
            module m;
                string s;
                initial begin s = "abc"; s[0] <= "z"; end
            endmodule
        )",
                       "nonblocking assignment to a string");
    }
    SUBCASE("one bit of a character") {
        check_rejected(R"(
            module m;
                string s;
                initial begin s = "abc"; s[0][3:0] <= 4'h1; end
            endmodule
        )",
                       "nonblocking assignment to a string");
    }
    SUBCASE("unqualified class property inside a method") {
        check_rejected(R"(
            module m;
                class C;
                    string p;
                    task automatic set(string v);
                        p <= v;
                    endtask
                endclass
                C c;
                initial begin c = new; c.set("x"); end
            endmodule
        )",
                       "nonblocking assignment to a class property");
    }
}

TEST_CASE("unsupported string constructs are rejected loudly") {
    SUBCASE("string module port") {
        check_rejected(R"(
            module sub(input string name);
            endmodule
            module m;
                string s;
                sub u(.name(s));
            endmodule
        )", "string module ports");
    }
    SUBCASE("string argument to a non-%s specifier") {
        check_rejected(R"(
            module m;
                string s;
                initial $display("%d", s);
            endmodule
        )", "requires %s");
    }
    // LRM 21.3.3 makes $sformat / $sformatf the exception to the literal-format
    // rule, so a runtime format is accepted (see the cases below). What stays
    // rejected is an argument the runtime descriptor cannot carry.
    SUBCASE("aggregate argument against a runtime $sformat format") {
        check_rejected(R"(
            module m;
                typedef struct { int a; int b; } pair_t;
                pair_t p;
                string s, f;
                initial begin f = "%p"; $sformat(s, f, 1, p); end
            endmodule
        )", "$sformat argument 4 is an unpacked struct");
    }
    SUBCASE("queue argument against a runtime $sformatf format") {
        check_rejected(R"(
            module m;
                int    q[$];
                string s, f;
                initial begin f = "%p"; s = $sformatf(f, q); end
            endmodule
        )", "$sformatf argument 2 is a queue");
    }
    SUBCASE("fixed unpacked array argument against a runtime $sformat format") {
        check_rejected(R"(
            module m;
                int    a[3];
                string s, f;
                initial begin f = "%p"; $sformat(s, f, a); end
            endmodule
        )", "$sformat argument 3 is a fixed unpacked array");
    }
    // Only $sformatf reaches Clotho with one: slang's SFormatFunction permits an
    // empty argument past the format, while the $sformat TASK rejects it outright.
    SUBCASE("empty argument against a runtime $sformatf format") {
        check_rejected(R"(
            module m;
                string s, f;
                initial begin f = "x"; s = $sformatf(f, , 1); end
            endmodule
        )", "$sformatf argument 2 is empty");
    }
    // slang admits any canBeStringLike format operand, which includes a byte
    // array -- whose characters live one per element, not packed, so there is no
    // LRM 6.16 conversion to reach for.
    SUBCASE("byte-array runtime $sformat format") {
        check_rejected(R"(
            module m;
                byte   ba[];
                string s;
                initial begin ba = new[3]; $sformat(s, ba, 1); end
            endmodule
        )", "$sformat format is a dynamic array");
    }
}

// -- A $sformat / $sformatf format that is not a string literal (LRM 21.3.3) --
//
// The clause is explicit that these two are the exception: "The format arguments
// to these tasks must be string literals ... The only exception is $sformat,
// whose second argument can be an expression of string data type." $sformatf is
// the same facility returning a string, so it takes the same format.
//
// Every expectation below was cross-checked against iverilog 13 and Verilator
// 5.050, which agree with each other on all of these shapes.

// The blocker that motivated this: Accellera UVM's uvm_phase.svh:1963 builds its
// jump-failure message from a four-piece concatenation of string literals. A
// concatenation is an integral expression of type bit[N] (LRM 5.9), not a string
// literal, but it IS a constant, so it folds to its text at compile time and takes
// the ordinary literal path (specifier validation included).
TEST_CASE("$sformat with a concatenated-literal format (the UVM shape)") {
    CHECK(run_capture(R"(
        module m;
            string s;
            initial begin
                $sformat(s, {"phase %s is neither a predecessor or successor of ",
                             "phase %s or is non-existant, so we cannot jump to it.  ",
                             "Phase control flow is now undefined so the simulation ",
                             "must terminate"}, "run", "main");
                $display("[%s]", s);
            end
        endmodule
    )") == "[phase run is neither a predecessor or successor of phase main or is "
           "non-existant, so we cannot jump to it.  Phase control flow is now "
           "undefined so the simulation must terminate]\n");
}

// LRM 21.3.3: "$sformat always interprets its second argument, and only its second argument, as a
// format string." A string literal after the format is a value, so it is bound to a specifier and
// not read as format text: "100%" would be an incomplete specifier. The same holds for a format
// that is a constant expression rather than a literal.
TEST_CASE("$sformat reads only its second argument as a format (LRM 21.3.3)") {
    CHECK(run_capture(R"(
        module m;
            string s;
            localparam string F = "x%s";
            initial begin
                $sformat(s, "%s", "100%");
                $display("[%s]", s);
                $sformat(s, "x%s", "100%");
                $display("[%s]", s);
                $sformat(s, F, "100%");
                $display("[%s]", s);
                $sformat(s, "%s-%s", "a", "b%");
                $display("[%s]", s);
            end
        endmodule
    )") == "[100%]\n[x100%]\n[x100%]\n[a-b%]\n");
}

// A conversion whose argument type does not match it is reconciled by the runtime
// exactly as build_format reconciles it in the IR: an integral under %e/%f/%g
// converts to real and a real under %d/%h/%b/%o rounds half away from zero into a
// signed 64-bit (LRM 21.2.1.2 -> 6.12.1), so -3.7 prints as -4 and as the 64-bit
// two's complement under %h.
TEST_CASE("runtime format reconciles a mismatched argument like the constant path") {
    CHECK(run_capture(R"(
        module m;
            string  s, f;
            real    r;
            integer i;
            initial begin
                i = -7;
                r = -3.7;
                $sformat(s, "%g|%f", i, i);
                $display("const [%s]", s);
                f = "%g|%f";
                $sformat(s, f, i, i);
                $display("dyn   [%s]", s);
                f = "%0d|%h";
                $sformat(s, f, r, r);
                $display("dyn   [%s]", s);
            end
        endmodule
    )") == "const [-7|-7.000000]\ndyn   [-7|-7.000000]\ndyn   [-4|fffffffffffffffc]\n");
}

// %p of a SINGULAR value is defined as that value "as [it] would [print]
// unformatted" (LRM 21.2.1.6's closing paragraph), which needs no aggregate
// machinery, so it works through a runtime format. It must print what a constant
// format prints: minimal decimal at the operand's own signedness, %g for a
// real, quotes around a string.
TEST_CASE("%p of a scalar, a real and a string through a runtime format") {
    CHECK(run_capture(R"(
        module m;
            string s, f, sv;
            real   r;
            initial begin
                sv = "qq";
                r  = 1.5;
                f  = "%p|%p|%p";
                $sformat(s, f, -3, r, sv);
                $display("[%s]", s);
                f = "%0p";
                $display("[%s]", $sformatf(f, sv));
            end
        endmodule
    )") == "[-3|1.5|\"qq\"]\n[\"qq\"]\n");
}

// LRM 21.3.3: a runtime format with too few or too many arguments issues a
// warning and continues execution for both $sformat and $sformatf.
TEST_CASE("runtime format warns and continues on argument count mismatch (LRM 21.3.3)") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            string    fmt, s;
            reg [7:0] v;
            initial begin
                fmt = "%0d";
                $sformat(s, fmt, 1, 2);
                $display("many:%s", s);
                fmt = "%0d %0d %0d";
                $sformat(s, fmt, 1);
                $display("few:%s", s);
                fmt = "%0d %0d";
                $display("f_few:%s", $sformatf(fmt, 7));
                fmt = "plain";
                $display("f_many:%s", $sformatf(fmt, 9));
                fmt = "%%";
                $display("ok:%s", $sformatf(fmt));
                fmt = "%0d";
                $sformat(v, fmt, 5, 6);
                $display("vec:%s", v);
            end
        endmodule
    )");
    CHECK(test::design_exit_code(run) == 0);
    CHECK(run.out == "many:1\nfew:1  \nf_few:7 \nf_many:plain\nok:%\nvec:5\n");
    auto count = [&](std::string_view needle) {
        size_t n = 0;
        for (size_t at = run.err.find(needle); at != std::string::npos; at = run.err.find(needle, at + needle.size())) {
            ++n;
        }
        return n;
    };
    CHECK(count("warning:") == 5u);
    CHECK(count("extra") == 3u);
    CHECK(count("more conversion specification") == 2u);
}

// $psprintf (a nonstandard tool alias for $sformatf, LRM 21.3.3) dispatches
// through the identical lowering -- slang models both via the same
// SFormatFunction class, differing only by the nonstandard-extension warning.
TEST_CASE("$psprintf is an alias for $sformatf") {
    CHECK(run_capture(R"(
        module m;
            string s;
            initial begin
                s = $psprintf("v=%0d h=%h s=%s", 42, 8'hab, "hi");
                $display("[%s] len=%0d", s, s.len());
            end
        endmodule
    )") == "[v=42 h=ab s=hi] len=14\n");
}

// `case` over a string selector. Not sanctioned by LRM 12.5 -- it words matching as
// `===`, which Table 11-1 bars on a string -- but not prohibited either, and read as
// content equality (6.16.9) because that is what `===` degenerates to on an operand
// with no x/z. See lower_case_string and docs/TODO.md. UVM needs it:
// uvm_string_to_verbosity dispatches `+UVM_VERBOSITY=` exactly this way.
//
// No oracle: iverilog 13 aborts compiling a string `case` (draw_eval_vec4
// assertion). Verilator 5.050 agrees with every expectation here.
TEST_CASE("case over a string selector matches on content") {
    const std::string out = run_capture(R"(
        module m;
            string s;
            initial begin
                s = "MEDIUM";
                case (s)
                    "LOW":    $display("1:low");
                    "MEDIUM": $display("1:medium");
                    default:  $display("1:other");
                endcase

                s = "zzz";
                case (s)
                    "LOW":   $display("2:low");
                    default: $display("2:default");
                endcase

                // A literal's NUL bytes are dropped where it becomes a string
                // (6.16), so this label IS "A" and matches -- there is no
                // zero-extension to a common width, which a string has no part in.
                s = "A";
                case (s)
                    "\000A": $display("3:nul-dropped");
                    default: $display("3:default");
                endcase

                s = "";
                case (s)
                    "":      $display("4:empty");
                    default: $display("4:default");
                endcase

                // First match wins (12.5), and a multi-label item is an OR.
                s = "b";
                case (s)
                    "a", "b": $display("5:set");
                    "b":      $display("5:later");
                    default:  $display("5:default");
                endcase

                // A label set through `inside` is the same comparison.
                s = "q";
                case (s) inside
                    "p", "q": $display("6:inside-set");
                    default:  $display("6:default");
                endcase
            end
        endmodule
    )");
    CHECK(out == "1:medium\n2:default\n3:nul-dropped\n4:empty\n5:set\n6:inside-set\n");
}

// A later label -- and any side effect in it -- must not be evaluated once an earlier
// item has matched (12.5's first-match chain), which is why the string path builds
// each predicate in the previous item's else region rather than all of them up front.
TEST_CASE("case over strings does not evaluate a later label after a match") {
    const std::string out = run_capture(R"(
        module m;
            int calls = 0;
            function automatic string tag();
                calls++;
                return "LATER";
            endfunction
            initial begin
                string s = "FIRST";
                case (s)
                    "FIRST": $display("matched first");
                    tag():   $display("matched later");
                    default: $display("default");
                endcase
                $display("calls=%0d", calls);
            end
        endmodule
    )");
    CHECK(out == "matched first\ncalls=0\n");
}

// `unique` keeps its 12.5.3 checks on the string path: the overlap report comes off
// the same per-item predicates the integral and real paths use. Two items match "X"
// here, so the statement runs the first and reports the overlap.
TEST_CASE("unique case over strings reports an overlap") {
    const test::DesignRun run = test::run_design_captured("module m;\n"
                                                          "    initial begin\n"
                                                          "        string s = \"X\";\n"
                                                          "        unique case (s)\n"
                                                          "            \"X\": $display(\"first\");\n"
                                                          "            \"X\": $display(\"second\");\n"
                                                          "        endcase\n"
                                                          "    end\n"
                                                          "endmodule\n");
    CHECK(run.out == "first\n");
    CHECK(run.err.find("unique") != std::string::npos);
}

// LRM 12.5: the case expression is evaluated once, before any item expression.
// An item that mutates the selector variable must not affect later comparisons.
TEST_CASE("case evaluates its selector once before any item expression") {
    const std::string out = run_capture(R"(
        module m;
            string s;
            int n;
            int calls = 0;

            function automatic string f(string x);
                s = "changed";
                return x;
            endfunction

            function automatic string sel_s();
                calls++;
                return "b";
            endfunction

            function automatic int fi(int x);
                n = 99;
                return x;
            endfunction

            function automatic int sel_i();
                calls++;
                return 2;
            endfunction

            initial begin
                s = "b";
                case (s)
                    f("a"), "b": $display("1:match");
                    default:     $display("1:default");
                endcase

                s = "b";
                unique case (s)
                    f("a"):  $display("2:bad");
                    "b":     $display("2:match");
                    default: $display("2:default");
                endcase

                s = "b";
                priority case (s)
                    f("a"):  $display("3:bad");
                    "b":     $display("3:match");
                    default: $display("3:default");
                endcase

                s = "b";
                case (s) inside
                    f("a"):  $display("4:bad");
                    "b":     $display("4:match");
                    default: $display("4:default");
                endcase

                calls = 0;
                case (sel_s())
                    "a":     $display("5:bad");
                    "b":     $display("5:match %0d", calls);
                    default: $display("5:default");
                endcase

                s = "b";
                case (1 ? s : "z")
                    f("a"), "b": $display("6:match");
                    default:     $display("6:default");
                endcase

                n = 2;
                case (n)
                    fi(1), 2: $display("7:match");
                    default:  $display("7:default");
                endcase

                n = 2;
                unique case (n)
                    fi(1):   $display("8:bad");
                    2:       $display("8:match");
                    default: $display("8:default");
                endcase

                n = 2;
                priority case (n)
                    fi(1):   $display("9:bad");
                    2:       $display("9:match");
                    default: $display("9:default");
                endcase

                n = 2;
                case (n) inside
                    fi(1):   $display("10:bad");
                    2:       $display("10:match");
                    default: $display("10:default");
                endcase

                calls = 0;
                case (sel_i())
                    1:       $display("11:bad");
                    2:       $display("11:match %0d", calls);
                    default: $display("11:default");
                endcase

                // A selector read in a loop reflects each iteration's value.
                for (int i = 0; i < 2; i++) begin
                    s = (i == 0) ? "a" : "b";
                    case (s)
                        "a": $display("12:a");
                        "b": $display("12:b");
                    endcase
                end
            end
        endmodule
    )");
    CHECK(out == "1:match\n2:match\n3:match\n4:match\n5:match 1\n6:match\n"
                 "7:match\n8:match\n9:match\n10:match\n11:match 1\n12:a\n12:b\n");
}

// -- A string in a wait, an event control and a sensitivity list (LRM 9.4.2, 9.4.3) --
//
// A string's value is its characters (LRM 6.16), so a store that leaves them as they
// were is no change and wakes nothing. All of these were refused. No oracle: iverilog
// 13 and Verilator 5.052 both fail to compile a wait or an event control on a string.

TEST_CASE("a string variable wakes what waits on its value") {
    constexpr std::string_view src = R"(
        module m;
          string s, t;
          int len, n;
          always_comb len = s.len();
          assign t = {s, "!"};
          always @(s) n++;
          initial begin
            #1;
            fork
              begin wait (s == "go"); $display("wait at %0t", $time); end
              begin @(s); $display("event at %0t s=%s", $time, s); end
              begin @(t); $display("net at %0t t=%s", $time, t); end
              begin @(len); $display("len at %0t %0d", $time, len); end
            join_none
            #1 s = "";
            #1 s = "ready";
            #1 s = "ready";
            #1 s = "go";
            #1 $display("end n=%0d", n);
          end
        endmodule
    )";
    // Storing "" over "" at 2 and "ready" over "ready" at 4 changes nothing. The
    // three woken at 3 run in no fixed order.
    const std::string out = run_capture(src);
    CHECK_MESSAGE(out.find("event at 3 s=ready\n") != std::string::npos, out);
    CHECK_MESSAGE(out.find("net at 3 t=ready!\n") != std::string::npos, out);
    CHECK_MESSAGE(out.find("len at 3 5\n") != std::string::npos, out);
    CHECK_MESSAGE(out.find("wait at 5\n") != std::string::npos, out);
    CHECK_MESSAGE(out.ends_with("end n=2\n"), out);
}

TEST_CASE("a string member, a string array element and a nonblocking string store wake a wait") {
    constexpr std::string_view src = R"(
        module m;
          typedef struct { int n; string name; } rec_t;
          rec_t  r, whole, from;
          string names [2];
          string nb;
          initial begin
            fork
              begin wait (r.name == "x"); $display("member at %0t", $time); end
              begin wait (names[1] == "y"); $display("element at %0t", $time); end
              begin wait (nb == "z"); $display("nonblocking at %0t", $time); end
              begin wait (whole.name == "w"); $display("whole at %0t", $time); end
            join_none
            from = '{1, "w"};
            #1 r.name = "x";
            #1 names[1] = "y";
            #1 nb <= "z";
            #1 whole = from;
            #1 $display("end");
          end
        endmodule
    )";
    CHECK(run_capture(src) == "member at 1\nelement at 2\nnonblocking at 3\nwhole at 4\nend\n");
}

// What a function reads is what a wait on it depends on (LRM 9.4.2), a string
// variable included, and `@` over a string expression compares its characters.
TEST_CASE("a function that reads a string variable is waited on through it") {
    constexpr std::string_view src = R"(
        module m;
          string mode;
          function bit armed(); return mode == "armed"; endfunction
          function string tag(); return {mode, "/"}; endfunction
          initial begin
            fork
              begin wait (armed()); $display("armed at %0t", $time); end
              begin @(tag()); $display("tag at %0t %s", $time, tag()); end
            join_none
            #1 mode = "idle";
            #1 mode = "armed";
            #1 $display("end");
          end
        endmodule
    )";
    CHECK(run_capture(src) == "tag at 1 idle/\narmed at 2\nend\n");
}

// `x = {x, "!"}` builds its result in the target in place, which leaves no old value
// to compare the new one with; a target something waits on takes the ordinary store.
TEST_CASE("a concatenation stored into a waited-on string wakes the wait") {
    constexpr std::string_view src = R"(
        module m;
          class C; string s; endclass
          C c = new;
          string v;
          task automatic append(ref string x); x = {x, "!"}; endtask
          initial begin
            fork
              begin wait (v == "a!"); $display("variable at %0t", $time); end
              begin wait (c.s == "b!"); $display("property at %0t", $time); end
              begin wait (v == "a!!"); $display("ref variable at %0t", $time); end
              begin wait (c.s == "b!!"); $display("ref property at %0t", $time); end
            join_none
            v = "a";
            c.s = "b";
            #1 v = {v, "!"};
            #1 c.s = {c.s, "!"};
            #1 append(v);
            #1 append(c.s);
            #1 $display("end");
          end
        endmodule
    )";
    CHECK(run_capture(src) == "variable at 1\nproperty at 2\nref variable at 3\nref property at 4\nend\n");
}

// The writers that are not an assignment: each sits inside the same compare of the
// characters before and after.
TEST_CASE("string methods and system tasks that write a string wake a wait on it") {
    constexpr std::string_view src = R"(
        module m;
          string s = "abc";
          string names [3];
          string q [$];
          initial begin
            fork
              begin wait (s == "xbc"); $display("putc at %0t", $time); end
              begin wait (s == "n=7"); $display("sformat at %0t", $time); end
              begin wait (s == "42"); $display("itoa at %0t", $time); end
              begin wait (s == "tok"); $display("sscanf at %0t", $time); end
              begin wait (names[0] == "a" && names[2] == "c"); $display("pattern at %0t", $time); end
              begin wait (names[0] == "c"); $display("reverse at %0t", $time); end
              begin wait (q.size() == 1 && q[0] == "z"); $display("queue at %0t", $time); end
            join_none
            #1 s.putc(0, "x");
            #1 $sformat(s, "n=%0d", 7);
            #1 s.itoa(42);
            #1 void'($sscanf("tok rest", "%s", s));
            #1 names = '{"a", "b", "c"};
            #1 names.reverse();
            #1 q.push_back("z");
            #1 $display("end");
          end
        endmodule
    )";
    CHECK(run_capture(src) == "putc at 1\nsformat at 2\nitoa at 3\nsscanf at 4\npattern at 5\n"
                              "reverse at 6\nqueue at 7\nend\n");
}

// LRM 10.6.2: a force overrides a procedural assignment until the release. The task still
// runs and returns what it read.
TEST_CASE("system task output arguments: a forced variable keeps its value") {
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".dat")).generic_string();
    const std::string src = R"(
module t;
  logic [15:0] v;
  int rc, fd;
  initial begin
    fd = $fopen(")" + path + R"(", "w"); $fwrite(fd, "ABCD7 "); $fclose(fd);
    fd = $fopen(")" + path + R"(", "r");
    force v = 16'h0011;
    $sformat(v, "AB");                  $display("%h", v);
    $swrite(v, "AB");                   $display("%h", v);
    rc = $ferror(fd, v);                $display("%h", v);
    rc = $sscanf("99", "%h", v);        $display("%h %0d", v, rc);
    rc = $sscanf("99", "%h", v[15:8]);  $display("%h %0d", v, rc);
    rc = $fgets(v, fd);                 $display("%h %0d", v, rc);
    rc = $fread(v, fd);                 $display("%h %0d", v, rc);
    rc = $fscanf(fd, "%h", v);          $display("%h %0d", v, rc);
    release v;
    rc = $sscanf("99", "%h", v);        $display("%h %0d", v, rc);
  end
endmodule
)";
    CHECK(run_capture(src) == R"(0011
0011
0011
0011 1
0011 1
0011 2
0011 2
0011 1
0099 1
)");
    std::remove(path.c_str());
}

// LRM 21.3.3: "Character ordering of the unpacked array is from left bound to right bound",
// by the rules of 5.9: "If the size differs, it is left justified."
TEST_CASE("system task output arguments: an unpacked array of byte") {
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".dat")).generic_string();
    const std::string src = R"(
module t;
  byte up [0:3], down [3:0], two [0:1];
  int rc, fd;
  initial begin
    $sformat(up, "abcd");  $display("%p", up);
    $sformat(down, "abcd"); $display("%0d %0d", down[3], down[0]);
    $swrite(up, "ab");     $display("%p", up);
    $sformat(two, "abc");  $display("%p", two);
    fd = $fopen(")" + path + R"(", "w"); $fwrite(fd, "abcde\n"); $fclose(fd);
    fd = $fopen(")" + path + R"(", "r");
    rc = $fgets(up, fd);   $display("%0d %p", rc, up);
    rc = $fgets(up, fd);   $display("%0d %p", rc, up);
    rc = $fgets(up, fd);   $display("%0d %p", rc, up);
  end
endmodule
)";
    CHECK(run_capture(src) == R"('{97, 98, 99, 100}
97 100
'{97, 98, 0, 0}
'{97, 98}
4 '{97, 98, 99, 100}
2 '{101, 10, 0, 0}
0 '{101, 10, 0, 0}
)");
    std::remove(path.c_str());
}

// LRM 11.4.12, 6.16.2.
TEST_CASE("a character of a string in a concatenation target") {
    CHECK(run_capture(R"(
module t;
  string s = "abc";
  logic [7:0] v;
  initial begin
    {s[0], v} = "XY";      $display("%s %s", s, v);
    {v, {s[1], s[2]}} = "123"; $display("%s %s", s, v);
    {s[0], v} += 16'h0101; $display("%s %s", s, v);
    {>>{s[2], v}} = "QR"; $display("%s %s", s, v);
  end
endmodule
)") == "Xbc Y\nX23 1\nY23 2\nY2Q R\n");
    const LowerResult r = lower_text("module t; string s; logic [7:0] v; initial {s[0], v} <= 16'h4142; endmodule\n");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("nonblocking assignment to a string is not supported") != std::string::npos);
}

// LRM 7.4.5: a slice is an unpacked array, whose elements out of range take no write.
TEST_CASE("system task output arguments: a slice of an array of byte") {
    CHECK(run_capture(R"(
module t;
  byte d[], f[0:4];
  int i = 1;
  function automatic void in_frame();
    byte e[] = new[3];
    $swrite(e[0:1], "pq"); $display("%p", e);
  endfunction
  initial begin
    d = new[4];
    $sformat(d[1:2], "xyz");   $display("%p", d);
    $sformat(d[i+:2], "a");    $display("%p", d);
    $sformat(d[3+:2], "mn");   $display("%p", d);
    $sformat(f[1:2], "xy");    $display("%p", f);
    $sformat(f[i+2+:2], "ab"); $display("%p", f);
    in_frame();
  end
endmodule
)") == "'{0, 120, 121, 0}\n'{0, 97, 0, 0}\n'{0, 97, 0, 109}\n'{0, 120, 121, 0, 0}\n'{0, 120, 121, 97, 98}\n"
       "'{112, 113, 0}\n");
}

TEST_CASE("system task output arguments: an assignment pattern of an array of byte") {
    CHECK(run_capture(R"(
module t;
  typedef byte U[3];
  byte a, b, c;
  initial begin
    $sformat(U'{a, b, c}, "xy"); $display("%0d %0d %0d", a, b, c);
    $swrite(U'{c, b, a}, "xyz"); $display("%0d %0d %0d", a, b, c);
  end
endmodule
)") == "120 121 0\n122 121 120\n");
}

TEST_CASE("system task output arguments: a queue or dynamic array of byte is rejected") {
    for (const char* target : { "byte t[$];", "byte t[];" }) {
        CAPTURE(target);
        const LowerResult r =
          lower_text(std::string("module m; ") + target + " initial $sformat(t, \"ab\"); endmodule\n");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("into a dynamic array or queue of byte is not supported") != std::string::npos);
    }
}

// A NUL read from a file is a character of the array (LRM 5.9), unlike of a string (6.16).
TEST_CASE("system task output arguments: $fgets keeps a NUL in an array of byte") {
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".dat")).generic_string();
    const std::string src = R"(
module t;
  byte up [0:3];
  int rc, fd;
  initial begin
    fd = $fopen(")" + path + R"(", "w"); $fwrite(fd, "%c%c%c", 8'd97, 8'd0, 8'd98); $fclose(fd);
    fd = $fopen(")" + path + R"(", "r");
    rc = $fgets(up, fd); $display("%0d %p", rc, up);
  end
endmodule
)";
    CHECK(run_capture(src) == "3 '{97, 0, 98, 0}\n");
    std::remove(path.c_str());
}

// LRM 10.6.2, 9.4.3.
TEST_CASE("system task output arguments: a forced string, a forced concatenation operand, a waiter") {
    CHECK(run_capture(R"(
module t;
  string s;
  logic [7:0] a, b;
  byte up [0:3];
  int rc;
  initial begin
    force a = 8'haa;
    rc = $sscanf("ff12", "%h", {a, b}); $display("%h %h %0d", a, b, rc);
    #1 $sformat(up, "abcd");
  end
  initial begin
    wait (up[1] == "b"); $display("woke %0t", $time);
  end
endmodule
)") == "aa 12 1\nwoke 1\n");
}

TEST_CASE("system task output arguments: a concatenation (LRM 11.4.12)") {
    CHECK(run_capture(R"(
module t;
  logic [7:0] a, b;
  int rc;
  initial begin
    rc = $sscanf("ff12", "%h", {a, b}); $display("%h %h", a, b);
    $sformat({a, b}, "xy");             $display("%h %h", a, b);
  end
endmodule
)") == "ff 12\n78 79\n");
}

// A select, member or odd-width output argument is stored as an assignment to it would be.
// $sformat carries the target shapes; every other task has one row per path of its own.
TEST_CASE("system task output arguments: a select, a member or an odd-width variable") {
    // generic_string(): a Windows path's backslashes would read as escapes in the literal.
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".dat")).generic_string();
    const std::string src = R"(
module t;
  logic [15:0] v;
  bit   [15:0] two;
  logic [11:0] w;
  struct packed { logic [3:0] a; logic [11:0] b; } s;
  logic [15:0] m [0:3];
  integer i = 2, rc, fd, c;
  initial begin
    v = 16'hA5A5; $sformat(v[3], "A");      $display("%b", v);
    v = 16'hA5A5; $sformat(v[i+:8], "k");   $display("%b", v);
    m[i] = 16'hA5A5; $sformat(m[i][7:0], "X"); $display("%h", m[i]);
    s = 16'hA5A5; $sformat(s.b, "ABC");     $display("%b", s);
    $sformat(w, "AB");                      $display("%b", w);

    fd = $fopen(")" + path +
                            R"(", "w"); $fwrite(fd, "AB"); $fclose(fd);
    fd = $fopen(")" + path +
                            R"(", "r");
    v = 16'hA5A5; rc = $fgets(v[7:0], fd);  $display("%0d %b", rc, v);
    $rewind(fd);
    v = 16'hA5A5; rc = $fread(v[11:4], fd); $display("%0d %b", rc, v);
    c = $fgetc(fd);
    v = 16'hA5A5; rc = $ferror(fd, v[7:0]); $display("%0d %b", rc, v);
    w = 12'hABC; rc = $ferror(fd, w);       $display("%0d %b", rc, w);

    v = 16'hA5A5; rc = $sscanf("123", "%h", v[7:0]); $display("%0d %h", rc, v);
    // Only the conversions that ran are assigned (LRM 21.3.4.3): the second target
    // must not write back what the first just stored.
    v = 16'hA5A5; rc = $sscanf("1 q", "%h %h", v[7:0], v[11:4]); $display("%0d %h", rc, v);
    v = 16'hA5A5; rc = $sscanf("1 q", "%h %h", v, v[7:0]);       $display("%0d %h", rc, v);

    // A z digit reaches a 4-state select; a 2-state select takes it as 0 (LRM 6.3.1).
    v = 16'hA5A5; rc = $sscanf("1z", "%h", v[7:0]);   $display("%0d %b", rc, v);
    two = 16'hA5A5; rc = $sscanf("1z", "%h", two[11:4]); $display("%0d %b", rc, two);
  end
endmodule
)";
    CHECK(run_capture(src) == R"(1010010110101101
1010010110101101
a558
1010001001000011
000101000010
1 1010010101000001
1 1010010000010101
0 1010010100000000
0 000000000000
1 a523
1 a501
1 0001
1 101001010001zzzz
1 1010000100000101
)");
    std::remove(path.c_str());
}

// Only string literals, and concatenations, replications and `?:` of nothing else, convert to a
// string without a cast (6.16, Table 6-9). An operator treats a literal as a number (11.10).
TEST_CASE("a number does not convert to a string without a cast") {
    struct Row {
        std::string_view stmt;
        std::string_view needle;
    };
    constexpr std::string_view assign = "no implicit conversion";
    constexpr std::string_view binary = "invalid operands to binary expression";
    constexpr std::string_view common = "is not comparable to common type";
    for (const Row row : { Row{ R"(s = "a" ^ "b";)", assign },
                           Row{ R"(s = -"a";)", assign },
                           Row{ R"(s = c ? ("a" ^ "b") : "c";)", assign },
                           Row{ R"(s = c ? "a" : 8'h41;)", assign },
                           Row{ R"(s = {8'h41, "c"};)", assign },
                           Row{ R"(s = {"a" ^ "b", "c"};)", assign },
                           Row{ R"(if (s == ("a" ^ "b")) ;)", binary },
                           Row{ R"(if (s == ~"a") ;)", binary },
                           Row{ R"(if (s == ("a" == "a")) ;)", binary },
                           Row{ R"(if (s == (c ? ("a" == "b") : "c")) ;)", binary },
                           Row{ R"(if (s == (c ? "ab" : 16'd5)) ;)", binary },
                           Row{ R"(case (s) "a" | "b": ; default: ; endcase)", common },
                           Row{ R"(if (s inside {["a" : !"b"]}) ;)", common },
                           Row{ R"(if (s inside {["a" : 8'h7a]}) ;)", common },
                           Row{ R"(if (s inside {["a" +/- "c"]}) ;)", common },
                           Row{ R"(case (s) inside ["a" +%- "b"]: ; default: ; endcase)", common },
                           Row{ R"(if (s inside {[s +/- "c"]}) ;)", "invalid bounds in value range" },
                           Row{ R"($display({s, "0" + n});)", "cannot mix strings and integers" } }) {
        const LowerResult r =
          lower_text(std::format("module m; string s; bit c; int n; initial begin {} end endmodule", row.stmt));
        INFO(row.stmt);
        clotho::test::check_error(r, ErrorReason::Illegal, row.needle);
    }
}

// A deliberate departure from 6.16 (docs/lrm/1012.md): beside a string, a 2-state 8-bit value
// converts as `string'(c)` does, so a zero adds no character.
TEST_CASE("a 2-state byte converts to a string beside one, and a constant agrees with run time") {
    constexpr std::string_view src = R"(
        module m;
            typedef byte char_t;
            typedef byte unsigned uchar_t;
            class C;
                byte member = "m";
            endclass
            parameter byte P = "p";
            localparam byte ZERO = 0, HIGH = -56;
            localparam string A = "a";
            localparam string FOLDED = {A, P, ZERO, HIGH};
            byte c = "b", zero = 0, high = -56;
            byte unsigned u = "u";
            char_t d = "d";
            uchar_t e = "e";
            byte arr[2] = '{"q", "r"};
            struct packed { char_t x, y; } pair = '{"x", "y"};
            byte q[$] = '{"z"};
            string s = "a", t, in = "abc", out, back;
            int n = 2;
            C obj = new;
            bit x = 1;
            bit [7:0] b8 = "h";
            bit signed [7:0] sb8 = "i";
            bit [1:0][3:0] vec = "j";
            struct packed { bit [3:0] hi, lo; } ps = "k";
            var bit [0:7] two = "l";
            bit [15:0] w = "no";
            logic [7:0] l8 = "v";

            function byte f();
                return "f";
            endfunction

            initial begin
                t = {s, c};            $display(t);
                t = {c, s};            $display(t);
                t = {s, u, d, e};      $display(t);
                t = {s, s[0], s.getc(0)};  $display(t);
                t = {s, arr[1], pair.y, obj.member, f(), P, m.c};  $display(t);
                t = {s, byte'(98), q.pop_front()};  $display(t);
                t = {s, b8, sb8, vec, ps, two};  $display(t);
                t = {s, 8'h62, w[15:8], w[7 -: 8]};  $display(t);
                t = {s, x ? c : d, c + c - c, (c = "g")};  $display(t);
                c = "b";
                t = {s, {c}, {w[15:12], w[3:0]}, byte'(l8)};  $display(t);
                t = {s, zero};         $display("%s %0d", t, t.len());
                t = {2{s, c}};         $display(t);
                t = {n{s, c}};         $display(t);
                t = {s, {s, c}};       $display(t);
                foreach (in[i]) begin
                    out = {out, in[i]};
                    back = {in[i], back};
                end
                $display("%s %s", out, back);
                t = {"a", c == "b" ? s : "n", c};  $display(t);
                t = {s, P, zero, high};
                $display("%0d %0d %0d %0d", FOLDED.len(), t.len(), FOLDED == t, t[2] == high);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "ab\n"
                              "ba\n"
                              "aude\n"
                              "aaa\n"
                              "arymfpb\n"
                              "abz\n"
                              "ahijkl\n"
                              "abno\n"
                              "abbg\n"
                              "abov\n"
                              "a 1\n"
                              "abab\n"
                              "abab\n"
                              "aab\n"
                              "abc cba\n"
                              "aab\n"
                              "3 3 1 1\n");
}

TEST_CASE("each 8-bit operand beside a string is warned about") {
    const LowerResult r = lower_text(R"(
        module m;
            string s, t;
            byte c, d;
            initial t = {s, c, "x", string'(d), 8'h64};
        endmodule
    )");
    INFO(r.diagnostic_text());
    CHECK(r.ok);
    CHECK(test::count_of_text(r.diagnostic_text(), "is not standard SystemVerilog (IEEE 1800 6.16)") == 2);
    CHECK(test::count_of_text(r.diagnostic_text(), "string-byte-concat") == 2);
}

// Only 2-state 8-bit values are taken: nothing 4-state, of another width, or of an enum type.
TEST_CASE("another integral operand beside a string needs a cast") {
    constexpr std::string_view mix = "cannot mix strings and integers";
    struct Row {
        std::string_view stmt;
        std::string_view needle;
    };
    for (const Row row : { Row{ "t = {s, i};", mix },
                           Row{ "t = {s, l8};", mix },
                           Row{ "t = {s, sl8};", mix },
                           Row{ "t = {s, pl};", mix },
                           Row{ "t = {s, 8'b0x};", mix },
                           Row{ "t = {s, LP};", mix },
                           Row{ "t = {s, b7};", mix },
                           Row{ "t = {s, b9};", mix },
                           Row{ "t = {s, b16};", mix },
                           Row{ "t = {s, 98};", mix },
                           Row{ "t = {s, en};", mix },
                           Row{ "t = {s, {c, c}};", mix },
                           Row{ "t = {s, {2{c}}};", mix },
                           Row{ "t = {s, {0{c}}};", mix },
                           Row{ "t = {s, x ? c : l8};", mix },
                           Row{ "t = {s, l ? c : c};", mix },
                           Row{ "t = {s, c + 1};", mix },
                           Row{ "t = {c, c};", "no implicit conversion" },
                           Row{ "t = c;", "no implicit conversion" },
                           Row{ "if (s == c) ;", "invalid operands to binary expression" },
                           Row{ R"({s, c} = "ab";)", "expression is not assignable" } }) {
        const LowerResult r = lower_text(std::format("module m; "
                                                     "typedef enum byte {{ A = 65 }} e_t; "
                                                     "string s, t; bit x; logic l; int i; byte c; e_t en; "
                                                     "logic [7:0] l8; logic signed [7:0] sl8; "
                                                     "struct packed {{ logic [7:0] m; }} pl; "
                                                     "bit [6:0] b7; bit [8:0] b9; bit [15:0] b16; "
                                                     "localparam LP = 8'h62; "
                                                     "initial begin {} end endmodule",
                                                     row.stmt));
        INFO(row.stmt);
        clotho::test::check_error(r, ErrorReason::Illegal, row.needle);
    }
}

TEST_CASE("string literals stay strings through replication, ?: and a cast") {
    constexpr std::string_view src = R"(
        module m;
            string s = "aa";
            byte b = "b";
            bit c = 1;
            initial begin
                $display(s == {2{"a"}});
                s = "ab";
                $display(s == (c ? "ab" : "cd"));
                s = "\003";
                $display(s == string'("a" ^ "b"));
                $display(b inside {["a" +/- "\001"]});
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1\n1\n1\n1\n");
}

// LRM 6.16: a string value cannot contain "\0", including results folded by $sformatf.
TEST_CASE("constant $sformatf drops NUL characters") {
    constexpr std::string_view src = R"(
        module t;
            localparam string P  = $sformatf("a%cb", 8'h0);
            localparam int    PL = P.len();
            localparam string E  = $sformatf("%c", 8'h0);
            localparam int    EL = E.len();
            localparam string U  = $sformatf("a%ub", 32'h0);
            localparam int    UL = U.len();
            localparam string OK = $sformatf("a%cb", 8'h41);
            localparam int    OL = OK.len();
            initial $display("%0d %0d %0d %0d %0d %0d %s %0d", P.len(), PL, E.len(), EL, U.len(), UL, OK, OL);
        endmodule
    )";
    CHECK(run_capture(src) == "2 2 0 0 2 2 aAb 3\n");
}

// LRM 6.16.9, 5.7.1: a leading x or z digit also fills the bits to its left, at run time as in a
// constant.
TEST_CASE("atohex and its kin extend a leading x or z digit") {
    CHECK(run_capture(R"(
        module t;
            localparam string SX = "x", SZ = "z1", SL = "0x1", SF = "xx111111";
            localparam integer X = SX.atohex(), Z = SZ.atobin(), L = SL.atohex(), F = SF.atohex(), O = SZ.atooct();
            string s; integer a, b, c, d, e;
            initial begin
                s = "x"; a = s.atohex(); s = "z1"; b = s.atobin(); e = s.atooct();
                s = "0x1"; c = s.atohex(); s = "xx111111"; d = s.atohex();
                $display("%h %b %h %h %o", a, b, c, d, e);
                $display("%0d", {a, b, c, d, e} === {X, Z, L, F, O});
            end
        endmodule
    )") == "xxxxxxxx zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz1 000000x1 xx111111 zzzzzzzzzz1\n1\n");
}

// LRM 21.3.3: only the first argument of $sformatf is a format.
TEST_CASE("a string literal after the format of $sformatf is a value") {
    CHECK(run_capture(R"(
        module t;
            localparam string F = "%s|%0d";
            initial begin
                $display("[%s]", $sformatf("%s-%s", "a%d", "100%"));
                $display("[%s]", $sformatf(F, "50%", 7));
            end
        endmodule
    )") == "[a%d-100%]\n[50%|7]\n");
}

// LRM 9.4.2, 6.16.2: the wait is on the value of the bit. The process that watches it has no frame,
// though the fork child around the wait has one.
TEST_CASE("a fork child waits for a bit of a string character") {
    CHECK(run_capture(R"(
        module t;
            string s = "AB";
            initial begin
                fork
                    begin @(s[0][0]); $display("woke %0t", $time); end
                    begin #1 s[0][3] = 1; #1 s[0][0] = 0; end
                join
                $display("%s", s);
            end
        endmodule
    )") == "woke 2\nHB\n");
}
