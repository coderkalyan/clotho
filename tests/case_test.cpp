#include <doctest/doctest.h>

#include <cstdio>
#include <format>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module's initial blocks and return everything it wrote to stdout.
// The case statements under test sit in an `initial` block and report the chosen
// branch with $display, so the captured text is the observable behavior.
std::string run_capture(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(*r.module);

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::rewind(tmp);
    std::string out;
    char        buf[256];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);

    return out;
}

} // namespace

namespace {

// JIT-run a module and return everything it wrote to stderr. Priority-case
// violation reports (LRM 12.5.3) go to stderr (a simulator diagnostic, not
// design output), so the captured text is the observable violation behavior.
std::string run_capture_stderr(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stderr);
    const int saved = dup(fileno(stderr));
    dup2(fileno(tmp), fileno(stderr));

    ir::run_jit(*r.module);

    std::fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);

    std::rewind(tmp);
    std::string out;
    char        buf[256];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);

    return out;
}

// Count non-overlapping occurrences of `needle` in `hay`.
size_t count_occ(std::string_view hay, std::string_view needle) {
    size_t n = 0;
    for (size_t p = hay.find(needle); p != std::string_view::npos; p = hay.find(needle, p + needle.size())) {
        n++;
    }
    return n;
}

} // namespace

// LRM 12.4.2 / 12.5.3 defer the violation report to the Observed region
// (LRM 4.4.2.4), not the Active region where the case executes. A clocked
// design exercises the drain-loop Observed flush (emit_active_run) rather than
// the time-0 initial-block path: two posedge instants each hit a no-match
// priority case, so each settled instant emits one report stamped with that
// instant's time (t=5, t=15), before the design finishes at t=25.
TEST_CASE("priority case: Observed-region report is stamped with the settled instant") {
    constexpr std::string_view src = R"(
        module m;
            logic       clk = 0;
            logic [1:0] sel = 2'b11;
            int         cnt = 0;
            always #5 clk = ~clk;
            always @(posedge clk) begin
                priority case (sel)
                    2'b00: ;
                    2'b01: ;
                endcase
                sel <= sel - 1;      // 11 (viol), 10 (viol), 01 (match)
                cnt <= cnt + 1;
                if (cnt == 2) $finish;
            end
        endmodule
    )";
    const std::string          err = run_capture_stderr(src);
    // One report per violating activation, each in its own time step (docs/LRM_NOTES.md, note 18).
    CHECK(count_occ(err, "no condition is true") == 2);
    // Each report carries the time of its own instant, proving the deferral
    // fires at the settled instant (drain-loop Observed flush), not at t=0.
    CHECK(err.find("time 5 ") != std::string::npos);
    CHECK(err.find("time 15 ") != std::string::npos);
}

// The report fires once per dynamic execution that finds no match.
TEST_CASE("priority case: reports once per no-match execution") {
    constexpr std::string_view src = R"(
        module m;
            int i;
            logic [1:0] sel;
            initial begin
                for (i = 0; i < 3; i++) begin
                    sel = 2'd3;
                    priority case (sel)
                        2'd0: $display("zero");
                    endcase
                end
            end
        endmodule
    )";
    CHECK(count_occ(run_capture_stderr(src), "no condition is true") == 3);
}

// A wildcard `priority casez` keeps the if-else chain (no switch/one-hot path)
// and still reports when no item's pattern matches.
TEST_CASE("priority casez: no matching pattern reports a violation") {
    constexpr std::string_view src = R"(
        module m;
            logic [1:0] sel;
            initial begin
                sel = 2'd3;
                priority casez (sel)
                    2'b0?: $display("lo");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("no condition is true") != std::string::npos);
}

// -- unique / unique0 (LRM 12.5.3) --

// unique reports a no-match like priority (default-less, no item matched).
TEST_CASE("unique case: no match, no default reports a no-match violation") {
    constexpr std::string_view src = R"(
        module m;
            logic [1:0] sel;
            initial begin
                sel = 2'd3;
                unique case (sel) 2'd0: $display("z"); 2'd1: $display("o"); endcase
            end
        endmodule
    )";
    const std::string          err = run_capture_stderr(src);
    CHECK(err.find("no condition is true") != std::string::npos);
    CHECK(err.find("not unique") == std::string::npos);
}

