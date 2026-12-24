#include <doctest/doctest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// A fresh dump path per run so cases (which ctest may run in parallel processes)
// never collide.
std::string unique_path() {
    // generic_string(): the result is spliced into a $dumpfile() string
    // literal, where a Windows path's backslashes would read as escapes.
    return (std::filesystem::temp_directory_path() / (test::detail::unique_stem() + ".vcd"))
      .generic_string();
}

// JIT-run a design and return the VCD it wrote. The source must open its dump with
// $dumpfile("OUT.vcd"); the token is rewritten to a unique path. stdout ($display)
// is discarded so a design's prints do not pollute the test log.
std::string run_vcd(std::string source, ir::SimulationConfig config = {}) {
    const std::string path = unique_path();
    const auto        tok  = source.find("OUT.vcd");
    REQUIRE(tok != std::string::npos);
    source.replace(tok, std::string_view("OUT.vcd").size(), path);

    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    std::FILE* null = std::fopen("/dev/null", "w");
    if (null != nullptr) {
        dup2(fileno(null), fileno(stdout));
    }

    ir::run_jit(*r.module, nullptr, config);

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);
    if (null != nullptr) {
        std::fclose(null);
    }

    std::ifstream in(path);
    REQUIRE(in.good());
    std::stringstream ss;
    ss << in.rdbuf();
    std::remove(path.c_str());
    return ss.str();
}

// The value-change body: everything after $enddefinitions.
std::string body_of(const std::string& vcd) {
    const auto pos = vcd.find("$enddefinitions");
    REQUIRE(pos != std::string::npos);
    return vcd.substr(vcd.find('\n', pos) + 1);
}

// The body without the lines that open and close a section (LRM 21.7.2.3), for a test
// about values and times rather than about the dump tasks.
std::string changes_of(const std::string& vcd) {
    std::istringstream in(body_of(vcd));
    std::string        out;
    for (std::string line; std::getline(in, line);) {
        if (!line.starts_with("$")) {
            out += line + "\n";
        }
    }
    return out;
}

bool contains(const std::string& hay, std::string_view needle) {
    return hay.find(needle) != std::string::npos;
}

// The header's scopes and variables, one per line, without the identifier codes
// the writer picks: `$var reg 1 ! clk $end` reads `reg 1 clk`.
std::string declarations(const std::string& vcd) {
    std::istringstream in(vcd.substr(0, vcd.find("$enddefinitions")));
    std::string        line;
    std::string        out;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string        tag, a, b, c, d;
        words >> tag;
        if (tag == "$scope") {
            words >> a >> b;
            out += "scope " + b + "\n";
        } else if (tag == "$upscope") {
            out += "upscope\n";
        } else if (tag == "$var") {
            words >> a >> b >> c >> d;
            out += a + " " + b + " " + d + "\n";
        }
    }
    return out;
}

// The variables each scope of the header holds directly, keyed by the scope's
// path of `<type> <name>` steps (`module tb/begin named`) and sorted, so a case
// pins which scope declares a variable and not the order the writer lists them.
// A variable reads `reg 32 p`.
std::map<std::string, std::set<std::string>> scope_vars(const std::string& vcd) {
    std::istringstream                           in(vcd.substr(0, vcd.find("$enddefinitions")));
    std::string                                  line;
    std::vector<std::string>                     path;
    std::map<std::string, std::set<std::string>> out;
    const auto                                   here = [&] {
        std::string key;
        for (const std::string& step : path) {
            key += (key.empty() ? "" : "/") + step;
        }
        return key;
    };
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string        tag, a, b, c, d;
        words >> tag;
        if (tag == "$scope") {
            words >> a >> b;
            path.push_back(a + " " + b);
        } else if (tag == "$upscope") {
            path.pop_back();
        } else if (tag == "$var") {
            words >> a >> b >> c >> d;
            out[here()].insert(a + " " + b + " " + d);
        }
    }
    return out;
}

} // namespace

TEST_CASE("vcd: scalar + vector value changes, with no-change suppression") {
    // A clock and a counter. Registration order (clk, count, next) fixes the
    // identifier codes !/"/#. $finish at #38 lands between edges, so the trace ends
    // cleanly at the #35 posedge with no same-time race at the boundary.
    const std::string src = R"(
        module top;
          reg clk = 0;
          reg [3:0] count = 0;
          wire [3:0] next = count + 1;
          always #5 clk = ~clk;
          always @(posedge clk) count <= next;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #38 $finish;
          end
        endmodule
    )";
    const std::string body = changes_of(run_vcd(src));

    // The full trace is deterministic. Note the compressed vectors (b100, not
    // b0100) and that #10/#20/#30 carry only the clock edge — count/next did not
    // change, so they are not re-emitted (LRM §21.7: one settled value per time).
    const std::string expected =
      "#0\n0!\nb0 \"\nb1 #\n"
      "#5\n1!\nb1 \"\nb10 #\n"
      "#10\n0!\n"
      "#15\n1!\nb10 \"\nb11 #\n"
      "#20\n0!\n"
      "#25\n1!\nb11 \"\nb100 #\n"
      "#30\n0!\n"
      "#35\n1!\nb100 \"\nb101 #\n";
    CHECK(body == expected);
}

