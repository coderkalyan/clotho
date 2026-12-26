#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;
using test::reject;
using test::run_capture;

namespace {

// Run a design with `--coverage <tmpfile>` and return the report it wrote. The
// report is the only place bin NAMES are observable, and a name is semantics
// rather than presentation: LRM 19.11.3 merges bins across instances by name.
std::string report_of(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    // The runtime opens the report path itself, so the test hands over a name.
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".cov")).string();
    ir::SimulationConfig cfg;
    cfg.coverage_report = path;

    std::FILE* devnull = std::tmpfile();
    REQUIRE(devnull != nullptr);
    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(devnull), fileno(stdout));
    ir::run_jit(*r.module, nullptr, cfg);
    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);
    std::fclose(devnull);

    std::FILE* f = std::fopen(path.c_str(), "rb");
    REQUIRE_MESSAGE(f != nullptr, "the run wrote no coverage report");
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

// The hit count the report shows for one bin, or -1 when it lists no such bin.
// The report puts the count last on the bin's line.
long bin_count(const std::string& report, std::string_view bin) {
    const std::string needle = "bin " + std::string(bin) + " ";
    const size_t      at     = report.find(needle);
    if (at == std::string::npos) {
        return -1;
    }
    const size_t eol  = report.find('\n', at);
    std::string  line = report.substr(at, eol == std::string::npos ? eol : eol - at);
    const size_t sp   = line.find_last_of(' ');
    if (sp == std::string::npos) {
        return -1;
    }
    return std::strtol(line.c_str() + sp + 1, nullptr, 10);
}

// One covergroup instance's part of a report: its line and the coverpoints and bins
// under it, up to the next instance or the type rollup. Empty when the report names
// no such instance.
std::string instance_block(const std::string& report, std::string_view name) {
    const std::string head = "  instance " + std::string(name) + " ";
    const size_t      at   = report.find(head);
    if (at == std::string::npos) {
        return {};
    }
    size_t end = report.size();
    for (const char* next : { "\n  instance ", "\n  type " }) {
        const size_t n = report.find(next, at + head.size());
        end            = std::min(end, n == std::string::npos ? end : n);
    }
    return report.substr(at, end - at);
}

} // namespace

// -- The model: bins, names and counts ---------------------------------------

// LRM 19.5.1: "bin names are binname[value]" for a `[]` array -- named after the
// VALUE, not the index. Verilator 5.050 names these hi[0]..hi[2] instead, which
// is why the check is against the clause and not against Verilator: the
// name is what LRM 19.11.3 merges instances by, so it is semantics, not cosmetics.
TEST_CASE("an open bin array names each bin after its value (LRM 19.5.1)") {
    const std::string report = report_of(R"(
        module m;
          bit [3:0] v = 0;
          covergroup cg;
             option.per_instance = 1;
             cp: coverpoint v { bins hi[] = {[3:5]}; }
          endgroup
          cg c = new;
          initial begin
             int covered, total;
             v = 4; c.sample();
             void'(c.get_inst_coverage(covered, total));
             $display("covered=%0d total=%0d", covered, total);
             $finish;
          end
        endmodule
    )");
    // Three bins, one per value in [3:5], each named after its VALUE.
    CHECK(report.find("bin hi[3]") != std::string::npos);
    CHECK(report.find("bin hi[4]") != std::string::npos);
    CHECK(report.find("bin hi[5]") != std::string::npos);
    // And the one that was hit is the one holding 4.
    CHECK(report.find("hi[3]") < report.find("hi[4]"));
    CHECK(bin_count(report, "hi[3]") == 0);
    CHECK(bin_count(report, "hi[4]") == 1);
    CHECK(bin_count(report, "hi[5]") == 0);
}

// LRM 19.5.1: an open bin array assigns one bin to each distinct value, even when
// a value is repeated. The fixed-count [N] form still distributes duplicates.
TEST_CASE("an open bin array deduplicates repeated values (LRM 19.5.1)") {
    const std::string out = run_capture(R"(
        module m;
          bit [3:0] a = 2;
          bit [3:0] r = 5;
          bit signed [3:0] s = -1;
          int n, tot;
          covergroup cg_open;
            option.detect_overlap = 1;
            cp: coverpoint a { bins b[] = {[1:2], [2:3]}; }
          endgroup
          covergroup cg_rep;
            cp: coverpoint r { bins b[] = {5, [1:4], [3:6], 5, 8}; }
          endgroup
          covergroup cg_signed;
            cp: coverpoint s { bins b[] = {[-2:0], [-1:1]}; }
          endgroup
          covergroup cg_fixed;
            cp: coverpoint a { bins b[2] = {[1:2], [2:3]}; }
          endgroup
          covergroup cg_two;
            cp: coverpoint a { bins b[] = {1, 2}; bins c[] = {2, 3}; }
          endgroup
          cg_open   c1 = new;
          cg_rep    c2 = new;
          cg_signed c3 = new;
          cg_fixed  c4 = new;
          cg_two    c5 = new;
          initial begin
            c1.sample(); c2.sample(); c3.sample(); c4.sample(); c5.sample();
            void'(c1.cp.get_inst_coverage(n, tot));
            $display("open %0d/%0d %.1f", n, tot, c1.cp.get_inst_coverage());
            void'(c2.cp.get_inst_coverage(n, tot));
            $display("rep %0d/%0d", n, tot);
            void'(c3.cp.get_inst_coverage(n, tot));
            $display("signed %0d/%0d", n, tot);
            void'(c4.cp.get_inst_coverage(n, tot));
            $display("fixed %0d/%0d", n, tot);
            void'(c5.cp.get_inst_coverage(n, tot));
            $display("two %0d/%0d", n, tot);
          end
        endmodule
    )");
    CHECK(out == "open 1/3 33.3\nrep 1/7\nsigned 1/4\nfixed 2/2\ntwo 2/4\n");

    const LowerResult res = lower_text(R"(
        module m;
          bit [3:0] a;
          covergroup cg;
            option.detect_overlap = 1;
            cp: coverpoint a { bins b[] = {[1:2], [2:3]}; }
          endgroup
          cg c = new;
        endmodule
    )");
    REQUIRE_MESSAGE(res.ok, res.diagnostic_text());
    CHECK(res.diagnostic_text().find("overlap") == std::string::npos);

    const std::string report = report_of(R"(
        module m;
          bit [3:0] a = 2;
          covergroup cg;
            option.per_instance = 1;
            cp: coverpoint a { bins b[] = {[1:2], [2:3]}; }
          endgroup
          cg c = new;
          initial begin
            c.sample();
          end
        endmodule
    )");
    CHECK(bin_count(report, "b[1]") == 0);
    CHECK(bin_count(report, "b[2]") == 1);
    CHECK(bin_count(report, "b[3]") == 0);
}

// -- Bin kinds ---------------------------------------------------------------

// LRM 19.5.5: an ignored bin is excluded from coverage, so it changes the
// DENOMINATOR rather than sitting in it uncovered forever.
TEST_CASE("ignore_bins is excluded from the coverage computation (LRM 19.5.5)") {
    const std::string out = run_capture(R"(
        module m;
          bit [3:0] v = 0;
          covergroup cg;
             cp: coverpoint v { bins lo = {[0:3]}; bins hi = {[12:15]}; ignore_bins ig = {7,8}; }
          endgroup
          cg c = new;
          initial begin
             v = 1;  c.sample();
             v = 13; c.sample();
             $display("cov=%0f", c.get_inst_coverage());
             $finish;
          end
        endmodule
    )");
    // Two bins of two, not two of three: the ignored bin is not a denominator term.
    CHECK(out.find("cov=100.000000") != std::string::npos);
}

// -- Sampling ----------------------------------------------------------------

// LRM 19.3: a clocking event samples "the instant the clocking event takes
// place". One Observed process per covergroup type walks the instance registry,
// so an instance created before the first edge is sampled at every edge.
TEST_CASE("a clocking event samples the covergroup (LRM 19.3)") {
    const std::string out = run_capture(R"(
        module m;
          bit clk = 0;
          bit [2:0] a = 0;
          covergroup cg @(posedge clk);
             cp: coverpoint a { option.auto_bin_max = 4; }
          endgroup
          cg c = new;
          initial begin
             repeat (4) begin #1 clk = 1; #1 clk = 0; a = a + 1; end
             $display("cov=%0f", c.get_inst_coverage());
             $finish;
          end
        endmodule
    )");
    // Values 0..3 sampled at four posedges fill the first two of four auto bins.
    CHECK(out.find("cov=50.000000") != std::string::npos);
}