// unique reports an overlap when >1 item matches (wildcard patterns), and still
// executes the first match.
TEST_CASE("unique casez: overlapping items report and run the first match") {
    constexpr std::string_view src = R"(
        module m;
            logic [1:0] sel;
            initial begin
                sel = 2'b11;
                unique casez (sel)
                    2'b1?: $display("hi");
                    2'b?1: $display("lo");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("not unique") != std::string::npos);
    CHECK(run_capture(src) == "hi\n"); // first match wins despite the violation
}

// A duplicate constant label IS an overlap: when the selector hits the shared
// value both items match. Dispatch runs through the deduped switch (first
// occurrence wins, "x"); the separately-computed overlap-predicate sum still
// sees both labels and reports the violation regardless.
TEST_CASE("unique case: duplicate constant label reports an overlap") {
    constexpr std::string_view src = R"(
        module m;
            logic [1:0] sel;
            initial begin
                sel = 2'd1;
                unique case (sel) 2'd1: $display("x"); 2'd1: $display("y"); endcase
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("not unique") != std::string::npos);
    CHECK(run_capture(src) == "x\n"); // first match still runs
}

// -- priority if (LRM 12.4.2) --
// Execution is ordered first-match (identical to a plain if); only the no-match
// report is added.

// A default-less priority-if chain with no true condition reports a no-match.
TEST_CASE("priority if: no true condition, no else reports a violation") {
    constexpr std::string_view src = R"(
        module m;
            logic [2:0] a;
            initial begin
                a = 3'd5;
                priority if (a==0) $display("z");
                else if (a==1) $display("o");
                else if (a==2) $display("t");
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("no condition is true") != std::string::npos);
    CHECK(run_capture(src).empty()); // nothing matched, so no branch ran
}

// A single-arm priority if (no else-if, no else) reports when its condition is
// false.
TEST_CASE("priority if: single arm, condition false, reports") {
    constexpr std::string_view src = R"(
        module m;
            logic [2:0] a;
            initial begin
                a = 3'd3;
                priority if (a==7) $display("hit");
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("no condition is true") != std::string::npos);
    CHECK(run_capture(src).empty());
}

// -- unique / unique0 if (LRM 12.4.2) --
// Overlap detection is eager (all conditions evaluated); execution runs the
// first true arm.

// unique reports a no-match (no condition true, no final else) like priority.
TEST_CASE("unique if: no true condition, no else reports a no-match") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] a;
            initial begin
                a = 4'b0100;
                unique if (a[0]) $display("lo"); else if (a[3]) $display("hi");
            end
        endmodule
    )";
    const std::string          err = run_capture_stderr(src);
    CHECK(err.find("no condition is true") != std::string::npos);
    CHECK(err.find("not unique") == std::string::npos);
}

// -- case ... inside (LRM 12.5.4 / 11.4.13) --

// unique case inside: two items overlapping on the same value is a reportable
// violation, but first-match execution still runs the earlier item.
TEST_CASE("unique case inside: overlapping range and label report and run the first") {
    constexpr std::string_view src = R"(
        module m;
            logic [2:0] status;
            initial begin
                status = 3'd5;
                unique case (status) inside
                    [0:5]: $display("A");
                    5, 7:  $display("B");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("not unique") != std::string::npos);
    CHECK(run_capture(src) == "A\n");
}

// `$` range bounds and string ranges of `case ... inside` (LRM 12.5.4 over
// 11.4.13): `[$:hi]` is "at most hi", `[lo:$]` "at least lo", a string range is
// lexicographic (6.16.9). iverilog 13 cannot parse these; expectations are the LRM's.
TEST_CASE("case inside: unbounded and string range bounds") {
    constexpr std::string_view src = R"(
        module m;
            int x;
            string s;
            initial begin
                for (x = 0; x < 20; x += 3)
                    case (x) inside
                        [$:3]:   $write("L");
                        [15:$]:  $write("H");
                        default: $write(".");
                    endcase
                $display("");
                s = "dog";
                case (s) inside
                    ["a":"c"]: $display("a-c");
                    ["d":"f"]: $display("d-f");
                    default:   $display("none");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture(src) == "LL...HH\nd-f\n");
}