TEST_CASE("vcd: header declares scopes, vars, and a timescale") {
    const std::string src = R"(
        `timescale 1ns/1ps
        module top;
          reg a = 0;
          reg [7:0] bus = 0;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(contains(vcd, "$timescale\n\t1ns\n$end"));
    CHECK(contains(vcd, "$scope module top $end"));
    CHECK(contains(vcd, "$var reg 1 ! a $end"));
    CHECK(contains(vcd, "$var reg 8 \" bus $end"));
    CHECK(contains(vcd, "$upscope $end"));
    CHECK(contains(vcd, "$enddefinitions $end"));
}

TEST_CASE("vcd: x and z render per bit") {
    // r is an uninitialized reg (x); w is an undriven 4-state net (z, LRM 6.6).
    const std::string src = R"(
        module top;
          reg [1:0] r;
          wire [1:0] w;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 $finish;
          end
        endmodule
    )";
    const std::string body = body_of(run_vcd(src));
    // 2-bit all-x compresses to "x", all-z to "z".
    CHECK(contains(body, "bx "));
    CHECK(contains(body, "bz "));
}

// LRM 21.7.2.2, Table 21-8: a reader left-extends a shortened vector with its
// leftmost digit when that is x or z, and with 0 otherwise. So leading zeros may be
// dropped only down to a 1 (Table 21-9: 0010 as b10); before an x or a z one 0 stays
// (Table 21-9: 0X10 as b0X10). Expected forms from those tables.
TEST_CASE("vcd: leading zeros before an x or z keep one zero") {
    const std::string src = R"(
        module top;
          reg [3:0] a;
          reg [3:0] b;
          reg [7:0] c;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 a = 4'b0x10; b = 4'b00z1; c = 8'b0000_0010;
            #1 $finish;
          end
        endmodule
    )";
    const std::string body = body_of(run_vcd(src));
    CHECK(contains(body, "b0x10 "));
    CHECK(contains(body, "b0z1 "));
    CHECK(contains(body, "b10 "));
}

TEST_CASE("vcd: nested instance hierarchy nests $scope/$upscope") {
    const std::string src = R"(
        module sub(input wire clk, output reg [2:0] q);
          initial q = 0;
          always @(posedge clk) q <= q + 1;
        endmodule
        module top;
          reg clk = 0;
          wire [2:0] q;
          sub u1(.clk(clk), .q(q));
          always #5 clk = ~clk;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #12 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    // top scope contains a nested u1 scope, each closed by its own $upscope.
    const auto top    = vcd.find("$scope module top $end");
    const auto u1     = vcd.find("$scope module u1 $end");
    const auto enddef = vcd.find("$enddefinitions");
    REQUIRE(top != std::string::npos);
    REQUIRE(u1 != std::string::npos);
    CHECK(top < u1);
    CHECK(u1 < enddef);
    CHECK(contains(vcd, "$var reg 3 "));   // u1.q, a 3-bit reg
}

TEST_CASE("vcd: storage the compiler adds is not dumped") {
    // $dumpvars dumps the variables of the model (LRM 21.7.1.2), and automatic
    // variables are not dumped (21.7.5). A repeat count (12.7.2), a task
    // argument copy, a net's driver contributions, a force, an assertion's
    // sampled history and automaton, a cover count and a clocking block's samples
    // and drives are kept by the compiler; none of them is a declared variable.
    const std::string src = R"(
        `timescale 1ns/1ps
        module counter(input logic clk, rst, output logic [7:0] count);
          always_ff @(posedge clk)
            if (rst) count <= '0;
            else     count <= count + 1;
        endmodule
        module tb;
          logic clk = 0, rst = 1;
          logic [7:0] count;
          logic [3:0] a = 0;
          wire w;
          assign w = a[0];
          assign w = a[1];
          wire #1 dw = a[2];
          logic [31:0] y;
          counter dut(.*);
          task automatic t(input int x, output int r); r = x + 1; endtask
          default clocking @(posedge clk); input a; endclocking
          clocking cb @(posedge clk); input a; output rst; endclocking
          a1: assert property (@(posedge clk) a != 0 |-> $past(a) != 4'hf);
          c1: cover property (@(posedge clk) a == 1);
          always #5 clk = ~clk;
          initial begin
            automatic int k = 1;
            fork #1 k = 2; join_none
          end
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            @(negedge clk) rst = 0;
            repeat (3) @(negedge clk) a = a + 1;
            t(a, y);
            force dw = 1'b0;
            #3 release dw;
            $finish;
          end
        endmodule
    )";
    CHECK(declarations(run_vcd(src)) == "scope tb\n"
                                        "reg 1 clk\n"
                                        "reg 1 rst\n"
                                        "reg 8 count\n"
                                        "reg 4 a\n"
                                        "wire 1 w\n"
                                        "wire 1 dw\n"
                                        "reg 32 y\n"
                                        "scope dut\n"
                                        "wire 1 clk\n"
                                        "wire 1 rst\n"
                                        "reg 8 count\n"
                                        "upscope\n"
                                        "upscope\n");
}

TEST_CASE("vcd: a named block's variables dump in its own begin scope") {
    // 21.7.2.1: a named block is a `begin` scope, and 21.7.5 puts the variables
    // declared in begin-end blocks inside it, nested blocks included.
    const std::string src = R"(
        module tb;
          int x;
          initial begin : named
            int p;
            p = 3;
            begin : inner
              int q;
              q = 5;
            end
          end
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "reg 32 x" } },
                                   { "module tb/begin named", { "reg 32 p" } },
                                   { "module tb/begin named/begin inner", { "reg 32 q" } } });
    // The registered indices follow the nesting: each variable still dumps its own value.
    CHECK(contains(body_of(vcd), "b11 "));
    CHECK(contains(body_of(vcd), "b101 "));
}

TEST_CASE("vcd: unnamed blocks with one variable name dump in distinct begin scopes") {
    // 21.7.2.1 requires a scope_identifier, so an unnamed block (and the implicit
    // block of a for loop's declaration) is given unnamedblk<N>, N counting the
    // unnamed blocks of the enclosing scope in source order. The two `o` are
    // different variables and a viewer must be able to tell them apart.
    const std::string src = R"(
        module tb;
          int x;
          initial begin
            int o;
            o = 1;
          end
          initial begin
            int o;
            o = 2;
          end
          initial for (int i = 0; i < 2; i++) x = i + 40;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "reg 32 x" } },
                                   { "module tb/begin unnamedblk1", { "reg 32 o" } },
                                   { "module tb/begin unnamedblk2", { "reg 32 o" } },
                                   { "module tb/begin unnamedblk3", { "reg 32 i" } } });
    CHECK(contains(body_of(vcd), "b1 "));
    CHECK(contains(body_of(vcd), "b10 "));
}

TEST_CASE("vcd: a subroutine's static variables dump in its function or task scope") {
    // 21.7.2.1 has `function` and `task` scopes. A static function's implicit
    // return variable (13.4.1) is one of its variables; reading it before it is
    // written (`acc = acc + a`) is what gives it storage of its own.
    const std::string src = R"(
        module tb;
          int x;
          function int acc(int a);
            static int n;
            n = n + 1;
            acc = acc + a;
          endfunction
          task t;
            static int ts;
            ts = 7;
          endtask
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            x = acc(1);
            t;
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "reg 32 x" } },
                                   { "module tb/function acc", { "reg 32 a", "reg 32 acc", "reg 32 n" } },
                                   { "module tb/task t", { "reg 32 ts" } } });
    CHECK(contains(body_of(vcd), "b111 "));
}

