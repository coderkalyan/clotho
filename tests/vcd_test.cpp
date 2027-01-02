#include <doctest/doctest.h>

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "Lower.h"
#include "Vcd.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"
#include "runtime/Runtime.h"

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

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

    REQUIRE(std::filesystem::exists(path));
    std::stringstream ss;
    ss << std::ifstream(path).rdbuf(); // closed here: Windows cannot remove an open file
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

// What follows `$var` on a header line, without the identifier code the writer
// picks: `reg 8 ! q [7:0] $end` reads `reg 8 q [7:0]`.
std::string var_text(std::istringstream& words) {
    std::string type, size, code, word;
    words >> type >> size >> code;
    std::string out = type + " " + size;
    while (words >> word && word != "$end") {
        out += " " + word;
    }
    return out;
}

// The header's scopes and variables (var_text), one per line.
std::string declarations(const std::string& vcd) {
    std::istringstream in(vcd.substr(0, vcd.find("$enddefinitions")));
    std::string        line;
    std::string        out;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string        tag, a, b;
        words >> tag;
        if (tag == "$scope") {
            words >> a >> b;
            out += "scope " + b + "\n";
        } else if (tag == "$upscope") {
            out += "upscope\n";
        } else if (tag == "$var") {
            out += var_text(words) + "\n";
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
        std::string        tag, a, b;
        words >> tag;
        if (tag == "$scope") {
            words >> a >> b;
            path.push_back(a + " " + b);
        } else if (tag == "$upscope") {
            path.pop_back();
        } else if (tag == "$var") {
            out[here()].insert(var_text(words));
        }
    }
    return out;
}

} // namespace

TEST_CASE("vcd: an array element written through a handle to a connected ref port") {
    // 23.3.3.2, 25.9, 21.7: the write is one of the variable connected to the port, which the
    // dump records, element by element.
    const std::string src = R"(
        interface bus(ref int a [2]);
        endinterface
        module top;
          int x [2];
          bus i(x);
          virtual bus v = i;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 v.a[1] = 8;
            #1 v.a[0] = 3;
            #1 $finish;
          end
        endmodule
    )";
    const test::vcd::Waveform wave = test::vcd::parse(run_vcd(src));
    const auto               last = [&](const std::string& name) {
        return std::stoul(wave.signals.at(name).changes.back().second, nullptr, 2);
    };
    CHECK(last("top.x[0]") == 3);
    CHECK(last("top.x[1]") == 8);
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
                                        "reg 8 count [7:0]\n"
                                        "reg 4 a [3:0]\n"
                                        "wire 1 w\n"
                                        "wire 1 dw\n"
                                        "reg 32 y [31:0]\n"
                                        "scope dut\n"
                                        "wire 1 clk\n"
                                        "wire 1 rst\n"
                                        "reg 8 count [7:0]\n"
                                        "upscope\n"
                                        "upscope\n");
}

TEST_CASE("vcd: unnamed blocks with one variable name dump in distinct begin scopes") {
    // 21.7.2.1 requires a scope_identifier, so an unnamed block (and the implicit
    // block of a for loop's declaration) is given unnamedblk<N>, N counting the
    // unnamed blocks of the enclosing scope in source order. The two `o` are
    // different variables and a viewer must be able to tell them apart. An
    // automatic variable is not dumped (21.7.5), so neither `t` nor the loop's `i`
    // appears, and the loop's block, which holds nothing else, makes no scope.
    const std::string src = R"(
        module tb;
          int x;
          initial begin
            static int o;
            automatic int t = 3;
            o = 1;
          end
          initial begin
            static int o;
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
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "integer 32 x" } },
                                   { "module tb/begin unnamedblk1", { "integer 32 o" } },
                                   { "module tb/begin unnamedblk2", { "integer 32 o" } } });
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
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "integer 32 x" } },
                                   { "module tb/function acc", { "integer 32 a", "integer 32 acc", "integer 32 n" } },
                                   { "module tb/task t", { "integer 32 ts" } } });
    CHECK(contains(body_of(vcd), "b111 "));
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
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "integer 32 x", "integer 32 y", "integer 32 z" } },
                                   { "module tb/function fs", { "integer 32 a", "integer 32 fs", "integer 32 ls" } },
                                   { "module tb/task ts", { "integer 32 io", "integer 32 o", "integer 32 t" } } });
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
    CHECK(scope_vars(vcd) == Vars{ { "module tb", { "integer 32 x" } },
                                   { "module tb/module u1/function f", { "integer 32 a", "integer 32 f" } },
                                   { "module tb/module u2/function f", { "integer 32 a", "integer 32 f" } } });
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
    CHECK(scope_vars(run_vcd(src)) == Vars{ { "module tb", { "integer 32 x" } } });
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
    CHECK(contains(vcd, "mem[0] [7:0] $end"));
    CHECK(contains(vcd, "mem[1] [7:0] $end"));
    CHECK(contains(vcd, "mem[2] [7:0] $end"));
    CHECK(contains(vcd, "mem[3] [7:0] $end"));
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
    CHECK(contains(vcd, "m[3] [3:0] $end"));
    CHECK(contains(vcd, "m[2] [3:0] $end"));
    CHECK(contains(vcd, "m[1] [3:0] $end"));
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