// type() (LRM 6.23): a type reference is a compile-time-only marker, legal
// only in an equality comparison with another type reference or as a case
// selector/item. Resolved entirely at lowering time (Type::isMatching), not
// through the runtime packed-comparison path.
TEST_CASE("type() equality and inequality comparisons") {
    constexpr std::string_view src = R"(
        module m;
            bit [12:0] a;
            real r;
            initial begin
                if (type(a) == type(bit[12:0])) $display("eq-same"); else $display("eq-diff");
                if (type(a) == type(r)) $display("eq-same"); else $display("eq-diff");
                if (type(a) != type(r)) $display("ne-diff"); else $display("ne-same");
                // byte is `bit signed [7:0]` (LRM 6.11.1) -- matches only the
                // signed form, not plain (unsigned) bit[7:0].
                if (type(bit[7:0]) == type(byte)) $display("eq-same"); else $display("eq-diff");
                if (type(bit signed [7:0]) == type(byte)) $display("eq-same"); else $display("eq-diff");
            end
        endmodule
    )";
    CHECK(run_capture(src) == "eq-same\neq-diff\nne-diff\neq-diff\neq-same\n");
}

// LRM 6.23's own example shape: a parameter type resolved via type(), dispatched
// through a `case (type(...))` selector.
TEST_CASE("case statement over type() selects the matching type item") {
    constexpr std::string_view src = R"(
        module m #(parameter type T = int) ();
            initial begin
                case (type(T))
                    type(bit[12:0]): $display("bit12");
                    type(real):      $display("real");
                    default:         $display("other");
                endcase
            end
        endmodule
        module top;
            m #(.T(bit[12:0])) u1();
            m #(.T(real)) u2();
            m #(.T(int)) u3();
        endmodule
    )";
    CHECK(run_capture(src) == "bit12\nreal\nother\n");
}

// No matching item and no default: the case statement is a no-op (mirrors
// plain-value case semantics), not a loud failure.
TEST_CASE("case statement over type() with no match and no default is a no-op") {
    constexpr std::string_view src = R"(
        module m;
            initial begin
                case (type(int))
                    type(real): $display("real");
                endcase
                $display("done");
            end
        endmodule
    )";
    CHECK(run_capture(src) == "done\n");
}

// LRM 12.6.1: a pattern-matching case can carry unique/priority qualifiers,
// which report the same violations as a plain case (LRM 12.5.3).
TEST_CASE("priority pattern case: no match, no default reports a violation") {
    constexpr std::string_view src = R"(
        module m;
            typedef union tagged packed { void Invalid; int Valid; } opt_t;
            initial begin
                opt_t u;
                u = tagged Invalid;
                priority case (u) matches
                    tagged Valid .n : $display("valid %0d", n);
                endcase
                $display("done");
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("no condition is true") != std::string::npos);
    // Nothing matched (Invalid), no default: only the trailing $display fires.
    CHECK(run_capture(src) == "done\n");
}

TEST_CASE("unique pattern case: two matching items report an overlap") {
    constexpr std::string_view src = R"(
        module m;
            typedef union tagged packed { void Invalid; int Valid; } opt_t;
            initial begin
                opt_t u;
                u = tagged Valid (5);
                unique case (u) matches
                    tagged Valid .a : $display("a %0d", a);
                    tagged Valid .b : $display("b %0d", b);
                endcase
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("not unique") != std::string::npos);
    // First-match execution is unchanged: only the first Valid item runs.
    CHECK(run_capture(src) == "a 5\n");
}

// -- A violation report is flushed when its thread reaches a flush point (LRM 12.4.2.1,
// 12.5.3.1, 16.4.2) --
//
// The reports are deferred to the Observed region like a deferred assertion's, and are discarded
// the same way when the process that made them executes again in the time step (an activation
// start, or a resume from an event control or wait) before the region is reached: a zero-delay
// glitch reports nothing. Expected output is derived from those clauses; no oracle is available
// (iverilog ignores `unique` and cannot parse `unique if`).