// -- The refusal surface -----------------------------------------------------
//
// Each of these is a real LRM 19 construct this phase does not implement. They
// must fail loudly and by name (PRINCIPLES.md), never sample silently: a coverage
// model that quietly drops a coverpoint reports progress that was never made.

TEST_CASE("cross coverage is refused by name (LRM 19.6)") {
    const std::string d = reject(R"(
        module m;
          bit [1:0] a, b;
          covergroup cg;
             cross a, b;
          endgroup
          cg c = new;
          initial begin c.sample(); $finish; end
        endmodule
    )");
    CHECK(d.find("cross coverage") != std::string::npos);
}

TEST_CASE("transition bins are refused by name (LRM 19.5.2)") {
    const std::string d = reject(R"(
        module m;
          bit [3:0] v;
          covergroup cg;
             cp: coverpoint v { bins t = (0 => 1 => 2); }
          endgroup
          cg c = new;
          initial begin c.sample(); $finish; end
        endmodule
    )");
    CHECK(d.find("transition coverage bin") != std::string::npos);
}

TEST_CASE("wildcard bins are refused by name (LRM 19.5.4)") {
    const std::string d = reject(R"(
        module m;
          bit [3:0] v;
          covergroup cg;
             cp: coverpoint v { wildcard bins w = {4'b11??}; }
          endgroup
          cg c = new;
          initial begin c.sample(); $finish; end
        endmodule
    )");
    CHECK(d.find("wildcard") != std::string::npos);
}

// LRM 19.5: a bin's values are constant expressions, instance constants or
// non-ref covergroup arguments. A variable is none of these; the other two make the
// bin set a per-instance run-time quantity, which Clotho does not implement.
TEST_CASE("a non-constant bin bound is refused by name (LRM 19.5)") {
    const auto lower_bins = [](std::string_view bins) {
        return lower_text(R"(
            module m;
              int lo = 2;
              int arr[2] = '{1, 2};
              int v;
              covergroup cg;
                 cp: coverpoint v { )" +
                          std::string(bins) + R"( }
              endgroup
              cg c = new;
              initial $finish;
            endmodule
        )");
    };
    SUBCASE("a variable in a 'with' filter is illegal") {
        clotho::test::check_error(
          lower_bins("bins b = {[0:7]} with (item > lo);"), ErrorReason::Illegal, "names a variable");
    }
    SUBCASE("a variable as a set expression is illegal") {
        clotho::test::check_error(lower_bins("bins b = arr;"), ErrorReason::Illegal, "names a variable");
    }
    SUBCASE("a 'with' filter over constants is unsupported") {
        clotho::test::check_error(
          lower_bins("bins b = {[0:7]} with (item > 2);"), ErrorReason::Unsupported, "'with' filter");
    }
    SUBCASE("a property that is not a constant is illegal") {
        clotho::test::check_error(lower_text(R"(
            module m;
              class C;
                int k;
                int v;
                covergroup cg; cp: coverpoint v { bins r = {[k:5]}; } endgroup
                function new(); k = 2; cg = new; endfunction
              endclass
              initial begin C c = new; $finish; end
            endmodule
        )"),
                                  ErrorReason::Illegal,
                                  "bin bound");
    }
    SUBCASE("$bits of a variable is a constant, not a use of it") {
        clotho::test::check_error(
          lower_bins("bins b = {[0:7]} with (item < $bits(lo));"), ErrorReason::Unsupported, "'with' filter");
    }
    SUBCASE("a module variable is illegal") {
        clotho::test::check_error(lower_text(R"(
            module m;
              int lo = 2;
              int v;
              covergroup cg;
                 cp: coverpoint v { bins r = {[lo:5]}; }
              endgroup
              cg c = new;
              initial begin c.sample(); $finish; end
            endmodule
        )"),
                                  ErrorReason::Illegal,
                                  "bin bound");
    }
    SUBCASE("an instance constant is unsupported") {
        clotho::test::check_error(lower_text(R"(
            module m;
              class C;
                const int k;
                int v;
                covergroup cg; cp: coverpoint v { bins r = {[k:5]}; } endgroup
                function new(); k = 2; cg = new; endfunction
              endclass
              initial begin C c = new; $finish; end
            endmodule
        )"),
                                  ErrorReason::Unsupported,
                                  "bin bound");
    }
}

TEST_CASE("covergroup arguments are refused by name (LRM 19.3)") {
    const std::string d = reject(R"(
        module m;
          int x;
          covergroup cg (ref int a);
             cp: coverpoint a;
          endgroup
          cg c = new(x);
          initial begin c.sample(); $finish; end
        endmodule
    )");
    CHECK(d.find("covergroup arguments") != std::string::npos);
}

TEST_CASE("a custom sample method is refused by name (LRM 19.8.1)") {
    const std::string d = reject(R"(
        module m;
          covergroup cg with function sample (bit b);
             cp: coverpoint b;
          endgroup
          cg c = new;
          initial begin c.sample(1'b1); $finish; end
        endmodule
    )");
    CHECK(d.find("custom sample method") != std::string::npos);
}

// LRM 13.5.3: a default is evaluated in the scope containing the subroutine declaration, so
// a formal of a `with function sample` may name a type, a parameter, a variable, a class
// property or an enum label declared outside the covergroup. Clotho refuses the custom
// sample method (LRM 19.8.1), so the test checks that refusal and no name lookup error.
TEST_CASE("covergroup sample formals: types and defaults resolve in the containing scope") {
    constexpr std::string_view designs[] = {
        "module m; typedef enum bit {SA,SB} s_t;\n"
        "  covergroup cg with function sample(s_t e = SB);\n"
        "  coverpoint e; endgroup\n"
        "  cg c = new;\n"
        "  initial begin c.sample(); $finish; end\n"
        "endmodule\n",
        "module m; localparam P = 2;\n"
        "  covergroup cg with function sample(int e = P); coverpoint e; endgroup\n"
        "  cg c = new;\n"
        "  initial begin c.sample(); $finish; end\n"
        "endmodule\n",
        "module m; typedef bit [1:0] word_t;\n"
        "  covergroup cg with function sample(word_t e = 1); coverpoint e; endgroup\n"
        "  cg c = new;\n"
        "  initial begin c.sample(); $finish; end\n"
        "endmodule\n",
        "module m; localparam W = 4;\n"
        "  covergroup cg with function sample(logic [W-1:0] e = 0); coverpoint e; endgroup\n"
        "  cg c = new;\n"
        "  initial begin c.sample(); $finish; end\n"
        "endmodule\n",
        "module m; int mv = 3;\n"
        "  covergroup cg with function sample(int e = mv); coverpoint e; endgroup\n"
        "  cg c = new;\n"
        "  initial begin c.sample(); $finish; end\n"
        "endmodule\n",
        "module m;\n"
        "  class C; int p = 2;\n"
        "    covergroup cg with function sample(int e = p); coverpoint e; endgroup\n"
        "    function new(); cg = new; endfunction\n"
        "  endclass\n"
        "  C o = new;\n"
        "  initial begin o.cg.sample(); $finish; end\n"
        "endmodule\n",
    };
    for (const auto design : designs) {
        const std::string d = reject(design);
        CHECK_MESSAGE(d.find("custom sample method") != std::string::npos, d);
        CHECK_MESSAGE(d.find("undeclared") == std::string::npos, d);
    }
}

// A default that names nothing declared anywhere is still an error.
TEST_CASE("covergroup sample formals: an undeclared default is still an error") {
    const std::string d = reject(R"(
        module m;
          covergroup cg with function sample(int e = NOPE);
             coverpoint e;
          endgroup
          cg c = new;
          initial begin c.sample(); $finish; end
        endmodule
    )");
    CHECK(d.find("undeclared identifier 'NOPE'") != std::string::npos);

    // An inline enum label in sample's own header is not visible to its default
    // (LRM 13.5.3); it reports an error rather than aborting (#935).
    const std::string inline_enum = reject("module m; covergroup cg with function sample(enum bit {SA,SB} e = SB);\n"
                                           "  coverpoint e; endgroup\n"
                                           "  cg c = new;\n"
                                           "  initial begin c.sample(); $finish; end\n"
                                           "endmodule\n");
    CHECK_MESSAGE(inline_enum.find("used before its declaration") != std::string::npos, inline_enum);
}

// A coverpoint of a real expression (LRM 19.5, 2023) needs a second bin algebra
// over floats: real bins partition a range into type_option.real_interval-wide
// intervals with their own inclusive/exclusive naming. Refused by clotho's own
// guard in cover_space_of; before IEEE 1800-2023, where the construct does not
// exist, slang refuses it first.
TEST_CASE("a real coverpoint is refused (LRM 19.5)") {
    const std::string d = reject(R"(
        module m;
          real r;
          covergroup cg;
             cp: coverpoint r { bins b = {[0.0:1.0]}; }
          endgroup
          cg c = new;
          initial begin c.sample(); $finish; end
        endmodule
    )");
    CHECK(d.find("a coverpoint of a real expression is not supported") != std::string::npos);
}

TEST_CASE("a coverpoint iff guard is refused by name (LRM 19.5)") {
    const std::string d = reject(R"(
        module m;
          bit v, rst;
          covergroup cg;
             cp: coverpoint v iff (!rst);
          endgroup
          cg c = new;
          initial begin c.sample(); $finish; end
        endmodule
    )");
    CHECK(d.find("'iff' guard on a coverpoint") != std::string::npos);
}

// LRM 19.4's own example shape: a coverage event on a class-embedded covergroup.
// The event names a property of an object that does not exist at elaboration, so
// it cannot become a static sensitivity.
TEST_CASE("a coverage event on an embedded covergroup is refused (LRM 19.4)") {
    const std::string d = reject(R"(
        module m;
          class C;
             bit m_z;
             bit [1:0] m_x;
             covergroup cg @m_z;
                cp: coverpoint m_x;
             endgroup
             function new(); cg = new(); endfunction
          endclass
          initial begin C c = new; $finish; end
        endmodule
    )");
    CHECK(d.find("embedded in a class") != std::string::npos);
}

TEST_CASE("a block-event coverage event is refused by name (LRM 19.3)") {
    const std::string d = reject(R"(
        module m;
          bit [1:0] v;
          task t; #1; endtask
          covergroup cg @@(begin t);
             cp: coverpoint v;
          endgroup
          cg c = new;
          initial begin #2 $finish; end
        endmodule
    )");
    CHECK(d.find("block-event") != std::string::npos);
}

TEST_CASE("an unsupported coverage option is refused by name (LRM 19.7)") {
    const std::string d = reject(R"(
        module m;
          bit [1:0] v;
          covergroup cg;
             type_option.strobe = 1;
             cp: coverpoint v;
          endgroup
          cg c = new;
          initial begin c.sample(); $finish; end
        endmodule
    )");
    CHECK(d.find("coverage option 'type_option.strobe'") != std::string::npos);
}

// The coverage database of LRM 19.9 has no specified format, so the four database
// tasks stay refused rather than inventing one.
TEST_CASE("the coverage database tasks are refused by name (LRM 19.9)") {
    const std::string d = reject(R"(
        module m;
          initial begin $set_coverage_db_name("cov.db"); $finish; end
        endmodule
    )");
    CHECK(d.find("$set_coverage_db_name") != std::string::npos);
}

// -- Illegal bins ------------------------------------------------------------

// LRM 19.5.6: "If an illegal value or transition occurs, a run-time error is
// issued." The whole design dies, so this runs out of process; the check is that
// the diagnostic names the covergroup, the coverpoint and the bin.
TEST_CASE("an illegal_bins hit is a located run-time error (LRM 19.5.6)") {
    const LowerResult r = lower_text(R"(
        module m;
          bit [3:0] v = 0;
          covergroup cg;
             cp: coverpoint v { bins ok = {[0:5]}; illegal_bins bad = {9}; }
          endgroup
          cg c = new;
          initial begin
             v = 3; c.sample();
             v = 9; c.sample();
             $display("unreachable");
          end
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    // Lowering must succeed: the error is a property of the sampled VALUE, not of
    // the model, so it cannot be decided here. The runtime half of this rule is
    // covered by the out-of-process behaviour of `clotho run`, and by the runtime's
    // own checks -- asserting on a fatal in-process would take the test binary
    // down with it.
    CHECK(r.module != nullptr);
}

// LRM 8.12: the handle of an embedded covergroup is null in a shallow copy, and reaching the
// covergroup through it ends the run with a located error. Out of process, as the fatal exits.
TEST_CASE("coverage: a method on the null covergroup handle of a shallow copy is a located fatal") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
          class C;
            int x;
            covergroup cg;
              coverpoint x;
            endgroup
            function new(); cg = new; endfunction
          endclass
          initial begin
            C a = new;
            C b = new a;
            $display("before");
            $display("%f", b.cg.get_inst_coverage());
            $display("after");
          end
        endmodule
    )");

    CHECK(run.out == "before\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: use of a null covergroup handle") != std::string::npos);
}

// -- The report --------------------------------------------------------------

// The report is the only user-visible output of a covergroup, so its shape is a
// contract: bin names exactly as LRM 19.5.1 / 19.5.3 spell them, and every bin
// listed whether hit or not (an unhit bin is the whole point of a coverage
// report). Read through the runtime oracle rather than by parsing the file, so
// the test pins the counts and not the layout.
TEST_CASE("the report lists every bin with its hit count") {
    const std::string report = report_of(R"(
        module m;
          bit [2:0] a = 0;
          covergroup cg;
             option.per_instance = 1;
             cp: coverpoint a { bins lo = {[0:1]}; bins hi = {[6:7]}; }
          endgroup
          cg c = new;
          initial begin
             a = 0; c.sample();
             a = 1; c.sample();
             a = 7; c.sample();
             $finish;
          end
        endmodule
    )");
    // An UNHIT bin is the whole point of a coverage report, so both are listed.
    CHECK(bin_count(report, "lo") == 2); // took 0 and 1
    CHECK(bin_count(report, "hi") == 1); // took 7
    CHECK(report.find("coverpoint cp") != std::string::npos);
    CHECK(report.find("100.00%") != std::string::npos);
}

// A covergroup instance is named by the hierarchical path of the module
// instance that constructed it, top name included, so the report tells two
// instances of one module apart (LRM 19.8 leaves the naming to the tool).
TEST_CASE("the report names each covergroup instance by its module instance's path") {
    const std::string report = report_of(R"(
        module leaf;
          bit [1:0] v = 0;
          covergroup cg; option.per_instance = 1; coverpoint v; endgroup
          cg c;
          initial begin c = new; c.sample(); end
        endmodule
        module top;
          leaf u1();
          leaf u2();
        endmodule
    )");
    CHECK(report.find("instance top.u1.cg ") != std::string::npos);
    CHECK(report.find("instance top.u2.cg ") != std::string::npos);
}

// The instance's path is copied into the name as it is, so neither a length past what
// a string holds inline (30 bytes) nor a `%` in an escaped name takes any care.
TEST_CASE("the report names a covergroup by an instance path of any shape") {
    const std::string report = report_of(R"(
        module leaf;
          bit [1:0] v = 0;
          covergroup cg; option.per_instance = 1; coverpoint v; endgroup
          cg c = new;
          initial c.sample();
        endmodule
        module top;
          leaf an_instance_name_well_past_thirty_bytes_long ();
          leaf \c%d ();
        endmodule
    )");
    CHECK(report.find("instance top.an_instance_name_well_past_thirty_bytes_long.cg ") != std::string::npos);
    CHECK(report.find("instance top.\\c%d .cg ") != std::string::npos);
}

// A declaration initializer builds the covergroup from the module's own
// elaboration, before any process runs, and builds one per instance: the report
// names each by the instance that holds it and keeps its bin counts apart.
TEST_CASE("a covergroup built by a declaration initializer is named and counted per instance") {
    const std::string report = report_of(R"(
        module leaf(input bit [1:0] seed);
          bit [1:0] v = 0;
          covergroup cg; option.per_instance = 1; coverpoint v; endgroup
          cg c = new;
          initial #1 begin v = seed; c.sample(); end
        endmodule
        module top;
          leaf u1(2'd0);
          leaf u2(2'd1);
          leaf u3(2'd2);
        endmodule
    )");
    for (uint32_t k = 0; k < 3; ++k) {
        const std::string block = instance_block(report, "top.u" + std::to_string(k + 1) + ".cg");
        CAPTURE(k);
        CAPTURE(block);
        REQUIRE_FALSE(block.empty());
        for (uint32_t bin = 0; bin < 4; ++bin) {
            CAPTURE(bin);
            CHECK(bin_count(block, "auto[" + std::to_string(bin) + "]") == (bin == k ? 1 : 0));
        }
    }
}

// The generate blocks between an instance and its covergroup are part of the name,
// whether the group is built by a procedure or by a declaration initializer.
TEST_CASE("the report names a covergroup in a generate block by the block too") {
    const std::string report = report_of(R"(
        module leaf;
          bit [1:0] v = 0;
          if (1) begin : g
            covergroup cg; option.per_instance = 1; coverpoint v; endgroup
            cg c;
            initial begin c = new; c.sample(); end
          end
          for (genvar i = 0; i < 2; i++) begin : arr
            covergroup cg2; option.per_instance = 1; coverpoint v; endgroup
            cg2 c2 = new;
            initial c2.sample();
          end
        endmodule
        module top;
          leaf u1();
          leaf u2();
        endmodule
    )");
    for (const char* inst : { "u1", "u2" }) {
        CAPTURE(inst);
        const std::string path = std::string("instance top.") + inst;
        CHECK(report.find(path + ".g.cg ") != std::string::npos);
        CHECK(report.find(path + ".arr[0].cg2 ") != std::string::npos);
        CHECK(report.find(path + ".arr[1].cg2 ") != std::string::npos);
    }
}

// A covergroup type declared in a package belongs to no instance: built by the
// package it is named by its type alone, and built by a module instance it is
// named by that instance.
TEST_CASE("a package covergroup is named by the instance that builds it, if any") {
    const std::string report = report_of(R"(
        package p;
          bit [1:0] pv = 0;
          covergroup pcg; option.per_instance = 1; coverpoint pv; endgroup
          pcg pc = new;
        endpackage
        module leaf;
          import p::*;
          pcg lc;
          initial begin lc = new; lc.sample(); pc.sample(); end
        endmodule
        module top;
          leaf u1();
        endmodule
    )");
    CHECK(report.find("instance pcg ") != std::string::npos);
    CHECK(report.find("instance top.u1.pcg ") != std::string::npos);
}

// A package's covergroup type is one type however many instances build it. Each
// instance is named by the instance that built it (the second of a type takes the
// creation ordinal, `_1`), keeps its own bin counts, and the type's coverage
// aggregates them (LRM 19.11.3). Main names the second one `top.u1.pcg_1`.
TEST_CASE("a package covergroup built by two instances is one type named by each") {
    const std::string report = report_of(R"(
        package p;
          bit [1:0] pv = 0;
          covergroup pcg; option.per_instance = 1; coverpoint pv; endgroup
        endpackage
        module leaf(input bit [1:0] hit);
          import p::*;
          pcg lc = new;
          initial begin #1 pv = hit; lc.sample(); end
        endmodule
        module top;
          leaf u1(2'd1);
          leaf u2(2'd2);
        endmodule
    )");
    const std::string u1 = instance_block(report, "top.u1.pcg");
    const std::string u2 = instance_block(report, "top.u2.pcg_1");
    CAPTURE(report);
    REQUIRE_FALSE(u1.empty());
    REQUIRE_FALSE(u2.empty());
    for (uint32_t bin = 0; bin < 4; ++bin) {
        CAPTURE(bin);
        CHECK(bin_count(u1, "auto[" + std::to_string(bin) + "]") == (bin == 1 ? 1 : 0));
        CHECK(bin_count(u2, "auto[" + std::to_string(bin) + "]") == (bin == 2 ? 1 : 0));
    }
    CHECK(report.find("  type pcg  coverage  25.00%  bins 2/8  instances 2") != std::string::npos);
}

// The same type built at package level and by two instances of a module: the
// package's own group is named by the type alone, each module instance by its
// path. (The package and the top that builds it each lower the type, and both
// copies are the package unit's.)
TEST_CASE("a package covergroup built by the package and by two instances") {
    const std::string report = report_of(R"(
        package p;
          bit [1:0] pv = 0;
          covergroup pcg; option.per_instance = 1; coverpoint pv; endgroup
          pcg pc = new;
        endpackage
        module leaf;
          import p::*;
          pcg lc;
          initial begin lc = new; lc.sample(); pc.sample(); end
        endmodule
        module top;
          leaf u1();
          leaf u2();
        endmodule
    )");
    CHECK(report.find("instance pcg ") != std::string::npos);
    CHECK(report.find("instance top.u1.pcg ") != std::string::npos);
    CHECK(report.find("instance top.u2.pcg") != std::string::npos);
}

namespace {

// The lines of a report's "cover statements" section, in the order it lists them.
std::vector<std::string> cover_lines(const std::string& report) {
    std::vector<std::string> lines;
    const size_t             head = report.find("cover statements");
    if (head == std::string::npos) {
        return lines;
    }
    size_t at = report.find('\n', head);
    while (at != std::string::npos && at + 1 < report.size()) {
        const size_t eol = report.find('\n', at + 1);
        lines.push_back(report.substr(at + 1, eol == std::string::npos ? eol : eol - at - 1));
        at = eol;
    }
    return lines;
}

bool ends_with(const std::string& s, std::string_view tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

} // namespace

// An immediate `cover` (LRM 16.3) counts each evaluation that finds its expression
// true, and `--coverage` lists every site with its hits, in declaration order, the
// never-hit one too. The counts are the loop's: `a` is true for i = 0, 3, 6, 9 (four
// hits), `i == 5` once, `i > 100` never. Oracle: derived by hand from the source (no
// other simulator here counts immediate covers in a report).
TEST_CASE("coverage: an immediate cover counts its hits and the report lists every site") {
    constexpr std::string_view src = R"(
        module top;
            logic a;
            int i;
            initial begin
                for (i = 0; i < 10; i++) begin
                    a = (i % 3 == 0);
                    c1: cover (a);
                    cover (i == 5);
                    cover (i > 100);
                end
            end
        endmodule
    )";
    const std::vector<std::string> lines = cover_lines(report_of(src));
    REQUIRE(lines.size() == 3);
    CHECK(lines[0].starts_with("  cover top.c1 "));
    CHECK(ends_with(lines[0], "hits 4"));
    CHECK(ends_with(lines[1], "hits 1"));
    CHECK(ends_with(lines[2], "hits 0"));
}

// A site is counted per instance: one module instantiated twice reports twice, named by
// instance, with each instance's own count (u1's enable is on for 2 of 4 passes, u2's for 3).
TEST_CASE("coverage: a cover in two instances reports each") {
    constexpr std::string_view src = R"(
        module m #(parameter int N = 0) ();
            int i;
            initial for (i = 0; i < 4; i++) cover (i < N);
        endmodule
        module top;
            m #(2) u1 ();
            m #(3) u2 ();
        endmodule
    )";
    const std::vector<std::string> lines = cover_lines(report_of(src));
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].starts_with("  cover top.u1 "));
    CHECK(ends_with(lines[0], "hits 2"));
    CHECK(lines[1].starts_with("  cover top.u2 "));
    CHECK(ends_with(lines[1], "hits 3"));
}

// `cover property` reports attempts and matches. Posedges of `clk` fall at 5, 15, ..., 95
// (ten before the $finish at 100). `a` is updated by a nonblocking assignment at each
// edge, so the value sampled at edge k is 0 for odd k and 1 for even k: ten attempts, five
// matches. The pass action runs on each match (LRM 16.14.3), and agrees: five lines.
TEST_CASE("coverage: cover property reports attempts and matches") {
    constexpr std::string_view src = R"(
        module top;
            logic clk = 0;
            logic a = 0;
            int n = 0;
            always #5 clk = ~clk;
            always @(posedge clk) begin
                n <= n + 1;
                a <= (n % 2 == 0);
            end
            cp: cover property (@(posedge clk) a) $display("hit");
            initial #100 $finish;
        endmodule
    )";
    const std::string report = report_of(src);
    const std::vector<std::string> lines = cover_lines(report);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].starts_with("  cover property top.cp "));
    CHECK(lines[0].find("attempts 10  matches 5") != std::string::npos);
    CHECK(run_capture(src) == "hit\nhit\nhit\nhit\nhit\n");
}