TEST_CASE("vcd: reals dump as $var real with decimal values") {
    // A real/shortreal has no bit representation in the file: it declares as
    // `$var real` and each change is `r<decimal> <id>` (LRM §21.7.2.1). The
    // decimals are `%.16g`, so 1/3 has 16 digits and -0.125 stays exact.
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

TEST_CASE("vcd: $dumplimit cuts the dump at the first write that would pass the limit") {
    // LRM 21.7.1.5: when the file reaches the limit, dumping stops and a comment records it.
    // Each write is checked, so the file never exceeds the limit, and it ends on a whole line.
    // Once cut, nothing resumes it: the trailing $dumpon / $dumpall add nothing.
    const auto design = [](const std::string& limit) {
        return R"(
            module top;
              reg [7:0] a = 0;
              always #5 a = a + 1;
              initial begin
                $dumpfile("OUT.vcd");
                )" +
               limit +
               R"(
                $dumpvars;
                #500 $dumpon;
                #5 $dumpall;
                #5 $finish;
              end
            endmodule
        )";
    };
    const std::string uncapped = run_vcd(design(""));
    // The header holds the temporary file's path, whose length depends on the platform, so
    // the limit is set past the header: the cut then falls among the value changes.
    const auto defs = uncapped.find("$enddefinitions");
    REQUIRE(defs != std::string::npos);
    const size_t      limit  = defs + 150;
    const std::string note   = std::format("$comment Dump file limit ({} bytes) reached. $end\n", limit);
    const std::string capped = run_vcd(design(std::format("$dumplimit({});", limit)));

    REQUIRE(capped.ends_with(note));
    REQUIRE(capped.size() <= limit);
    const std::string kept = capped.substr(0, capped.size() - note.size());
    // Strip $version before comparing: the two runs write to different temp paths.
    const auto after_version = [](const std::string& vcd) {
        const auto pos = vcd.find("$timescale\n");
        REQUIRE(pos != std::string::npos);
        return vcd.substr(pos);
    };
    const std::string whole = after_version(uncapped);
    const std::string head  = after_version(kept);
    REQUIRE(whole.starts_with(head));    // identical content up to the cut
    REQUIRE(whole.size() > head.size()); // and the run really was truncated
    CHECK(head.ends_with("\n"));         // no value cut short
    CHECK(changes_of(kept).find("#5\n") != std::string::npos);
    // The cut is as late as the limit allows: the next line, with the 5 bytes reserved for
    // an open section's $end and the comment, would not fit.
    const size_t next = whole.find('\n', head.size()) + 1 - head.size();
    CHECK(capped.size() + next + 5 > limit);
}

TEST_CASE("vcd: $dumplimit does not write a value that does not fit whole") {
    // A 64-bit value is one write. A limit inside it leaves it out rather than cutting it
    // short, and the file still stops within the limit.
    const auto design = [](const std::string& limit) {
        return R"(
            module top;
              logic [63:0] v = 0;
              initial begin
                $dumpfile("OUT.vcd");
                )" +
               limit +
               R"(
                $dumpvars;
                #1 v = '1;
                repeat (16) begin #1 v = 0; #1 v = 2; end // enough for every limit to cut
                #1 $finish;
              end
            endmodule
        )";
    };
    const std::string value = "b" + std::string(64, '1') + " !\n";
    // Where the value is in the whole dump: the header before it holds the temporary path.
    const size_t at = run_vcd(design("")).find(value);
    REQUIRE(at != std::string::npos);
    // The comment and the reserved $end take under 64 bytes, so these limits run from
    // cutting before the value to keeping all of it.
    bool omitted    = false;
    bool kept_whole = false;
    for (size_t cap = at; cap <= at + value.size() + 64; cap += 4) {
        const std::string note = std::format("$comment Dump file limit ({} bytes) reached. $end\n", cap);
        const std::string vcd  = run_vcd(design(std::format("$dumplimit({});", cap)));
        REQUIRE(vcd.size() <= cap);
        REQUIRE(vcd.ends_with(note));
        const std::string kept = vcd.substr(0, vcd.size() - note.size());
        CHECK(kept.ends_with("\n"));
        const bool whole = kept.find(value) != std::string::npos;
        CHECK((whole || kept.find("b11") == std::string::npos));
        omitted |= !whole;
        kept_whole |= whole;
    }
    CHECK(omitted);
    CHECK(kept_whole);
}

TEST_CASE("vcd: $dumplimit counts the header") {
    // The header is writes too: a limit smaller than its first line stops the dump before
    // that line, so the file is the comment alone.
    const std::string src = R"(
        module top; logic a = 1;
          initial begin $dumpfile("OUT.vcd"); $dumplimit(60); $dumpvars; end
        endmodule
    )";
    CHECK(run_vcd(src) == "$comment Dump file limit (60 bytes) reached. $end\n");
}

// Runs `source` in a fresh directory, and returns the file it wrote there as dump.vcd, the
// name a $dumpfile without one gives (LRM 21.7.1.1).
std::string run_default_name(const std::string& source) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / test::detail::unique_stem();
    std::filesystem::create_directories(dir);
    const std::filesystem::path before = std::filesystem::current_path();
    std::filesystem::current_path(dir);
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::fflush(stdout);
    const int  saved = dup(fileno(stdout));
    std::FILE* null  = std::fopen("/dev/null", "w");
    if (null != nullptr) {
        dup2(fileno(null), fileno(stdout));
    }
    ir::run_jit(*r.module, nullptr, {});
    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);
    if (null != nullptr) {
        std::fclose(null);
    }

    std::stringstream ss;
    ss << std::ifstream(dir / "dump.vcd").rdbuf(); // closed here: Windows cannot remove an open file
    std::filesystem::current_path(before);
    std::filesystem::remove_all(dir);
    return ss.str();
}

TEST_CASE("vcd: $dumpfile without a file name dumps to dump.vcd") {
    // LRM 21.7.1.1: the file name is optional and defaults to "dump.vcd", with or without
    // parentheses.
    for (const std::string form : { "", "()" }) {
        const std::string src = "module t; logic a = 1; initial begin $dumpfile" + form + "; $dumpvars; end endmodule";
        CHECK(changes_of(run_default_name(src)) == "#0\n1!\n");
    }
}