namespace {

// `STMT` is replaced in `design`. The statements read `a` and `b`.
std::string with_stmt(std::string design, std::string_view stmt) {
    design.replace(design.find("STMT"), 4, stmt);

    return design;
}

// A statement that violates when both `a` and `b` are true (an overlap).
constexpr std::string_view overlap_stmts[] = {
    "unique case (1'b1) a: ; b: ; endcase",
    "unique0 case (1'b1) a: ; b: ; endcase",
    "unique if (a) ; else if (b) ;",
    "unique0 if (a) ; else if (b) ;",
};

} // namespace

// A design that has both kinds of report flushes both: a violation report and, in the process
// beside it, a deferred assertion's.
TEST_CASE("unique case report: the glitch of the reported design, beside a deferred assertion") {
    const std::string err = run_capture_stderr(R"(
        module t; logic a = 0, b = 0;
          always @* begin unique case (1'b1) a: ; b: ; endcase end
          always @* assert #0 (a ^ b) else $error("deferred viol");
          initial begin #1 a = 1; #1 b = 1; #0 a = 0; #1 b = 0; #0 a = 1; end
        endmodule
    )");
    CHECK_EQ(count_occ(err, "not unique"), 0u);
    CHECK_EQ(count_occ(err, "no condition"), 0u);
    CHECK_EQ(count_occ(err, "deferred viol"), 0u);
}

// A violation that stands at the end of the time step still reports, once.
TEST_CASE("unique / priority report: a violation that persists is still reported once") {
    for (const std::string_view stmt : overlap_stmts) {
        CAPTURE(stmt);
        const std::string err = run_capture_stderr(with_stmt(R"(
            module t;
              logic a = 0, b = 0;
              always @(a or b) begin STMT end
              initial begin #1 a = 1; #1 b = 1; #0 b = 1; end
            endmodule
        )",
                                                             stmt));
        CHECK_EQ(count_occ(err, "not unique"), 1u);
        CHECK(err.find("at time 2 ") != std::string::npos);
    }
}

// The check sits in a task or a function the process calls: it is tagged with the generation of
// the process that called it, however deep.
TEST_CASE("unique / priority report: a check in a called task or function is flushed with its caller") {
    const auto glitch = [](std::string_view decls, std::string_view call) {
        std::string design = R"(
            module t;
              logic a = 0, b = 0;
              DECLS
              always @(a or b) begin CALL end
              initial begin #1 a = 1; #1 b = 1; #0 a = 0; #1 b = 0; end
            endmodule
        )";
        design.replace(design.find("DECLS"), 5, decls);
        design.replace(design.find("CALL"), 4, call);

        return run_capture_stderr(design);
    };
    const auto none = [&](std::string_view decls, std::string_view call) {
        const std::string err = glitch(decls, call);
        CHECK_EQ(count_occ(err, "not unique"), 0u);
    };
    SUBCASE("a virtual method") {
        none("class C; virtual function void chk(); unique case (1'b1) a: ; b: ; endcase endfunction endclass\n"
             "C h = new;",
             "h.chk();");
    }
    SUBCASE("a function whose violation stands is still reported") {
        const std::string err = run_capture_stderr(R"(
            module t;
              logic a = 0, b = 0;
              function automatic void chk(); unique case (1'b1) a: ; b: ; endcase endfunction
              always @(a or b) chk();
              initial begin #1 a = 1; #1 b = 1; end
            endmodule
        )");
        CHECK_EQ(count_occ(err, "not unique"), 1u);
    }
}