TEST_CASE("vcd: generate blocks dump as begin scopes named as hierarchical paths name them") {
    // The scope_type for a generate block is not in the LRM (21.7.2.1); they dump
    // as `begin`, like the blocks of 21.7.5. The names are the ones the hierarchy
    // gives them (27.6): the label, `loop[<genvar>]` for a loop's entries, and
    // genblk<n> for an unnamed block, n numbering the generate constructs of the
    // scope in source order whether or not they are named.
    const std::string src = R"(
        module tb;
          int x;
          if (1) begin : g
            int gv;
            initial gv = 3;
          end
          for (genvar i = 0; i < 2; i++) begin : lp
            int lv;
            initial lv = i + 5;
            if (i == 0) begin : inner
              int iv;
              initial iv = 9;
            end
          end
          if (1) begin
            int uv;
            initial uv = 11;
          end
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "reg 32 x" } },
                                   { "module tb/begin g", { "reg 32 gv" } },
                                   { "module tb/begin lp[0]", { "reg 32 lv" } },
                                   { "module tb/begin lp[0]/begin inner", { "reg 32 iv" } },
                                   { "module tb/begin lp[1]", { "reg 32 lv" } },
                                   { "module tb/begin genblk3", { "reg 32 uv" } } });
    // Every variable still dumps its own value: 3, 5, 6, 9, 11.
    for (const char* value : { "b11 ", "b101 ", "b110 ", "b1001 ", "b1011 " }) {
        CHECK(contains(body_of(vcd), value));
    }
}

// LRM 21.7.2.1: a value change names an identifier code a $var declared. A net of a
// generate block that a child instance's port names is declared once, in the block,
// and the port declares the same code; no second, undeclared copy of the net is
// dumped.
TEST_CASE("vcd: a generate block's net a child port names dumps only under declared codes") {
    const std::string src = R"(
        module c(input a, output y);
          assign y = a;
        endmodule
        module t;
          reg r;
          if (1) begin : g
            wire w;
            c u(.a(r), .y(w));
          end
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            r = 0;
            #1 r = 1;
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    std::set<std::string> declared;
    {
        std::istringstream in(vcd.substr(0, vcd.find("$enddefinitions")));
        std::string        line;
        while (std::getline(in, line)) {
            std::istringstream words(line);
            std::string        tag, type, size, code;
            words >> tag >> type >> size >> code;
            if (tag == "$var") {
                declared.insert(code);
            }
        }
    }
    std::istringstream in(body_of(vcd));
    std::string        line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#' || line[0] == '$') {
            continue;
        }
        const size_t      space = line.find(' ');
        const std::string code  = space == std::string::npos ? line.substr(1) : line.substr(space + 1);
        CHECK_MESSAGE(declared.contains(code), "value change `", line, "` names an undeclared code");
    }
}

TEST_CASE("vcd: an instance in a generate block dumps inside the block's scope") {
    // The instance is a `module` scope of its own inside the generate block's
    // scope, and the parent's variables declared after it keep their values. Two
    // instances of the parent are the same unit: each dumps its own copy.
    const std::string src = R"(
        module sub(input logic c);
          int sv;
          initial sv = 13;
        endmodule
        module mid;
          logic c = 0;
          if (1) begin : g
            int gv;
            initial gv = 3;
            sub u(c);
          end
          int after;
          initial after = 21;
        endmodule
        module tb;
          mid m0();
          mid m1();
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module tb/module m0", { "reg 1 c", "reg 32 after" } },
                                   { "module tb/module m0/begin g", { "reg 32 gv" } },
                                   { "module tb/module m0/begin g/module u", { "wire 1 c", "reg 32 sv" } },
                                   { "module tb/module m1", { "reg 1 c", "reg 32 after" } },
                                   { "module tb/module m1/begin g", { "reg 32 gv" } },
                                   { "module tb/module m1/begin g/module u", { "wire 1 c", "reg 32 sv" } } });
    // 3, 13 and 21 once per instance: 6 value changes in the first instant.
    const std::string body = body_of(vcd);
    for (const char* value : { "b11 ", "b1101 ", "b10101 " }) {
        const auto first = body.find(value);
        REQUIRE(first != std::string::npos);
        CHECK(body.find(value, first + 1) != std::string::npos);
    }
}

TEST_CASE("vcd: a net of a generate block that names another signal dumps in the block's scope") {
    // `w` is a second name for `a` (one storage, one identifier code), and it is
    // declared in the block, so it dumps there and not in the module's scope.
    const std::string src = R"(
        module tb;
          logic a = 0;
          if (1) begin : g
            wire w;
            assign w = a;
          end
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            #1 a = 1;
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "reg 1 a" } }, { "module tb/begin g", { "wire 1 w" } } });
}

TEST_CASE("vcd: a static subroutine's formals dump in its scope, an automatic one's do not") {
    // 13.3.2 / 13.4.2: the formals of a static subroutine are static variables, so
    // 21.7.1.2's "all the variables" includes them. An automatic subroutine's
    // formals live in a per-call frame (13.3.1) and are not dumped. The task
    // writes its input and output formals and then waits, so their values at time
    // 0 are the mid-body ones, not what the copy-out leaves at time 2.
    const std::string src = R"(
        module tb;
          int x, y, z;
          function int fs(int a);
            int ls;
            a = a + 20;
            ls = a + 1;
            return ls;
          endfunction
          function automatic int fa(int p);
            return p + 100;
          endfunction
          task ts(input int t, output int o, inout int io);
            t = t + 40;
            o = 7;
            #2;
            io = io + t;
          endtask
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            z = 1;
            x = fs(1);
            x = fa(3);
            ts(5, y, z);
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "reg 32 x", "reg 32 y", "reg 32 z" } },
                                   { "module tb/function fs", { "reg 32 a", "reg 32 ls" } },
                                   { "module tb/task ts", { "reg 32 io", "reg 32 o", "reg 32 t" } } });
    const std::string body   = body_of(vcd);
    const auto        at_two = body.find("#2\n");
    REQUIRE(at_two != std::string::npos);
    const std::string at_zero = body.substr(0, at_two);
    CHECK(contains(at_zero, "b10101 "));              // a = 1 + 20
    CHECK(contains(at_zero, "b101101 "));             // t = 5 + 40, written before the #2
    CHECK(contains(at_zero, "b111 "));                // o = 7, written before the #2
    CHECK(contains(body.substr(at_two), "b101110 ")); // io = 1 + 45 after the #2
}