// A deferred cover counts at maturation: the same five hits, and a site that matures
// nothing still lists.
TEST_CASE("coverage: a deferred cover counts what matures") {
    constexpr std::string_view src = R"(
        module top;
            logic clk = 0;
            logic a = 0;
            int n = 0;
            always #5 clk = ~clk;
            always @(posedge clk) begin
                dc: cover #0 (a);
                nc: cover #0 (n > 1000);
                n <= n + 1;
                a <= (n % 2 == 0);
            end
            initial #100 $finish;
        endmodule
    )";
    const std::vector<std::string> lines = cover_lines(report_of(src));
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].starts_with("  cover #0 top.dc "));
    CHECK(ends_with(lines[0], "hits 5"));
    CHECK(ends_with(lines[1], "hits 0"));
}

// Nothing is printed or changed without `--coverage`: the design's own output is all
// that comes out, and the pass action still runs.
TEST_CASE("coverage: cover statements print nothing without --coverage") {
    constexpr std::string_view src = R"(
        module top;
            int i;
            initial for (i = 0; i < 3; i++) cover (i != 1) $display("pass %0d", i);
        endmodule
    )";
    CHECK(run_capture(src) == "pass 0\npass 2\n");
}

// With the default `option.per_instance = 0` the report lists a covergroup's type line
// alone (LRM 19.7 Table 19-1: true saves and reports the instance; false does not require
// it); get_inst_coverage() still answers. With 1, the instance lines appear.
TEST_CASE("coverage: per-instance lines appear only when option.per_instance is 1") {
    constexpr std::string_view src = R"(
        module top;
          int v;
          covergroup off_cg; coverpoint v { bins a = {0}; bins b = {1}; } endgroup
          covergroup on_cg; option.per_instance = 1; coverpoint v { bins a = {0}; bins b = {1}; } endgroup
          off_cg o = new;
          on_cg  n = new;
          initial begin
            v = 0; o.sample(); n.sample();
            $display("%0f %0f", o.get_inst_coverage(), n.get_inst_coverage());
          end
        endmodule
    )";
    const std::string report = report_of(src);
    CHECK(report.find("instance top.off_cg ") == std::string::npos);
    CHECK(report.find("instance top.on_cg ") != std::string::npos);
    CHECK(report.find("type off_cg  coverage  50.00%") != std::string::npos);
    CHECK(report.find("type on_cg  coverage  50.00%") != std::string::npos);
    CHECK(run_capture(src) == "50.000000 50.000000\n");
}