// Only a resume from an event control or a wait statement is a flush point (LRM 12.4.2.1).
TEST_CASE("unique / priority report: a delay inside a called task does not flush the calling process's report") {
    const std::string err = run_capture_stderr(R"(
        module t;
          logic a = 1, b = 1;
          task automatic w; #1; endtask
          initial begin
            unique case (1'b1) a: ; b: ; endcase
            w();
          end
        endmodule
    )");
    CHECK_EQ(count_occ(err, "not unique"), 1u);
}

// A fork child is a thread of its own: its resumes flush its own reports, and the reports of the
// thread that forked it are not its to flush.
TEST_CASE("unique / priority report: a fork child flushes its own reports at its own resumes") {
    SUBCASE("the child resumed twice in one time step reports once") {
        const std::string err = run_capture_stderr(R"(
            module t;
              logic a = 1, b = 1; event e;
              initial fork
                forever begin @(e); unique case (1'b1) a: ; b: ; endcase end
              join_none
              initial begin #1 -> e; #0 -> e; end
            endmodule
        )");
        CHECK_EQ(count_occ(err, "not unique"), 1u);
    }
    SUBCASE("a child that has ended still has its report issued") {
        const std::string err = run_capture_stderr(R"(
            module t;
              logic a = 1, b = 1;
              initial begin
                fork unique case (1'b1) a: ; b: ; endcase join_none
                #1;
              end
            endmodule
        )");
        CHECK_EQ(count_occ(err, "not unique"), 1u);
    }
    SUBCASE("the parent's resume does not flush the child's report") {
        const std::string err = run_capture_stderr(R"(
            module t;
              logic a = 1, b = 1; event e;
              initial begin
                fork unique case (1'b1) a: ; b: ; endcase join_none
                @(e);
              end
              initial #0 -> e;
            endmodule
        )");
        CHECK_EQ(count_occ(err, "not unique"), 1u);
    }
}

// -- `disable` is a flush point of a deferred assertion's report (LRM 16.4.4), not of a violation report --
//
// 12.4.2.1 lists two flush points for a unique/priority report and a disable of the outermost scope is
// neither, so the report matures in the Observed region, also in a process that holds an `assert #0`
// whose report the same disable drops. A disable of a non-outermost block flushes neither (16.4.4).
// Expected output is derived from those clauses; no oracle is available (iverilog ignores `unique`).
TEST_CASE("unique / priority report: a disable of the outermost scope does not flush it") {
    constexpr std::string_view self = R"(
        module t;
          logic a = 1, b = 1;
          initial begin : blk
            ASSERT
            unique if (a) ; else if (b) ;
            disable blk;
          end
        endmodule
    )";
    constexpr std::string_view remote = R"(
        module t;
          logic a = 1, b = 1;
          initial begin : blk
            ASSERT
            unique if (a) ; else if (b) ;
            @(posedge a);
          end
          initial begin #0; disable blk; end
        endmodule
    )";
    constexpr std::string_view assert_stmt = "assert #0 (a == 0) else $error(\"deferred fail\");";
    for (const std::string_view design : { self, remote }) {
        const auto with = [&](std::string_view assertion) {
            std::string d(design);
            d.replace(d.find("ASSERT"), 6, assertion);

            return run_capture_stderr(d);
        };
        SUBCASE("without a deferred assertion") {
            CHECK_EQ(count_occ(with(""), "not unique"), 1u);
        }
        SUBCASE("with a deferred assertion, whose report the disable drops") {
            const std::string err = with(assert_stmt);
            CHECK_EQ(count_occ(err, "not unique"), 1u);
            CHECK_EQ(count_occ(err, "deferred fail"), 0u);
        }
    }
}

TEST_CASE("unique / priority report: a disable of a non-outermost block flushes no report") {
    const std::string err = run_capture_stderr(R"(
        module t;
          logic a = 1, b = 1;
          initial begin : outer
            begin : inner
              assert #0 (a == 0) else $error("deferred fail");
              unique if (a) ; else if (b) ;
              disable inner;
            end
          end
        endmodule
    )");
    CHECK_EQ(count_occ(err, "not unique"), 1u);
    CHECK_EQ(count_occ(err, "deferred fail"), 1u);
}

// -- Forms of `case` that Clotho lowers in a way of their own --
//
// The rules are tested in tests/lrm/selection_statements. These designs reach the forms below,
// each of which can be wrong while the general one is right. Delete a group with its form.

// Labels that repeat an earlier constant are dropped (`Lowerer::lower_case_item`).

// casez: two identical wildcard labels -- the later is dead (identical label
// yields an identical match predicate).
TEST_CASE("duplicate casez wildcard label is dead") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] s;
            initial begin
                s = 4'b1010;
                casez (s)
                    4'b1?1?: $display("first");
                    4'b1?1?: $display("dup");
                    default: $display("def");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture(src) == "first\n");
}