TEST_CASE("vcd: an escaped name keeps its backslash, and a dot in it is part of the name") {
    // LRM 5.6.1 and 21.7.2.1: a reference is an identifier, and an escaped one keeps its
    // backslash. A dot inside it is not a level of the hierarchy.
    const std::string src = R"(
        module sub;
          logic \c.d ;
          initial \c.d = 1;
        endmodule
        module top;
          logic \a+b , \x.y , plain;
          logic [1:0] \m+n [0:1];
          sub u();
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
          end
        endmodule
    )";
    CHECK(declarations(run_vcd(src)) == "scope top\n"
                                        "reg 1 \\a+b\n"
                                        "reg 1 \\x.y\n"
                                        "reg 1 plain\n"
                                        "reg 2 \\m+n [0] [1:0]\n"
                                        "reg 2 \\m+n [1] [1:0]\n"
                                        "scope u\n"
                                        "reg 1 \\c.d\n"
                                        "upscope\n"
                                        "upscope\n");
}

TEST_CASE("vcd: an event triggered before $dumpoff in the same step is written") {
    // LRM 21.7.1.4: while dumping is on, the dump records the changes of the time step,
    // and an event's trigger is one. The $dumpoff checkpoint then shows k as x.
    const std::string src = R"(
        module top; reg k; event e;
          initial begin $dumpfile("OUT.vcd"); k = 0; $dumpvars; #1 k = 1; ->e; $dumpoff; end
        endmodule
    )";
    CHECK(changes_of(run_vcd(src)) == "#0\n0!\n#1\nx!\n1\"\n");
}

TEST_CASE("vcd: $dumpall in a final procedure is dumped at the end time") {
    // LRM 21.7.1.4: $dumpall makes a checkpoint of the current values. The final
    // procedures run at the end time (9.2.3), so their checkpoint is written there.
    const std::string src = R"(
        module top; reg r = 0;
          initial begin $dumpfile("OUT.vcd"); $dumpvars; #1 r = 1; #1 r <= 0; end
          final $dumpall;
        endmodule
    )";
    CHECK(changes_of(run_vcd(src)) == "#0\n0!\n#1\n1!\n#2\n0!\n0!\n");
}

TEST_CASE("vcd: a $dumpall in a final procedure after $finish is dumped at the finish time") {
    // $finish ends the time step without its postponed region. The dump closes after the
    // final blocks, and the $dumpall they make checkpoints the value the step ended with.
    const std::string src = R"(
        module top; reg r = 0;
          initial begin $dumpfile("OUT.vcd"); $dumpvars; #1 r = 1; $finish; end
          final $dumpall;
        endmodule
    )";
    CHECK(body_of(run_vcd(src)) == "#0\n$dumpvars\n0!\n$end\n#1\n$dumpall\n1!\n$end\n");
}

// LRM 21.7.1.2: the execution of all $dumpvars tasks shall be at the same simulation time. The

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

// LRM 21.7.1.2: the execution of all $dumpvars tasks shall be at the same simulation time. The
// design runs in a child process, so its stderr is the run's own; the dump goes to a unique path.
std::string run_stderr(std::string source) {
    const std::string path = unique_path();
    const auto        tok  = source.find("OUT.vcd");
    REQUIRE(tok != std::string::npos);
    source.replace(tok, std::string_view("OUT.vcd").size(), path);
    const test::DesignRun run = test::run_design_captured(source);
    std::remove(path.c_str());
    return run.err;
}

int occurrences(const std::string& hay, std::string_view needle) {
    int n = 0;
    for (auto p = hay.find(needle); p != std::string::npos; p = hay.find(needle, p + needle.size())) {
        ++n;
    }
    return n;
}

constexpr std::string_view kLateDumpvars = "called at a later simulation time";

TEST_CASE("vcd: $dumpvars calls at a later time than the first are reported once") {
    const std::string err = run_stderr(R"(
        module top; reg r = 0;
          initial begin $dumpfile("OUT.vcd"); #1 r = 1; end
          initial begin $dumpvars; #1 $dumpvars; #1 $dumpvars; end
          initial #5 $finish;
        endmodule
    )");
    CHECK(occurrences(err, kLateDumpvars) == 1);
}

TEST_CASE("vcd: $dumpvars calls at the time of the first are not reported") {
    const std::string err = run_stderr(R"(
        module top; reg [7:0] a = 0;
          always #5 a = a + 1;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            $dumpoff;
            $dumpvars;
            #12 $finish;
          end
        endmodule
    )");
    CHECK(occurrences(err, kLateDumpvars) == 0);
}

TEST_CASE("vcd: two $dumpvars at one time write the dump one call writes") {
    const std::string one = R"(
        module top; reg [7:0] a = 0;
          always #5 a = a + 1;
          initial begin $dumpfile("OUT.vcd"); $dumpvars; #12 $finish; end
        endmodule
    )";
    const std::string two = R"(
        module top; reg [7:0] a = 0;
          always #5 a = a + 1;
          initial begin $dumpfile("OUT.vcd"); $dumpvars; $dumpvars; #12 $finish; end
        endmodule
    )";
    const auto        after_version = [](const std::string& vcd) {
        const auto pos = vcd.find("$timescale\n");
        REQUIRE(pos != std::string::npos);
        return vcd.substr(pos);
    };
    CHECK(after_version(run_vcd(two)) == after_version(run_vcd(one)));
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
    CHECK(contains(vcd,
                   "$scope module u0 $end\n$var integer 32 ! k $end\n$var event 1 # e $end\n"
                   "$var event 1 $ f $end\n$upscope $end\n$scope module u1 $end\n"
                   "$var integer 32 \" k $end\n$var event 1 % e $end\n$var event 1 & f $end\n"));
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