TEST_CASE("vcd: each instance of a module dumps its own static formals") {
    // 13.4.2: a static function's items belong to the instance that declares it.
    const std::string src = R"(
        module u;
          function int f(int a);
            return a + 1;
          endfunction
        endmodule
        module tb;
          u u1();
          u u2();
          int x;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            x = u1.f(5);
            x = u2.f(9);
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "reg 32 x" } },
                                   { "module tb/module u1/function f", { "reg 32 a" } },
                                   { "module tb/module u2/function f", { "reg 32 a" } } });
    CHECK(contains(body_of(vcd), "b101 "));  // u1.f's a
    CHECK(contains(body_of(vcd), "b1001 ")); // u2.f's a
}

TEST_CASE("vcd: a class's static method has no dumped formals") {
    // 8.10: a static method's variables are automatic unless declared otherwise,
    // and 21.7.2.1's scope types have no class.
    const std::string src = R"(
        class C;
          static function int f(int q);
            return q + 1;
          endfunction
        endclass
        module tb;
          int x;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, tb);
            x = C::f(3);
            #1 $finish;
          end
        endmodule
    )";
    using Vars = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(run_vcd(src)) == Vars{ { "module tb", { "reg 32 x" } } });
}

TEST_CASE("vcd: $dumpoff writes an all-x checkpoint, $dumpon resumes") {
    const std::string src = R"(
        module top;
          reg [1:0] r;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 r = 2'b10;
            #5 $dumpoff;
            #5 $dumpon;
            #5 $finish;
          end
        endmodule
    )";
    const std::string body = body_of(run_vcd(src));
    // #0 x, #5 the assignment, #10 the dumpoff all-x checkpoint, #15 the dumpon
    // re-dump of the current value; each dump in its section (LRM 21.7.2.3, 21.7.2.4).
    const std::string expected = "#0\n$dumpvars\nbx !\n$end\n"
                                 "#5\nb10 !\n"
                                 "#10\n$dumpoff\nbx !\n$end\n"
                                 "#15\n$dumpon\nb10 !\n$end\n";
    CHECK(body == expected);
}

TEST_CASE("vcd: unpacked-array memory dumps one $var per element") {
    const std::string src = R"(
        module top;
          reg [7:0] mem [0:3];
          integer i;
          initial begin
            for (i = 0; i < 4; i = i + 1) mem[i] = 0;
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 mem[2] = 8'hAB;
            #5 $finish;
          end
        endmodule
    )";
    const std::string vcd  = run_vcd(src);
    const std::string body = body_of(vcd);
    // Each element is its own $var named mem[<addr>] over the declared [0:3] range.
    CHECK(contains(vcd, "mem[0] $end"));
    CHECK(contains(vcd, "mem[1] $end"));
    CHECK(contains(vcd, "mem[2] $end"));
    CHECK(contains(vcd, "mem[3] $end"));
    // Only mem[2] changes at #5, to 0xAB; the other elements are not re-emitted.
    CHECK(contains(body, "#5\nb10101011 "));
}

// LRM 21.7: a dump records each change of value, however it was assigned.
TEST_CASE("vcd: a whole-array copy dumps the elements it changed") {
    const std::string vcd = run_vcd(R"(
        module top;
          int a [2], b [2], c [4];
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 a[0] = 5;
            #1 b = a;
            #1 a[1] = 6;
            #1 b = a;
            #1 c[1:2] = a;
            #1 $finish;
          end
        endmodule
    )");
    const auto        id  = [&](const std::string& name) {
        const size_t at    = vcd.find(" " + name + " $end");
        const size_t start = vcd.rfind(' ', at - 1) + 1;
        return vcd.substr(start, at - start);
    };
    const std::string body = body_of(vcd);
    CHECK(contains(body, "#2\nb101 " + id("b[0]") + "\n#3\n"));
    CHECK(contains(body, "#4\nb110 " + id("b[1]") + "\n"));
    CHECK(contains(body, "#5\nb101 " + id("c[1]") + "\nb110 " + id("c[2]") + "\n"));
}

TEST_CASE("vcd: nonblocking array-element writes are dumped per element") {
    // mem[idx] <= ... each cycle: the touched element must re-emit on its write
    // cycle only (array writes are instrumented, not always-scanned).
    const std::string src = R"(
        module top;
          reg clk = 0;
          reg [7:0] mem [0:3];
          reg [1:0] idx = 0;
          integer i;
          initial for (i = 0; i < 4; i = i + 1) mem[i] = 0;
          always #5 clk = ~clk;
          always @(posedge clk) begin
            mem[idx] <= mem[idx] + 8'h11;
            idx <= idx + 1;
          end
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #45 $finish;
          end
        endmodule
    )";
    const std::string body = body_of(run_vcd(src));
    // mem[0] is written at the first posedge (#5) -> 0x11; mem[1] at #15, etc.
    CHECK(contains(body, "#5\n"));
    CHECK(contains(body, "b10001 "));   // 0x11 on the written element
    // Count 0x11 (b10001) emissions: one per element as each is written once.
    size_t n = 0;
    for (size_t p = body.find("b10001 "); p != std::string::npos; p = body.find("b10001 ", p + 1)) {
        ++n;
    }
    CHECK(n == 4);   // mem[0..3] each written once over the run
}

TEST_CASE("vcd: descending array range names elements by declared address") {
    const std::string src = R"(
        module top;
          reg [3:0] m [3:1];
          initial begin
            m[3] = 0; m[2] = 0; m[1] = 0;
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(contains(vcd, "m[3] $end"));
    CHECK(contains(vcd, "m[2] $end"));
    CHECK(contains(vcd, "m[1] $end"));
}