// A run whose every item duplicates an EARLIER residual item's constant
// dedups to zero live arms; find_switch_run must skip switch emission and
// recurse straight through rather than emit an empty/invalid switch.
TEST_CASE("case: a run that dedups to zero arms falls through correctly") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] s;
            logic [3:0] k;
            initial begin
                k = 4'd15;
                for (int i = 0; i < 10; i++) begin
                    s = i[3:0];
                    case (s)
                        4'd9, k: $display("R");
                        4'd9:    $display("dup1");
                        4'd9:    $display("dup2");
                        default: $display("F");
                    endcase
                end
            end
        endmodule
    )";
    CHECK(run_capture(src) == "F\nF\nF\nF\nF\nF\nF\nF\nF\nR\n");
}

// `case (1'b1)` over single bits of one vector is a bit scan (`Lowerer::build_onehot_plan`).

TEST_CASE("one-hot ascending: lowest set bit wins") {
    // bits 1 and 3 set; LSB-first source order -> bit 1 (arm a1) wins.
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] s;
            initial begin
                s = 4'b1010;
                case (1'b1)
                    s[0]: $display("a0");
                    s[1]: $display("a1");
                    s[2]: $display("a2");
                    s[3]: $display("a3");
                    default: $display("def");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a1\n");
}

TEST_CASE("one-hot descending: highest set bit wins") {
    // bits 1 and 3 set; MSB-first source order -> bit 3 (arm m3) wins.
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] s;
            initial begin
                s = 4'b1010;
                case (1'b1)
                    s[3]: $display("m3");
                    s[2]: $display("m2");
                    s[1]: $display("m1");
                    s[0]: $display("m0");
                    default: $display("def");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture(src) == "m3\n");
}

TEST_CASE("one-hot: x/z bit is not a definite 1 (skipped)") {
    // bit 0 = x (no match), bit 2 = 1 -> arm a2.
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] s;
            initial begin
                s = 4'b010x;
                case (1'b1)
                    s[0]: $display("a0");
                    s[1]: $display("a1");
                    s[2]: $display("a2");
                    default: $display("def");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a2\n");
}

TEST_CASE("one-hot: no definite-1 bit hits default") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] s;
            initial begin
                s = 4'bxxxx;
                case (1'b1)
                    s[0]: $display("a0");
                    s[1]: $display("a1");
                    s[2]: $display("a2");
                    default: $display("def");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture(src) == "def\n");
}

TEST_CASE("one-hot with a gap in indices masks unselected bits") {
    // Only bits 0 and 3 are arms; bit 1 is set but has no arm -> must not
    // shadow. Here bit 3 set, bit 1 set -> arm for bit 3 (ascending: lowest
    // *selected* set bit is 3 since bit-0 arm's bit is 0).
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] s;
            initial begin
                s = 4'b1010;
                case (1'b1)
                    s[0]: $display("a0");
                    s[3]: $display("a3");
                    default: $display("def");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a3\n");
}

// Non-monotonic arm order can't use ctz/clz (source-order priority differs from
// bit order under multiple set bits); it falls back to the chain and still
// yields the source-order first match.
TEST_CASE("one-hot non-monotonic order falls back to chain (source priority)") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] s;
            initial begin
                s = 4'b0011;
                case (1'b1)
                    s[2]: $display("n2");
                    s[0]: $display("n0");
                    s[1]: $display("n1");
                    default: $display("nd");
                endcase
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n0\n");
}