TEST_CASE("vcd: var_type and size follow the declaration, not the width or the matching type") {
    // 21.7.2.1, 21.7.5 and Table 21-11. `bit signed [31:0]` matches `int`, but is
    // not declared as one; an enum is dumped as its base type, and a packed
    // array of enums is a packed array; uwire is written as wire (21.7.2.3).
    const std::string src = R"(
        typedef int number_t;
        typedef time stamp_t;
        typedef enum {A, B} state_t;
        typedef enum logic [1:0] {E, F} level_t;
        typedef enum logic [4:1] {G = 1} offset_t;
        typedef enum logic [0:0] {H, I} bit_t;
        module tb;
          bit signed [31:0] bs;
          int unsigned iu;
          number_t tn;
          stamp_t ts;
          enum byte {C} eb;
          enum int {D} ei;
          state_t [1:0] sa;
          wire integer wi;
          uwire [3:0] uw;
          tri [7:0] tr;
          wire level_t we;
          offset_t eg;
          bit_t ev;
          realtime rt;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
          end
        endmodule
    )";
    CHECK(scope_vars(run_vcd(src)) == std::map<std::string, std::set<std::string>>{ { "module tb",
                                                                                      { "reg 32 bs [31:0]",
                                                                                        "integer 32 iu",
                                                                                        "integer 32 tn",
                                                                                        "time 64 ts",
                                                                                        "reg 8 eb [7:0]",
                                                                                        "integer 32 ei",
                                                                                        "reg 64 sa [63:0]",
                                                                                        "wire 32 wi [31:0]",
                                                                                        "wire 4 uw [3:0]",
                                                                                        "tri 8 tr [7:0]",
                                                                                        "wire 2 we [1:0]",
                                                                                        "reg 4 eg [4:1]",
                                                                                        "reg 1 ev [0:0]",
                                                                                        "realtime 64 rt" } } });
}

TEST_CASE("vcd: instances that differ in a parameter keep their own types and ranges") {
    // 21.7.2.3 a) and Table 21-11: what is declared differs per instance.
    const std::string                                  src = R"(
        module m #(int L = 0, type T = int);
          logic [L+3:L] v;
          T x;
        endmodule
        module tb;
          m #(0, int) a();
          m #(4, bit [31:0]) b();
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
          end
        endmodule
    )";
    const std::map<std::string, std::set<std::string>> want{
        { "module tb/module a", { "reg 4 v [3:0]", "integer 32 x" } },
        { "module tb/module b", { "reg 4 v [7:4]", "reg 32 x [31:0]" } },
    };
    CHECK(scope_vars(run_vcd(src)) == want);
}

TEST_CASE("vcd: an array port names its elements as the port declares them") {
    // 21.7.2.3 d). A ref port shares the array element by element from the left
    // (13.5.2), and its own range names the elements.
    const std::string src = R"(
        module c(ref logic [7:0] r [2:3]);
          initial #1 r[2] = 8'd22;
        endmodule
        module tb;
          logic [7:0] m [1:0];
          c u(m);
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    // Codes `!` and `"` are m[1] and m[0]; r[2] is the leftmost, as m[1] is.
    CHECK(contains(vcd, "$var reg 8 ! m[1] [7:0] $end\n$var reg 8 \" m[0] [7:0] $end\n"));
    CHECK(contains(vcd, "$var reg 8 ! r[2] [7:0] $end\n$var reg 8 \" r[3] [7:0] $end\n"));
    CHECK(contains(changes_of(vcd), "#1\nb10110 !\n"));
}

TEST_CASE("vcd: a function returning an event is dumped as an event") {
    const std::string src = R"(
        module tb;
          event e;
          function event pick(input bit s);
            if (s) pick = e;
          endfunction
          initial begin
            event got;
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 got = pick(1);
            #1 ->e;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(scope_vars(vcd) ==
          std::map<std::string, std::set<std::string>>{ { "module tb", { "event 1 e" } },
                                                        { "module tb/begin unnamedblk1", { "event 1 got" } },
                                                        { "module tb/function pick", { "event 1 pick", "reg 1 s" } } });
    CHECK(changes_of(vcd).find('b') == std::string::npos);
}

TEST_CASE("vcd: a vector's reference has its index range, and [0:0] is written as a vector") {
    // 21.7.2.3 a), 6.9, 21.7.5: the declared range of a vector, `[width-1:0]`
    // for the other packed shapes, and vector values also at one bit (21.7.2.2).
    const std::string src = R"(
        typedef logic [0:7] up_t;
        module tb;
          up_t up = 8'h80;
          logic [3:-2] mixed;
          logic [-1:-4] negative;
          logic [3:3] high = 0;
          logic [3:2][0:3] two;
          struct packed { logic only; } one;
          logic plain = 0;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 high = 1; plain = 1;
            #1 $dumpoff;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(declarations(vcd) == "scope tb\n"
                               "reg 8 up [0:7]\n"
                               "reg 6 mixed [3:-2]\n"
                               "reg 4 negative [-1:-4]\n"
                               "reg 1 high [3:3]\n"
                               "reg 8 two [7:0]\n"
                               "reg 1 one [0:0]\n"
                               "reg 1 plain\n"
                               "upscope\n");
    // Codes `!` to `'` in declaration order.
    CHECK(contains(vcd, "b10000000 !\n"));
    CHECK(contains(vcd, "#1\nb1 $\n1'\n"));
    CHECK(contains(vcd, "bx $\n"));
    CHECK(contains(vcd, "bx &\n"));
    CHECK(contains(vcd, "x'\n"));
}

