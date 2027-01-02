#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

// One branch site's counts, label -> count ("then"/"else", "continue"/"exit",
// "arm0".."armK"/"default").
using Counts = std::map<std::string, long>;

namespace doctest {
template<>
struct StringMaker<Counts> {
    static String convert(const Counts& c) {
        std::string s = "{";
        for (const auto& [label, n] : c) {
            if (s.size() > 1) {
                s += ' ';
            }
            s += label + "=" + std::to_string(n);
        }
        s += "}";
        return String(s.c_str());
    }
};
} // namespace doctest

namespace {

// Run a design with a feedback report path and return the report it wrote.
std::string report_of(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    // The runtime opens the report path itself, so the test hands over a name.
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".fb")).string();
    ir::SimulationConfig cfg;
    cfg.feedback_report = path;

    std::FILE* devnull = std::tmpfile();
    REQUIRE(devnull != nullptr);
    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(devnull), fileno(stdout));
    ir::run_jit(*r.module, nullptr, cfg, {}, loc_resolver(r));
    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);
    std::fclose(devnull);

    std::FILE* f = std::fopen(path.c_str(), "rb");
    REQUIRE_MESSAGE(f != nullptr, "the run wrote no feedback report");
    std::string out;
    char        buf[512];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    std::fclose(f);
    std::remove(path.c_str());
    return out;
}

// The 1-based line of `source` holding `marker` (an SV comment such as
// "// [if]"), so tests never count raw-string lines by hand. The marker must
// occur exactly once.
int line_of(std::string_view source, std::string_view marker) {
    const size_t at = source.find(marker);
    REQUIRE_MESSAGE(at != std::string_view::npos, "no marker " << std::string(marker));
    REQUIRE_MESSAGE(source.find(marker, at + 1) == std::string_view::npos,
                    "marker " << std::string(marker) << " is not unique");
    return 1 + static_cast<int>(std::count(source.begin(), source.begin() + at, '\n'));
}

// The counts of the unique `kind` site whose <where> (file:line:col) is on
// source line `line`. A site line reads `<where> <kind> <label> <n> ...`.
Counts site(const std::string& report, int line, std::string_view kind) {
    std::vector<Counts> found;
    std::istringstream  in(report);
    std::string         text;
    while (std::getline(in, text)) {
        std::istringstream       ls(text);
        std::vector<std::string> tok;
        for (std::string t; ls >> t;) {
            tok.push_back(t);
        }
        const auto k = std::find(tok.begin(), tok.end(), kind);
        if (k == tok.end() || k == tok.begin()) {
            continue;
        }
        // <where> is the token(s) before the kind; the line sits between the
        // last two colons (the file name is unspecified and may hold colons).
        std::string where;
        for (auto w = tok.begin(); w != k; ++w) {
            where += (where.empty() ? "" : " ") + *w;
        }
        const size_t c2 = where.rfind(':');
        if (c2 == std::string::npos || c2 == 0) {
            continue;
        }
        const size_t c1 = where.rfind(':', c2 - 1);
        if (c1 == std::string::npos) {
            continue;
        }
        const std::string ln  = where.substr(c1 + 1, c2 - c1 - 1);
        char*             end = nullptr;
        const long        at  = std::strtol(ln.c_str(), &end, 10);
        if (ln.empty() || *end != '\0' || at != line) {
            continue;
        }
        Counts       c;
        const size_t first = static_cast<size_t>(k - tok.begin()) + 1;
        REQUIRE_MESSAGE((tok.size() - first) % 2 == 0, "malformed site line: " << text);
        for (size_t i = first; i + 1 < tok.size(); i += 2) {
            c[tok[i]] = std::strtol(tok[i + 1].c_str(), nullptr, 10);
        }
        found.push_back(c);
    }
    REQUIRE_MESSAGE(found.size() == 1,
                    "expected exactly one " << std::string(kind) << " site on line " << line << ", found "
                                            << found.size() << " in:\n"
                                            << report);
    return found.front();
}

} // namespace

TEST_CASE("feedback: the report starts with its version header") {
    const std::string report = report_of(R"(
        module m;
          int n;
          initial n = 1;
        endmodule
    )");
    CHECK(report.rfind("clotho-feedback 0\n", 0) == 0);
}

// 1. if/else under a for loop with a known pattern.
TEST_CASE("feedback: if/else inside a loop counts each branch taken") {
    const std::string src    = R"(
        module m;
          int t, e;
          initial begin
            for (int i = 0; i < 10; i++) begin  // [for]
              if (i % 3 == 0)                   // [if]
                t++;
              else
                e++;
            end
          end
          final $display("%0d %0d", t, e);
        endmodule
    )";
    const std::string report = report_of(src);
    // i = 0..9; i%3==0 for i in {0,3,6,9} -> then 4, the other 6 -> else 6.
    CHECK(site(report, line_of(src, "// [if]"), "cond") == Counts{ { "then", 4 }, { "else", 6 } });
    // The test i<10 passes for i=0..9 (10 times) and fails once at i=10.
    CHECK(site(report, line_of(src, "// [for]"), "loop") == Counts{ { "continue", 10 }, { "exit", 1 } });
}

// 2. if without else; if on an x (and a z) condition counts as else (LRM 12.4).
TEST_CASE("feedback: if without else and an unknown condition count as else") {
    const std::string src    = R"(
        module m;
          logic u;
          wire  w;
          int c, d;
          initial begin
            for (int i = 0; i < 5; i++)
              if (i > 1)                       // [noelse]
                c++;
            for (int j = 0; j < 3; j++) begin
              if (u)                           // [x]
                c++;
              if (!u)                          // [notx]
                d++;
              else
                d--;
              if (w)                           // [z]
                c++;
            end
          end
          final $display("%0d %0d", c, d);
        endmodule
    )";
    const std::string report = report_of(src);
    // i = 0..4; i>1 for i in {2,3,4} -> then 3; i in {0,1} -> else 2 (no else clause).
    CHECK(site(report, line_of(src, "// [noelse]"), "cond") == Counts{ { "then", 3 }, { "else", 2 } });
    // u is a never-assigned logic, x throughout; x is not true -> else, 3 iterations.
    CHECK(site(report, line_of(src, "// [x]"), "cond") == Counts{ { "then", 0 }, { "else", 3 } });
    // !x is x (LRM 11.4.7) -> else each of the 3 iterations.
    CHECK(site(report, line_of(src, "// [notx]"), "cond") == Counts{ { "then", 0 }, { "else", 3 } });
    // w is an undriven wire, z throughout (LRM 6.6.1); z is not true -> else 3.
    CHECK(site(report, line_of(src, "// [z]"), "cond") == Counts{ { "then", 0 }, { "else", 3 } });
}