// The one-hot reverse case, `case (1'b1)` over single-bit selects, is chosen at
// lowering time when its selector folds to 1. A selector that calls a function
// is evaluated at run time: 1'(1) is 1 and selects the set bit, 1'(2) is 0 and
// selects the first clear one.
TEST_CASE("a call in a case selector keeps the one-hot form from being chosen") {
    CHECK(run_capture(R"(
        module m;
            function int tick(); static int n = 0; n = n + 1; return n; endfunction
            logic [3:0] v = 4'b0100;
            initial begin
                repeat (2) begin
                    case (1'(tick()))
                        v[0]: $write("A ");
                        v[1]: $write("B ");
                        v[2]: $write("C ");
                        v[3]: $write("D ");
                    endcase
                end
                $display("");
            end
        endmodule
    )") == "C A \n");
}

// A real selector has a path of its own (`Lowerer::lower_case_real`). It matches by IEEE-754
// equality (docs/LRM_NOTES.md, note 19).

// An integral label against a real selector converts to real (11.8.1), so `2`
// matches 2.0; -0.0 and 0.0 are the same IEEE-754 value; a multi-label item ORs
// its labels.
TEST_CASE("case with a real selector compares by value") {
    const std::string out = run_capture(R"(
        module m;
            real r;
            initial begin
                r = 2.0;
                case (r) 1.5: $display("a"); 2: $display("int-label"); default: $display("d"); endcase
                r = -0.0;
                case (r) 0.0: $display("negzero"); default: $display("nz-d"); endcase
                r = 2.5;
                case (r) 1.5, 2.5, 3.5: $display("multi"); default: $display("md"); endcase
                r = 9.0;
                case (r) 1.5: $display("x"); 2.5: $display("y"); default: $display("dflt"); endcase
            end
        endmodule
    )");
    CHECK(out == "int-label\nnegzero\nmulti\ndflt\n");
}

// 12.5's linear search stops at the first match, so a later label is never
// evaluated -- the real path chains lazily rather than computing every
// predicate up front. iverilog also reports zero calls to bump().
TEST_CASE("a real case stops the search at the first match") {
    const std::string out = run_capture(R"(
        module m;
            real r;
            int  hit;
            function automatic real bump();
                hit = hit + 1;
                return 9.0;
            endfunction
            initial begin
                hit = 0;
                r = 1.0;
                case (r) 1.0: $display("first"); bump(): $display("second"); default: $display("dd"); endcase
                $display("bump calls=%0d", hit);
            end
        endmodule
    )");
    CHECK(out == "first\nbump calls=0\n");
}

// `case ... inside` over reals: 11.4.13 membership is the pair of relational
// comparisons, and Table 11-1 DOES define those for reals, so this arm needs no
// interpretation. iverilog 13 does not parse a ranged `case ... inside` at all,
// so the expectations are the LRM's: closed bounds, and a singular member
// compares by value. (A case_inside_item is a bare range_list, A.6.7: no braces,
// unlike the `inside` operator's open_range_list.)
TEST_CASE("case inside with real ranges and members") {
    const std::string out = run_capture(R"(
        module m;
            real r;
            initial begin
                r = 1.25;
                case (r) inside [1.0:2.0]: $display("in-range"); default: $display("out"); endcase
                r = 5.5;
                case (r) inside [1.0:2.0], 5.5: $display("in-set"); default: $display("out2"); endcase
                r = 3.0;
                case (r) inside [1.0:2.0], 5.5: $display("in3"); default: $display("out3"); endcase
                r = 2.0;
                case (r) inside [1.0:2.0]: $display("closed-hi"); default: $display("open-hi"); endcase
            end
        endmodule
    )");
    CHECK(out == "in-range\nin-set\nout3\nclosed-hi\n");
}

// unique/unique0 keep their 12.5.3 checks on the real path: the per-item
// predicates that feed the overlap sum are the same ones dispatch uses.
TEST_CASE("unique case on a real reports an overlap and runs the first match") {
    constexpr std::string_view src = R"(
        module m;
            real r;
            initial begin
                r = 1.5;
                unique case (r) 1.5: $display("a"); 1.5: $display("b"); endcase
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("not unique") != std::string::npos);
    CHECK(run_capture(src) == "a\n");
}

// A default-less priority case over reals that matches nothing reports the
// no-match violation, exactly as the integral path does.
TEST_CASE("priority case on a real reports a no-match") {
    constexpr std::string_view src = R"(
        module m;
            real r;
            initial begin
                r = 7.25;
                priority case (r) 1.5: $display("a"); 2.5: $display("b"); endcase
            end
        endmodule
    )";
    CHECK(run_capture_stderr(src).find("no condition is true") != std::string::npos);
    CHECK(run_capture(src).empty());
}