TEST_CASE("vcd: a port is described by its own declaration, not by the signal it is connected to") {
    // Each name has its own declared type and range, also where the two have one
    // storage and may share an identifier code (21.7.2.3 b).
    const std::string           src = R"(
        module p(input wire [0:3] a, output tri [7:4] q, input var logic [0:0] flag, input var int k,
                 ref logic [-2:-5] r);
        endmodule
        module tb;
          logic [3:0] v = 2;
          wire [3:0] n;
          wire [7:4] w;
          logic s = 0;
          logic signed [31:0] word = 0;
          p u1(.a(n), .q(w), .flag(s), .k(word), .r(v));
          p u2(.a(n), .q(), .flag(s & 1'b1), .k(word + 1), .r(v));
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 s = 1;
          end
        endmodule
    )";
    const std::string           vcd = run_vcd(src);
    const std::set<std::string> ports{
        "wire 4 a [0:3]", "tri 4 q [7:4]", "reg 1 flag [0:0]", "integer 32 k", "reg 4 r [-2:-5]"
    };
    const std::map<std::string, std::set<std::string>> want{
        { "module tb", { "reg 4 v [3:0]", "wire 4 n [3:0]", "wire 4 w [7:4]", "reg 1 s", "reg 32 word [31:0]" } },
        { "module tb/module u1", ports },
        { "module tb/module u2", ports },
    };
    CHECK(scope_vars(vcd) == want);
}

TEST_CASE("vcd: a one-bit vector and a scalar that hold one value are each written in their own format") {
    // 21.7.2.2: "Each type is dumped in its own format", so names share a code
    // only if their values are written alike. `[0:0]` is a vector (6.9).
    const std::string src = R"(
        module c(input var logic [0:0] f, input var logic g);
        endmodule
        module tb;
          logic s = 0;
          logic [0:0] v = 0;
          wire [0:0] w;
          assign w = s;
          c u(.f(s), .g(v));
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 s = 1; v = 1;
            #1 $dumpoff;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    // What a $var line's code is, by reference.
    const auto code = [&](const std::string& ref) {
        const size_t end   = vcd.find(" " + ref + " $end");
        const size_t start = vcd.rfind(' ', end - 1);
        REQUIRE(end != std::string::npos);
        return vcd.substr(start + 1, end - start - 1);
    };
    for (const std::string& scalar : { code("s"), code("g") }) {
        CHECK(contains(vcd, "#0\n$dumpvars\n"));
        CHECK(contains(vcd, "\n1" + scalar + "\n"));
        CHECK(contains(vcd, "\nx" + scalar + "\n"));
        CHECK(!contains(vcd, " " + scalar + "\n"));
    }
    for (const std::string& vector : { code("f [0:0]"), code("v [0:0]"), code("w [0:0]") }) {
        CHECK(contains(vcd, "\nb1 " + vector + "\n"));
        CHECK(contains(vcd, "\nbx " + vector + "\n"));
        CHECK(!contains(vcd, "\n1" + vector + "\n"));
    }
}

TEST_CASE("vcd: an interconnect port is typed as the net it is merged with") {
    // It has no net type of its own (6.6.8): 23.3.3.7.1 makes the merged net
    // that of the other side.
    const std::string                                  src = R"(
        module leaf(inout interconnect p);
        endmodule
        module pulled(inout tri1 p);
        endmodule
        module tb;
          wire a, b;
          leaf u(a);
          leaf v(b);
          pulled t(b);
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
          end
        endmodule
    )";
    const std::map<std::string, std::set<std::string>> want{
        { "module tb", { "wire 1 a", "wire 1 b" } },
        { "module tb/module u", { "wire 1 p" } },
        { "module tb/module v", { "tri1 1 p" } },
        { "module tb/module t", { "tri1 1 p" } },
    };
    CHECK(scope_vars(run_vcd(src)) == want);
}