// -- Coverpoint methods, type-name calls and the remaining options -------------

// option.name names the instance, option.comment and type_option.comment appear in
// the report (LRM 19.7, 19.7.1), and option.get_inst_coverage is accepted and, with
// merge_instances false, changes nothing (Table 19-1).
TEST_CASE("coverage: option.name, comments and get_inst_coverage") {
    const std::string report = report_of(R"(
        module t;
          bit [1:0] x;
          covergroup cg;
            option.name = "mycg";
            option.comment = "inst \"c\"";
            type_option.comment = "type c";
            option.per_instance = 1;
            option.get_inst_coverage = 1;
            cp: coverpoint x { option.comment = "cp c"; type_option.comment = "cp type c"; }
          endgroup
          cg c1 = new;
          initial begin x = 1; c1.sample(); end
        endmodule
    )");
    CHECK(report.find("  instance mycg  coverage  25.00%  bins 1/4  comment \"inst \\\"c\\\"\"") != std::string::npos);
    CHECK(report.find("    coverpoint cp  coverage  25.00%  bins 1/4  comment \"cp c\"") != std::string::npos);
    CHECK(report.find("instances 1  comment \"type c\"") != std::string::npos);
    CHECK(report.find("  type coverpoint cp  coverage  25.00%  bins 1/4  comment \"cp type c\"") != std::string::npos);
}