TEST_CASE("vcd: signals wider than 64 bits dump as full multi-word vectors") {
    const std::string src = R"(
        module top;
          reg [95:0] w = 0;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 w = 96'hDEAD_BEEF_1234_5678_9ABC_DEF0;
            #5 $finish;
          end
        endmodule
    )";
    const std::string vcd  = run_vcd(src);
    const std::string body = body_of(vcd);
    CHECK(contains(vcd, "$var reg 96 "));   // declared at full width in the header
    // 0xDEADBEEF123456789ABCDEF0 as 96 binary bits, MSB first, no leading-zero loss
    // (the MSB is 1, so the full width prints).
    CHECK(contains(body, "b110111101010110110111110111011110001001000110100010101100111100"
                         "010011010101111001101111011110000 "));
}

TEST_CASE("vcd: wide four-state value renders x then the settled bits") {
    const std::string src = R"(
        module top;
          reg [70:0] w;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 w = 71'h5A;
            #5 $finish;
          end
        endmodule
    )";
    const std::string body = changes_of(run_vcd(src));
    CHECK(contains(body, "#0\nbx "));         // uninitialized 71-bit reg is all-x
    CHECK(contains(body, "#5\nb1011010 "));   // 0x5A, leading zeros dropped
}

TEST_CASE("vcd: high-activity trace stays ordered through the writer thread") {
    // Enough instants to exceed the writer's handoff threshold many times over, so
    // the background writer processes multiple buffers. A race would corrupt the
    // record order; assert the time markers come out strictly increasing and the
    // final value is correct.
    const std::string src = R"(
        module top;
          reg [15:0] a = 0;
          always #1 a = a + 1;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #2000 $finish;
          end
        endmodule
    )";
    const std::string body = body_of(run_vcd(src));

    long prev  = -1;
    long times = 0;
    for (size_t i = 0; i < body.size();) {
        if (body[i] == '#') {
            const long t = std::strtol(body.c_str() + i + 1, nullptr, 10);
            CHECK(t > prev);   // strictly increasing: no reordering across the thread
            prev = t;
            ++times;
        }
        i = body.find('\n', i);
        if (i == std::string::npos) {
            break;
        }
        ++i;
    }
    // One instant per tick 0..2000: the always block fires at t=2000 (a -> 2000)
    // before $finish, and that final value is dumped at #2000 — matches iverilog 13
    // (both emit 2001 markers ending b11111010000). $finish does not suppress the
    // current instant's postponed-region dump.
    CHECK(times == 2001);
    CHECK(contains(body, "b11111001111 !"));    // a == 1999 at the penultimate instant
    CHECK(contains(body, "#2000\nb11111010000 !")); // a == 2000 dumped at the finish instant
}

TEST_CASE("vcd: dirty set re-emits only signals that actually change") {
    // `moving` toggles every posedge (an NBA target); `still` is written the same
    // value every posedge, and `idle` is never written. All three appear at #0
    // (the initial dump); afterwards only `moving` should re-appear -- the NBA
    // commit touches `still` too, but the flush diff suppresses the no-change.
    const std::string src = R"(
        module top;
          reg clk = 0;
          reg [3:0] moving = 0;
          reg [3:0] still  = 7;
          reg [3:0] idle   = 3;
          always #5 clk = ~clk;
          always @(posedge clk) begin
            moving <= moving + 1;
            still  <= 7;
          end
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #28 $finish;
          end
        endmodule
    )";
    const std::string body = body_of(run_vcd(src));

    // The initial dump at #0 carries all three; count later re-emissions.
    const auto count = [&](std::string_view id) {
        size_t n = 0;
        for (size_t p = body.find(id); p != std::string::npos; p = body.find(id, p + 1)) {
            ++n;
        }
        return n;
    };
    // Identify each var's id from the header is overkill; instead check that only
    // one 4-bit value line pattern recurs. `moving` reaches 1,2 over #28; `still`
    // and `idle` never change after #0. Concretely: exactly one #0 block, and after
    // it only `moving`'s edges produce vector lines.
    CHECK(count("#0") == 1);
    // moving = 1 at first posedge (#5), 2 at #15, 3 at #25 -> b1, b10, b11 appear.
    CHECK(contains(body, "b1 "));
    CHECK(contains(body, "b10 "));
    CHECK(contains(body, "b11 "));
    // `still` holds 7 (b111) and `idle` holds 3 (b11) only at #0; b111 must not
    // recur (still never changes value).
    CHECK(count("b111 ") == 1);
}

TEST_CASE("vcd: $dumpvars(0, top) matches the bare whole-design form") {
    const std::string bare = R"(
        module top;
          reg [3:0] count = 0;
          always #5 count = count + 1;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #18 $finish;
          end
        endmodule
    )";
    const std::string scoped = R"(
        module top;
          reg [3:0] count = 0;
          always #5 count = count + 1;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, top);
            #18 $finish;
          end
        endmodule
    )";
    CHECK(body_of(run_vcd(bare)) == body_of(run_vcd(scoped)));
}

TEST_CASE("vcd: dump opened from a task traces the whole run") {
    // $dumpfile / $dumpvars are legal in a task a process calls. The design-wide
    // "does this design dump?" scan used to look at process bodies only, so the
    // per-instant flush was never emitted and the file held just the final
    // instant. Compare against the same setup written inline.
    const std::string in_task = R"(
        module top;
          reg [3:0] count = 0;
          always #5 count = count + 1;
          task automatic open_dump;
            $dumpfile("OUT.vcd");
            $dumpvars(0, top);
          endtask
          initial begin
            open_dump();
            #18 $finish;
          end
        endmodule
    )";
    const std::string inline_ = R"(
        module top;
          reg [3:0] count = 0;
          always #5 count = count + 1;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, top);
            #18 $finish;
          end
        endmodule
    )";
    const std::string body    = changes_of(run_vcd(in_task));
    CHECK(body == changes_of(run_vcd(inline_)));
    CHECK(body == "#0\nb0 !\n#5\nb1 !\n#10\nb10 !\n#15\nb11 !\n");
}