// 3. Loops: nested for, while exited by break, plain while, repeat, do-while.
TEST_CASE("feedback: loop tests count continues and test-failure exits") {
    const std::string src    = R"(
        module m;
          int n, w, q, r, z0, cnt, d;
          initial begin
            n = 0;
            for (int j = 0; j < 3; j++) begin        // [outer]
              for (int k = 0; k < 4; k++)            // [inner]
                n++;
            end
            w = 0;
            while (w < 100) begin                    // [brk]
              if (w == 5)                            // [brkif]
                break;
              w++;
            end
            q = 0;
            while (q < 3)                            // [while]
              q++;
            r = 4;
            z0 = 0;
            cnt = 0;
            repeat (r)                               // [rep]
              cnt++;
            repeat (z0)                              // [rep0]
              cnt++;
            d = 0;
            do begin                                 // [do]
              d++;
            end
            while (d < 3);
          end
          final $display("%0d %0d %0d %0d %0d", n, w, q, cnt, d);
        endmodule
    )";
    const std::string report = report_of(src);
    // Inner loop runs its body N=4 times per entry, entered M=3 times:
    // continue 4*3 = 12, exit once per entry = 3.
    CHECK(site(report, line_of(src, "// [inner]"), "loop") == Counts{ { "continue", 12 }, { "exit", 3 } });
    // Outer: j = 0..2 pass (3), j = 3 fails (1).
    CHECK(site(report, line_of(src, "// [outer]"), "loop") == Counts{ { "continue", 3 }, { "exit", 1 } });
    // w<100 passes with w = 0,1,2,3,4,5 (6 times); at w==5 the body breaks,
    // which is not a test-failure exit -> exit 0.
    CHECK(site(report, line_of(src, "// [brk]"), "loop") == Counts{ { "continue", 6 }, { "exit", 0 } });
    // w==5 is checked for w = 0..5: true once, false 5 times.
    CHECK(site(report, line_of(src, "// [brkif]"), "cond") == Counts{ { "then", 1 }, { "else", 5 } });
    // q<3 passes for q = 0,1,2 and fails at q = 3.
    CHECK(site(report, line_of(src, "// [while]"), "loop") == Counts{ { "continue", 3 }, { "exit", 1 } });
    // repeat (4): remaining count 4,3,2,1 > 0 passes 4 times, 0 fails once.
    CHECK(site(report, line_of(src, "// [rep]"), "loop") == Counts{ { "continue", 4 }, { "exit", 1 } });
    // repeat (0): the first test already fails.
    CHECK(site(report, line_of(src, "// [rep0]"), "loop") == Counts{ { "continue", 0 }, { "exit", 1 } });
    // do-while: body runs unconditionally (d=1), then d<3 tested at d = 1, 2
    // (pass, 2 more bodies) and d = 3 (fail). Body ran k=3 times: continue
    // k-1 = 2, exit 1.
    CHECK(site(report, line_of(src, "// [do]"), "loop") == Counts{ { "continue", 2 }, { "exit", 1 } });
}

// 4. Short-circuit && and || with 2-state known operands.
TEST_CASE("feedback: && and || count whether the right operand was evaluated") {
    const std::string src    = R"(
        module m;
          bit r1, r2;
          initial begin
            for (int i = 0; i < 6; i++) begin
              r1 = (i > 1) && (i < 4);                // [and]
              r2 = (i < 1) || (i == 5);               // [or]
            end
          end
          final $display("%0d %0d", r1, r2);
        endmodule
    )";
    const std::string report = report_of(src);
    // i = 0..5. &&: left i>1 true for i in {2,3,4,5} -> then 4 (right evaluated);
    // false for {0,1} -> else 2.
    CHECK(site(report, line_of(src, "// [and]"), "select") == Counts{ { "then", 4 }, { "else", 2 } });
    // ||: left i<1 true only for i=0 -> else 1; false for i = 1..5 -> then 5.
    CHECK(site(report, line_of(src, "// [or]"), "select") == Counts{ { "then", 5 }, { "else", 1 } });
}

// 5. Constant case on a 2-bit 2-state selector.
TEST_CASE("feedback: a constant case counts each arm and the default") {
    const std::string src    = R"(
        module m;
          bit [1:0] s;
          int c0, c1, c2, cd, g0, g1;
          initial begin
            for (int i = 0; i < 10; i++) begin
              s = i[1:0];
              case (s)                                // [case]
                2'd0: c0++;
                2'd1: c1++;
                2'd2: c2++;
                default: cd++;
              endcase
              case (s)                                // [group]
                2'd0, 2'd3: g0++;
                2'd1: g1++;
              endcase
            end
          end
          final $display("%0d %0d %0d %0d %0d %0d", c0, c1, c2, cd, g0, g1);
        endmodule
    )";
    const std::string report = report_of(src);
    // i = 0..9 gives s = 0,1,2,3,0,1,2,3,0,1: s=0 x3, s=1 x3, s=2 x2, s=3 x2.
    // Items 0,1,2 are arm0..arm2; s=3 matches none -> default 2.
    CHECK(site(report, line_of(src, "// [case]"), "switch") ==
          Counts{ { "arm0", 3 }, { "arm1", 3 }, { "arm2", 2 }, { "default", 2 } });
    // The group {0,3} is one arm: 3+2 = 5; {1} -> 3; s=2 matches nothing ->
    // default 2 though the source has no default item.
    CHECK(site(report, line_of(src, "// [group]"), "switch") ==
          Counts{ { "arm0", 5 }, { "arm1", 3 }, { "default", 2 } });
}

// 6. An if inside a function, counted per call.
TEST_CASE("feedback: an if inside a function counts every call") {
    const std::string src    = R"(
        module m;
          function automatic int clampv(int v);
            if (v > 10)                               // [fif]
              return 10;
            return v;
          endfunction
          int acc;
          initial begin
            acc = 0;
            for (int i = 0; i < 4; i++)
              acc += clampv(i * 5);
            acc += clampv(20);
          end
          final $display("%0d", acc);
        endmodule
    )";
    const std::string report = report_of(src);
    // Calls with v = 0, 5, 10, 15 (loop) and 20: v>10 for 15 and 20 -> then 2;
    // 0, 5, 10 -> else 3.
    CHECK(site(report, line_of(src, "// [fif]"), "cond") == Counts{ { "then", 2 }, { "else", 3 } });
}

// 7. Two instances of one module share a site; counts are summed.
TEST_CASE("feedback: counts of one module's site sum over its instances") {
    const std::string src    = R"(
        module child(input logic clk, input logic [7:0] v, output int hits, output int misses);
          always @(posedge clk) begin
            if (v > 8'd2)                             // [cif]
              hits++;
            else
              misses++;
          end
        endmodule
        module top;
          logic clk = 1'b0;
          logic [7:0] a = 8'd0;
          logic [7:0] b = 8'd0;
          wire [31:0] h1, m1, h2, m2;
          child c1(.clk(clk), .v(a), .hits(h1), .misses(m1));
          child c2(.clk(clk), .v(b), .hits(h2), .misses(m2));
          initial begin
            for (int i = 0; i < 4; i++) begin         // [tfor]
              a = i;
              b = i + 3;
              #1 clk = 1'b1;
              #1 clk = 1'b0;
            end
          end
          final $display("%0d %0d %0d %0d", h1, m1, h2, m2);
        endmodule
    )";
    const std::string report = report_of(src);
    // clk starts at 0 by its initializer (no edge). The top loop sets a/b at
    // t = 0,2,4,6 and raises clk at t = 1,3,5,7, a full step after the data
    // settles, so there is no race. Each instance wakes 4 times and sees:
    //   c1 sees v = 0,1,2,3 -> v>2 once:   then 1, else 3
    //   c2 sees v = 3,4,5,6 -> v>2 always: then 4, else 0
    // One site line, summed: then 5, else 3.
    CHECK(site(report, line_of(src, "// [cif]"), "cond") == Counts{ { "then", 5 }, { "else", 3 } });
    // The top loop runs i = 0..3 and exits at i = 4.
    CHECK(site(report, line_of(src, "// [tfor]"), "loop") == Counts{ { "continue", 4 }, { "exit", 1 } });
}

// 8. $finish ends the run; the report holds only what ran before it.
TEST_CASE("feedback: $finish inside a loop stops the counts where it ran") {
    const std::string src    = R"(
        module m;
          int n;
          initial begin
            for (int i = 0; i < 100; i++) begin       // [floop]
              if (i == 4)                             // [fin]
                $finish;
              #1 n++;
              $display("%0d", n);
            end
          end
        endmodule
    )";
    const std::string report = report_of(src);
    // The test i<100 passes for i = 0..4 (5 times); at i=4 the if takes then
    // and $finish ends the simulation. The #1 after it is the process's next
    // yield, so the loop test never runs again and never exits by its test.
    CHECK(site(report, line_of(src, "// [floop]"), "loop") == Counts{ { "continue", 5 }, { "exit", 0 } });
    // i==4 is false for i = 0..3 (else 4) and true once at i = 4 (then 1).
    CHECK(site(report, line_of(src, "// [fin]"), "cond") == Counts{ { "then", 1 }, { "else", 4 } });
}

