#include <vector>

#include <doctest/doctest.h>

#include <cstdint>
#include <set>
#include <string_view>

#include "Lower.h"
#include "ir/Ir.h"
#include "ir/Module.h"

using namespace clotho;

namespace {

struct Design {
    std::string_view name;
    std::string_view source;
};

// A spread of opcodes wide enough that the invariant sweep below is worth
// running. These are lowered, never executed, so $fscanf's file need not exist.
constexpr Design kDesigns[] = {
    // $monitor is the case that motivated this file: its extra record is a
    // StrobePendInfo, not an operand run.
    { "monitor",
      R"(
        module m;
          int x;
          initial begin
            x = 1;
            $monitor("x=%0d", x);
            $strobe("x=%0d", x);
            $display("x=%0d", x);
            $write("w");
            $monitoroff;
            $monitoron;
            #1 $finish;
          end
        endmodule
      )" },
    { "file_io",
      R"(
        module m;
          integer fd, n, a, b;
          string s;
          reg [63:0] v;
          initial begin
            fd = $fopen("clotho_operands_test_missing.txt", "r");
            n = $fscanf(fd, "%d %d", a, b);
            n = $sscanf("1 2", "%d %d", a, b);
            $fdisplay(fd, "a=%0d", a);
            $sformat(v, "a=%0d", a);
            s = $sformatf("b=%0d", b);
            $fclose(fd);
          end
        endmodule
      )" },
    { "control",
      R"(
        module m;
          int i, y;
          logic [7:0] sel;
          initial begin
            for (i = 0; i < 4; i = i + 1) y = y + i;
            while (i > 0) i = i - 1;
            repeat (3) y = y + 1;
            case (sel)
              8'd0: y = 1;
              8'd1, 8'd2: y = 2;
              default: y = 3;
            endcase
            if (y inside {1, 2, [5:9]}) y = 0;
          end
        endmodule
      )" },
    { "fork",
      R"(
        module m;
          int g;
          task automatic tk(input int d);
            int v;
            v = d;
            fork
              #1 g = v;
              #2 v = v + 1;
            join
          endtask
          initial fork
            #1 $display("a");
            #2 $display("b");
          join
          initial tk(3);
        endmodule
      )" },
    { "containers",
      R"(
        module m;
          int q[$];
          int d[];
          int aa[string];
          int v;
          initial begin
            q.push_back(1);
            q.push_front(2);
            v = q.pop_back();
            v = q.size();
            q.delete();
            d = new[4];
            v = d.size();
            d.delete();
            aa["k"] = 5;
            v = aa["k"];
            v = aa.num();
            if (aa.exists("k")) aa.delete("k");
          end
        endmodule
      )" },
    { "exprs",
      R"(
        module m;
          logic [7:0] a, b;
          logic [15:0] c;
          logic [31:0] r;
          initial begin
            a = 8'hA5;
            c = {a, b};
            r = {4{a}};
            b = a[3:0];
            b = c[a];
            b = a ? b : c[7:0];
            r = a + b * 2;
          end
        endmodule
      )" },
    { "strength",
      R"(
        module m;
          wire w;
          logic x, y;
          assign (strong0, strong1) w = x;
          assign (weak0,   weak1)   w = y;
        endmodule
      )" },
    { "subroutines",
      R"(
        module m;
          function automatic int dbl(input int v); return v * 2; endfunction
          task automatic show(input int v); $display("%0d", v); endtask
          int r;
          initial begin
            r = dbl(21);
            show(r);
            if (r != 42) $error("bad %0d", r);
            $info("info");
            $warning("warn");
          end
        endmodule
      )" },
};

// The invariant every operand must satisfy, for every tag, in every body: an
// operand is a real instruction of the same body that was created before its
// user. A record read as the wrong type breaks one or both, so this catches a
// wrong row of the opcode table without needing to know what that tag is.
void check_body(const ir::Ir& ir, std::string_view design, std::string_view body, std::set<ir::Inst::Tag>& seen) {
    const uint32_t n = ir.inst_count();

    for (uint32_t k = 0; k < n; ++k) {
        const auto i   = static_cast<ir::Index>(k);
        const auto tag = static_cast<uint32_t>(ir.tag(i));
        seen.insert(ir.tag(i));

        std::vector<ir::Index> all;
        ir.for_each_operand(i, [&](ir::Index op) { all.push_back(op); });

        for (const ir::Index op : all) {
            const auto raw = static_cast<uint32_t>(op);
            REQUIRE_MESSAGE(raw < n,
                            design,
                            "/",
                            body,
                            ": tag ",
                            tag,
                            " at %",
                            k,
                            " walked out-of-bounds operand %",
                            raw,
                            " (body has ",
                            n,
                            " instructions)");
            REQUIRE_MESSAGE(raw < k,
                            design,
                            "/",
                            body,
                            ": tag ",
                            tag,
                            " at %",
                            k,
                            " walked operand %",
                            raw,
                            " which does not precede it");
        }
    }
}

std::set<ir::Inst::Tag> sweep_all() {
    std::set<ir::Inst::Tag> seen;

    for (const Design& d : kDesigns) {
        // Every tag of the design as written.
        const LowerResult r = lower_text(d.source, nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
        REQUIRE_MESSAGE(r.ok, d.name, ": ", r.diagnostic_text());
        REQUIRE(r.module != nullptr);

        const ir::Module& m = *r.module;
        for (size_t k = 0; k < m.processes().size(); ++k) {
            check_body(m.processes()[k].ir, d.name, "process", seen);
        }
        for (size_t f = 0; f < m.function_count(); ++f) {
            check_body(m.function(static_cast<ir::FunctionId>(f)).ir, d.name, "function", seen);
        }
    }

    return seen;
}

} // namespace

// The generic sweep. Ir::for_each_operand is total: any consumer may call it on
// any tag.
//
// What this does and does not guarantee is worth being precise about. A run read
// from the wrong record is caught here whenever the bogus {start, end} escapes
// the body. It is NOT caught when the fabricated pair happens to land in bounds
// with backward-pointing values; the monitor_set case below pins one such
// record, and this sweep is the net for tags nobody thought to write a focused
// test for.
TEST_CASE("for_each_operand yields only real, dominating operands for every tag") {
    const std::set<ir::Inst::Tag> seen = sweep_all();
    // A lowering change that gutted the sweep would still pass the pinned-tag
    // check below if it kept those few; this guards the breadth around them.
    CHECK(seen.size() >= 50);
}

// The sweep is only worth as much as the opcodes it reaches, so pin the ones
// that motivated it. Without this a lowering change could quietly stop
// producing MonitorSet and the regression above would pass vacuously.
TEST_CASE("the operand sweep reaches the tags it is meant to cover") {
    const std::set<ir::Inst::Tag> seen = sweep_all();

    for (const ir::Inst::Tag t : { ir::Inst::Tag::MonitorSet,
                                   ir::Inst::Tag::StrobePend,
                                   ir::Inst::Tag::Display,
                                   ir::Inst::Tag::FDisplay,
                                   ir::Inst::Tag::Fscanf,
                                   ir::Inst::Tag::Sscanf,
                                   ir::Inst::Tag::Sformat,
                                   ir::Inst::Tag::InsideSet,
                                   ir::Inst::Tag::Fork,
                                   ir::Inst::Tag::Loop,
                                   ir::Inst::Tag::Concat,
                                   ir::Inst::Tag::Repl,
                                   ir::Inst::Tag::StrengthRes,
                                   ir::Inst::Tag::Finish,
                                   ir::Inst::Tag::Call,
                                   ir::Inst::Tag::TaskCall,
                                   ir::Inst::Tag::Severity,
                                   ir::Inst::Tag::QueuePushBack,
                                   ir::Inst::Tag::AssocSelect }) {
        CHECK_MESSAGE(seen.contains(t), "sweep never reached tag ", static_cast<uint32_t>(t));
    }
}

// The original crash, pinned directly: monitor_set carries a StrobePendInfo
// (one FunctionId word). Decoded as an ExtraSlice that word becomes `start` and
// an unrelated neighbouring word becomes `end`, so the deferred body's args
// masquerade as operands of the monitor_set itself.
TEST_CASE("monitor_set exposes no operands") {
    const LowerResult r = lower_text(kDesigns[0].source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    bool found = false;
    for (const ir::Process& p : r.module->processes()) {
        for (uint32_t k = 0; k < p.ir.inst_count(); ++k) {
            const auto i = static_cast<ir::Index>(k);
            if (p.ir.tag(i) != ir::Inst::Tag::MonitorSet) {
                continue;
            }
            found = true;
            p.ir.for_each_operand(i, [](ir::Index) { FAIL("monitor_set has no operand"); });
        }
    }
    CHECK(found);
}

// That a definite `inside` proves definite is tested in analysis_test.cpp, which
// owns the DesignFacts helpers.
TEST_CASE("inside walks its selector, members and range endpoints") {
    constexpr std::string_view src = R"(
        module m;
          logic [3:0] sel;
          logic       hit;
          initial begin
            sel = 4'd3;
            hit = sel inside {4'd1, 4'd3, [4'd8:4'd9]};
            $display("%b", hit);
          end
        endmodule
    )";

    const LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    bool found = false;
    for (const ir::Process& p : r.module->processes()) {
        const ir::Ir& ir = p.ir;
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto i = static_cast<ir::Index>(k);
            if (ir.tag(i) != ir::Inst::Tag::InsideSet) {
                continue;
            }
            found = true;

            // The selector, two members and a two-endpoint range.
            size_t walked = 0;
            ir.for_each_operand(i, [&](ir::Index) { ++walked; });
            CHECK(walked == 5);
        }
    }
    CHECK(found);
}