TEST_CASE("vcd: reals dump as $var real with decimal values") {
    // A real/shortreal has no bit representation in the file: it declares as
    // `$var real` and each change is `r<decimal> <id>` (LRM §21.7.2.1). The
    // decimals are the shortest round-tripping form, so 1/3 keeps all 16 digits a
    // double needs and -0.125 stays exact.
    const std::string src = R"(
        module top;
          real r;
          shortreal s;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            r = 1.5;
            s = 2.5;
            #5 r = -0.125;
            #5 r = 1.0 / 3.0;
            #5 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    // The size field is meaningless for a real, and is 64 for both widths.
    CHECK(contains(vcd, "$var real 64 ! r $end"));
    CHECK(contains(vcd, "$var real 64 \" s $end"));
    CHECK(changes_of(vcd) == "#0\nr1.5 !\nr2.5 \"\n"
                             "#5\nr-0.125 !\n"
                             "#10\nr0.3333333333333333 !\n");
}

TEST_CASE("vcd: a real powers on at zero and checkpoints as NaN under $dumpoff") {
    // A real has no x, so the all-x $dumpoff checkpoint has no bit pattern to
    // write; NaN is the value it cannot otherwise hold (and iverilog's spelling).
    const std::string src = R"(
        module top;
          real r;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 r = 1.5;
            #5 $dumpoff;
            #5 $dumpon;
            #5 $finish;
          end
        endmodule
    )";
    CHECK(changes_of(run_vcd(src)) == "#0\nr0 !\n#5\nr1.5 !\n#10\nrNaN !\n#15\nr1.5 !\n");
}

TEST_CASE("vcd: real memories and nonblocking real targets are dumped per change") {
    // Reals ride the ordinary dumped-signal paths: one $var per array element, and
    // the NBA commit touch marks a real target dirty like any other scalar.
    const std::string src = R"(
        module top;
          reg clk = 0;
          real mem [0:1];
          real q;
          always #5 clk = ~clk;
          always @(posedge clk) q <= 2.5;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            mem[0] = 0.5;
            mem[1] = -1.0;
            #8 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(contains(vcd, "$var real 64 \" mem[0] $end"));
    CHECK(contains(vcd, "$var real 64 # mem[1] $end"));
    CHECK(changes_of(vcd) == "#0\n0!\nr0.5 \"\nr-1 #\nr0 $\n#5\n1!\nr2.5 $\n");
}

TEST_CASE("vcd: $dumplimit stops the dump at an instant boundary and says so") {
    // LRM §21.7.1.5: dumping stops when the file reaches the limit and a comment
    // records it. The cap is tested at instant boundaries, so the file holds whole
    // instants only -- byte-identical to the uncapped dump up to the cut. Once cut,
    // nothing resumes it: the trailing $dumpon / $dumpall add nothing.
    const std::string capped_src = R"(
        module top;
          reg [7:0] a = 0;
          always #5 a = a + 1;
          initial begin
            $dumpfile("OUT.vcd");
            $dumplimit(300);
            $dumpvars;
            #500 $dumpon;
            #5 $dumpall;
            #5 $finish;
          end
        endmodule
    )";
    const std::string uncapped_src = R"(
        module top;
          reg [7:0] a = 0;
          always #5 a = a + 1;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #500 $dumpon;
            #5 $dumpall;
            #5 $finish;
          end
        endmodule
    )";
    const std::string capped   = run_vcd(capped_src);
    const std::string uncapped = run_vcd(uncapped_src);

    const std::string_view note = "$comment Dump file limit (300 bytes) reached. $end\n";
    REQUIRE(capped.ends_with(note));
    const std::string kept = capped.substr(0, capped.size() - note.size());
    CHECK(uncapped.starts_with(kept));      // whole instants, identical content
    CHECK(kept.size() >= 300);              // cut at the first boundary past the cap
    CHECK(kept.size() < uncapped.size());   // and the run really was truncated
}

TEST_CASE("vcd: $dumplimit(0) leaves the dump uncapped") {
    const std::string src = R"(
        module top;
          reg [7:0] a = 0;
          always #5 a = a + 1;
          initial begin
            $dumpfile("OUT.vcd");
            $dumplimit(0);
            $dumpvars;
            #500 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(!contains(vcd, "$comment"));
    CHECK(contains(body_of(vcd), "#495\n"));
}

TEST_CASE("vcd: a named event declares $var event and pulses at each trigger") {
    // An event has occurrences, not a value: the declaration is `$var event 1`,
    // and each trigger instant carries the bare pulse `1<id>` with no complement.
    const std::string src = R"(
        module top;
          event e;
          reg [1:0] r;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            r = 2'b10;
            #5 -> e;
            #5 -> e;
            r = 2'b01;
            #5 $finish;
          end
        endmodule
    )";
    const std::string vcd  = run_vcd(src);
    const std::string body = changes_of(vcd);
    CHECK(contains(vcd, "$var event 1 ! e $end"));
    // #0 states r only -- an event has no power-on value to dump, so the initial
    // $dumpvars must not pulse it.
    CHECK(body == "#0\nb10 \"\n#5\n1!\n#10\n1!\nb1 \"\n");
}

TEST_CASE("vcd: every trigger form reaches the dump, once per instant") {
    // `-> e` (blocking), `->> e` (NBA region) and `->> #d e` (delayed) all converge
    // on the same stamp-and-service path, so all three must pulse; two triggers of
    // one event in a single instant collapse to the one pulse VCD can express.
    const std::string src = R"(
        module top;
          event a, b, c;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 ->> a;
            #5 ->> #3 b;
            #10 -> c; -> c;
            #5 $finish;
          end
        endmodule
    )";
    const std::string body = body_of(run_vcd(src));
    // a at #5, b at #10+3, c once at #20. Verified against iverilog 13, which
    // writes the same three pulses at the same three instants.
    CHECK(body == "#5\n1!\n#13\n1\"\n#20\n1#\n");
}

