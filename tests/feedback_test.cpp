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