TEST_CASE("feedback: the counts of a package's class are the class's and do not depend on other classes") {
    const auto design = [](std::string_view more, std::string_view use) {
        return std::string(R"(
        package pk;
          class Gate;
            int open;
            function void skip(); endfunction
            function void step(int v); if (v > 2) open++; endfunction // [if]
          endclass
          )") + std::string(more) +
               R"(
        endpackage
        module t;
          pk::Gate g = new;
          initial begin
            )" +
               std::string(use) + R"(
            g.skip();
            for (int i = 0; i < 5; i++) g.step(i);
            $display("%0d", g.open);
          end
        endmodule
        )";
    };
    // The lines of the class's owner.
    const auto of_gate = [](const std::string& report) {
        const size_t at = report.find("owner pk::Gate.fb ");
        REQUIRE_MESSAGE(at != std::string::npos, report);
        return report.substr(at, report.find("\nowner ", at) - at + 1); // with the last newline
    };
    const std::string base = design("", "");
    const std::string gate = of_gate(report_of(base));
    CHECK(site(gate, line_of(base, "// [if]"), "cond") == Counts{ { "then", 2 }, { "else", 3 } });
    const std::string other = design("class Other; int n; function void f(int v); if (v > 0) n++; endfunction endclass "
                                     "function automatic int g(int v); return v > 1 ? 1 : 0; endfunction",
                                     "begin pk::Other o = new; o.f(pk::g(2)); $display(\"%0d\", o.n); end");
    CHECK(of_gate(report_of(other)) == gate);
}

TEST_CASE("feedback: instances of a module that call functions of which only one can finish the run") {
    // The function a leaf calls is found through its interface port and an upward name, so it
    // differs between the instances: `quiet`'s returns, and `last`'s ends the run at v == 3.
    const std::string decls = R"(
        interface ifc(input bit clk);
          function automatic void g(int v); h(v); endfunction
        endinterface
        module leaf(ifc i, input int v);
          int n, m;
          always @(posedge i.clk) begin
            i.g(v);
            if (v > 2) n++;                           // [after]
          end
          always @(posedge i.clk) if (v > 1) m++;     // [second]
          final $display("%0d %0d", n, m);
        endmodule
        module quiet(input bit clk);
          function automatic void h(int v); endfunction
          ifc i(clk);
        endmodule
        module last(input bit clk);
          function automatic void h(int v); if (v == 3) $finish; endfunction
          ifc i(clk);
        endmodule
    )";
    const auto        top   = [&](const char* first, const char* second) {
        return decls + "module t; bit clk; int v;\n" + first + " x(clk);\n" + second + R"( y(clk);
          leaf l0(x.i, v);
          leaf l1(y.i, v);
          initial for (int k = 0; k < 6; k++) begin v = k; #1 clk = 1; #1 clk = 0; end
        endmodule
        )";
    };
    // Both see v = 0..2 and take no `then`. At v == 3 `last`'s leaf does not come back from the
    // call. The other one runs first when it is the first instance.
    for (const std::string& src : { top("quiet", "last"), top("last", "quiet") }) {
        const std::string report = report_of(src);
        const Counts      after  = site(report, line_of(src, "// [after]"), "cond");
        CHECK(after.at("else") == 6);
        CHECK(after.at("then") <= 1);
        // The block after it takes `else` for v = 0 and 1, and `then` for 2. Whether it runs at
        // v == 3 depends on the order, but a run that did not happen is no `else`.
        const Counts second = site(report, line_of(src, "// [second]"), "cond");
        CHECK(second.at("else") == 4);
        CHECK(second.at("then") >= 2);
        CHECK(second.at("then") <= 4);
    }
}

TEST_CASE("feedback: a timed $finish cuts off a still-running process") {
    const std::string src    = R"(
        module m;
          int k, ev;
          initial forever begin
            #2 k = k + 1;
            if (k % 3 == 0)                           // [tick]
              ev++;
            $display("%0d %0d", k, ev);
          end
          initial #9 $finish;
        endmodule
    )";
    const std::string report = report_of(src);
    // The forever process tests at t = 2,4,6,8 with k = 1,2,3,4 (no tie with
    // the $finish at t = 9; t = 10 never happens). k%3==0 only for k=3 ->
    // then 1, else 3.
    CHECK(site(report, line_of(src, "// [tick]"), "cond") == Counts{ { "then", 1 }, { "else", 3 } });
}

// 9. Ten if sites in one loop body: a threshold, an if without else, a single
// hit, a never-taken and an always-taken test, an else-if chain (each link is
// tested only when the one before it failed) and an if nested in another.
TEST_CASE("feedback: sequential, chained and nested ifs in one body count their own runs") {
    const std::string src    = R"(
        module m;
          int lt_t, lt_e, odd_t, one_t, one_e, nev_t, nev_e, alw_t;
          int ch1, ch2, ch3, ch4, in_t, in_e, out_e;
          initial begin
            for (int i = 0; i < 12; i++) begin        // [sfor]
              if (i < 4)                              // [slt]
                lt_t++;
              else
                lt_e++;
              if (i % 2 == 1)                         // [sodd]
                odd_t++;
              if (i == 7)                             // [sone]
                one_t++;
              else
                one_e++;
              if (i > 20)                             // [snever]
                nev_t++;
              else
                nev_e++;
              if (i >= 0)                             // [salways]
                alw_t++;
              if (i < 3)                              // [sch1]
                ch1++;
              else if (i < 7)                         // [sch2]
                ch2++;
              else if (i != 9)                        // [sch3]
                ch3++;
              else
                ch4++;
              if (i % 4 != 3) begin                   // [sout]
                if (i % 2 == 0)                       // [sin]
                  in_t++;
                else
                  in_e++;
              end
              else
                out_e++;
            end
          end
          final $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
                         lt_t, lt_e, odd_t, one_t, one_e, nev_t, nev_e, alw_t,
                         ch1, ch2, ch3, ch4, in_t, in_e, out_e);
        endmodule
    )";
    const std::string report = report_of(src);
    // i = 0..11 pass the test (12), i = 12 fails it (1).
    CHECK(site(report, line_of(src, "// [sfor]"), "loop") == Counts{ { "continue", 12 }, { "exit", 1 } });
    // i<4 for i = 0..3 -> then 4; 4..11 -> else 8.
    CHECK(site(report, line_of(src, "// [slt]"), "cond") == Counts{ { "then", 4 }, { "else", 8 } });
    // Odd i = 1,3,5,7,9,11 -> then 6; the 6 even i take else (no clause).
    CHECK(site(report, line_of(src, "// [sodd]"), "cond") == Counts{ { "then", 6 }, { "else", 6 } });
    // i==7 once -> then 1, else 11.
    CHECK(site(report, line_of(src, "// [sone]"), "cond") == Counts{ { "then", 1 }, { "else", 11 } });
    // i never exceeds 11 -> then 0, else 12.
    CHECK(site(report, line_of(src, "// [snever]"), "cond") == Counts{ { "then", 0 }, { "else", 12 } });
    // i (a signed int) is never negative -> then 12, else 0.
    CHECK(site(report, line_of(src, "// [salways]"), "cond") == Counts{ { "then", 12 }, { "else", 0 } });
    // Chain head, all 12 passes: i<3 for 0,1,2 -> then 3; else 9.
    CHECK(site(report, line_of(src, "// [sch1]"), "cond") == Counts{ { "then", 3 }, { "else", 9 } });
    // Second link, only the head's 9 failures i = 3..11: i<7 for 3,4,5,6 ->
    // then 4; 7..11 -> else 5.
    CHECK(site(report, line_of(src, "// [sch2]"), "cond") == Counts{ { "then", 4 }, { "else", 5 } });
    // Third link, only i = 7..11: i!=9 for 7,8,10,11 -> then 4; i=9 -> else 1.
    CHECK(site(report, line_of(src, "// [sch3]"), "cond") == Counts{ { "then", 4 }, { "else", 1 } });
    // i%4==3 for i = 3,7,11 -> else 3; the other 9 -> then 9.
    CHECK(site(report, line_of(src, "// [sout]"), "cond") == Counts{ { "then", 9 }, { "else", 3 } });
    // Nested: only the outer's 9 then passes, i = 0,1,2,4,5,6,8,9,10: even
    // 0,2,4,6,8,10 -> then 6; odd 1,5,9 -> else 3.
    CHECK(site(report, line_of(src, "// [sin]"), "cond") == Counts{ { "then", 6 }, { "else", 3 } });
}