TEST_CASE("vcd: every net and variable type, as a signal, as each kind of port and in an interface") {
    // The var_type and size of 21.7.2.1, 21.7.5 and Table 21-11, the range of
    // 21.7.2.3 a). A position a type cannot be declared in is left out.
    enum : unsigned { Sig = 1, In = 2, Out = 4, Inout = 8, Ref = 16, If = 32 };
    constexpr unsigned net  = Sig | In | Out | Inout | If;
    constexpr unsigned var  = Sig | In | Out | Ref | If;
    struct Row {
        const char* type;
        unsigned    positions;
        const char* var; // var_type and size, or null for no `$var`
        const char* range = "";
    };
    const Row rows[] = {
        { "wire", net, "wire 1" },
        { "tri", net, "tri 1" },
        { "tri0", net, "tri0 1" },
        { "tri1", net, "tri1 1" },
        { "triand", net, "triand 1" },
        { "trior", net, "trior 1" },
        { "wand", net, "wand 1" },
        { "wor", net, "wor 1" },
        { "uwire", net & ~Inout, "wire 1" },
        { "supply0", net, "supply0 1" },
        { "supply1", net, "supply1 1" },
        { "bit", var, "reg 1" },
        { "logic", var, "reg 1" },
        { "reg", var, "reg 1" },
        { "byte", var, "reg 8", "[7:0]" },
        { "shortint", var, "reg 16", "[15:0]" },
        { "int", var, "integer 32" },
        { "longint", var, "reg 64", "[63:0]" },
        { "integer", var, "integer 32" },
        { "time", var, "time 64" },
        { "real", var, "real 64" },
        { "shortreal", var, "real 64" },
        { "realtime", var, "realtime 64" },
        { "enum_t", var, "integer 32" },
        { "based_t", var, "reg 3", "[2:0]" },
        { "struct_t", var, "reg 4", "[3:0]" },
        { "union_t", var, "reg 4", "[3:0]" },
        { "event", var, "event 1" },
        { "either_t", var, nullptr },
        { "chandle", Sig | If, nullptr },
        { "virtual plain", Sig, nullptr },
    };
    const std::string types = R"(
        typedef enum {A, B} enum_t;
        typedef enum logic [2:0] {C, D} based_t;
        typedef struct packed { logic [3:0] a; } struct_t;
        typedef union packed { logic [3:0] a; bit [3:0] b; } union_t;
        typedef union { int i; shortint s; } either_t;
        interface plain;
        endinterface
    )";
    struct Position {
        unsigned    bit;
        const char* dir;
        const char* inst;
    };
    const Position ports[] = {
        { In, "input", "u_in" }, { Out, "output", "u_out" }, { Inout, "inout", "u_io" }, { Ref, "ref", "u_ref" }
    };

    for (const Row& row : rows) {
        CAPTURE(row.type);
        const std::string                            type   = row.type;
        const bool                                   is_net = (row.positions & Inout) != 0 || type == "uwire";
        std::string                                  mods   = types;
        std::string                                  body   = type + " s;\n";
        std::map<std::string, std::set<std::string>> want;
        const auto                                   expect = [&](const std::string& scope, const char* name) {
            if (row.var != nullptr) {
                want[scope].insert(std::string(row.var) + " " + name + (*row.range ? " " : "") + row.range);
            }
        };
        expect("module tb", "s");
        for (const Position& p : ports) {
            if ((row.positions & p.bit) == 0) {
                continue;
            }
            // An input or output variable is declared `var` (23.2.2.3).
            const std::string kind = !is_net && p.bit != Ref ? " var " : " ";
            mods += "module m_" + std::string(p.inst) + "(" + p.dir + kind + type + " p);\nendmodule\n";
            body += type + " s_" + p.inst + ";\nm_" + p.inst + " " + p.inst + "(s_" + p.inst + ");\n";
            expect("module tb", ("s_" + std::string(p.inst)).c_str());
            expect("module tb/module " + std::string(p.inst), "p");
        }
        if ((row.positions & If) != 0) {
            mods += "interface holds;\n" + type + " p;\nendinterface\n";
            body += "holds u_if();\n";
            expect("module tb/module u_if", "p");
        }
        const std::string src =
          mods + "module tb;\n" + body + "initial begin $dumpfile(\"OUT.vcd\"); $dumpvars; end\nendmodule\n";
        CHECK(scope_vars(run_vcd(src)) == want);
    }

    // An interconnect is declared as a port here and takes the net's type.
    CHECK(scope_vars(run_vcd(R"(
        module m(inout interconnect p);
        endmodule
        module tb;
          wand s;
          m u(s);
          initial begin $dumpfile("OUT.vcd"); $dumpvars; end
        endmodule
    )")) == std::map<std::string, std::set<std::string>>{ { "module tb", { "wand 1 s" } },
                                                          { "module tb/module u", { "wand 1 p" } } });
}

TEST_CASE("vcd: a variable whose type has no VCD type is left out") {
    // 21.7.5: only "some" SystemVerilog types can be dumped. A $var of one of
    // these would hold an address or a meaningless number.
    const std::string src = R"(
        interface intf;
          logic req;
        endinterface
        module tb;
          typedef union { int i; shortint s; } either_t;
          chandle handle, handles[2];
          either_t u, us[2][2];
          covergroup cg; endgroup
          cg cover_handle = new;
          intf bus();
          virtual intf vif, vifs[2];
          event events[2];
          event e;
          logic a;
          function chandle f(); static chandle last; return last; endfunction
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            void'(f());
            #1 vif = bus; u.i = 5; a = 1; -> e;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    CHECK(scope_vars(vcd) ==
          std::map<std::string, std::set<std::string>>{ { "module tb", { "event 1 e", "reg 1 a" } },
                                                        { "module tb/module bus", { "reg 1 req" } } });
    // Only `a` and `e` change at #1, on the codes their $var lines give.
    CHECK(changes_of(vcd).substr(changes_of(vcd).find("#1\n")) == "#1\n1!\n1\"\n");
}

TEST_CASE("vcd: a package's dump holds only the variables it declares") {
    // An array method's iterator and a package function's implicit return
    // variable are nobody's declaration: neither is dumped, nor named by the
    // warning for the unpacked structs left out, which names a static local
    // once per scope.
    const std::string src = R"(
        package p;
          typedef struct { int a; } us;
          us arr[2];
          int a[2] = '{1, 2};
          int s = a.sum(x) with (x * 2);
          int t = arr.sum(y) with (y.a);
          function us f(int x); static us kept; f.a = x; kept.a = x; endfunction
        endpackage
        module tb;
          int m;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            m = p::f(3).a + p::s;
          end
        endmodule
    )";
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(run_vcd(src)) ==
          Vars{ { "module tb", { "integer 32 m" } },
                { "module p", { "integer 32 a[0]", "integer 32 a[1]", "integer 32 s", "integer 32 t" } },
                { "module p/function f", { "integer 32 x" } } });
    const LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(contains(r.diagnostic_text(), "2 in all, the first 'p.arr'"));
}