TEST_CASE("vcd: a forced dump does not invent an event trigger") {
    // $dumpall / $dumpon re-state current values, and an event has none. A trigger
    // missed while dumping was off must not surface as a pulse at the $dumpon
    // instant either -- that would report an occurrence at a time it did not occur.
    // (iverilog gets both of these wrong: it pulses every event at time 0, at
    // $dumpall, and again at $dumpon.)
    const std::string src = R"(
        module top;
          event e;
          reg r;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            r = 0;
            #5 $dumpall;
            #5 $dumpoff;
            #2 -> e;
            #3 $dumpon;
            #5 -> e;
            #5 $finish;
          end
        endmodule
    )";
    const std::string body = body_of(run_vcd(src));
    // #0 r=0; #5 $dumpall re-states r alone; #10 the $dumpoff checkpoint makes r
    // unknown (the event is skipped, it has nothing to make unknown); #15 $dumpon
    // re-states r; #20 the real trigger.
    CHECK(body == "#0\n$dumpvars\n0\"\n$end\n"
                  "#5\n$dumpall\n0\"\n$end\n"
                  "#10\n$dumpoff\nx\"\n$end\n"
                  "#15\n$dumpon\n0\"\n$end\n"
                  "#20\n1!\n");
}

TEST_CASE("vcd: an event triggering at the dumpvars instant still pulses") {
    // The never-triggered sentinel is UINT64_MAX, so a trigger at tick 0 is a real
    // change against it -- the initial dump must carry the pulse rather than lose
    // it to the shadow starting at zero.
    const std::string src = R"(
        module top;
          event e;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            -> e;
            #5 $finish;
          end
        endmodule
    )";
    const std::string body = changes_of(run_vcd(src));
    CHECK(body == "#0\n1!\n");
}

TEST_CASE("vcd: events in submodules dump in their own scope") {
    const std::string src = R"(
        module sub;
          event se;
          initial #7 -> se;
        endmodule
        module top;
          event e;
          sub u();
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 -> e;
            #10 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(contains(vcd, "$scope module top $end\n$var event 1 ! e $end\n$scope module u $end\n"
                        "$var event 1 \" se $end\n$upscope $end\n$upscope $end\n"));
    CHECK(body_of(vcd) == "#5\n1!\n#7\n1\"\n");
}

TEST_CASE("vcd: a $dumpvars in the body of twin instances dumps both instances' events") {
    // The registration is one function of root, whichever instance's body calls it
    // (cli_test: --stat=unit-code shows the twins share their code): the reassigned
    // events of both instances are dumped in their own scopes and pulse at their own
    // triggers, though only u0 runs the `$dumpvars`.
    const std::string src = R"(
        module leaf(input int k);
          event e, f;
          initial begin
            #1;
            f = e;
            $dumpfile("OUT.vcd");
            if (k == 1) $dumpvars;
            #k -> e;
            #1 -> f;
          end
        endmodule
        module top;
          leaf u0(.k(1));
          leaf u1(.k(4));
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    // Each `k` is a bound port: its storage is top's, registered before either
    // child's scope, so the two k codes come first.
    CHECK(contains(vcd, "$scope module u0 $end\n$var reg 32 ! k $end\n$var event 1 # e $end\n"
                        "$var event 1 $ f $end\n$upscope $end\n$scope module u1 $end\n"
                        "$var reg 32 \" k $end\n$var event 1 % e $end\n$var event 1 & f $end\n"));
    CHECK(changes_of(vcd) == "#1\nb1 !\nb100 \"\n#2\n1#\n#3\n1#\n#5\n1%\n#6\n1%\n");
}

TEST_CASE("vcd: a checkpoint with nothing to checkpoint writes no time marker") {
    // $dumpoff makes every dumped variable unknown, but an event has no value to
    // make unknown. When events are all there is, the checkpoint must write
    // nothing at all rather than a bare `#tick` with no changes under it.
    const std::string src = R"(
        module top;
          event e;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 -> e;
            #5 $dumpoff;
            #5 $finish;
          end
        endmodule
    )";
    CHECK(body_of(run_vcd(src)) == "#5\n1!\n");
}

// -- Signals with no $var form -------------------------------------------------
//
// A whole-design dump has to represent every declared signal. A string, a heap
// container, an unpacked struct and a class handle have no fixed-width value, and
// `layout()` reports width 0 for all but the handle -- so before this check a
// queue dumped as `$var reg 1 ! q $end` aliased to its ring pointer (never
// changing), and an unpacked struct crashed codegen on its null leaf slot type.

namespace {

void reject_dump(std::string_view decl, std::string_view needle) {
    std::string src = "module top;\n  ";
    src += decl;
    src += "\n  initial begin\n    $dumpfile(\"/dev/null\");\n    $dumpvars(0, top);\n    #1 $finish;\n"
           "  end\nendmodule\n";
    const LowerResult r = lower_text(src);
    CHECK_FALSE(r.ok);
    CAPTURE(r.diagnostic_text());
    CHECK(r.diagnostic_text().find(needle) != std::string::npos);
}

} // namespace

TEST_CASE("vcd: a signal with no $var form is refused, naming the signal") {
    SUBCASE("queue") {
        reject_dump("int q[$];", "$dumpvars cannot dump 'q': queue has no VCD representation");
    }
    SUBCASE("dynamic array") {
        reject_dump("int d[];", "$dumpvars cannot dump 'd': dynamic array has no VCD representation");
    }
    SUBCASE("associative array") {
        reject_dump("int a[string];", "$dumpvars cannot dump 'a': associative array has no VCD representation");
    }
    SUBCASE("string") {
        reject_dump("string s;", "$dumpvars cannot dump 's': string has no VCD representation");
    }
    SUBCASE("unpacked struct") {
        reject_dump("struct { int f; logic [3:0] g; } st;",
                    "$dumpvars cannot dump 'st': unpacked struct has no VCD representation");
    }
    SUBCASE("array of unpacked structs") {
        reject_dump("struct { int f; } sa[2];",
                    "$dumpvars cannot dump 'sa': unpacked struct has no VCD representation");
    }
    SUBCASE("class handle") {
        const LowerResult r = lower_text(R"(
            class C;
              int x;
            endclass
            module top;
              C h;
              initial begin
                $dumpfile("/dev/null");
                $dumpvars(0, top);
                #1 $finish;
              end
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("$dumpvars cannot dump 'h': class handle has no VCD representation") !=
              std::string::npos);
    }
}

TEST_CASE("vcd: an undumped design may still declare a container") {
    // The refusal is a property of the DUMP, not of the type: the same design
    // without $dumpvars simulates.
    const LowerResult r = lower_text(R"(
        module top;
          int q[$];
          initial begin
            q.push_back(7);
            if (q[0] != 7) $fatal(1, "bad");
          end
        endmodule
    )");
    CHECK_MESSAGE(r.ok, r.diagnostic_text());
}