// 10. break and continue leave the body early, so an if after them misses
// those passes. A break in an inner loop leaves only that loop: the outer
// body's if after it still runs on every outer pass.
TEST_CASE("feedback: break and continue skip the later sites of their pass") {
    const std::string src    = R"(
        module m;
          int u, be, bo, cl, cg, uo, ue, nq, pe, po;
          initial begin
            for (int i = 0; i < 10; i++) begin        // [bfor]
              if (i == 6)                             // [bbrk]
                break;
              if (i % 2 == 0)                         // [bafter]
                be++;
              else
                bo++;
            end
            for (int j = 0; j < 8; j++) begin         // [cfor]
              if (j % 3 == 1)                         // [ccont]
                continue;
              if (j < 4)                              // [cafter]
                cl++;
              else
                cg++;
            end
            u = 0;
            while (u < 20) begin                      // [uwh]
              u++;
              if (u % 4 == 0)                         // [ucont]
                continue;
              if (u == 10)                            // [ubrk]
                break;
              if (u % 2 == 1)                         // [ulast]
                uo++;
              else
                ue++;
            end
            for (int p = 0; p < 4; p++) begin         // [nouter]
              for (int q = 0; q < 3; q++) begin       // [ninner]
                if (q == p)                           // [nbrk]
                  break;
                nq++;
              end
              if (p % 2 == 0)                         // [npost]
                pe++;
              else
                po++;
            end
          end
          final $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d", u, be, bo, cl, cg, uo, ue, nq, pe, po);
        endmodule
    )";
    const std::string report = report_of(src);
    // i<10 passes for i = 0..6 (7); the pass at i = 6 breaks, which is no exit.
    CHECK(site(report, line_of(src, "// [bfor]"), "loop") == Counts{ { "continue", 7 }, { "exit", 0 } });
    // i==6 is tested for i = 0..6: then 1, else 6.
    CHECK(site(report, line_of(src, "// [bbrk]"), "cond") == Counts{ { "then", 1 }, { "else", 6 } });
    // Only i = 0..5 reach it: even 0,2,4 -> then 3; odd 1,3,5 -> else 3.
    CHECK(site(report, line_of(src, "// [bafter]"), "cond") == Counts{ { "then", 3 }, { "else", 3 } });
    // continue still runs j++ and the test: j = 0..7 pass (8), j = 8 fails (1).
    CHECK(site(report, line_of(src, "// [cfor]"), "loop") == Counts{ { "continue", 8 }, { "exit", 1 } });
    // j%3==1 for j = 1,4,7 -> then 3; 0,2,3,5,6 -> else 5.
    CHECK(site(report, line_of(src, "// [ccont]"), "cond") == Counts{ { "then", 3 }, { "else", 5 } });
    // Only j = 0,2,3,5,6 reach it: j<4 for 0,2,3 -> then 3; 5,6 -> else 2.
    CHECK(site(report, line_of(src, "// [cafter]"), "cond") == Counts{ { "then", 3 }, { "else", 2 } });
    // The while tests u = 0..9 (all pass, 10); the pass that makes u = 10
    // breaks, so the test never fails.
    CHECK(site(report, line_of(src, "// [uwh]"), "loop") == Counts{ { "continue", 10 }, { "exit", 0 } });
    // After u++, u = 1..10: u%4==0 for 4,8 -> then 2 (continue); else 8.
    CHECK(site(report, line_of(src, "// [ucont]"), "cond") == Counts{ { "then", 2 }, { "else", 8 } });
    // Reached for u = 1,2,3,5,6,7,9,10: u==10 -> then 1 (break); else 7.
    CHECK(site(report, line_of(src, "// [ubrk]"), "cond") == Counts{ { "then", 1 }, { "else", 7 } });
    // Reached for u = 1,2,3,5,6,7,9: odd 1,3,5,7,9 -> then 5; even 2,6 -> else 2.
    CHECK(site(report, line_of(src, "// [ulast]"), "cond") == Counts{ { "then", 5 }, { "else", 2 } });
    // Outer: p = 0..3 pass, p = 4 fails.
    CHECK(site(report, line_of(src, "// [nouter]"), "loop") == Counts{ { "continue", 4 }, { "exit", 1 } });
    // Inner, per outer pass p: q = 0..p pass and q = p breaks while p < 3
    // (p+1 passes: 1, 2, 3); for p = 3, q = 0,1,2 pass and q = 3 fails the
    // test. continue 1+2+3+3 = 9, exit 1 (only p = 3).
    CHECK(site(report, line_of(src, "// [ninner]"), "loop") == Counts{ { "continue", 9 }, { "exit", 1 } });
    // One test per inner pass (9): q==p true for p = 0,1,2 -> then 3; false
    // for q < p, i.e. 0+1+2 for p = 0..2 plus 3 for p = 3 -> else 6.
    CHECK(site(report, line_of(src, "// [nbrk]"), "cond") == Counts{ { "then", 3 }, { "else", 6 } });
    // Every outer pass p = 0..3 reaches it: even 0,2 -> then 2; 1,3 -> else 2.
    CHECK(site(report, line_of(src, "// [npost]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
}

// 11. return leaves a function early, from inside an if and from inside a
// loop: the function's later sites run only on calls that have not returned
// yet, and a loop left by return does not exit by its test.
TEST_CASE("feedback: an early return skips the function's later sites") {
    const std::string src    = R"(
        module m;
          int vals[6];
          int r, acc, pos, nonpos;
          function automatic int f(int v);
            if (v < 0)                                // [fneg]
              return -1;
            for (int j = 0; j < 4; j++) begin         // [ffor]
              if (j * j == v)                         // [fsq]
                return j;
            end
            if (v > 10)                               // [fbig]
              return 100;
            return 0;
          endfunction
          initial begin
            vals[0] = -1;
            vals[1] = 0;
            vals[2] = 4;
            vals[3] = 5;
            vals[4] = 9;
            vals[5] = 20;
            acc = 0;
            for (int k = 0; k < 6; k++) begin         // [fcall]
              r = f(vals[k]);
              if (r > 0)                              // [fres]
                pos++;
              else
                nonpos++;
              acc += r;
            end
          end
          final $display("%0d %0d %0d", acc, pos, nonpos);
        endmodule
    )";
    const std::string report = report_of(src);
    // f is called 6 times, with v = -1, 0, 4, 5, 9, 20:
    //   v=-1: v<0 -> return -1.
    //   v=0:  j=0 passes, 0*0==0 -> return 0.
    //   v=4:  j=0,1,2 pass; squares 0,1 miss, 4 hits -> return 2.
    //   v=5:  j=0..3 pass, squares 0,1,4,9 miss; j=4 fails; v>10 false -> 0.
    //   v=9:  j=0..3 pass; 0,1,4 miss, 9 hits at j=3 -> return 3.
    //   v=20: j=0..3 pass, all miss; j=4 fails; v>10 true -> return 100.
    // v<0: then 1 (v=-1), else 5.
    CHECK(site(report, line_of(src, "// [fneg]"), "cond") == Counts{ { "then", 1 }, { "else", 5 } });
    // Passes 1+3+4+4+4 = 16; only v=5 and v=20 fail the test (2). A return
    // from inside the loop is no exit.
    CHECK(site(report, line_of(src, "// [ffor]"), "loop") == Counts{ { "continue", 16 }, { "exit", 2 } });
    // One test per pass (16): hits for v=0,4,9 -> then 3; misses 0+2+4+3+4 ->
    // else 13.
    CHECK(site(report, line_of(src, "// [fsq]"), "cond") == Counts{ { "then", 3 }, { "else", 13 } });
    // Reached only by v=5 (else) and v=20 (then).
    CHECK(site(report, line_of(src, "// [fbig]"), "cond") == Counts{ { "then", 1 }, { "else", 1 } });
    // k = 0..5 pass, k = 6 fails.
    CHECK(site(report, line_of(src, "// [fcall]"), "loop") == Counts{ { "continue", 6 }, { "exit", 1 } });
    // Results -1, 0, 2, 0, 3, 100: r>0 for 2, 3, 100 -> then 3, else 3.
    CHECK(site(report, line_of(src, "// [fres]"), "cond") == Counts{ { "then", 3 }, { "else", 3 } });
}

// 12. A task that waits between two ifs, called from a loop with an if after
// the call. The run ends while the last call is parked inside the task, so that
// call's second if and the caller's if after it never run.
TEST_CASE("feedback: a task parked between two ifs when the run ends") {
    const std::string src    = R"(
        module m;
          int ev_t, ev_e, gt_t, gt_e, one_t, one_e;
          task automatic step(input int v);
            if (v % 2 == 0)                           // [tev]
              ev_t++;
            else
              ev_e++;
            #3;
            if (v > 2)                                // [tgt]
              gt_t++;
            else
              gt_e++;
          endtask
          initial begin
            for (int i = 0; i < 5; i++) begin         // [tfor]
              step(i);
              if (i == 1)                             // [tpost]
                one_t++;
              else
                one_e++;
            end
          end
          initial #13 $finish;
          final $display("%0d %0d %0d %0d %0d %0d", ev_t, ev_e, gt_t, gt_e, one_t, one_e);
        endmodule
    )";
    const std::string report = report_of(src);
    // Call i runs the task's first if at t = 3i, then its second if and the
    // caller's if at t = 3i+3. The $finish at t = 13 (nothing else happens at
    // 13) falls inside call i = 4 (t = 12..15): calls 0..3 completed, call 4
    // ran only the first if.
    // The test passed for i = 0..4 and never ran again: continue 5, exit 0.
    CHECK(site(report, line_of(src, "// [tfor]"), "loop") == Counts{ { "continue", 5 }, { "exit", 0 } });
    // First if, v = 0..4: even 0,2,4 -> then 3; 1,3 -> else 2.
    CHECK(site(report, line_of(src, "// [tev]"), "cond") == Counts{ { "then", 3 }, { "else", 2 } });
    // Second if, v = 0..3: v>2 for 3 -> then 1; 0,1,2 -> else 3.
    CHECK(site(report, line_of(src, "// [tgt]"), "cond") == Counts{ { "then", 1 }, { "else", 3 } });
    // Caller's if, i = 0..3: i==1 -> then 1; 0,2,3 -> else 3.
    CHECK(site(report, line_of(src, "// [tpost]"), "cond") == Counts{ { "then", 1 }, { "else", 3 } });
}