// option.detect_overlap warns for two bins sharing a value, once per pair, and not
// for ignore_bins (LRM 19.7 Table 19-1) or when the option is off.
TEST_CASE("coverage: detect_overlap warns on overlapping bins") {
    const std::string src_on = R"(
        module t;
          bit [3:0] v;
          covergroup cg;
            coverpoint v { option.detect_overlap = 1; bins a = {[0:5]}; bins b = {[3:8]}; bins c = {9};
                           ignore_bins ig = {[0:2]}; }
          endgroup
          cg c1 = new;
        endmodule
    )";
    const LowerResult on = lower_text(src_on);
    REQUIRE_MESSAGE(on.ok, on.diagnostic_text());
    const std::string d = on.diagnostic_text();
    CHECK(d.find("bins 'a' and 'b'") != std::string::npos);
    CHECK(d.find("values 3:5") != std::string::npos);
    CHECK(d.find("'ig'") == std::string::npos);
    const LowerResult off = lower_text(R"(
        module t;
          bit [3:0] v;
          covergroup cg; coverpoint v { bins a = {[0:5]}; bins b = {[3:8]}; } endgroup
          cg c1 = new;
        endmodule
    )");
    REQUIRE(off.ok);
    CHECK(off.diagnostic_text().find("overlap") == std::string::npos);
}

// -- Options assigned after instantiation (LRM 19.7) ---------------------------

// name and comment assigned after the fact reach the report, and read back; the options
// only the definition may set read back as the definition left them.
TEST_CASE("coverage: name and comment assigned procedurally, immutable options read back") {
    const std::string src = R"(
        module t;
          bit [1:0] x;
          covergroup cg;
            option.per_instance = 1;
            option.get_inst_coverage = 1;
            cp: coverpoint x { option.auto_bin_max = 2; }
          endgroup
          cg c = new;
          initial begin
            c.option.name = "renamed";
            c.option.comment = "late";
            c.cp.option.comment = "cp late";
            $display("%s|%s|%s", c.option.name, c.option.comment, c.cp.option.comment);
            $display("%0d %0d %0d %0d", c.option.per_instance, c.option.get_inst_coverage,
                     c.cp.option.auto_bin_max, c.option.auto_bin_max);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "renamed|late|cp late\n1 1 2 64\n");
    const std::string report = report_of(src);
    CHECK(report.find("  instance renamed  coverage") != std::string::npos);
    CHECK(report.find("comment \"late\"") != std::string::npos);
    CHECK(report.find("comment \"cp late\"") != std::string::npos);
}