TEST_CASE("vcd: a packed struct signal dumps as the vector it is") {
    // Only the UNPACKED aggregate has no value image; a packed struct is a vector
    // and must keep dumping.
    const std::string src = R"(
        module top;
          struct packed { logic [3:0] hi; logic [3:0] lo; } ps;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #5 ps = 8'hA5;
            #5 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(contains(vcd, "$var reg 8 ! ps $end"));
    CHECK(contains(body_of(vcd), "b10100101 !"));
}

TEST_CASE("vcd: members of a group spanning instances dump their own instance's signals") {
    // The two clocked blocks share one sensitivity (the interface's clk) and so
    // run as one group over two instances; each member touches the dump index
    // of ITS instance's counters (a blocking write and an NBA commit). The
    // trace must be what the unfused schedule writes, and must show each
    // instance's own values.
    const std::string src = R"(
        interface bus_if; logic clk = 0; endinterface
        module leaf(bus_if b, input int id);
          reg [3:0] m = 0, n = 0;
          always @(posedge b.clk) begin
            m = m + id[3:0];
            n <= n + 4'd1;
          end
        endmodule
        module top;
          bus_if bus();
          leaf u0(bus, 1);
          leaf u1(bus, 3);
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 bus.clk = 1; #1 bus.clk = 0; #1 bus.clk = 1; #1 $finish;
          end
        endmodule
    )";
    const std::string fused = run_vcd(src);
    CHECK(run_vcd(src, { .fuse = false }) == fused);
    // u0.m runs 1, 2 and u1.m runs 3, 6; both n counters reach 2.
    const std::string body = body_of(fused);
    CHECK(contains(body, "b1 "));
    CHECK(contains(body, "b10 "));
    CHECK(contains(body, "b11 "));
    CHECK(contains(body, "b110 "));
}

// A write through a `ref` formal is a change of the actual at the time it happens
// (LRM 21.7.1: a value change is dumped when it occurs), not when the task that made
// it returns.
TEST_CASE("vcd: a write through a ref argument after a delay is dumped at its time") {
    const std::string tail = R"(
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, t);
            tk(x);
          end
        endmodule
    )";
    SUBCASE("the last write coincides with the return") {
        const std::string src = "module t; int x;\n"
                                "task automatic tk(ref int r); #1 r = 5; #4 r = 6; endtask" +
                                tail;
        CHECK(changes_of(run_vcd(src)) == "#0\nb0 !\n#1\nb101 !\n#5\nb110 !\n");
    }
    SUBCASE("the task returns after its last write") {
        const std::string src = "module t; int x;\n"
                                "task automatic tk(ref int r); #1 r = 5; #4 r = 6; #3; endtask" +
                                tail;
        CHECK(changes_of(run_vcd(src)) == "#0\nb0 !\n#1\nb101 !\n#5\nb110 !\n");
    }
    SUBCASE("a write reverted before the return") {
        const std::string src = "module t; int x;\n"
                                "task automatic tk(ref int r); #1 r = 5; #1 r = 0; #2; endtask" +
                                tail;
        CHECK(changes_of(run_vcd(src)) == "#0\nb0 !\n#1\nb101 !\n#2\nb0 !\n");
    }
    SUBCASE("an element of a fixed array") {
        const std::string src = "module t; int x; int a[3];\n"
                                "task automatic tk(ref int r); #1 r = 5; #4 r = 6; endtask\n"
                                "initial begin $dumpfile(\"OUT.vcd\"); $dumpvars(0, t); tk(a[1]); end\n"
                                "endmodule\n";
        CHECK(changes_of(run_vcd(src)) == "#0\nb0 !\nb0 \"\nb0 #\nb0 $\n#1\nb101 #\n#5\nb110 #\n");
    }
    SUBCASE("a four-state variable") {
        const std::string src = "module t; logic [3:0] x;\n"
                                "task automatic tk(ref logic [3:0] r); #1 r = 4'b1x0z; #4 r = 4'd6; endtask" +
                                tail;
        CHECK(changes_of(run_vcd(src)) == "#0\nbx !\n#1\nb1x0z !\n#5\nb110 !\n");
    }
    SUBCASE("a ref passed on to a second task") {
        const std::string src = "module t; int x;\n"
                                "task automatic leaf(ref int r); #1 r = 5; #4 r = 6; endtask\n"
                                "task automatic tk(ref int r); leaf(r); endtask" +
                                tail;
        CHECK(changes_of(run_vcd(src)) == "#0\nb0 !\n#1\nb101 !\n#5\nb110 !\n");
    }
    SUBCASE("two instances share one compiled task") {
        // Same parameters, different port values: one task body serves both instances, so
        // the thunk's context and the dump-var index come from the caller.
        const std::string src = R"(
            module n(input int d);
              int x;
              task automatic tk(ref int r, input int v); #1 r = v; #4 r = v + 1; endtask
              initial begin #0; tk(x, d); end
            endmodule
            module t;
              n w0(30);
              n w1(40);
              initial begin $dumpfile("OUT.vcd"); $dumpvars(0, t); end
            endmodule
        )";
        // Codes: w0.d `!`, w1.d `"`, w0.x `#`, w1.x `$` (the writer numbers the ports first);
        // both x write at 1 and 5.
        CHECK(changes_of(run_vcd(src)) == "#0\nb11110 !\nb101000 \"\nb0 #\nb0 $\n"
                                          "#1\nb11110 #\nb101000 $\n"
                                          "#5\nb11111 #\nb101001 $\n");
    }
    SUBCASE("an actual that has waiters") {
        const std::string src = "module t; int x;\n"
                                "task automatic tk(ref int r); #1 r = 5; #4 r = 6; endtask\n"
                                "always @(x) $display(\"%0d\", x);\n"
                                "initial begin $dumpfile(\"OUT.vcd\"); $dumpvars(0, t); tk(x); end\n"
                                "endmodule\n";
        CHECK(changes_of(run_vcd(src)) == "#0\nb0 !\n#1\nb101 !\n#5\nb110 !\n");
    }
}