#ifndef _WIN32
// A forked child, as DPI code may make one, has the parent's dump state and the
// pipe that wakes its writer, but no writer thread. A crash there must not reach
// the parent's.
TEST_CASE("vcd: a crash flush in a forked child leaves the parent's dump alone") {
    const std::string path   = unique_path();
    uint8_t           value  = 0;
    const rt_vcd_row  rows[] = {
        { .kind = RT_VCD_ROW_SCOPE, .name_len = 1, .name = "t", .flags = RT_VCD_SCOPE_MODULE },
        { .kind     = RT_VCD_ROW_VAR,
          .name_len = 1,
          .name     = "v",
          .width    = 8,
          .mm       = &value,
          .var_type = "reg",
          .range    = "" },
        { .kind = RT_VCD_ROW_UPSCOPE },
    };
    rt_vcd_open(path.c_str(), static_cast<uint32_t>(path.size()), 1, nullptr, 0);
    rt_vcd_dumpvars(nullptr, 1000000, rows, 3);
    rt_vcd_flush(0);
    const pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
        rt_vcd_crash_flush();
        _exit(0);
    }
    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    value = 1;
    rt_vcd_touch(0);
    rt_vcd_flush(5);
    rt_vcd_close();

    std::stringstream ss;
    ss << std::ifstream(path).rdbuf();
    std::remove(path.c_str());
    CHECK(body_of(ss.str()) == "#0\n$dumpvars\nb0 !\n$end\n#5\nb1 !\n");
}
#endif

TEST_CASE("vcd: an interface subroutine's formal dumps once, including through a virtual interface") {
    // LRM 13.4.2, 21.7.1.2: a static formal declared ahead of the body for an
    // interface instance must not be declared again when the body is built.
    const std::string fn_src = R"(
        interface ifc;
          int d;
          function int g(int a);
            return a;
          endfunction
        endinterface
        module top;
          ifc i0();
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 i0.d = i0.g(3);
            #1 $finish;
          end
        endmodule
    )";
    const std::string fn_vcd = run_vcd(fn_src);
    CHECK(declarations(fn_vcd) ==
          "scope top\nscope i0\ninteger 32 d\nscope g\ninteger 32 a\ninteger 32 g\nupscope\nupscope\nupscope\n");
    CHECK(changes_of(fn_vcd).substr(changes_of(fn_vcd).find("#1\n")) == "#1\nb11 !\nb11 \"\n");

    const std::string vif_src = R"(
        interface I;
          logic d = 0;
          task st(input logic v);
            d = v;
          endtask
        endinterface
        module tb;
          I i();
          virtual I v;
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            v = i;
            #1 v.st(1);
            #1 $finish;
          end
        endmodule
    )";
    const std::string vif_vcd = run_vcd(vif_src);
    CHECK(declarations(vif_vcd) == "scope tb\nscope i\nreg 1 d\nscope st\nreg 1 v\nupscope\nupscope\nupscope\n");
    CHECK(changes_of(vif_vcd).substr(changes_of(vif_vcd).find("#1\n")) == "#1\n1!\n1\"\n");
}

TEST_CASE("vcd: a write-only static function dumps its return variable") {
    // LRM 13.4.1, 13.4.2, 21.7.1.2: the implicit return variable of a static
    // function is a static variable even when every path writes it before reading it.
    const std::string src = R"(
        interface ifc;
          function static int h(input int b);
            h = b + 2;
          endfunction
        endinterface
        module t;
          ifc i0();
          function static int f(input int a);
            f = a + 1;
          endfunction
          function automatic int fa(input int a);
            fa = a + 3;
          endfunction
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 void'(f(1));
            void'(i0.h(2));
            void'(fa(4));
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) == Vars{ { "module t/function f", { "integer 32 a", "integer 32 f" } },
                                   { "module t/module i0/function h", { "integer 32 b", "integer 32 h" } } });
    const std::string after = changes_of(vcd).substr(changes_of(vcd).find("#1\n"));
    CHECK(contains(after, "b10 "));  // f = 1 + 1
    CHECK(contains(after, "b100 ")); // h = 2 + 2
}

TEST_CASE("vcd: unpacked-array formals of static subroutines dump their elements") {
    // LRM 13.4.2, 21.7.1.2: a fixed-size unpacked-array formal of a static
    // subroutine is a static variable, like a static local of the same type.
    const std::string src = R"(
        package p;
          function static int pf(input logic [3:0] pa[2]);
            pf = pa[0] + pa[1];
          endfunction
        endpackage
        module tb;
          logic [3:0] m[2] = '{1, 2};
          logic [3:0] md[3:2] = '{5, 6};
          real rm[2] = '{1.5, 2.5};
          logic [3:0] out_m[2];
          int y;
          function int f(input logic [3:0] a[2], input logic [3:0] d[3:2], input real r[2], input int k);
            static logic [3:0] loc[2];
            loc = a;
            f = int'(a[0]) + int'(loc[1]) + int'(d[3]) + int'(r[0]) + k;
          endfunction
          function automatic int fa(input logic [3:0] aa[2]);
            return int'(aa[0]);
          endfunction
          task ts(output logic [3:0] o[2]);
            o[0] = 4'd7;
            o[1] = 4'd8;
            #2;
          endtask
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars;
            #1 y = f(m, md, rm, 3) + p::pf(m) + fa(m);
            ts(out_m);
            #1 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    const auto vars       = scope_vars(vcd);
    CHECK(vars.at("module tb/function f") == std::set<std::string>{ "integer 32 f",
                                                                    "integer 32 k",
                                                                    "real 64 r[0]",
                                                                    "real 64 r[1]",
                                                                    "reg 4 a[0] [3:0]",
                                                                    "reg 4 a[1] [3:0]",
                                                                    "reg 4 d[2] [3:0]",
                                                                    "reg 4 d[3] [3:0]",
                                                                    "reg 4 loc[0] [3:0]",
                                                                    "reg 4 loc[1] [3:0]" });
    CHECK(vars.at("module tb/task ts") == std::set<std::string>{ "reg 4 o[0] [3:0]", "reg 4 o[1] [3:0]" });
    CHECK(vars.at("module p/function pf") == std::set<std::string>{ "reg 4 pa[0] [3:0]", "reg 4 pa[1] [3:0]" });
    const std::string after = changes_of(vcd).substr(changes_of(vcd).find("#1\n"));
    CHECK(contains(after, "r1.5 "));
    CHECK(contains(after, "r2.5 "));
    CHECK(contains(after, "b111 "));  // o[0] = 7
    CHECK(contains(after, "b1000 ")); // o[1] = 8
}