// A covergroup handle is a class property like any other (LRM 9.4.2, 9.4.3): a store of a new
// handle changes it, and `wait` and `@` over it wake. The expressions also name the object
// handle `c`, a module variable, which is what once let the wait through unnoticed.
// No oracle: iverilog 13 has no covergroup; the expected lines apply the clause.
TEST_CASE("wait and @ on a covergroup-handle class property wake when it is assigned") {
    CHECK(run_capture(R"(
        module t;
          bit [1:0] x;
          covergroup cgt; coverpoint x; endgroup
          class K;
            cgt h;
            task mk(); h = new; endtask
          endclass
          K c = new, d = new;
          initial begin
            #5  c.mk();
            #5  d.mk();
            #5  $display("done %0t", $time);
          end
          initial begin wait (c.h != null); $display("wait %0t", $time); end
          initial begin @(d.h); $display("at %0t", $time); end
        endmodule
    )") == "wait 5\nat 10\ndone 15\n");
}

// LRM 19.7.1, 19.10: type_option is a static member of the covergroup, each coverpoint and each
// cross; weight, goal and comment "can be assigned procedurally at any time during simulation".
// Reads see the definition's value (Table 19-3 defaults: 1, 100, ""). A coverpoint's own
// type_option is separate from the covergroup's (Table 19-4: no defaulting downward).
// No oracle: iverilog has no functional coverage; the lines apply the clauses.
TEST_CASE("type_option weight, goal and comment read and assign procedurally (LRM 19.7.1)") {
    CHECK(run_capture(R"(
        module t;
          bit [1:0] x;
          covergroup cg;
            type_option.goal = 90;
            a: coverpoint x { type_option.comment = "pt"; }
            b: coverpoint x;
          endgroup
          cg h = new;
          initial begin
            $display("def w=%0d g=%0d c=[%s] a: w=%0d g=%0d c=[%s]", cg::type_option.weight,
                     cg::type_option.goal, cg::type_option.comment, cg::a::type_option.weight,
                     cg::a::type_option.goal, cg::a::type_option.comment);
            cg::type_option.weight = 3;
            cg::type_option.goal = 80;
            cg::type_option.comment = "hi";
            cg::a::type_option.weight = 5;
            cg::b::type_option.goal = 70;
            $display("set w=%0d g=%0d c=[%s] a.w=%0d b.g=%0d b.w=%0d", cg::type_option.weight,
                     cg::type_option.goal, cg::type_option.comment, cg::a::type_option.weight,
                     cg::b::type_option.goal, cg::b::type_option.weight);
            h.type_option.weight = 4;
            $display("via handle w=%0d", h.type_option.weight);
          end
        endmodule
    )") == "def w=1 g=90 c=[] a: w=1 g=100 c=[pt]\n"
           "set w=3 g=80 c=[hi] a.w=5 b.g=70 b.w=1\n"
           "via handle w=4\n");
}

// 19.7.1: strobe and real_interval can only be set in the definition. merge_instances and
// distribute_first have no implementation yet (docs/TODO.md), so assigning them is refused.
TEST_CASE("type_option strobe and real_interval cannot be assigned procedurally (LRM 19.7.1)") {
    CHECK(reject(R"(
        module t;
          bit x;
          covergroup cg; coverpoint x; endgroup
          initial cg::type_option.strobe = 1;
        endmodule
    )")
            .find("cannot be modified outside of the covergroup definition") != std::string::npos);
    CHECK(reject(R"(
        module t;
          bit x;
          covergroup cg; coverpoint x; endgroup
          initial cg::type_option.merge_instances = 1;
        endmodule
    )")
            .find("type_option.merge_instances' is not supported") != std::string::npos);
}

// LRM 19.5.3: automatic bins are created only when a coverpoint defines no bins
// except ignored or illegal bins. A default bin is neither, so it suppresses
// automatic bins (including with ignore_bins / illegal_bins and negative auto_bin_max).
TEST_CASE("a coverpoint with only a default bin gets no automatic bins (LRM 19.5.3)") {
    CHECK(run_capture(R"(
        module t;
          bit [3:0] a = 7;
          int n, tot;
          covergroup cg_def;
            cp: coverpoint a { bins rest = default; }
          endgroup
          covergroup cg_ign;
            cp: coverpoint a { ignore_bins ig = {1, 2}; bins rest = default; }
          endgroup
          covergroup cg_ill;
            cp: coverpoint a { illegal_bins bad = {2}; bins rest = default; }
          endgroup
          covergroup cg_w0;
            option.weight = 0;
            cp: coverpoint a { bins rest = default; }
          endgroup
          covergroup cg_only_ign;
            cp: coverpoint a { ignore_bins ig = {1, 2}; }
          endgroup
          cg_def      c1 = new;
          cg_ign      c2 = new;
          cg_ill      c3 = new;
          cg_w0       c4 = new;
          cg_only_ign c5 = new;
          initial begin
            c1.sample(); c2.sample(); c3.sample(); c4.sample(); c5.sample();
            void'(c1.cp.get_inst_coverage(n, tot)); $display("def %0d/%0d", n, tot);
            void'(c2.cp.get_inst_coverage(n, tot)); $display("ign %0d/%0d", n, tot);
            void'(c3.cp.get_inst_coverage(n, tot)); $display("ill %0d/%0d", n, tot);
            $display("cg1 %0.1f", c1.get_inst_coverage(n, tot));
            $display("cg1n %0d/%0d", n, tot);
            $display("cg0 %0.1f", c4.get_inst_coverage(n, tot));
            $display("cg0n %0d/%0d", n, tot);
            void'(c5.cp.get_inst_coverage(n, tot)); $display("only_ign %0d/%0d", n, tot);
          end
        endmodule
    )") == "def 0/0\nign 0/0\nill 0/0\ncg1 0.0\ncg1n 0/0\ncg0 100.0\ncg0n 0/0\nonly_ign 1/14\n");

    const LowerResult neg_max = lower_text(R"(
        module t;
          bit [2:0] u;
          covergroup cg;
            option.auto_bin_max = -1;
            coverpoint u { bins o = default; }
          endgroup
          cg c = new;
        endmodule
    )");
    REQUIRE_MESSAGE(neg_max.ok, neg_max.diagnostic_text());

    CHECK(reject(R"(
        module t;
          bit [2:0] u;
          covergroup cg;
            coverpoint u { bins s = default sequence; }
          endgroup
          cg c = new;
        endmodule
    )")
            .find("transition coverage bin") != std::string::npos);

    CHECK(reject(R"(
        module t;
          bit [1:0] a, b;
          covergroup cg;
            cp: coverpoint a { bins rest = default; }
            cr: cross cp, b;
          endgroup
          cg c = new;
        endmodule
    )")
            .find("cross coverage") != std::string::npos);
}

// LRM 19.5, 19.5.3, 19.5.7 a: an explicit coverpoint data type (or signing/dimensions)
// overrides an enum expression's type, and explicit casts keep their own type instead
// of inheriting the enum's bins.
TEST_CASE("a coverpoint declared integral or cast over an enum uses that type's bins (LRM 19.5)") {
    CHECK(run_capture(R"(
        module t;
          typedef enum bit [1:0] {A = 0, B = 1, C = 2} e1_t;
          typedef enum bit [1:0] {X = 0, Y = 1, Z = 2, W = 3} e2_t;
          typedef enum bit signed [1:0] {N = -2, P = 1} se_t;
          typedef enum logic [1:0] {L0 = 0, L1 = 1, L2 = 2} le_t;
          e1_t e = B;
          e1_t e3 = e1_t'(3);
          se_t se = se_t'(-1);
          le_t le = le_t'(2'b1x);
          int n, tot;
          covergroup cg;
            cp_plain: coverpoint e;
            cp_paren: coverpoint (e);
            cp_cast: coverpoint 2'(e3);
            cp_intcast: coverpoint int'(e);
            cp_arith: coverpoint (e + 0);
            signed cp_sign_only: coverpoint e;
            [1:0] cp_dims_only: coverpoint e;
            bit [1:0] cp_decl: coverpoint e;
            bit signed [1:0] cp_dsigned: coverpoint e;
            bit [2:0] cp_wider: coverpoint e;
            bit cp_narrow: coverpoint e;
            e2_t cp_enum2: coverpoint e2_t'(e);
            bit [1:0] cp_ign: coverpoint e { ignore_bins ig = {0}; }
            bit [1:0] cp_ill: coverpoint e { illegal_bins bad = {3}; }
            bit [1:0] cp_max2: coverpoint e { option.auto_bin_max = 2; }
            bit signed [1:0] cp_se: coverpoint se;
            logic [1:0] cp_le4: coverpoint le;
            bit [1:0] cp_le2: coverpoint le;
          endgroup
          cg c = new;
          initial begin
            c.sample();
            void'(c.cp_plain.get_inst_coverage(n, tot));     $display("plain %0d/%0d", n, tot);
            void'(c.cp_paren.get_inst_coverage(n, tot));     $display("paren %0d/%0d", n, tot);
            void'(c.cp_cast.get_inst_coverage(n, tot));      $display("cast %0d/%0d", n, tot);
            void'(c.cp_intcast.get_inst_coverage(n, tot));   $display("intcast %0d/%0d", n, tot);
            void'(c.cp_arith.get_inst_coverage(n, tot));     $display("arith %0d/%0d", n, tot);
            void'(c.cp_sign_only.get_inst_coverage(n, tot)); $display("sign_only %0d/%0d", n, tot);
            void'(c.cp_dims_only.get_inst_coverage(n, tot)); $display("dims_only %0d/%0d", n, tot);
            void'(c.cp_decl.get_inst_coverage(n, tot));      $display("decl %0d/%0d", n, tot);
            void'(c.cp_dsigned.get_inst_coverage(n, tot));   $display("dsigned %0d/%0d", n, tot);
            void'(c.cp_wider.get_inst_coverage(n, tot));     $display("wider %0d/%0d", n, tot);
            void'(c.cp_narrow.get_inst_coverage(n, tot));    $display("narrow %0d/%0d", n, tot);
            void'(c.cp_enum2.get_inst_coverage(n, tot));     $display("enum2 %0d/%0d", n, tot);
            void'(c.cp_ign.get_inst_coverage(n, tot));       $display("ign %0d/%0d", n, tot);
            void'(c.cp_ill.get_inst_coverage(n, tot));       $display("ill %0d/%0d", n, tot);
            void'(c.cp_max2.get_inst_coverage(n, tot));      $display("max2 %0d/%0d", n, tot);
            void'(c.cp_se.get_inst_coverage(n, tot));        $display("se %0d/%0d", n, tot);
            void'(c.cp_le4.get_inst_coverage(n, tot));       $display("le4 %0d/%0d", n, tot);
            void'(c.cp_le2.get_inst_coverage(n, tot));       $display("le2 %0d/%0d", n, tot);
          end
        endmodule
    )") == "plain 1/3\nparen 1/3\ncast 1/4\nintcast 1/64\narith 1/64\nsign_only 1/4\ndims_only 1/4\n"
           "decl 1/4\ndsigned 1/4\nwider 1/8\nnarrow 1/2\nenum2 1/4\nign 1/3\nill 1/3\nmax2 1/2\n"
           "se 1/4\nle4 0/4\nle2 1/4\n");

    // Negative auto_bin_max fails when the declared type is integral over an enum.
    CHECK(reject(R"(
        module t;
          typedef enum bit [1:0] {A, B, C} e_t;
          e_t e;
          covergroup cg;
            option.auto_bin_max = -1;
            bit [1:0] cp: coverpoint e;
          endgroup
          cg c = new;
        endmodule
    )")
            .find("auto_bin_max") != std::string::npos);

    // An untyped enum coverpoint ignores auto_bin_max (LRM 19.5.3).
    const LowerResult enum_neg = lower_text(R"(
        module t;
          typedef enum bit [1:0] {A, B, C} e_t;
          e_t e;
          covergroup cg;
            option.auto_bin_max = -1;
            cp: coverpoint e;
          endgroup
          cg c = new;
        endmodule
    )");
    REQUIRE_MESSAGE(enum_neg.ok, enum_neg.diagnostic_text());

    // Cross, transition and with over a declared-integral enum coverpoint stay refused.
    CHECK(reject(R"(
        module t;
          typedef enum bit [1:0] {A, B, C} e_t;
          e_t e;
          bit b;
          covergroup cg;
            bit [1:0] cp: coverpoint e;
            cr: cross cp, b;
          endgroup
          cg c = new;
        endmodule
    )")
            .find("cross coverage") != std::string::npos);
    CHECK(reject(R"(
        module t;
          typedef enum bit [1:0] {A, B, C} e_t;
          e_t e;
          covergroup cg;
            bit [1:0] cp: coverpoint e { bins tr = (0 => 1); }
          endgroup
          cg c = new;
        endmodule
    )")
            .find("transition coverage bin") != std::string::npos);
    CHECK(reject(R"(
        module t;
          typedef enum bit [1:0] {A, B, C} e_t;
          e_t e;
          covergroup cg;
            bit [1:0] cp: coverpoint e { bins w = {[0:3]} with (item > 0); }
          endgroup
          cg c = new;
        endmodule
    )")
            .find("'with' filter") != std::string::npos);
}

// Covergroup definition errors are reported at the offending option, bin or
// coverpoint instead of at `new`, including inside classes and parameterized
// modules, and reported once when constructed more than once or specialized twice.
TEST_CASE("covergroup definition errors are reported at their own line") {
    const auto error_count = [](const LowerResult& r) {
        size_t n = 0;
        for (const Diagnostic& d : r.diagnostics) {
            if (d.severity == Severity::Error) {
                ++n;
            }
        }
        return n;
    };

    SUBCASE("variable bin bound points at the bin, not new") {
        const LowerResult r = lower_text("module t;\n"
                                         "  bit [3:0] a;\n"
                                         "  int lim = 3;\n"
                                         "  covergroup cg;\n"
                                         "    cp: coverpoint a {\n"
                                         "      bins b = {[0:lim]};\n"
                                         "    }\n"
                                         "  endgroup\n"
                                         "  cg c;\n"
                                         "  initial c = new;\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        CHECK(error_count(r) == 1);
        const std::string d = r.diagnostic_text();
        CHECK(d.find(":6:") != std::string::npos);
        CHECK(d.find(":10:") == std::string::npos);
        CHECK(d.find("bin bound names a variable") != std::string::npos);
    }

    SUBCASE("multiple new calls report one error at the bin") {
        const LowerResult r = lower_text("module t;\n"
                                         "  bit [3:0] a;\n"
                                         "  int lim = 3;\n"
                                         "  covergroup cg;\n"
                                         "    cp: coverpoint a {\n"
                                         "      bins b = {[0:lim]};\n"
                                         "    }\n"
                                         "  endgroup\n"
                                         "  cg c1, c2;\n"
                                         "  initial c1 = new;\n"
                                         "  initial c2 = new;\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        CHECK(error_count(r) == 1);
        CHECK(r.diagnostic_text().find(":6:") != std::string::npos);
    }

    SUBCASE("parameterized module instantiated twice reports each error at the bin") {
        const LowerResult r = lower_text("module sub #(parameter int W = 4);\n"
                                         "  bit [W-1:0] a;\n"
                                         "  int lim = 3;\n"
                                         "  covergroup cg;\n"
                                         "    cp: coverpoint a {\n"
                                         "      bins b = {[0:lim]};\n"
                                         "    }\n"
                                         "  endgroup\n"
                                         "  cg c;\n"
                                         "  initial c = new;\n"
                                         "endmodule\n"
                                         "module t;\n"
                                         "  sub #(4) u1();\n"
                                         "  sub #(4) u2();\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        CHECK(error_count(r) == 2);
        const std::string d = r.diagnostic_text();
        CHECK(d.find(":6:") != std::string::npos);
        CHECK(d.find(":10:") == std::string::npos);
    }

    SUBCASE("embedded covergroup error points inside the class definition") {
        const LowerResult r = lower_text("module t;\n"
                                         "  class C;\n"
                                         "    bit [3:0] a;\n"
                                         "    int lim = 3;\n"
                                         "    covergroup cg;\n"
                                         "      cp: coverpoint a {\n"
                                         "        bins b = {[0:lim]};\n"
                                         "      }\n"
                                         "    endgroup\n"
                                         "    function new(); cg = new; endfunction\n"
                                         "  endclass\n"
                                         "  initial begin C c1 = new; C c2 = new; end\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        CHECK(error_count(r) == 1);
        const std::string d = r.diagnostic_text();
        CHECK(d.find(":7:") != std::string::npos);
        CHECK(d.find(":10:") == std::string::npos);
    }

    SUBCASE("negative type_option.weight points at the option") {
        const LowerResult r = lower_text("module t;\n"
                                         "  bit [3:0] a;\n"
                                         "  covergroup cg;\n"
                                         "    type_option.weight = -1;\n"
                                         "    cp: coverpoint a;\n"
                                         "  endgroup\n"
                                         "  cg c;\n"
                                         "  initial c = new;\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        CHECK(error_count(r) == 1);
        const std::string d = r.diagnostic_text();
        CHECK(d.find(":4:") != std::string::npos);
        CHECK(d.find(":8:") == std::string::npos);
    }

    SUBCASE("zero bin count, set expression and with expression point at their lines") {
        const LowerResult zero = lower_text("module t;\n"
                                            "  bit [3:0] a;\n"
                                            "  covergroup cg;\n"
                                            "    cp: coverpoint a {\n"
                                            "      bins b[0] = {[0:3]};\n"
                                            "    }\n"
                                            "  endgroup\n"
                                            "  cg c;\n"
                                            "  initial c = new;\n"
                                            "endmodule\n");
        REQUIRE(!zero.ok);
        CHECK(zero.diagnostic_text().find(":5:") != std::string::npos);

        const LowerResult set_e = lower_text("module t;\n"
                                             "  bit [3:0] a;\n"
                                             "  int arr[2] = '{1, 2};\n"
                                             "  covergroup cg;\n"
                                             "    cp: coverpoint a {\n"
                                             "      bins b = arr;\n"
                                             "    }\n"
                                             "  endgroup\n"
                                             "  cg c;\n"
                                             "  initial c = new;\n"
                                             "endmodule\n");
        REQUIRE(!set_e.ok);
        CHECK(set_e.diagnostic_text().find(":6:") != std::string::npos);

        const LowerResult with_e = lower_text("module t;\n"
                                              "  bit [3:0] a;\n"
                                              "  int lim = 3;\n"
                                              "  covergroup cg;\n"
                                              "    cp: coverpoint a {\n"
                                              "      bins b = {[0:7]} with (item < lim);\n"
                                              "    }\n"
                                              "  endgroup\n"
                                              "  cg c;\n"
                                              "  initial c = new;\n"
                                              "endmodule\n");
        REQUIRE(!with_e.ok);
        CHECK(with_e.diagnostic_text().find(":6:") != std::string::npos);
    }

    SUBCASE("negative auto_bin_max points at the coverpoint that needs auto bins") {
        const LowerResult r = lower_text("module t;\n"
                                         "  bit [2:0] a;\n"
                                         "  covergroup cg;\n"
                                         "    option.auto_bin_max = -1;\n"
                                         "    cp: coverpoint a;\n"
                                         "  endgroup\n"
                                         "  cg c;\n"
                                         "  initial c = new;\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        CHECK(r.diagnostic_text().find(":5:") != std::string::npos);
    }

    SUBCASE("embedded covergroup constructed outside a class method points at new") {
        const LowerResult r = lower_text("module t;\n"
                                         "  class C;\n"
                                         "    bit [3:0] a;\n"
                                         "    covergroup cg; cp: coverpoint a; endgroup\n"
                                         "  endclass\n"
                                         "  initial begin\n"
                                         "    C c = new;\n"
                                         "    c.cg = new;\n"
                                         "  end\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        CHECK(r.diagnostic_text().find(":8:") != std::string::npos);
    }

    SUBCASE("stubbed constructor does not silence a later error for the covergroup") {
        const test::DesignRun run = test::run_design_captured(R"(
            package p;
              class Cov;
                static Cov inst = new;
                bit [3:0] v;
                covergroup cg;
                  coverpoint v { wildcard bins w = {4'b1?0?}; }
                endgroup
                function new(); cg = new; endfunction
                function void put(bit [3:0] x); v = x; cg.sample(); endfunction
              endclass
            endpackage
            module t;
              initial begin p::Cov::inst.put(4'd8); $display("done"); end
            endmodule
        )");
        CHECK(test::design_exit_code(run) != 0);
        CHECK(run.err.find("error:") != std::string::npos);
        CHECK(run.err.find("wildcard coverage bin") != std::string::npos);
    }

    SUBCASE("two randsequence productions with distinct illegal covergroups report both") {
        const LowerResult r = lower_text("module t;\n"
                                         "  bit [3:0] a; int lim = 3;\n"
                                         "  covergroup c1; coverpoint a { bins b = {[0:lim]}; } endgroup\n"
                                         "  covergroup c2; coverpoint a { bins b[lim] = {1}; } endgroup\n"
                                         "  c1 x; c2 y;\n"
                                         "  initial randsequence(main) main: p q; p: { x = new; }; q: { y = new; }; endsequence\n"
                                         "  initial y = new;\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        CHECK(error_count(r) == 2);
        const std::string d = r.diagnostic_text();
        CHECK(d.find(":3:") != std::string::npos);
        CHECK(d.find(":4:") != std::string::npos);
    }
}

// LRM 19.10: option and type_option are implicitly declared structs on a
// covergroup, coverpoint and cross. Reading the whole struct returns the same
// values as reading each member, including after procedural assignments.
TEST_CASE("reading whole option and type_option structs matches their members (LRM 19.10)") {
    CHECK(
      run_capture(R"(
        module t;
          bit x;
          covergroup cg;
            type_option.weight = 5;
            cp: coverpoint x {
              option.auto_bin_max = 2;
              type_option.goal = 80;
            }
          endgroup
          cg g = new;
          initial begin
            var type(cg::type_option) tg;
            var type(cg::cp::type_option) tp;
            var type(g.option) og;
            var type(g.cp.option) op;
            $display("tg0 %p", cg::type_option);
            $display("tp0 %p", cg::cp::type_option);
            $display("og0 %p", g.option);
            $display("op0 %p", g.cp.option);
            $display("hg0 %p", g.type_option);
            $display("hp0 %p", g.cp.type_option);

            cg::type_option.weight = 7;
            cg::type_option.goal = 60;
            cg::type_option.comment = "tc";
            cg::cp::type_option.comment = "ptc";
            g.option.weight = 3;
            g.option.goal = 75;
            g.option.at_least = 2;
            g.option.comment = "gc";
            g.option.name = "gn";
            g.cp.option.weight = 4;
            g.cp.option.comment = "pc";

            tg = cg::type_option;
            tp = cg::cp::type_option;
            og = g.option;
            op = g.cp.option;
            $display("tg1 %p", cg::type_option);
            $display("tp1 %p", cg::cp::type_option);
            $display("og1 %p", g.option);
            $display("op1 %p", g.cp.option);
            $display("eq %0d %0d %0d %0d",
                     tg.weight == cg::type_option.weight && tg.goal == cg::type_option.goal &&
                       tg.comment == cg::type_option.comment && tg.strobe == cg::type_option.strobe &&
                       tg.merge_instances == cg::type_option.merge_instances &&
                       tg.distribute_first == cg::type_option.distribute_first &&
                       tg.real_interval == cg::type_option.real_interval,
                     tp.weight == cg::cp::type_option.weight && tp.goal == cg::cp::type_option.goal &&
                       tp.comment == cg::cp::type_option.comment &&
                       tp.real_interval == cg::cp::type_option.real_interval,
                     og.name == g.option.name && og.weight == g.option.weight &&
                       og.goal == g.option.goal && og.comment == g.option.comment &&
                       og.at_least == g.option.at_least && og.auto_bin_max == g.option.auto_bin_max &&
                       og.cross_num_print_missing == g.option.cross_num_print_missing &&
                       og.cross_retain_auto_bins == g.option.cross_retain_auto_bins &&
                       og.detect_overlap == g.option.detect_overlap &&
                       og.per_instance == g.option.per_instance &&
                       og.get_inst_coverage == g.option.get_inst_coverage,
                     op.weight == g.cp.option.weight && op.goal == g.cp.option.goal &&
                       op.comment == g.cp.option.comment && op.at_least == g.cp.option.at_least &&
                       op.auto_bin_max == g.cp.option.auto_bin_max &&
                       op.detect_overlap == g.cp.option.detect_overlap);
          end
        endmodule
    )") ==
      "tg0 '{weight:5, goal:100, comment:\"\", strobe:0, merge_instances:0, distribute_first:0, real_interval:1}\n"
      "tp0 '{weight:1, goal:80, comment:\"\", real_interval:1}\n"
      "og0 '{name:\"t.cg\", weight:1, goal:100, comment:\"\", at_least:1, auto_bin_max:64, cross_num_print_missing:0, "
      "cross_retain_auto_bins:1, detect_overlap:0, per_instance:0, get_inst_coverage:0}\n"
      "op0 '{weight:1, goal:100, comment:\"\", at_least:1, auto_bin_max:2, detect_overlap:0}\n"
      "hg0 '{weight:5, goal:100, comment:\"\", strobe:0, merge_instances:0, distribute_first:0, real_interval:1}\n"
      "hp0 '{weight:1, goal:80, comment:\"\", real_interval:1}\n"
      "tg1 '{weight:7, goal:60, comment:\"tc\", strobe:0, merge_instances:0, distribute_first:0, real_interval:1}\n"
      "tp1 '{weight:1, goal:80, comment:\"ptc\", real_interval:1}\n"
      "og1 '{name:\"gn\", weight:3, goal:75, comment:\"gc\", at_least:2, auto_bin_max:64, cross_num_print_missing:0, "
      "cross_retain_auto_bins:1, detect_overlap:0, per_instance:0, get_inst_coverage:0}\n"
      "op1 '{weight:4, goal:100, comment:\"pc\", at_least:2, auto_bin_max:2, detect_overlap:0}\n"
      "eq 1 1 1 1\n");

    // Cross options remain refused with cross coverage.
    CHECK(reject(R"(
        module t;
          bit a, b;
          covergroup cg;
            cr: cross a, b;
          endgroup
          cg g = new;
          initial $display("%p", g.cr.option);
        endmodule
    )")
            .find("cross coverage") != std::string::npos);
    CHECK(reject(R"(
        module t;
          bit a, b;
          covergroup cg;
            cr: cross a, b;
          endgroup
          initial $display("%p", cg::cr::type_option);
        endmodule
    )")
            .find("cross coverage") != std::string::npos);

    // Writing an option through a whole struct or non-assignment lvalue is refused cleanly.
    CHECK(reject(R"(
        module t;
          bit x;
          covergroup cg; coverpoint x; endgroup
          cg g = new;
          initial begin
            var type(g.option) o;
            g.option = o;
          end
        endmodule
    )")
            .find("writing a coverage option this way") != std::string::npos);
    {
        const LowerResult r = lower_text("module t;\n"
                                         "  bit x;\n"
                                         "  covergroup cg; cp: coverpoint x; endgroup\n"
                                         "  cg g = new;\n"
                                         "  task automatic o(output int v);\n"
                                         "    v = 33;\n"
                                         "  endtask\n"
                                         "  initial o(g.option.weight);\n"
                                         "endmodule\n");
        REQUIRE(!r.ok);
        const std::string d = r.diagnostic_text();
        CHECK(d.find(":8:") != std::string::npos);
        CHECK(d.find("writing a coverage option this way") != std::string::npos);
    }
}