// 13. $finish from another process while processes are parked between two
// ifs (on an event and on a delay): the if before the wait has run once more
// than the if after it.
TEST_CASE("feedback: $finish while parked between two ifs counts only the first") {
    const std::string src    = R"(
        module m;
          bit clk;
          int k, ea_t, ea_e, eb_t, eb_e, da_t, da_e, db_t, db_e;
          always #5 clk = ~clk;
          always begin
            if (k % 2 == 0)                           // [ea]
              ea_t++;
            else
              ea_e++;
            @(posedge clk);
            if (k < 2)                                // [eb]
              eb_t++;
            else
              eb_e++;
            k++;
          end
          initial begin
            for (int i = 0; i < 100; i++) begin       // [dfor]
              if (i % 3 == 0)                         // [da]
                da_t++;
              else
                da_e++;
              #10;
              if (i % 2 == 1)                         // [db]
                db_t++;
              else
                db_e++;
            end
          end
          initial #42 $finish;
          final $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d",
                         k, ea_t, ea_e, eb_t, eb_e, da_t, da_e, db_t, db_e);
        endmodule
    )";
    const std::string report = report_of(src);
    // clk is a bit: it starts at 0 with no time-0 edge and rises at t = 5, 15,
    // 25, 35 (45 is after the end). The always process runs [ea] at t = 0 and
    // parks; each rise wakes the already-parked process for [eb], k++, [ea]
    // and the next park. Only it writes k. At the $finish (t = 42, when no
    // other process runs) it is parked after [ea] with k = 4: [ea] ran for
    // k = 0..4, [eb] for k = 0..3.
    // [ea]: even 0,2,4 -> then 3; 1,3 -> else 2.
    CHECK(site(report, line_of(src, "// [ea]"), "cond") == Counts{ { "then", 3 }, { "else", 2 } });
    // [eb]: k<2 for 0,1 -> then 2; 2,3 -> else 2.
    CHECK(site(report, line_of(src, "// [eb]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
    // The initial process shares nothing with the others. It runs [da] at
    // t = 0,10,20,30,40 (i = 0..4) and [db] at t = 10,20,30,40 (i = 0..3); at
    // t = 42 it is parked in the #10 after [da] for i = 4.
    // The test passed for i = 0..4 and never failed.
    CHECK(site(report, line_of(src, "// [dfor]"), "loop") == Counts{ { "continue", 5 }, { "exit", 0 } });
    // [da]: i%3==0 for 0,3 -> then 2; 1,2,4 -> else 3.
    CHECK(site(report, line_of(src, "// [da]"), "cond") == Counts{ { "then", 2 }, { "else", 3 } });
    // [db]: odd 1,3 -> then 2; 0,2 -> else 2.
    CHECK(site(report, line_of(src, "// [db]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
}

// 14. disable of an enclosing named block from inside it resumes after the
// block (LRM 9.6.2). Leaving a plain block runs what follows it in the loop
// body; leaving the loop's body block acts as continue; leaving a block around
// the loop acts as break and also skips what follows the loop in that block.
TEST_CASE("feedback: a lexical disable resumes after the disabled block") {
    const std::string src    = R"(
        module m;
          int i;
          int in_t, in_e, af_t, af_e, sk_t, sk_e, po_t, po_e;
          initial begin
            begin : outer
              for (i = 0; i < 10; i++) begin : body   // [xfor]
                begin : blk
                  if (i % 3 == 2)                     // [xself]
                    disable blk;
                  if (i < 4)                          // [xin]
                    in_t++;
                  else
                    in_e++;
                end
                if (i == 4)                           // [xcont]
                  disable body;
                if (i == 7)                           // [xout]
                  disable outer;
                if (i % 2 == 0)                       // [xafter]
                  af_t++;
                else
                  af_e++;
              end
              if (i > 0)                              // [xskip]
                sk_t++;
              else
                sk_e++;
            end
            if (i == 7)                               // [xpost]
              po_t++;
            else
              po_e++;
          end
          final $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d", i, in_t, in_e, af_t, af_e, sk_t, sk_e, po_t, po_e);
        endmodule
    )";
    const std::string report = report_of(src);
    // Per pass i (a module variable, so it keeps its value after the loop):
    // i = 2,5 leave blk, skipping [xin]; i = 4 leaves body, so i++ and the
    // loop test run as for continue; i = 7 leaves outer, skipping the rest of
    // the loop and [xskip]; [xpost] then runs with i = 7.
    // The test passes for i = 0..7 (8) and never fails.
    CHECK(site(report, line_of(src, "// [xfor]"), "loop") == Counts{ { "continue", 8 }, { "exit", 0 } });
    // Tested on every pass i = 0..7: i%3==2 for 2,5 -> then 2; else 6.
    CHECK(site(report, line_of(src, "// [xself]"), "cond") == Counts{ { "then", 2 }, { "else", 6 } });
    // Reached for i = 0,1,3,4,6,7: i<4 for 0,1,3 -> then 3; 4,6,7 -> else 3.
    CHECK(site(report, line_of(src, "// [xin]"), "cond") == Counts{ { "then", 3 }, { "else", 3 } });
    // After blk, so leaving blk does not skip it: i = 0..7, i==4 -> then 1;
    // else 7.
    CHECK(site(report, line_of(src, "// [xcont]"), "cond") == Counts{ { "then", 1 }, { "else", 7 } });
    // Skipped only at i = 4: i = 0,1,2,3,5,6,7, i==7 -> then 1; else 6.
    CHECK(site(report, line_of(src, "// [xout]"), "cond") == Counts{ { "then", 1 }, { "else", 6 } });
    // Reached for i = 0,1,2,3,5,6: even 0,2,6 -> then 3; odd 1,3,5 -> else 3.
    CHECK(site(report, line_of(src, "// [xafter]"), "cond") == Counts{ { "then", 3 }, { "else", 3 } });
    // The loop never exits by its test, so this never runs.
    CHECK(site(report, line_of(src, "// [xskip]"), "cond") == Counts{ { "then", 0 }, { "else", 0 } });
    // Runs once, after outer is left with i = 7.
    CHECK(site(report, line_of(src, "// [xpost]"), "cond") == Counts{ { "then", 1 }, { "else", 0 } });
}

// 15. Another process disables named blocks by hierarchical name while their
// processes are parked inside them (LRM 9.6.2). Each target resumes after its
// block: the if after the wait inside the block is skipped for that pass and
// the if after the block runs; a block around a loop leaves the loop without a
// test failure and skips the rest of the block.
TEST_CASE("feedback: a remote disable skips the rest of the parked block") {
    const std::string src    = R"(
        module m;
          int i, j, done;
          int pr_t, pr_e, in_t, in_e, po_t, po_e, l_t, l_e, sk_t, sk_e, lp_t, lp_e;
          initial begin : tgt
            for (i = 0; i < 4; i++) begin             // [rfor]
              begin : blk
                if (i % 2 == 0)                       // [rpre]
                  pr_t++;
                else
                  pr_e++;
                #10;
                if (i < 2)                            // [rin]
                  in_t++;
                else
                  in_e++;
              end
              if (i == 1)                             // [rpost]
                po_t++;
              else
                po_e++;
            end
          end
          initial begin : tgt2
            begin : lblk
              for (j = 0; j < 100; j++) begin         // [lfor]
                if (j % 2 == 0)                       // [lif]
                  l_t++;
                else
                  l_e++;
                #4;
              end
              if (j > 50)                             // [lskip]
                sk_t++;
              else
                sk_e++;
            end
            if (j == 3)                               // [lpost]
              lp_t++;
            else
              lp_e++;
          end
          initial begin
            #15;
            disable m.tgt.blk;
            disable m.tgt2.lblk;
            done = 1;
          end
          final $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
                         i, j, done, pr_t, pr_e, in_t, in_e, po_t, po_e,
                         l_t, l_e, sk_t, sk_e, lp_t, lp_e);
        endmodule
    )";
    const std::string report = report_of(src);
    // The loop variables are module variables, so the loops add no unnamed
    // scope and m.tgt.blk, m.tgt2.lblk name the blocks. The disables run at
    // t = 15, when tgt is parked in blk's #10 of pass i = 1 (due at t = 20) and
    // tgt2 in the #4 of pass j = 3 (due at t = 16); only the disabler runs at
    // t = 15, and the targets share no variables.
    // tgt: t=0 i=0 [rpre]; t=10 [rin] [rpost], i=1 [rpre]; t=15 disabled ->
    // [rpost] (i=1), i=2 [rpre]; t=25 [rin] [rpost], i=3 [rpre]; t=35 [rin]
    // [rpost], i=4 fails the test.
    CHECK(site(report, line_of(src, "// [rfor]"), "loop") == Counts{ { "continue", 4 }, { "exit", 1 } });
    // i = 0..3: even 0,2 -> then 2; 1,3 -> else 2.
    CHECK(site(report, line_of(src, "// [rpre]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
    // Skipped for i = 1: i = 0,2,3, i<2 for 0 -> then 1; 2,3 -> else 2.
    CHECK(site(report, line_of(src, "// [rin]"), "cond") == Counts{ { "then", 1 }, { "else", 2 } });
    // After the block, so it runs for every i = 0..3: i==1 -> then 1; else 3.
    CHECK(site(report, line_of(src, "// [rpost]"), "cond") == Counts{ { "then", 1 }, { "else", 3 } });
    // tgt2: j = 0..3 pass the test at t = 0,4,8,12, then the disable leaves
    // the loop with j = 3: no test failure.
    CHECK(site(report, line_of(src, "// [lfor]"), "loop") == Counts{ { "continue", 4 }, { "exit", 0 } });
    // j = 0..3: even 0,2 -> then 2; 1,3 -> else 2.
    CHECK(site(report, line_of(src, "// [lif]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
    // The rest of lblk is skipped: never runs.
    CHECK(site(report, line_of(src, "// [lskip]"), "cond") == Counts{ { "then", 0 }, { "else", 0 } });
    // Runs once after lblk with j = 3.
    CHECK(site(report, line_of(src, "// [lpost]"), "cond") == Counts{ { "then", 1 }, { "else", 0 } });
}

// 16. A process saves its own handle (process::self(), LRM 9.7) and another
// process kills it while it is parked mid-body: the if after the park never
// runs for that pass and the loop never tests again.
TEST_CASE("feedback: a killed process counts nothing after its park") {
    const std::string src    = R"(
        module m;
          process p;
          int a_t, a_e, b_t, b_e, killed;
          initial begin
            p = process::self();
            for (int i = 0; i < 10; i++) begin        // [kfor]
              if (i % 2 == 0)                         // [kpre]
                a_t++;
              else
                a_e++;
              #10;
              if (i % 3 == 0)                         // [kpost]
                b_t++;
              else
                b_e++;
            end
          end
          initial begin
            #35;
            p.kill();
            killed = 1;
          end
          final $display("%0d %0d %0d %0d %0d", a_t, a_e, b_t, b_e, killed);
        endmodule
    )";
    const std::string report = report_of(src);
    // The target sets p at t = 0 and runs [kpre] at t = 0,10,20,30 (i = 0..3)
    // and [kpost] at t = 10,20,30 (i = 0..2). kill() runs at t = 35, when the
    // target is parked in the #10 of pass i = 3 (due at t = 40) and no other
    // process runs.
    // The test passed for i = 0..3 and never ran again.
    CHECK(site(report, line_of(src, "// [kfor]"), "loop") == Counts{ { "continue", 4 }, { "exit", 0 } });
    // i = 0..3: even 0,2 -> then 2; 1,3 -> else 2.
    CHECK(site(report, line_of(src, "// [kpre]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
    // i = 0..2: i%3==0 for 0 -> then 1; 1,2 -> else 2.
    CHECK(site(report, line_of(src, "// [kpost]"), "cond") == Counts{ { "then", 1 }, { "else", 2 } });
}

// 17. A while whose test holds && (a select site inside the loop test, on the
// loop's own line, told apart by kind) and a do-while left by break.
TEST_CASE("feedback: && in a while test and a do-while left by break") {
    const std::string src    = R"(
        module m;
          int w, wc, d, dc;
          initial begin
            for (int r = 0; r < 2; r++) begin               // [wfor]
              w = 0;
              while ((w < 4) && (w != 2 + 5 * r)) begin     // [wsel]
                wc++;
                w++;
              end
            end
            d = 0;
            do begin                                        // [dob]
              d++;
              if (d == 4)                                   // [dobrk]
                break;
              dc++;
            end
            while (d < 10);
          end
          final $display("%0d %0d %0d %0d", w, wc, d, dc);
        endmodule
    )";
    const std::string report = report_of(src);
    // r = 0..1 pass, r = 2 fails.
    CHECK(site(report, line_of(src, "// [wfor]"), "loop") == Counts{ { "continue", 2 }, { "exit", 1 } });
    // r=0 (right operand w != 2): tests at w = 0,1,2; w<4 holds each time, so
    // the right operand runs 3 times (true, true, false): continue 2, exit 1.
    // r=1 (right operand w != 7): tests at w = 0..3 run the right operand
    // (true, continue 4); at w = 4 the left fails and the right is skipped
    // (exit 1).
    // Loop: continue 2+4 = 6, exit 1+1 = 2.
    CHECK(site(report, line_of(src, "// [wsel]"), "loop") == Counts{ { "continue", 6 }, { "exit", 2 } });
    // &&: right operand evaluated 3+4 = 7 times, skipped once.
    CHECK(site(report, line_of(src, "// [wsel]"), "select") == Counts{ { "then", 7 }, { "else", 1 } });
    // The body runs with d = 1,2,3,4; the test after d = 1,2,3 passes (3) and
    // d = 4 breaks before reaching it. The first pass is not a test outcome.
    CHECK(site(report, line_of(src, "// [dob]"), "loop") == Counts{ { "continue", 3 }, { "exit", 0 } });
    // d = 1..4: d==4 -> then 1; else 3.
    CHECK(site(report, line_of(src, "// [dobrk]"), "cond") == Counts{ { "then", 1 }, { "else", 3 } });
}

// 18. A forever loop left by break: every entry of its body is a continue and
// it never exits by a test. A repeat whose count comes from an enclosing for,
// with a continue in its body.
TEST_CASE("feedback: a forever left by break and a repeat inside a for") {
    const std::string src    = R"(
        module m;
          int f, ev_t, ev_e, lo_t, lo_e, po_t, po_e, rc, ra, rb;
          initial begin
            f = 0;
            forever begin                             // [fev]
              f++;
              if (f % 2 == 0)                         // [fevev]
                ev_t++;
              else
                ev_e++;
              if (f == 5)                             // [fevbrk]
                break;
              if (f < 3)                              // [fevlo]
                lo_t++;
              else
                lo_e++;
            end
            if (f == 5)                               // [fevpost]
              po_t++;
            else
              po_e++;
            rc = 0;
            for (int i = 0; i < 4; i++) begin         // [rfor]
              repeat (i) begin                        // [rrep]
                rc++;
                if (rc == 2)                          // [rskip]
                  continue;
                if (rc % 3 == 0)                      // [rif]
                  ra++;
                else
                  rb++;
              end
            end
          end
          final $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
                         f, ev_t, ev_e, lo_t, lo_e, po_t, po_e, rc, ra, rb);
        endmodule
    )";
    const std::string report = report_of(src);
    // The body is entered 5 times (f = 1..5 after f++); the fifth breaks.
    CHECK(site(report, line_of(src, "// [fev]"), "loop") == Counts{ { "continue", 5 }, { "exit", 0 } });
    // f = 1..5: even 2,4 -> then 2; 1,3,5 -> else 3.
    CHECK(site(report, line_of(src, "// [fevev]"), "cond") == Counts{ { "then", 2 }, { "else", 3 } });
    // f = 1..5: f==5 -> then 1; else 4.
    CHECK(site(report, line_of(src, "// [fevbrk]"), "cond") == Counts{ { "then", 1 }, { "else", 4 } });
    // Skipped by the breaking pass: f = 1..4, f<3 for 1,2 -> then 2; 3,4 -> else 2.
    CHECK(site(report, line_of(src, "// [fevlo]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
    // Runs once after the break, f = 5.
    CHECK(site(report, line_of(src, "// [fevpost]"), "cond") == Counts{ { "then", 1 }, { "else", 0 } });
    // i = 0..3 pass, i = 4 fails.
    CHECK(site(report, line_of(src, "// [rfor]"), "loop") == Counts{ { "continue", 4 }, { "exit", 1 } });
    // repeat (i) for i = 0..3: i passes and 1 exit per entry (continue still
    // counts down, LRM 12.8): continue 0+1+2+3 = 6, exit 4.
    CHECK(site(report, line_of(src, "// [rrep]"), "loop") == Counts{ { "continue", 6 }, { "exit", 4 } });
    // The body runs 6 times with rc = 1..6: rc==2 -> then 1; else 5.
    CHECK(site(report, line_of(src, "// [rskip]"), "cond") == Counts{ { "then", 1 }, { "else", 5 } });
    // Skipped for rc = 2: rc = 1,3,4,5,6, rc%3==0 for 3,6 -> then 2; 1,4,5 -> else 3.
    CHECK(site(report, line_of(src, "// [rif]"), "cond") == Counts{ { "then", 2 }, { "else", 3 } });
}

// 19. A task that returns early from an if skips its delay and everything after
// it, and its caller resumes at once; every call completes.
TEST_CASE("feedback: an early return from a task skips its delay and later ifs") {
    const std::string src    = R"(
        module m;
          int l_t, l_e, p_t, p_e, tot;
          task gate(input int v);
            if (v % 3 == 2)                           // [gret]
              return;
            #1;
            if (v < 3)                                // [glate]
              l_t++;
            else
              l_e++;
            tot += v;
          endtask
          initial begin
            for (int i = 0; i < 6; i++) begin         // [gfor]
              gate(i);
              if (i % 2 == 0)                         // [gpost]
                p_t++;
              else
                p_e++;
            end
          end
          final $display("%0d %0d %0d %0d %0d", l_t, l_e, p_t, p_e, tot);
        endmodule
    )";
    const std::string report = report_of(src);
    // One process, no overlap: each call finishes (after #1, or at once on
    // return) before the caller goes on. The run ends when no event is left.
    // i = 0..5 pass the test and i = 6 fails it.
    CHECK(site(report, line_of(src, "// [gfor]"), "loop") == Counts{ { "continue", 6 }, { "exit", 1 } });
    // Called with v = 0..5: v%3==2 for v = 2,5 -> then 2 (return); else 4.
    CHECK(site(report, line_of(src, "// [gret]"), "cond") == Counts{ { "then", 2 }, { "else", 4 } });
    // Only the calls that did not return reach it, v = 0,1,3,4: v<3 for 0,1 ->
    // then 2; 3,4 -> else 2.
    CHECK(site(report, line_of(src, "// [glate]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
    // A return resumes the caller after the call, so the caller's if runs for
    // every i = 0..5: even 0,2,4 -> then 3; odd 1,3,5 -> else 3.
    CHECK(site(report, line_of(src, "// [gpost]"), "cond") == Counts{ { "then", 3 }, { "else", 3 } });
}

// 20. Arms of a constant case that leave the loop body: continue skips the if
// after the case, and a break under an if inside an arm ends the loop (a case is
// not a loop, so break leaves the for, LRM 12.8).
TEST_CASE("feedback: a case arm that continues or breaks skips the code after the case") {
    const std::string src    = R"(
        module m;
          int a0, a2, ad, af_t, af_e;
          initial begin
            for (int i = 0; i < 12; i++) begin        // [wfor]
              case (i % 4)                            // [wcase]
                0: a0++;
                1: continue;
                2: begin
                  if (i == 10)                        // [wbrk]
                    break;
                  a2++;
                end
                default: ad++;
              endcase
              if (i % 2 == 0)                         // [waft]
                af_t++;
              else
                af_e++;
            end
          end
          final $display("%0d %0d %0d %0d %0d", a0, a2, ad, af_t, af_e);
        endmodule
    )";
    const std::string report = report_of(src);
    // The loop runs i = 0..10 and the pass at i = 10 breaks (i = 11 never
    // comes): the test passes 11 times and never fails.
    CHECK(site(report, line_of(src, "// [wfor]"), "loop") == Counts{ { "continue", 11 }, { "exit", 0 } });
    // i%4 for i = 0..10 is 0,1,2,3,0,1,2,3,0,1,2: arm0 (0) x3, arm1 (1) x3,
    // arm2 (2) x3, default (3) x2.
    CHECK(site(report, line_of(src, "// [wcase]"), "switch") ==
          Counts{ { "arm0", 3 }, { "arm1", 3 }, { "arm2", 3 }, { "default", 2 } });
    // Reached by arm2 only, i = 2,6,10: i==10 -> then 1; else 2.
    CHECK(site(report, line_of(src, "// [wbrk]"), "cond") == Counts{ { "then", 1 }, { "else", 2 } });
    // Skipped by arm1 (i = 1,5,9) and by the break (i = 10); reached for
    // i = 0,2,3,4,6,7,8: even 0,2,4,6,8 -> then 5; odd 3,7 -> else 2.
    CHECK(site(report, line_of(src, "// [waft]"), "cond") == Counts{ { "then", 5 }, { "else", 2 } });
}

// 21. continue in a do-while jumps to the end of the loop, where the test runs
// (LRM 12.8): the test still counts, and an if after the continue misses those
// passes.
TEST_CASE("feedback: continue in a do-while still runs the test") {
    const std::string src    = R"(
        module m;
          int d, de, dd;
          initial begin
            d = 0;
            do begin                                  // [cdo]
              d++;
              if (d % 3 == 0)                         // [ccont]
                continue;
              if (d % 2 == 0)                         // [clate]
                de++;
              else
                dd++;
            end
            while (d < 8);
          end
          final $display("%0d %0d %0d", d, de, dd);
        endmodule
    )";
    const std::string report = report_of(src);
    // The body runs with d = 1..8, the first time without a test. The test then
    // runs after each body, continued or not: d = 1..7 pass (7) and d = 8
    // fails (1).
    CHECK(site(report, line_of(src, "// [cdo]"), "loop") == Counts{ { "continue", 7 }, { "exit", 1 } });
    // Tested on every body, d = 1..8: d%3==0 for 3,6 -> then 2; else 6.
    CHECK(site(report, line_of(src, "// [ccont]"), "cond") == Counts{ { "then", 2 }, { "else", 6 } });
    // Reached for d = 1,2,4,5,7,8: even 2,4,8 -> then 3; odd 1,5,7 -> else 3.
    CHECK(site(report, line_of(src, "// [clate]"), "cond") == Counts{ { "then", 3 }, { "else", 3 } });
}

// 22. A loop body that is a named block, disabled by another process while the
// loop is parked in it, acts like continue (LRM 9.6.2, Example 3): the loop
// control runs, so the test counts, and the rest of that pass is skipped.
TEST_CASE("feedback: a remote disable of a parked loop body acts as continue") {
    const std::string src    = R"(
        module m;
          int i, done;
          int a_t, a_e, b_t, b_e;
          initial begin : tgt
            for (i = 0; i < 4; i++) begin : lb        // [bfor]
              if (i % 2 == 0)                         // [bpre]
                a_t++;
              else
                a_e++;
              #10;
              if (i < 2)                              // [bpost]
                b_t++;
              else
                b_e++;
            end
          end
          initial begin
            #15;
            disable m.tgt.lb;
            done = 1;
          end
          final $display("%0d %0d %0d %0d %0d %0d", i, done, a_t, a_e, b_t, b_e);
        endmodule
    )";
    const std::string report = report_of(src);
    // The loop variable is a module variable, so the for adds no scope and
    // m.tgt.lb names the body block. The only events are tgt's at t = 0,10,20,25,
    // 35 and the disabler's at t = 15: nothing else runs at t = 15 and the
    // disabler shares no variable with tgt.
    // t=0:  i=0 [bpre] then, #10.
    // t=10: [bpost] i=0 then; i=1 passes the test, [bpre] else, #10 (due t=20).
    // t=15: the disable ends the body (the #10 is cancelled); i++ gives i=2,
    //       the test passes, [bpre] then, #10 (due t=25).
    // t=25: [bpost] i=2 else; i=3 passes, [bpre] else, #10.
    // t=35: [bpost] i=3 else; i=4 fails the test.
    // The test passed for i = 0,1,2,3 and failed once at i = 4.
    CHECK(site(report, line_of(src, "// [bfor]"), "loop") == Counts{ { "continue", 4 }, { "exit", 1 } });
    // i = 0..3: even 0,2 -> then 2; odd 1,3 -> else 2.
    CHECK(site(report, line_of(src, "// [bpre]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
    // Skipped for i = 1 (disabled while parked): i = 0 -> then 1; i = 2,3 ->
    // else 2.
    CHECK(site(report, line_of(src, "// [bpost]"), "cond") == Counts{ { "then", 1 }, { "else", 2 } });
}

// 23. Another process disables a task while a call is parked inside it
// (LRM 9.6.2): that call ends at once and its caller resumes after the call, so
// the caller's if after the call runs while the task's if after the wait does
// not.
TEST_CASE("feedback: a disabled task call resumes its caller after the call") {
    const std::string src    = R"(
        module m;
          int done;
          int ev_t, ev_e, gt_t, gt_e, po_t, po_e;
          task step(input int v);
            if (v % 2 == 0)                           // [dev]
              ev_t++;
            else
              ev_e++;
            #10;
            if (v > 1)                                // [dgt]
              gt_t++;
            else
              gt_e++;
          endtask
          initial begin
            for (int i = 0; i < 4; i++) begin         // [dfor]
              step(i);
              if (i == 1)                             // [dpost]
                po_t++;
              else
                po_e++;
            end
          end
          initial begin
            #15;
            disable step;
            done = 1;
          end
          final $display("%0d %0d %0d %0d %0d %0d %0d", done, ev_t, ev_e, gt_t, gt_e, po_t, po_e);
        endmodule
    )";
    const std::string report = report_of(src);
    // The caller's events are at t = 0,10,15,25,35 and the disabler's at t = 15
    // alone (the call parked at t=10 is due at t=20, cancelled). The call that
    // the caller starts at t=15 begins after the disable ran, so it is not
    // disabled; the disabler shares no variable with the caller.
    // t=0:  step(0): [dev] then, #10.
    // t=10: [dgt] v=0 else; [dpost] i=0 else; step(1): [dev] else, #10 (due 20).
    // t=15: the disable ends step(1); [dpost] i=1 then; step(2): [dev] then, #10.
    // t=25: [dgt] v=2 then; [dpost] i=2 else; step(3): [dev] else, #10.
    // t=35: [dgt] v=3 then; [dpost] i=3 else; i=4 fails the test.
    CHECK(site(report, line_of(src, "// [dfor]"), "loop") == Counts{ { "continue", 4 }, { "exit", 1 } });
    // v = 0..3: even 0,2 -> then 2; odd 1,3 -> else 2.
    CHECK(site(report, line_of(src, "// [dev]"), "cond") == Counts{ { "then", 2 }, { "else", 2 } });
    // Reached by the calls v = 0 (else), 2 (then) and 3 (then); the disabled
    // call v = 1 never gets there.
    CHECK(site(report, line_of(src, "// [dgt]"), "cond") == Counts{ { "then", 2 }, { "else", 1 } });
    // After the call, so it runs for every i = 0..3: i==1 (the disabled call)
    // -> then 1; else 3.
    CHECK(site(report, line_of(src, "// [dpost]"), "cond") == Counts{ { "then", 1 }, { "else", 3 } });
}

// The members of one comb group are counted by the group's activations, so each
// member's branch must still come out as that member's own (expected values from
// an oracle agent, LRM 9.2.2.2: one run at time 0, then one per change of `a`).
TEST_CASE("feedback: comb blocks fused into one group count their own branches") {
    const std::string src    = R"(
        module top;
            logic [3:0] a = 0;
            logic b0, b1, b2;
            always_comb if (a == 4'd3) b0 = 1; else b0 = 0;   // [c0]
            always_comb if (a > 4'd4) b1 = 1; else b1 = 0;    // [c1]
            always_comb if (a[0]) b2 = 1; else b2 = 0;        // [c2]
            initial begin
                for (int i = 0; i < 8; i++) begin
                    a = i;
                    #1;
                end
                $display("%b%b%b", b2, b1, b0);
                $finish;
            end
        endmodule
    )";
    const std::string report = report_of(src);
    CHECK(site(report, line_of(src, "// [c0]"), "cond") == Counts{ { "then", 1 }, { "else", 7 } });
    CHECK(site(report, line_of(src, "// [c1]"), "cond") == Counts{ { "then", 3 }, { "else", 5 } });
    CHECK(site(report, line_of(src, "// [c2]"), "cond") == Counts{ { "then", 4 }, { "else", 4 } });
}

// A blocking write of a variable that a `force` holds is not performed (LRM 10.6.2): it is a
// branch of its own, and what the performing of it decides counts only the writes performed.
TEST_CASE("feedback: a write that a force drops counts as dropped") {
    constexpr std::string_view src    = R"(
module t;
  logic [7:0] s = 0, u;
  logic clk = 0;
  always @(posedge clk) s = s + 1; // [write]
  always @(s) u = s;
  initial begin
    force s = 5;
    repeat (6) begin #1 clk = 1; #1 clk = 0; end
    release s;
    repeat (4) begin #1 clk = 1; #1 clk = 0; end
    $display("%0d %0d", s, u);
    $finish(0);
  end
endmodule
)";
    const std::string          report = report_of(src);
    CHECK(site(report, line_of(src, "// [write]"), "cond") == Counts{ { "then", 4 }, { "else", 6 } });
    CHECK(site(report, line_of(src, "// [write]"), "change") == Counts{ { "taken", 4 }, { "not", 0 } });
}