TEST_CASE("vcd: a port connected to a package variable dumps under $dumpvars(0, top)") {
    // LRM 21.7.1.2: $dumpvars(0, top) dumps every variable under top, including
    // ports aliased to package variables that the dump does not list directly.
    const std::string src = R"(
        package p;
          logic [3:0] bus = 0;
          logic [3:0] inv = 4'd2;
          logic [3:0] outv;
          logic [3:0] arr[2] = '{4'd1, 4'd2};
        endpackage
        module sub(
          ref logic [3:0] r,
          input logic [3:0] a,
          output logic [3:0] o,
          ref logic [3:0] ar[2]
        );
          initial begin
            #1 r = 4'd3;
            o = a + 4'd4;
            ar[1] = 4'd9;
          end
        endmodule
        module top;
          sub u(p::bus, p::inv, p::outv, p::arr);
          initial begin
            $dumpfile("OUT.vcd");
            $dumpvars(0, top);
            #3 $finish;
          end
        endmodule
    )";
    const std::string vcd = run_vcd(src);
    using Vars            = std::map<std::string, std::set<std::string>>;
    CHECK(scope_vars(vcd) ==
          Vars{ { "module top/module u",
                  { "reg 4 ar[0] [3:0]", "reg 4 ar[1] [3:0]", "reg 4 o [3:0]", "reg 4 r [3:0]", "wire 4 a [3:0]" } } });
    const std::string after = changes_of(vcd).substr(changes_of(vcd).find("#1\n"));
    CHECK(contains(after, "b11 "));   // r = 3
    CHECK(contains(after, "b110 "));  // o = 2 + 4
    CHECK(contains(after, "b1001 ")); // ar[1] = 9

    // Bare $dumpvars still lists both the package variable and the port alias.
    const std::string bare_src = R"(
        package p; logic [3:0] bus = 0; endpackage
        module sub(ref logic [3:0] r); initial begin #1 r = 3; end endmodule
        module top;
          sub u(p::bus);
          initial begin $dumpfile("OUT.vcd"); $dumpvars; #2 $finish; end
        endmodule
    )";
    const std::string bare_vcd = run_vcd(bare_src);
    CHECK(scope_vars(bare_vcd) ==
          Vars{ { "module p", { "reg 4 bus [3:0]" } }, { "module top/module u", { "reg 4 r [3:0]" } } });
    CHECK(changes_of(bare_vcd).substr(changes_of(bare_vcd).find("#1\n")) == "#1\nb11 !\n");
}

TEST_CASE("vcd: $version records the $dumpfile call text as written") {
    // LRM 21.7.2.3: $version names the $dumpfile call with its unevaluated
    // filename expression.
    const auto version_of = [](const std::string& vcd) {
        const auto start = vcd.find("$version\n");
        REQUIRE(start != std::string::npos);
        const auto end = vcd.find("$end\n", start);
        REQUIRE(end != std::string::npos);
        return vcd.substr(start, end - start + 5);
    };

    const std::string path   = unique_path();
    const auto        slash  = path.rfind('/');
    const std::string dir    = slash == std::string::npos ? "" : path.substr(0, slash + 1);
    const std::string file   = slash == std::string::npos ? path : path.substr(slash + 1);
    const std::string expr   = "{\"" + dir + "\", \"" + file + "\"}";
    const std::string concat = "module t; logic a = 0; initial begin $dumpfile(" + expr + "); $dumpvars; end endmodule";
    const LowerResult r1     = lower_text(concat);
    REQUIRE_MESSAGE(r1.ok, r1.diagnostic_text());
    ir::run_jit(*r1.module, nullptr, {});
    std::stringstream s1;
    s1 << std::ifstream(path).rdbuf();
    std::remove(path.c_str());
    CHECK(contains(version_of(s1.str()), "\t$dumpfile(" + expr + ")\n"));

    const std::string var_src = "module t; logic a = 0; initial begin automatic string fname = \"" + path +
                                "\"; $dumpfile(fname); $dumpvars; end endmodule";
    const LowerResult r2      = lower_text(var_src);
    REQUIRE_MESSAGE(r2.ok, r2.diagnostic_text());
    ir::run_jit(*r2.module, nullptr, {});
    std::stringstream s2;
    s2 << std::ifstream(path).rdbuf();
    std::remove(path.c_str());
    CHECK(contains(version_of(s2.str()), "\t$dumpfile(fname)\n"));

    // Omitted filename forms still record the call as written.
    const std::string empty =
      version_of(run_default_name("module t; logic a = 1; initial begin $dumpfile; $dumpvars; end endmodule"));
    CHECK(contains(empty, "\t$dumpfile\n"));
    const std::string parens =
      version_of(run_default_name("module t; logic a = 1; initial begin $dumpfile(); $dumpvars; end endmodule"));
    CHECK(contains(parens, "\t$dumpfile()\n"));
}
