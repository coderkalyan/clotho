#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallString.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Object/ObjectFile.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/TargetParser/Triple.h>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Builder.h"
#include "ir/Jit.h"
#include "ir/LlvmBackend.h"
#include "ir/Module.h"

using namespace clotho;

namespace {

// Parameter list of every `define` whose symbol contains `needle`, in emission
// order. Lets a case assert the ABI SHAPE of a set of functions without pinning
// LLVM's uniquing suffixes, which shift when unrelated functions are added.
std::vector<std::string> define_params(const std::string& ir, std::string_view needle) {
    std::vector<std::string> out;
    for (size_t p = ir.find("define "); p != std::string::npos; p = ir.find("define ", p + 1)) {
        const std::string line = ir.substr(p, ir.find('\n', p) - p);
        const size_t      open = line.find('(');
        const size_t      close = line.rfind(')');
        if (open == std::string::npos || close == std::string::npos || close < open) {
            continue;
        }
        if (line.substr(0, open).find(needle) != std::string::npos) {
            out.push_back(line.substr(open, close - open + 1));
        }
    }
    return out;
}

// Lower SystemVerilog text to a Module and emit LLVM IR as a string. The emit
// helpers lower the design as written: they inspect how a construct lowers.
std::string emit(std::string_view source) {
    const LowerResult result = lower_text(source, nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE(result.ok);
    REQUIRE(result.module != nullptr);

    std::string              text;
    llvm::raw_string_ostream os(text);
    REQUIRE(ir::emit_llvm(*result.module, os));
    return text;
}

// Emit with an explicit config (e.g. {.thunk = false} to force the coroutine
// form for structural assertions on both lowerings).
std::string emit(std::string_view source, ir::SimulationConfig config) {
    const LowerResult result = lower_text(source, nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE(result.ok);
    REQUIRE(result.module != nullptr);

    std::string              text;
    llvm::raw_string_ostream os(text);
    REQUIRE(ir::emit_llvm(*result.module, os, config));
    return text;
}

// Emit without the optimization pipeline: for assertions on the backend's own
// emission structure (block labels, typed GEPs), which the pipeline is free to
// rewrite.
std::string emit_raw(std::string_view source, ir::SimulationConfig config = { .lower_coro = false }) {
    const LowerResult result = lower_text(source, nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE(result.ok);
    REQUIRE(result.module != nullptr);

    std::string              text;
    llvm::raw_string_ostream os(text);
    config.lower_coro = false;
    // As the CLI does for a design lowered as written: every declared signal
    // keeps its storage.
    config.as_written = true;
    REQUIRE(ir::emit_llvm(*result.module, os, config));
    return text;
}

// JIT-run a module and return everything its initial blocks wrote to stdout.
// The config lets a test A/B the same design across lowerings (e.g. thunk vs
// --no-thunk) and assert byte-identical output.
std::string run_capture(std::string_view source, ir::SimulationConfig config = {}) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(*r.module, nullptr, config);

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

// Run a design and capture what it writes to stderr — used to observe the
// $finish / $stop exit banner (LRM Table 20-1), which is a simulator diagnostic
// routed to stderr, not the design's stdout.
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
size_t count_substr(const std::string& hay, std::string_view needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) {
        ++n;
    }
    return n;
}

// Count the definitions (lines starting with "define") whose line holds both `a`
// and `b`: what a function is named and how it is declared, without the calls and
// declarations of it other modules print.
size_t count_defs(const std::string& ir, std::string_view a, std::string_view b) {
    size_t n = 0;
    for (size_t start = 0; start < ir.size();) {
        size_t end = ir.find('\n', start);
        end        = end == std::string::npos ? ir.size() : end;
        const std::string_view line(ir.data() + start, end - start);
        n += line.starts_with("define ") && line.find(a) != std::string_view::npos &&
                 line.find(b) != std::string_view::npos
               ? 1
               : 0;
        start = end + 1;
    }
    return n;
}

// The text of the function whose definition line holds `header`, or empty when no
// definition does.
std::string function_text(const std::string& ir, std::string_view header) {
    const size_t at = ir.find(header);
    if (at == std::string::npos) {
        return {};
    }
    const size_t nl    = ir.rfind('\n', at);
    const size_t start = nl == std::string::npos ? 0 : nl + 1;
    if (!std::string_view(ir).substr(start).starts_with("define ")) {
        return {};
    }
    const size_t end = ir.find("\n}\n", at);
    return ir.substr(start, end == std::string::npos ? std::string::npos : end + 3 - start);
}

// The argument count of the one call `ir` makes to a function whose symbol ends
// with `callee` (e.g. ".fn.f"; a unit's symbols lead with its key), or ~0 when it
// makes none or several.
size_t call_arity(const std::string& ir, std::string_view callee) {
    const std::string head  = "call void @";
    size_t            found = std::string::npos;
    size_t            n     = 0;
    for (size_t at = ir.find(head); at != std::string::npos; at = ir.find(head, at + head.size())) {
        const size_t           open = ir.find('(', at);
        const std::string_view name(ir.data() + at + head.size() - 1, open - (at + head.size() - 1));
        if (name.ends_with(callee)) {
            found = open;
            ++n;
        }
    }
    if (n != 1) {
        return ~size_t{ 0 };
    }
    const size_t close = ir.find(')', found);
    return 1 + static_cast<size_t>(std::count(ir.begin() + static_cast<std::ptrdiff_t>(found),
                                              ir.begin() + static_cast<std::ptrdiff_t>(close),
                                              ','));
}

constexpr std::string_view kAlu = R"(
    module alu(
        input            clk,
        input            rst,
        input     [1:0]  op,
        input     [7:0]  a,
        input     [7:0]  b,
        output    [7:0]  result
    );
        reg  [7:0] acc;
        wire [7:0] next;

        assign next = (op == 2'd0) ? (a + b) :
                      (op == 2'd1) ? (a - b) :
                      (op == 2'd2) ? (a & b) :
                                     (a ^ b);

        always @(posedge clk)
            if (rst) acc <= 8'd0;
            else     acc <= next;

        assign result = acc;
    endmodule
)";

} // namespace

TEST_CASE("alu emits verifiable llvm ir") {
    const std::string ir  = emit(kAlu);
    const std::string raw = emit_raw(kAlu);

    // State is typed: the module definition gets a named state struct, the root
    // %clotho.state composes it, and it lives as one internal global whose
    // initializer is the whole power-on state (X = 0xFF00 for a 4-state byte),
    // so main emits no rt_alloc and no per-signal init stores.
    CHECK(raw.find("%alu.state = type") != std::string::npos);
    CHECK(raw.find("@clotho.state = ") != std::string::npos);
    CHECK(raw.find("i16 -256") != std::string::npos);

    // Two combinational assigns + one sequential always block. The assigns are the
    // instance's one comb group (`.f2`), so they emit as two units. All are
    // suspension-free, so by default they lower to plain per-activation thunks --
    // the entry of each schedule group, in the module of its unit: void, taking the
    // address of the group's wake slot, the instance record and the timing-wheel
    // ptr, no coroutine. Under --no-thunk each is instead a switched-resume
    // coroutine ramp returning the handle (CoroSplit then emits
    // .resume/.destroy/.cleanup parts, which don't match "define ptr @alu.p").
    // Definitions only: declarations print without argument names.
    CHECK(count_defs(ir, "@alu.p1.entry(", "(ptr %wake, ptr %ctx, ptr %wheel)") == 1);
    CHECK(count_defs(ir, ".f2.entry(", "(ptr %wake, ptr %ctx, ptr %wheel)") == 1);
    const std::string co = emit(kAlu, { .thunk = false });
    CHECK(count_substr(co, "define ptr @alu.") == 2);
    CHECK(co.find("(ptr %ctx, ptr %wheel)") != std::string::npos);

    // Datapath ops present.
    CHECK(ir.find(" add ") != std::string::npos);
    CHECK(ir.find(" sub ") != std::string::npos);

    // Signal access via constant typed GEPs off a base the instance's record
    // holds, def-relative (%alu.state): a unit's code names no instance's state
    // global (asserted on raw IR; instcombine canonicalizes GEP shapes). The root's trace
    // tables (extra asserts) name each instance's storage by its global on purpose, so the
    // search leaves out the `@clotho.trace.*` definitions.
    std::string unit_code;
    for (size_t at = 0; at < raw.size();) {
        const size_t end  = std::min(raw.find('\n', at), raw.size());
        const auto   line = std::string_view(raw).substr(at, end - at);
        if (!line.starts_with("@clotho.trace.")) {
            unit_code.append(line).push_back('\n');
        }
        at = end + 1;
    }
    CHECK(unit_code.find("%alu.state, ptr %") != std::string::npos);
    CHECK(unit_code.find("%alu.state, ptr @clotho.inst.alu.state") == std::string::npos);
    CHECK(ir.find("store i16") != std::string::npos);

    // The if/else lowers to branches.
    CHECK(ir.find("br i1") != std::string::npos);
}

TEST_CASE("2-state vs 4-state widths") {
    // Driven from an initial so the writes land in one initial process; an assign
    // would lower to its own scheduled process, which is fine but adds coroutine
    // noise this layout-focused case does not need.
    constexpr std::string_view src = R"(
        module m(input bit [3:0] x, output bit [3:0] y, output logic [7:0] z);
            initial begin
                y = x & x;
                z = 8'hAB;
            end
        endmodule
    )";
    const std::string          ir  = emit(src);
    const std::string          raw = emit_raw(src);

    // Every signal keeps its LLVM slot type, named per (domain, width) — and
    // the module's state struct lists them by alignment, widest first: z
    // (logic[7:0], an i16) then x, y (bit[3:0]). The 2-state signals are decoupled
    // from the packed-word paths (no ABI / NBA / array), so they get the genuine
    // single-iW slot `%bit.4 = { i4 }`; the 4-state z keeps the i(2W) must|may
    // word. Named-type layout survives only in the raw IR (the optimizer drops it).
    CHECK(raw.find("%m.state = type { %logic.nz.8, %bit.4, %bit.4 }") != std::string::npos);
    CHECK(raw.find("%bit.4 = type { i4 }") != std::string::npos);
    CHECK(raw.find("%logic.nz.8 = type { i16 }") != std::string::npos);
    CHECK(raw.find("@clotho.state = ") != std::string::npos);
    // z's must|may word is an i16 (2W = 16).
    CHECK(ir.find("store i16") != std::string::npos);
    CHECK(ir.find("define ptr @m.") != std::string::npos);
}

TEST_CASE("instance state structs replicate per instantiation as per-scope globals") {
    constexpr std::string_view src = R"(
        module leaf(input logic a, output logic [7:0] q);
            logic [7:0] cnt;
            always @(posedge a) cnt <= cnt + 8'd1;
            assign q = ~cnt;
        endmodule
        module top;
            logic clk;
            logic [7:0] q0, q1;
            leaf u0(.a(clk), .q(q0));
            leaf u1(.a(clk), .q(q1));
        endmodule
    )";
    const std::string          raw = emit_raw(src);

    // One state struct per module definition holding its OWN signals only;
    // each instance scope owns a separate state global of that type (two
    // %leaf.state globals for the two instances), and the standalone NBA
    // shadow global carries the staging fields. No z sources → every slot
    // elided. Named-type layout survives only in the raw IR (the optimizer
    // drops it).
    CHECK(raw.find("%leaf.state = type { %logic.nz.8, %logic.nz.8, %logic.nz.1 }") != std::string::npos);
    CHECK(raw.find("%top.state = type { %logic.nz.8, %logic.nz.8, %logic.nz.1 }") != std::string::npos);
    // Whether a global is internal or external depends on whether another module
    // names it, which is not what this test is about.
    const auto global_line = [&](std::string_view name) {
        const size_t at = raw.find(name);
        return at == std::string::npos ? std::string() : raw.substr(at, raw.find('\n', at) - at);
    };
    CHECK(global_line("@clotho.inst.top.u0.state = ").find(" global %leaf.state") != std::string::npos);
    CHECK(global_line("@clotho.inst.top.u1.state = ").find(" global %leaf.state") != std::string::npos);
    CHECK(raw.find("@clotho.inst.top.u0.shadow = internal global %leaf.state.shadow") != std::string::npos);
    CHECK(raw.find("@clotho.inst.top.u1.shadow = internal global %leaf.state.shadow") != std::string::npos);
    // Exactly one definition of the leaf struct type (deduplicated, no .0 clone).
    CHECK(raw.find("%leaf.state.0") == std::string::npos);
}

// Regression: two or more self-starting continuous assigns share the nproc-sized
// active queue. An initial block drains first (LIFO) and its input writes service
// the assigns' still-unrun static subscriptions; without marking them scheduled at
// seed time each is re-pushed, overflowing the queue and corrupting a handle.
TEST_CASE("multiple continuous assigns woken by a store do not overflow the queue") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b, c, d, y1, y2;
            assign y1 = a & b;
            assign y2 = c | d;
            initial begin
                a = 1; b = 1; c = 0; d = 0;
                #1 $display("%b %b", y1, y2);
                a = 0; d = 1;
                #1 $display("%b %b", y1, y2);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 0\n0 1\n");
}

TEST_CASE("single-bit xor uses the packed truth-table immediate") {
    constexpr std::string_view src = R"(
        module m(input logic a, input logic b, output logic y);
            assign y = a ^ b;
        endmodule
    )";
    const std::string          ir  = emit(src);

    // Width-1 XOR shifts the 16-entry packed LUT (0x23A200E0 = 597819616) by the
    // operand index instead of unpacking must/may planes.
    CHECK(ir.find("lshr i32 597819616") != std::string::npos);
}

TEST_CASE("guarded wide xor: known fast path and X slow path agree with LRM") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a, b, y;
            initial begin
                a = 8'hAA;        b = 8'hCC;        y = a ^ b; $display("%b", y);
                a = 8'b1010_101x; b = 8'b0000_0000; y = a ^ b; $display("%b", y);
                a = 8'b0000_00xx; b = 8'b0000_0011; y = a ^ b; $display("%b", y);
            end
        endmodule
    )";
    // Known^known takes the fast leg (AA^CC); any X bit takes the slow leg, where
    // X^anything = X and known bits xor normally.
    CHECK(run_capture(src) == "01100110\n1010101x\n000000xx\n");
}

TEST_CASE("wide xor keeps the generic unpack path") {
    constexpr std::string_view src = R"(
        module m(input logic [7:0] a, input logic [7:0] b, output logic [7:0] y);
            assign y = a ^ b;
        endmodule
    )";
    const std::string          ir  = emit(src);

    // The LUT immediate is single-bit only; an 8-bit XOR must not use it.
    CHECK(ir.find("597819616") == std::string::npos);
}

TEST_CASE("single-bit add reuses the xor truth-table immediate, no branch") {
    constexpr std::string_view src = R"(
        module m(input logic a, input logic b, output logic y);
            assign y = a + b;
        endmodule
    )";
    const std::string          ir  = emit(src);

    // 1-bit add truncates the carry to a^b, so it indexes the LUT (== XOR1_LUT)
    // instead of the branching arithmetic path.
    CHECK(ir.find("lshr i32 597819616") != std::string::npos);
    CHECK(ir.find("arith.x") == std::string::npos);
}

TEST_CASE("single-bit add agrees with LRM, including X") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b, y;
            initial begin
                a = 1'b1; b = 1'b1; y = a + b; $display("%b", y);
                a = 1'b1; b = 1'b0; y = a + b; $display("%b", y);
                a = 1'bx; b = 1'b1; y = a + b; $display("%b", y);
            end
        endmodule
    )";
    // 1+1 truncates to 0; 1+0 = 1; x + anything = x.
    CHECK(run_capture(src) == "0\n1\nx\n");
}

TEST_CASE("wide add keeps the branching arithmetic path") {
    constexpr std::string_view src = R"(
        module m(input logic [7:0] a, input logic [7:0] b, output logic [7:0] y);
            assign y = a + b;
        endmodule
    )";
    const std::string          ir  = emit_raw(src);

    // Not the single-bit LUT path; the branching arithmetic lowering is used.
    CHECK(ir.find("597819616") == std::string::npos);
    CHECK(ir.find("arith") != std::string::npos);
}

TEST_CASE("single-bit sub reuses the xor truth-table immediate, no branch") {
    const std::string ir = emit(R"(
        module m(input logic a, input logic b, output logic y);
            assign y = a - b;
        endmodule
    )");
    // 1-bit sub truncates the borrow to a^b, so it shares the XOR LUT.
    CHECK(ir.find("lshr i32 597819616") != std::string::npos);
    CHECK(ir.find("arith.x") == std::string::npos);
}

TEST_CASE("single-bit sub agrees with LRM, including X") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b, y;
            initial begin
                a = 1'b1; b = 1'b1; y = a - b; $display("%b", y);
                a = 1'b0; b = 1'b1; y = a - b; $display("%b", y);
                a = 1'bx; b = 1'b1; y = a - b; $display("%b", y);
            end
        endmodule
    )";
    // 1-1 = 0; 0-1 borrows, truncates to 1; x - anything = x.
    CHECK(run_capture(src) == "0\n1\nx\n");
}

TEST_CASE("single-bit mul uses its own truth-table immediate, no branch") {
    const std::string ir = emit(R"(
        module m(input logic a, input logic b, output logic y);
            assign y = a * b;
        endmodule
    )");
    // Mul's table differs from xor (0*x = x), so a distinct immediate.
    CHECK(ir.find("lshr i32 -526254048") != std::string::npos);
    CHECK(ir.find("597819616") == std::string::npos);
    CHECK(ir.find("arith.x") == std::string::npos);
}

TEST_CASE("single-bit mul agrees with LRM: value is and, but X propagates") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b, y;
            initial begin
                a = 1'b1; b = 1'b1; y = a * b; $display("%b", y);
                a = 1'b1; b = 1'b0; y = a * b; $display("%b", y);
                a = 1'b0; b = 1'bx; y = a * b; $display("%b", y);
                a = 1'bx; b = 1'b1; y = a * b; $display("%b", y);
            end
        endmodule
    )";
    // 1*1 = 1; 1*0 = 0; but 0*x = x (arithmetic X rule), unlike bitwise 0&x = 0.
    CHECK(run_capture(src) == "1\n0\nx\nx\n");
}

TEST_CASE("wide mul keeps the branching arithmetic path") {
    const std::string ir = emit_raw(R"(
        module m(input logic [7:0] a, input logic [7:0] b, output logic [7:0] y);
            assign y = a * b;
        endmodule
    )");
    CHECK(ir.find("-526254048") == std::string::npos);
    CHECK(ir.find("arith") != std::string::npos);
}

TEST_CASE("single-bit div/mod/pow use their own truth-table immediates, no branch") {
    const std::string div = emit(R"(
        module m(input logic a, input logic b, output logic y); assign y = a / b; endmodule
    )");
    CHECK(div.find("lshr i32 -492699614") != std::string::npos); // DIV1_LUT
    CHECK(div.find("divmod.x") == std::string::npos);

    const std::string mod = emit(R"(
        module m(input logic a, input logic b, output logic y); assign y = a % b; endmodule
    )");
    CHECK(mod.find("lshr i32 581042210") != std::string::npos);  // MOD1_LUT
    CHECK(mod.find("divmod.x") == std::string::npos);

    const std::string pow = emit(R"(
        module m(input logic a, input logic b, output logic y); assign y = a ** b; endmodule
    )");
    CHECK(pow.find("lshr i32 -475922397") != std::string::npos); // POW1_LUT
    CHECK(pow.find("pow.x") == std::string::npos);
    CHECK(pow.find("rt_pow") == std::string::npos);
}

TEST_CASE("single-bit div agrees with LRM, including divide-by-zero and X") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b, y;
            initial begin
                a = 1'b1; b = 1'b1; y = a / b; $display("%b", y);
                a = 1'b0; b = 1'b1; y = a / b; $display("%b", y);
                a = 1'b1; b = 1'b0; y = a / b; $display("%b", y);
                a = 1'bx; b = 1'b1; y = a / b; $display("%b", y);
            end
        endmodule
    )";
    // 1/1 = 1; 0/1 = 0; divide-by-zero = x; x / anything = x.
    CHECK(run_capture(src) == "1\n0\nx\nx\n");
}

TEST_CASE("single-bit mod agrees with LRM, including divide-by-zero and X") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b, y;
            initial begin
                a = 1'b1; b = 1'b1; y = a % b; $display("%b", y);
                a = 1'b0; b = 1'b1; y = a % b; $display("%b", y);
                a = 1'b1; b = 1'b0; y = a % b; $display("%b", y);
                a = 1'bx; b = 1'b1; y = a % b; $display("%b", y);
            end
        endmodule
    )";
    // a % 1 = 0; divide-by-zero = x; x % anything = x.
    CHECK(run_capture(src) == "0\n0\nx\nx\n");
}

TEST_CASE("single-bit pow agrees with LRM, including X") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b, y;
            initial begin
                a = 1'b0; b = 1'b0; y = a ** b; $display("%b", y);
                a = 1'b0; b = 1'b1; y = a ** b; $display("%b", y);
                a = 1'b1; b = 1'b0; y = a ** b; $display("%b", y);
                a = 1'bx; b = 1'b1; y = a ** b; $display("%b", y);
            end
        endmodule
    )";
    // 0**0 = 1; 0**1 = 0; 1**0 = 1; x ** anything = x.
    CHECK(run_capture(src) == "1\n0\n1\nx\n");
}

// `**` above one bit is one call to rt_pow, which works out Table 11-4 and the wrap at the
// result's width; what the generated code adds is the decision on x and z bits, which the
// routine never sees, and only when an operand can have them. One unsigned bit stays a
// truth table: a signed one is -1 and is the routine's.
TEST_CASE("pow calls rt_pow above one bit and stays a truth table at one unsigned bit") {
    // Variables rather than ports: a port is a net, which is 4-state whatever its type says.
    const auto raw = [](std::string_view declarations) {
        return emit_raw("module m; " + std::string(declarations) + " initial y = a ** b; endmodule");
    };
    SUBCASE("one unsigned bit, either domain: the table and no call") {
        CHECK(raw("logic a, b, y;").find("rt_pow") == std::string::npos);
        CHECK(raw("bit a, b, y;").find("rt_pow") == std::string::npos);
    }
    SUBCASE("a signed one-bit base or exponent is the routine's") {
        CHECK(raw("logic signed a; logic b, y;").find("call i32 @rt_pow") != std::string::npos);
        CHECK(raw("logic a, y; logic signed b;").find("call i32 @rt_pow") != std::string::npos);
    }
    SUBCASE("4-state operands: x and z bits are decided before the call") {
        const std::string ir = raw("logic [7:0] a, y; logic [3:0] b;");
        CHECK(count_substr(ir, "call i32 @rt_pow") == 1);
        CHECK(ir.find("pow.x") != std::string::npos);
        CHECK(ir.find("pow.val") != std::string::npos);
        CHECK(ir.find("pow.loop") == std::string::npos);
    }
    SUBCASE("a 2-state base is lifted by the frontend, so the x test is raw IR and not optimized code") {
        // slang types `**` as 4-state (0 ** -1 is x), so the base arrives lifted; the optimizer
        // sees that a lifted 2-state value has no x or z bit and drops the test, and with it
        // the block that builds the x. The operands come from a plusarg so that nothing folds.
        constexpr std::string_view source = R"(
            module m;
                bit [63:0] a, y; bit [7:0] b; int n;
                initial begin
                    if (!$value$plusargs("N=%d", n)) n = 5;
                    a = n; b = n + 1; y = a ** b; $display("%h", y);
                end
            endmodule
        )";
        CHECK(emit_raw(source).find("pow.x") != std::string::npos);
        const std::string optimized = emit(source);
        CHECK(count_substr(optimized, "call i32 @rt_pow") == 1);
        CHECK(optimized.find("pow.x") == std::string::npos);
    }
    SUBCASE("no width multiplies in the generated code") {
        // The operands come from a plusarg so that nothing folds.
        for (const uint32_t width : { 32u, 64u, 128u, 200u, 1000u }) {
            const std::string ir = emit("module m; logic [" + std::to_string(width - 1) + ":0] a, y; logic [7:0] b; int n; " +
                                        "initial begin if (!$value$plusargs(\"N=%d\", n)) n = 5; a = n; b = n + 1; y = a ** b; " +
                                        "$display(\"%h\", y); end endmodule");
            CAPTURE(width);
            CHECK(count_substr(ir, "call i32 @rt_pow") == 1);
            CHECK(ir.find("rt_wide_mul") == std::string::npos);
            CHECK(ir.find("mul i" + std::to_string(width)) == std::string::npos);
        }
    }
}

// Signed ** covers LRM Table 11-4: signed base at a non-negative exponent (the product
// needs no sign: its low bits are the same either way) and the negative-exponent corners
// (op1==0 -> X, op1==1 -> 1, op1==-1 -> parity of op2, |op1|>1 -> 0). Values match
// iverilog 13. tests/wide_arith_test.cpp checks every pair of small operands and random
// ones at every width against the routine directly.
TEST_CASE("signed pow agrees with LRM Table 11-4") {
    constexpr std::string_view src = R"(
        module m;
            integer a, e, r;
            task show(input integer base, input integer exp);
                begin a = base; e = exp; r = a ** e; $display("%0d", r); end
            endtask
            initial begin
                show(-3, 3);   // -27  signed base, positive exponent
                show(-2, 2);   // 4
                show(-3, 0);   // 1    exp 0 -> 1
                show(2, -2);   // 0    |op1|>1, negative exp
                show(1, -5);   // 1
                show(-1, -7);  // -1   op1==-1, odd exp
                show(-1, -8);  // 1    op1==-1, even exp
                show(-1, 7);   // -1
                show(0, -1);   // x    op1==0, negative exp
                show(5, -1);   // 0
            end
        endmodule
    )";
    CHECK(run_capture(src) == "-27\n4\n1\n0\n1\n-1\n1\n-1\nx\n0\n");
}

// A bare literal exponent is 2-state, so with a 4-state base the operands are
// mixed-domain. The backend must lift the exponent to 4-state or the x test shifts an
// iW word by its full width (poison), which the optimizer turns into an unreachable
// process body. Regression: `x ** 3` and an unsigned constant exponent both once
// produced no output. The 2-state `int` operands below are the call without an x test.
TEST_CASE("pow with a constant / mixed-domain exponent is not miscompiled") {
    constexpr std::string_view src = R"(
        module m;
            integer a4, r4;
            reg [31:0] u;
            int ai, ei, ri;
            initial begin
                a4 = -3;     r4 = a4 ** 3;      $display("%0d", r4);  // -27, literal exp (2-state)
                r4 = (-3) ** 3;                 $display("%0d", r4);  // -27, both constant
                u = 32'd3;   u = u ** 32'd3;    $display("%0d", u);   // 27,  unsigned const exp
                ai = -4; ei = 3; ri = ai ** ei; $display("%0d", ri);  // -64, 2-state signed
                ai = 2;  ei = -3; ri = ai ** ei; $display("%0d", ri); // 0,   2-state neg exp
            end
        endmodule
    )";
    CHECK(run_capture(src) == "-27\n-27\n27\n-64\n0\n");
}

// The x-producing corner of Table 11-4 (0 ** negative) is coerced to 0 when the
// result type is 2-state (LRM 6.3.1) but kept as x in a 4-state result. iverilog
// keeps x even for a 2-state `int` here, an inconsistency with its own plain
// x-assignment coercion; Clotho follows the LRM (docs/LRM_NOTES.md, note 15).
TEST_CASE("0 ** negative coerces X to 0 in a 2-state result") {
    CHECK(run_capture(R"(module m; int r; integer q;
        initial begin r = 0 ** -1; $display("%0d", r); q = 0 ** -1; $display("%0d", q); end
        endmodule)") == "0\nx\n");
}

// The exponent is self-determined, so it can be one bit. The inline loop shifted it right
// by its own width, which is poison, and the optimizer deleted the rest of the process:
// "start" printed and nothing after the power did.
TEST_CASE("pow with a one-bit exponent does not delete the rest of the process") {
    CHECK(run_capture(R"(module m;
        logic [7:0] a, r; logic e; bit be; logic signed se;
        initial begin
            $display("start");
            a = 8'd3; e = 1'b1;  r = a ** e;  $display("%0d", r);
            be = 1'b1;           r = a ** be; $display("%0d", r);
            e = 1'b0;            r = a ** e;  $display("%0d", r);
            se = 1'b1;           r = a ** se; $display("%0d", r);
            $display("end");
        end
        endmodule)") == "start\n3\n3\n1\n0\nend\n");
}

TEST_CASE("wide div keeps the branching divmod path") {
    const std::string ir = emit(R"(
        module m(input logic [7:0] a, input logic [7:0] b, output logic [7:0] y);
            assign y = a / b;
        endmodule
    )");
    CHECK(ir.find("-492699614") == std::string::npos);
    CHECK(ir.find("divmod") != std::string::npos);
}

TEST_CASE("single-bit == and != use truth-table immediates") {
    const std::string eq = emit(R"(
        module m(input logic a, input logic b, output logic y); assign y = (a == b); endmodule
    )");
    CHECK(eq.find("lshr i32 -526254045") != std::string::npos); // EQ1_LUT

    const std::string ne = emit(R"(
        module m(input logic a, input logic b, output logic y); assign y = (a != b); endmodule
    )");
    CHECK(ne.find("lshr i32 597819616") != std::string::npos);  // NE1_LUT == XOR1_LUT
}

TEST_CASE("single-bit == / != agree with LRM, including X") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b, e, n;
            initial begin
                a = 1'b1; b = 1'b1; e = (a == b); n = (a != b); $display("%b%b", e, n);
                a = 1'b1; b = 1'b0; e = (a == b); n = (a != b); $display("%b%b", e, n);
                a = 1'b0; b = 1'b0; e = (a == b); n = (a != b); $display("%b%b", e, n);
                a = 1'bx; b = 1'b1; e = (a == b); n = (a != b); $display("%b%b", e, n);
            end
        endmodule
    )";
    // equal->==1,!=0; unequal->==0,!=1; X operand -> both x.
    CHECK(run_capture(src) == "10\n01\n10\nxx\n");
}

TEST_CASE("wide == keeps the icmp compare path") {
    const std::string ir = emit(R"(
        module m(input logic [7:0] a, input logic [7:0] b, output logic y);
            assign y = (a == b);
        endmodule
    )");
    CHECK(ir.find("-526254045") == std::string::npos);
    CHECK(ir.find("icmp") != std::string::npos);
}

TEST_CASE("wide == / != are X only when ambiguous (LRM 11.4.5)") {
    // 11.4.5: x/z bits yield X only if the relation is ambiguous. A position
    // where both operands are known and unequal decides the result (== 0, != 1)
    // regardless of the unknown bits; only "known bits all equal + some x/z"
    // is X. All lines byte-match iverilog.
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a, b;
            initial begin
                a = 8'b10000000; b = 8'b0000000x; $display("%b%b", a == b, a != b);
                a = 8'b0000100x; b = 8'b00000001; $display("%b%b", a == b, a != b);
                a = 8'b1000000x; b = 8'b10000001; $display("%b%b", a == b, a != b);
                a = 8'b000000x1; b = 8'b00000001; $display("%b%b", a == b, a != b);
                a = 8'b0000zz11; b = 8'b00001011; $display("%b%b", a == b, a != b);
                a = 8'h5a;       b = 8'h5a;       $display("%b%b", a == b, a != b);
                a = 8'h5a;       b = 8'h5b;       $display("%b%b", a == b, a != b);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "01\n"  // bit 7 known-unequal: definite, despite b's x
          "01\n"  // bit 3 known-unequal: definite, despite a's x
          "xx\n"  // known bits equal, bit 0 unknown: ambiguous
          "xx\n"  // known bits equal, bit 1 unknown: ambiguous
          "xx\n"  // z counts as unknown; known bits equal: ambiguous
          "10\n"  // known equal
          "01\n"); // known unequal
}

TEST_CASE("=== / !== stay bit-exact where == is definite or ambiguous") {
    // 11.4.5's ambiguity rule does not apply to case equality: x/z compare
    // bit-for-bit and the result is always known. Operands mirror the == test
    // above so a regression that reroutes === through the sharpened == fails.
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a, b;
            initial begin
                a = 8'b10000000; b = 8'b0000000x; $display("%b%b", a === b, a !== b);
                a = 8'b1000000x; b = 8'b10000001; $display("%b%b", a === b, a !== b);
                a = 8'b1000000x; b = 8'b1000000x; $display("%b%b", a === b, a !== b);
            end
        endmodule
    )";
    // vs iverilog.
    CHECK(run_capture(src) == "01\n01\n10\n");
}

TEST_CASE("==? kept positions follow the sharpened == (LRM 11.4.6)") {
    // Non-wildcard positions compare "as for the logical equality" operator, so
    // a definite mismatch on a kept bit beats a left-operand x elsewhere.
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a, b;
            initial begin
                a = 8'b10000000; b = 8'b0000000x; $display("%b%b", a ==? b, a !=? b);
                a = 8'b1000000x; b = 8'b00000001; $display("%b%b", a ==? b, a !=? b);
                a = 8'b1000000x; b = 8'b10000001; $display("%b%b", a ==? b, a !=? b);
            end
        endmodule
    )";
    // Line 1: bit 0 wildcarded, bit 7 known-unequal -> definite 0/1.
    // Line 2: no wildcards; bit 7 known-unequal decides despite a's x -> 0/1.
    // Line 3: no wildcards; known bits equal, a bit 0 x -> ambiguous. vs iverilog.
    CHECK(run_capture(src) == "01\n01\nxx\n");
}

TEST_CASE("===, !==, ==?, and ^~ operators agree with LRM 4-state semantics") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] a, b;
            initial begin
                a = 4'b001x; b = 4'b0011;
                $display("%b%b%b%b", a===b, a!==b, a==?b, a^~b);
                a = 4'b001x; b = 4'b001x;
                $display("%b%b%b%b", a===b, a!==b, a==?b, a^~b);
                a = 4'b0011; b = 4'b001x;
                $display("%b%b%b%b", a===b, a!==b, a==?b, a^~b);
                a = 4'bzz01; b = 4'bzz01;
                $display("%b%b%b%b", a===b, a!==b, a==?b, a^~b);
            end
        endmodule
    )";
    // Each line is %b%b%b%b = ===, !==, ==? (1 bit each) then ^~ (4 bits).
    // === bit-exact (incl x/z); !== its negation; ==? wildcards the right operand's
    // x/z then X-propagating == (so 001x==?0011 is x, 001x==?001x is 1); ^~ is
    // bitwise xnor with X where either bit is x/z. Cross-checked against iverilog.
    CHECK(run_capture(src) ==
          "01x111x\n"   // 001x vs 0011: 0,1,x,111x
          "101111x\n"   // 001x vs 001x: 1,0,1,111x
          "011111x\n"   // 0011 vs 001x: 0,1,1,111x
          "101xx11\n"); // zz01 vs zz01: 1,0,1,xx11
}

TEST_CASE("!=? is the negation of ==?, X-propagating") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] a, b;
            initial begin
                a = 4'b0011; b = 4'b001x; $display("%b%b", a==?b, a!=?b);
                a = 4'b001x; b = 4'b0011; $display("%b%b", a==?b, a!=?b);
                a = 4'b0101; b = 4'b001x; $display("%b%b", a==?b, a!=?b);
            end
        endmodule
    )";
    // !=? negates ==?; an x result stays x. vs iverilog.
    CHECK(run_capture(src) == "10\nxx\n01\n");
}

TEST_CASE("single-bit ^~ uses the bxnor truth-table immediate (== EQ1)") {
    const std::string ir = emit(R"(
        module m(input logic a, input logic b, output logic y); assign y = a ^~ b; endmodule
    )");
    CHECK(ir.find("lshr i32 -526254045") != std::string::npos); // BXNOR1_LUT == EQ1_LUT
}

TEST_CASE("wide ^~ lowers as xnor over the xor path") {
    const std::string ir = emit(R"(
        module m(input logic [7:0] a, input logic [7:0] b, output logic [7:0] y);
            assign y = a ^~ b;
        endmodule
    )");
    CHECK(ir.find("-526254045") == std::string::npos); // not the 1-bit LUT
    // bnot's plane swap. Asserted on the call: this used to match `fshl` in a
    // `declare` nothing called, which linking the unit modules into one drops.
    CHECK(ir.find("call i16 @llvm.bswap.i16") != std::string::npos);
}

TEST_CASE("single-bit &&, ||, !, ~ agree with LRM Kleene semantics") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b;
            initial begin
                a = 1'b0; b = 1'b0; $display("%b%b%b%b", a&&b, a||b, !a, ~a);
                a = 1'b1; b = 1'bx; $display("%b%b%b%b", a&&b, a||b, !a, ~a);
                a = 1'b0; b = 1'bx; $display("%b%b%b%b", a&&b, a||b, !a, ~a);
                a = 1'bx; b = 1'bx; $display("%b%b%b%b", a&&b, a||b, !a, ~a);
                a = 1'b1; b = 1'b0; $display("%b%b%b%b", a&&b, a||b, !a, ~a);
            end
        endmodule
    )";
    // 1-bit && / || are the monotone bitwise & / |; ! is the same op as ~ at one
    // bit. Verified against iverilog: false dominates && (0&&x=0), true dominates
    // || (1||x=1).
    CHECK(run_capture(src) == "0011\nx100\n0x11\nxxxx\n0100\n");
}

// -> / <-> (LRM 11.4.7): a -> b == !a || b, a <-> b == (a->b) && (b->a).
// Verified against iverilog -- no side effects here, so the short-circuit vs.
// eager evaluation difference (see function_test.cpp) does not affect the
// computed value, only whether a side effect runs.
TEST_CASE("-> and <-> agree with LRM Kleene semantics") {
    constexpr std::string_view src = R"(
        module m;
            logic a, b;
            initial begin
                a = 1'b0; b = 1'b0; $display("%b%b", a->b, a<->b);
                a = 1'b0; b = 1'b1; $display("%b%b", a->b, a<->b);
                a = 1'b1; b = 1'b0; $display("%b%b", a->b, a<->b);
                a = 1'b1; b = 1'b1; $display("%b%b", a->b, a<->b);
                a = 1'bx; b = 1'b1; $display("%b%b", a->b, a<->b);
                a = 1'bx; b = 1'b0; $display("%b%b", a->b, a<->b);
                a = 1'bx; b = 1'bx; $display("%b%b", a->b, a<->b);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "11\n10\n00\n11\n1x\nxx\nxx\n");
}

TEST_CASE("single-bit && lowers to a packed and (no truth reduction)") {
    const std::string ir = emit(R"(
        module m(input logic a, input logic b, output logic y); assign y = a && b; endmodule
    )");
    CHECK(ir.find("and i2") != std::string::npos);
}

TEST_CASE("multi-bit relational and logical guard X (branchy), agree with LRM") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] a, b;
            initial begin
                a=4'd5;    b=4'd3; $display("%b%b%b%b%b%b", a<b, a<=b, a>b, a>=b, a&&b, a||b);
                a=4'd3;    b=4'd3; $display("%b%b%b%b%b%b", a<b, a<=b, a>b, a>=b, a&&b, a||b);
                a=4'b001x; b=4'd3; $display("%b%b%b%b%b%b", a<b, a<=b, a>b, a>=b, a&&b, a||b);
                a=4'd0;    b=4'b001x; $display("%b%b%b%b%b%b", a<b, a<=b, a>b, a>=b, a&&b, a||b);
                a=4'b001x; b=4'd0; $display("%b%b%b%b%b%b", a<b, a<=b, a>b, a>=b, a&&b, a||b);
            end
        endmodule
    )";
    // Relationals: any x/z -> X. Logical: cold (Kleene) path still resolves a
    // dominating operand (001x is nonzero -> true; 0 -> false). vs iverilog.
    CHECK(run_capture(src) ==
          "001111\n"   // 5,3
          "010111\n"   // 3,3
          "xxxx11\n"   // 001x(true),3   -> rel x, &&=1, ||=1
          "xxxx01\n"   // 0(false),001x  -> &&=0, ||=1
          "xxxx01\n"); // 001x(true),0   -> &&=0, ||=1
}

TEST_CASE("ordered relational guards X with a branch") {
    const std::string ir = emit_raw(R"(
        module m(input logic [7:0] a, input logic [7:0] b, output logic y);
            assign y = a < b;
        endmodule
    )");
    CHECK(ir.find("bit.val") != std::string::npos); // branchy fast/cold split
    CHECK(ir.find("icmp ult i8") != std::string::npos);
}

TEST_CASE("delay suspends and reschedules on the wheel") {
    constexpr std::string_view src = R"(
        module d;
            initial begin
                $display("hi");
                #20;
                $display("bye");
            end
        endmodule
    )";
    const std::string          ir  = emit(src);

    // #20 lowers to: schedule a wheel timer relative to now (one ABI crossing, the
    // runtime adds `now`), and suspend. The coroutine intrinsics themselves are
    // lowered away by CoroSplit; the runtime calls are what remain.
    CHECK(ir.find("call i64 @rt_wheel_now") == std::string::npos);
    CHECK(ir.find("call void @rt_wheel_schedule_rel") != std::string::npos);
    // The timer callback that wakes the suspended coroutine by pushing its handle
    // onto the active queue.
    CHECK(!define_params(ir, "@clotho.enqueue_timer").empty());
    // main drains the wheel: advance while timers are pending (the pending-check
    // is folded into the tick, one ABI crossing per timestep).
    CHECK(ir.find("call i32 @rt_wheel_advance") != std::string::npos);
}

TEST_CASE("multi-bit if / ?: predicates reduce to LRM truth values") {
    // A predicate wider than one bit must be reduced to its 1-bit truth value
    // (LRM §12.4: true if any bit is 1). `sel = 8'd2` has bit 0 clear but bit 1
    // set, so a naive low-bit truncation would wrongly read false. Both `if` and
    // `?:` must agree it is true. Before the reduction landed this also produced a
    // mismatched-width icmp that failed verifyModule.
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [7:0] sel;
                integer r;
                sel = 8'd2;
                if (sel) r = 1; else r = 0;
                $display("if=%0d", r);
                r = sel ? 7 : 9;
                $display("tern=%0d", r);
                sel = 8'd0;
                if (sel) r = 1; else r = 0;
                $display("ifz=%0d", r);
                r = sel ? 7 : 9;
                $display("ternz=%0d", r);
            end
        endmodule
    )");
    CHECK(out == "if=1\ntern=7\nifz=0\nternz=9\n");
}

TEST_CASE("if vs ?: propagate an ambiguous predicate differently") {
    // An X/Z condition is ambiguous. `if` takes the else branch (LRM §12.4);
    // `?:` returns the bitwise merge of both operands (LRM §11.4.11): bits that
    // agree pass through, bits that differ become X. Z bits read as X. Verified
    // against iverilog.
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [3:0] s;
                logic [3:0] r;
                s = 4'bxxxx;
                if (s) r = 4'b1010; else r = 4'b0101;
                $display("if=%b", r);
                r = s ? 4'b1100 : 4'b1010;
                $display("tern=%b", r);
                s = 4'bzz00;
                if (s) r = 4'b1111; else r = 4'b0000;
                $display("ifz=%b", r);
            end
        endmodule
    )");
    CHECK(out == "if=0101\ntern=1xx0\nifz=0000\n");
}

TEST_CASE("signed arithmetic obeys LRM signedness across the operator set") {
    // Sign extension on widening, signed compare, signed divide/modulo (trunc
    // toward zero, INT_MIN/-1 overflow wrap), signed multiply/add widening, and
    // the mixed-sign rule (LRM §11.8.1: any unsigned operand => unsigned op).
    // $signed/$unsigned reinterpret without changing the bits but drive later
    // sign-extension. All values cross-checked against iverilog.
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic signed [3:0] a4; logic signed [7:0] b8, b8u;
                logic signed [3:0] d1, d2;
                logic signed [7:0] e1; logic [7:0] e2;
                logic [3:0] u4; logic signed [3:0] sm4;
                logic signed [31:0] mn, q, r;
                logic signed [3:0] h1, h2; logic signed [7:0] hr, ir2;
                a4 = -4'sd3; b8 = a4;       $display("%0d", b8);            // -3
                b8u = $unsigned(4'b1111);   $display("%0d", b8u);           // 15
                $display("%0d", $signed(4'b1111));                          // -1
                d1 = -1; d2 = 1;            $display("%0d", d1 < d2);       // 1
                e1 = -1; e2 = 1;            $display("%0d", e1 < e2);       // 0
                u4 = 4'b1111;               $display("%0d", $signed(u4) < 0); // 1
                $display("%0d %0d %0d %0d", -7/2, 7/-2, -7%2, 7%-2);        // -3 -3 -1 1
                mn = -2147483648; q = mn/-1; r = mn%-1;
                $display("%0d %0d", q, r);                                  // -2147483648 0
                h1 = -2; h2 = 3; hr = h1*h2; $display("%0d", hr);           // -6
                ir2 = h1 + h1;             $display("%0d", ir2);            // -4
            end
        endmodule
    )");
    CHECK(out == "-3\n15\n-1\n1\n0\n1\n-3 -3 -1 1\n-2147483648 0\n-6\n-4\n");
}

TEST_CASE("a widening cast extends by the source's signedness, not the target's") {
    // LRM 6.24.1: a cast "shall return the value that a variable of the casting
    // type would hold after being assigned the expression", which sends it to
    // LRM 11.8.3: "extend the size of the right-hand side, performing sign
    // extension if, and only if, the type of the right-hand side is signed".
    // `bit` and `logic` are unsigned, so int'(1'b1) is 1.
    //
    // Regression: the cast lowered to a single resize that took its extension from
    // the TARGET type, so every unsigned source widened into a signed target
    // sign-extended. The frontend now picks ZExt or SExt from the source (LRM 6.24.1,
    // 11.8.3), and an IMPLICIT assignment conversion was already right. Every value here agrees
    // between iverilog 13 and Verilator 5.050.
    const std::string out = run_capture(R"(
        module m;
            initial begin
                bit b1 = 1'b1; logic l1 = 1'b1; bit [1:0] b2 = 2'b11;
                byte nb = -1; int y;
                y = int'(b1); $display("%0d", y);   // 1
                y = b1;       $display("%0d", y);   // 1
                y = int'(l1); $display("%0d", y);   // 1
                y = int'(b2); $display("%0d", y);   // 3
                y = int'(nb); $display("%0d", y);   // -1: a signed source still sign-extends
                y = b2;       $display("%0d", y);   // 3
                y = nb;       $display("%0d", y);   // -1
            end
        endmodule
    )");
    CHECK(out == "1\n1\n1\n3\n-1\n3\n-1\n");
}

TEST_CASE("cast signedness matrix over source kinds, targets, and widths") {
    // Every source below has its MSB set, so a sign-extension bug is visible as
    // a negative result. The bug reached every unsigned source widened into a
    // signed target -- 1, 2, 7, 8, 31, 32 and 33 bits alike, and packed structs
    // and enums as much as plain vectors -- so this is not a width-1 story.
    // Signed sources are the negative control: they must keep sign-extending.
    // Cross-checked against iverilog 13 and Verilator 5.050, which agree.
    const std::string out = run_capture(R"(
        module m;
            typedef struct packed { bit [3:0] a; bit [3:0] b; } sp_t;
            typedef enum bit [2:0] { E7 = 3'd7 } en_t;
            initial begin
                bit [1:0] u2 = 2'b11; logic [6:0] u7 = 7'h7F;
                bit [30:0] u31 = 31'h7FFF_FFFF; logic [31:0] u32 = 32'hFFFF_FFFF;
                bit [32:0] u33 = 33'h1_FFFF_FFFF;
                byte unsigned ub = 8'hFF; sp_t sp = 8'hFF; en_t en = E7;
                bit signed [1:0] s2 = 2'b11; logic signed [6:0] s7 = 7'h7F;
                bit signed [30:0] s31 = 31'h7FFF_FFFF;
                $display("%0d %0d %0d", int'(u2), longint'(u7), shortint'(u2));
                $display("%0d %0d", int'(u31), longint'(u32));
                $display("%0d %0d", longint'(u33), int'(ub));
                $display("%0d %0d %0d", int'(sp), longint'(en), byte'(en));
                $display("%0d %0d %0d", int'(s2), longint'(s7), int'(s31));
            end
        endmodule
    )");
    CHECK(out == "3 127 3\n2147483647 4294967295\n8589934591 255\n255 7 7\n-1 -1 -1\n");
}

TEST_CASE("the resize path's other conversions keep their own extension rule") {
    // The operators that share the resize path, and which of them the cast bug
    // could have reached:
    //   - `signed'` / `unsigned'` and $signed / $unsigned never widen (LRM
    //     6.24.1, 20.5: the result keeps $bits(expression)), so they were right.
    //   - a size cast N'(expr) passes the operand's signedness through unchanged
    //     (LRM 6.24.1), so source and target always agree and it was right.
    //   - an implicit assignment conversion was right, because slang splits it.
    //   - a call argument and a return value are frontend-manufactured coercions
    //     with nothing to split them, so both carried the bug.
    //   - LRM 11.8.2's propagated-operand rule is the opposite one and must
    //     survive: in `u8 + s4` the propagated type is unsigned (any unsigned
    //     operand makes it so, 11.8.1), so the SIGNED operand zero-extends.
    // Values cross-checked against iverilog 13 and Verilator 5.050.
    const std::string out = run_capture(R"(
        module m;
            function automatic int widen(int v); return v; endfunction
            function automatic int ret_u2(bit [1:0] v); return v; endfunction
            initial begin
                bit [1:0] u2 = 2'b11; logic [7:0] u8 = 8'd1;
                logic signed [3:0] s4 = -1; logic [7:0] z8; logic signed [7:0] t8;
                $display("%0d %0d", signed'(u2), unsigned'(s4));      // -1 15
                $display("%0d %0d", $signed(u2), $unsigned(s4));      // -1 15
                $display("%0d %0d", 8'(u2), 8'(s4));                  // 3 -1
                $display("%0d %0d", widen(u2), ret_u2(u2));           // 3 3
                z8 = s4; t8 = u2; $display("%0d %0d", z8, t8);        // 255 3
                $display("%0d %0d", u8 + s4, u8 * s4);                // 16 15
            end
        endmodule
    )");
    CHECK(out == "-1 15\n-1 15\n3 -1\n3 3\n255 3\n16 15\n");
}

TEST_CASE("LRM 7.12.3 sum with (int'(item)) over set bits") {
    // The standard's own worked example for forcing a bit-array reduction to 32
    // bits. Each `item` is an unsigned 1-bit value, so int'(item) is 1 and four
    // set bits sum to 4; sign-extending them summed to -4. The receiver is a
    // queue so this does not depend on fixed-size-array reduction support.
    // iverilog cannot parse a queue reduction; checked against Verilator 5.050.
    const std::string out = run_capture(R"(
        module m;
            initial begin
                bit bit_arr[$] = '{ 1'b1, 1'b1, 1'b1, 1'b1 };
                logic lq[$] = '{ 1'b1, 1'b1, 1'b1, 1'b1 };
                int y;
                y = bit_arr.sum with ( int'(item) ); $display("%0d", y);  // 4
                y = lq.sum with ( int'(item) );      $display("%0d", y);  // 4
            end
        endmodule
    )");
    CHECK(out == "4\n4\n");
}

TEST_CASE("a constant-folded cast extends by the source's signedness too") {
    // The elaboration-time path is slang's constant evaluator, not the resize
    // instruction, so it answers separately from the runtime one and is checked
    // separately. Same LRM 6.24.1 / 11.8.3 rule, same oracle agreement.
    const std::string out = run_capture(R"(
        module m;
            localparam int P1 = int'(1'b1);
            localparam int P2 = int'(2'b11);
            localparam int P3 = int'(-1);
            localparam int P4 = longint'(8'hFF);
            initial $display("%0d %0d %0d %0d", P1, P2, P3, P4);
        endmodule
    )");
    CHECK(out == "1 3 -1 255\n");
}

TEST_CASE("shifts define the out-of-range amount instead of emitting poison") {
    // LRM §11.4.10: a shift amount >= the operand width yields 0 for <<, >>, and
    // unsigned >>>, while signed >>> fills with the sign bit. LLVM shift ops are
    // poison at amount >= width, so the backend must guard the range; it also
    // must test the untruncated amount so multiples of 2**width (e.g. >>256 on an
    // 8-bit value) do not alias to a no-op. Cross-checked against iverilog.
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [7:0] u; logic signed [7:0] s; logic [15:0] amt;
                u = 8'hFF; s = -8'sd1;
                $display("%0d %0d %0d", u << 8, u >> 8, u >> 300);          // 0 0 0
                $display("%0d %0d", u << 256, u >> 256);                    // 0 0
                $display("%0d %0d", s >>> 8, s >>> 256);                    // -1 -1
                $display("%0d", $signed(8'b11111000) >>> 1);               // -4
                $display("%0d", u >>> 1);                                   // 127
                amt = 16'd256; $display("%0d", u >> amt);                   // 0
                amt = 16'd3;   $display("%0d", u >> amt);                   // 31
            end
        endmodule
    )");
    CHECK(out == "0 0 0\n0 0\n-1 -1\n-4\n127\n0\n31\n");
}

TEST_CASE("delay inside a conditional splits cleanly") {
    // A #delay nested in an if/else branch suspends mid-conditional. The point is
    // that CoroSplit handles the resulting CFG and the module still verifies —
    // emit() REQUIREs emit_llvm (which runs the coroutine passes and verifyModule)
    // to succeed, so a malformed split would fail this test outright.
    constexpr std::string_view src = R"(
        module c;
            logic flag;
            initial begin
                flag = 1;
                $display("start");
                if (flag) begin
                    #10;
                    $display("then");
                end else begin
                    #99;
                    $display("else");
                end
                $display("done");
            end
        endmodule
    )";
    const std::string          ir  = emit(src);

    // The conditional's branch and both delays' schedules survive lowering.
    CHECK(ir.find("br i1") != std::string::npos);
    CHECK(count_substr(ir, "call void @rt_wheel_schedule") == 2);
    CHECK(!define_params(ir, "@clotho.enqueue_timer").empty());
}

TEST_CASE("event waits emit wait queues, always loops, and queue servicing") {
    // A clocked counter feeding a level-sensitive combinational block, driven by
    // an initial that blocks on @(doubled). Exercises every wait mechanism: a
    // persistent always-block subscription, a one-shot intra-body @(sig), and the
    // blocking store that services the queue. emit() REQUIREs verifyModule, so a
    // malformed always-loop / wait-suspend CFG fails this test outright.
    constexpr std::string_view src = R"(
        module w;
            reg clk, rst;
            reg [7:0] d, q, doubled;
            integer i;
            always @(posedge clk) if (rst) q = 8'd0; else q = q + 8'd1;
            always @(d or q)      doubled = d + q;
            initial begin
                rst = 1; d = 8'd10; clk = 0;
                #5 clk = 1; #5 clk = 0; rst = 0;
                for (i = 0; i < 3; i = i + 1) begin
                    #5 clk = 1;
                    @(doubled);
                    $display("q=%0d doubled=%0d", q, doubled);
                    #5 clk = 0;
                end
            end
        endmodule
    )";
    const std::string          ir  = emit(src);

    // An intra-body @(doubled) waits in doubled's dynamic any-change bucket (with
    // a length), named for its edge and emitted only when used.
    CHECK(ir.find("@clotho.wait.doubled.dyn.any = ") != std::string::npos);
    CHECK(ir.find("@clotho.wait.doubled.dyn.any.len = ") != std::string::npos);
    // Both always blocks are suspension-free, so by default they lower to plain
    // per-activation thunks (no forever wait loop); servicing still has a static
    // and a dynamic scan from the blocking stores. The always-loop coroutine
    // form appears under --no-thunk. Labels asserted on raw IR (simplifycfg
    // merges and renames blocks).
    const std::string raw = emit_raw(src);
    CHECK(raw.find("nsta.body") != std::string::npos);
    CHECK(raw.find("dyn.head") != std::string::npos);
    CHECK(count_substr(raw, ".entry(ptr %wake") == 2);
    CHECK(raw.find("always.loop") == std::string::npos);
    CHECK(emit_raw(src, { .thunk = false }).find("always.loop") != std::string::npos);
}

TEST_CASE("an always whose body parks at an event control waits at its head; a plain one stays subscribed") {
    // `n` has no park of its own: it is one thunk, subscribed once to clk's static posedge
    // bucket (S1). `m` parks at an intra-body @(posedge done), which arms its wake word, so
    // its leading control cannot be a static entry that would wake it there (B51): it waits for
    // clk at the top of its loop, a dynamic waiter like its wait on done.
    constexpr std::string_view src = R"(
        module w;
            reg clk = 0, done = 0; reg [3:0] n = 0, m = 0;
            always @(posedge clk) n = n + 1;
            always @(posedge clk) begin @(posedge done); m = m + 1; end
            initial begin #1 clk = 1; #1 done = 1; end
        endmodule
    )";
    const std::string ir = emit(src);
    CHECK(ir.find("@clotho.wait.clk.dyn.pos = internal global [1 x { ptr, ptr }]") != std::string::npos);
    CHECK(ir.find("@clotho.wait.done.dyn.pos = internal global [1 x { ptr, ptr }]") != std::string::npos);
    const std::string raw = emit_raw(src);
    CHECK(raw.find("always.head") != std::string::npos);
    CHECK(count_substr(raw, ".entry(ptr %wake") == 1);
    CHECK(raw.find("always.loop") == std::string::npos);
    // Without thunks the plain one is a subscribed coroutine with a body-first loop; the other
    // does not change.
    const std::string coro = emit_raw(src, { .thunk = false });
    CHECK(coro.find("always.loop") != std::string::npos);
    CHECK(coro.find("always.head") != std::string::npos);
}

TEST_CASE("bare initial @(event) blocks; it does not run at time zero") {
    // A top-level event control on an `initial` is a one-shot wait, not process
    // sensitivity (LRM 9.4): with no driver ever producing the edge the body
    // must never run. Regression: the wait used to be hoisted into the
    // process's sensitivity list and discarded, firing the body at time zero.
    constexpr std::string_view src = R"(
        module m;
            reg s = 1;
            initial @(negedge s) $display("fired");
            initial begin #10; $display("end at %0t", $time); $finish; end
        endmodule
    )";
    // vs iverilog: "fired" never appears.
    CHECK(run_capture(src) == "end at 10\n");
}

TEST_CASE("bare initial @(event) fires once when the edge arrives") {
    constexpr std::string_view src = R"(
        module m;
            reg s = 1;
            initial @(negedge s) $display("fired at %0t", $time);
            initial begin #3 s = 0; #10 $finish; end
        endmodule
    )";
    // vs iverilog.
    CHECK(run_capture(src) == "fired at 3\n");
}

TEST_CASE("bare initial @(posedge clk) waits for the first edge only") {
    constexpr std::string_view src = R"(
        module m;
            reg clk = 0;
            always #5 clk = ~clk;
            initial @(posedge clk) $display("posedge at %0t", $time);
            initial #23 $finish;
        endmodule
    )";
    // One shot: fires at the first posedge (t=5), not again at t=15. vs iverilog.
    CHECK(run_capture(src) == "posedge at 5\n");
}

TEST_CASE("bare initial #delay defers the statement (not hoisted)") {
    // The sibling of the @(event) case: a top-level delay on an `initial`
    // already lowered intra-body; pin that down.
    constexpr std::string_view src = R"(
        module m;
            initial #5 $display("at %0t", $time);
            initial #10 $finish;
        endmodule
    )";
    // vs iverilog.
    CHECK(run_capture(src) == "at 5\n");
}

TEST_CASE("always @(posedge clk) sensitivity hoisting is unchanged") {
    constexpr std::string_view src = R"(
        module m;
            reg clk = 0;
            reg [3:0] n = 0;
            always #5 clk = ~clk;
            always @(posedge clk) begin
                n = n + 1;
                $display("tick %0d at %0t", n, $time);
            end
            initial #23 $finish;
        endmodule
    )";
    // vs iverilog.
    CHECK(run_capture(src) == "tick 1 at 5\ntick 2 at 15\n");
}

TEST_CASE("$finish in a process lowers to a cooperative rt_finish_coop call") {
    constexpr std::string_view src = R"(
        module m;
            initial begin
                $display("done");
                $finish;
            end
        endmodule
    )";
    const std::string          ir  = emit(src);

    // rt_finish_coop(banner_ptr, now, level); omitted argument defaults to 1.
    // A process body takes the cooperative form, which returns so the body can
    // leave through its own epilogue (docs/design/cooperative-finish.md); the
    // noreturn rt_finish is for sites that cannot yet unwind that way.
    CHECK(ir.find("@rt_finish_coop(") != std::string::npos);
    CHECK(ir.find(", i32 1)") != std::string::npos);
    // ...and only that form: the noreturn rt_finish must not appear, or the
    // body would jump out over its own frame instead of returning through it.
    CHECK(ir.find("@rt_finish(") == std::string::npos);
}

TEST_CASE("$stop lowers identically to $finish") {
    constexpr std::string_view src = R"(
        module m;
            initial $stop;
        endmodule
    )";
    const std::string          ir  = emit(src);

    CHECK(ir.find("@rt_finish_coop(") != std::string::npos);
}

TEST_CASE("$finish with a diagnostic-level argument passes the level through") {
    constexpr std::string_view src = R"(
        module m;
            initial $finish(2);
        endmodule
    )";
    const std::string          ir  = emit(src);

    // The 0/1/2 level reaches the runtime as the third argument (here 2).
    CHECK(ir.find("@rt_finish_coop(") != std::string::npos);
    CHECK(ir.find(", i32 2)") != std::string::npos);
}

// LRM §20.2 / Table 20-1: the default $finish (level 1) prints "simulation time
// and location" — verified vs iverilog, which prints a banner with the time and
// file:line. Clotho routes it to stderr (a diagnostic), so the design's stdout
// stays clean. The lower_text buffer is named "source"; the design has no
// timescale, so time 0 renders in the default 1 s precision.
TEST_CASE("$finish (default level) prints a time+location banner to stderr") {
    constexpr std::string_view src = R"(
        module m;
            initial $finish;
        endmodule
    )";
    const std::string err = run_capture_stderr(src);
    CHECK(err == "source:3: $finish called at 0 s\n");
}

// $stop shares the banner path but names itself in the text.
TEST_CASE("$stop prints its own banner") {
    constexpr std::string_view src = R"(
        module m;
            initial $stop;
        endmodule
    )";
    const std::string err = run_capture_stderr(src);
    CHECK(err == "source:3: $stop called at 0 s\n");
}

// Level 2 appends the resource line (LRM Table 20-1). The numbers are host
// state, so only the shape is pinned — but the shape is what carries the unit
// normalization: getrusage reports ru_maxrss in kilobytes on Linux and bytes on
// the BSDs (macOS), and Windows has no getrusage at all, so an unnormalized
// read would silently misreport by 1024x on one host family and not build on
// another.
TEST_CASE("$finish(2) appends a memory and CPU-time line") {
    constexpr std::string_view src = R"(
        module m;
            initial $finish(2);
        endmodule
    )";
    const std::string err = run_capture_stderr(src);
    CHECK(err.starts_with("source:3: $finish called at 0 s\n  Memory: "));
    CHECK(err.find(" KB  CPU time: ") != std::string::npos);
    CHECK(err.ends_with(" seconds\n"));
    // A live process has a nonzero peak resident set on every supported host;
    // a zero here means the query failed rather than that memory was free.
    const size_t mem = err.find("Memory: ") + 8;
    CHECK(std::stoull(err.substr(mem)) > 0);
}

// Level 0 prints nothing (LRM Table 20-1).
TEST_CASE("$finish(0) prints no banner") {
    constexpr std::string_view src = R"(
        module m;
            initial $finish(0);
        endmodule
    )";
    CHECK(run_capture_stderr(src).empty());
}

// The banner reports the simulation time at the point of the call, rendered in
// the design's time precision.
TEST_CASE("$finish banner reports the current simulation time") {
    constexpr std::string_view src = R"(
        `timescale 1ns/1ps
        module m;
            initial #12 $finish;
        endmodule
    )";
    const std::string err = run_capture_stderr(src);
    CHECK(err == "source:4: $finish called at 12 ns\n");
}

// The same banner from inside a plain function. A function is not a coroutine and
// takes no wheel parameter, but the wheel is a module global, so the reported time
// is the real one rather than a 0 fallback.
TEST_CASE("$finish inside a function reports the current simulation time") {
    constexpr std::string_view src = R"(
        `timescale 1ns/1ps
        module m;
            int n = 1;
            function automatic int die(input int x); if (x != 0) $finish; return x; endfunction
            initial begin #7; if (die(n) == 0) $display("unreachable"); end
        endmodule
    )";
    CHECK(run_capture_stderr(src) == "source:5: $finish called at 7 ns\n");
}

// A $finish ends the settle wave it is in: the processes it woke before it ran
// do not run afterwards (lower_finish empties the active ring). The function is
// lowered before anything that pushes onto that ring, so the reset cannot depend
// on the ring having been made by something lowered earlier.
TEST_CASE("$finish inside a function leaves nothing queued to run after it") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 0;
            function void stop(); $finish; endfunction
            always @(a) $display("ran after $finish");
            initial begin #1 a = 1; stop(); end
        endmodule
    )";
    CHECK(run_capture(src).empty());
}

// The same body in two instances of one unit is one code, whatever was lowered
// between them: the second instance's $finish is not lowered after a push onto
// the ring that the first was lowered before. Whichever instance finishes
// first, the other is queued and does not run.
TEST_CASE("instances of a unit that finishes run the same code") {
    constexpr std::string_view src = R"(
        module m;
            logic clk = 0, en = 0;
            int hits = 0;
            initial forever begin
                @(posedge clk iff en);
                hits++;
                if (hits == 2) begin $display("hits=%0d", hits); $finish; end
            end
            initial begin
                en = 0; clk = 1; #1 clk = 0; #1;
                en = 1; clk = 1; #1 clk = 0; #1;
                clk = 1; #1 clk = 0; #1;
            end
        endmodule
        module top; m u0(); m u1(); endmodule
    )";
    CHECK(run_capture(src) == "hits=2\n");
}

// A declaration initializer's stores generate no event (LRM 6.8), and that is a
// property of the process being lowered, not of whatever is lowered after it. A
// comb chain through three instances fuses into one group whose members are
// functions of their own, and it is lowered after the initializer of the other
// top ahead of it: every member store has to wake its reader all the same.
TEST_CASE("a fused group lowered after a declaration initializer still wakes its readers") {
    constexpr std::string_view src = R"(
        module early; logic q = 1; endmodule
        module leaf(input logic [7:0] v, output logic [7:0] o); assign o = v; endmodule
        module mid(input logic [7:0] v, output logic [7:0] o); leaf l(v, o); endmodule
        module top;
            logic [7:0] x;
            wire  [7:0] y;
            mid m(x, y);
            initial begin x = 5; #1 $display("y=%0d", y); x = 7; #1 $display("y=%0d", y); end
        endmodule
    )";
    const std::string expected = "y=5\ny=7\n";
    CHECK(run_capture(src) == expected);
    CHECK(run_capture(src, { .fuse = false }) == expected);
}

TEST_CASE("$time and $stime read the simulation clock") {
    // With no timescale the wheel tick count is the time-unit-scaled value, so
    // $time returns the raw clock and $stime mirrors it (truncated to 32 bits).
    const std::string out = run_capture(R"(
        module m;
            initial begin
                $display("%0d", $time);
                #5;
                $display("%0d %0d", $time, $stime);
                #3;
                $display("%0d", $time);
            end
        endmodule
    )");

    CHECK(out == "0\n5 5\n8\n");
}

TEST_CASE("$time lowers to an rt_wheel_now call") {
    constexpr std::string_view src = R"(
        module m;
            initial $display("%0d", $time);
        endmodule
    )";
    const std::string          ir  = emit(src);

    CHECK(ir.find("call i64 @rt_wheel_now(") != std::string::npos);
}

TEST_CASE("timescale scales delays into the global precision and $time back to the unit") {
    // The wheel counts in the design's finest precision (1ps here, from top).
    // sub's #5 is 5 ns == 5000 ticks, so it fires AFTER top's #4000 (4000 ticks),
    // proving the delay scaled up. sub's $time scales back to its 1ns unit (5),
    // while top's 1ps unit reads ticks directly (4000).
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module sub;
            initial #5 $display("sub %0d", $time);
        endmodule
        `timescale 1ps/1ps
        module top;
            sub s();
            initial #4000 $display("top %0d", $time);
        endmodule
    )");

    CHECK(out == "top 4000\nsub 5\n");
}

// LRM 9.4.1: a delay that "evaluates to a negative value ... shall be interpreted
// as a two's-complement unsigned integer of the same size as a time variable", so
// `int d = -1` is 2**64 - 1, not 2**32 - 1: a signed amount narrower than 64 bits
// sign-extends. Each negative amount below used to be zero-extended and fired at
// its own width's maximum (4294967295, 65535, 255, 15), before the 2**32 finish;
// now none fires before it. An unsigned 32-bit all-ones amount is not negative and
// still fires at 4294967295. Oracle: iverilog 13 (`int d = -1; #(d)` fires at
// 18446744073709551615); the run ends at 2**32 so the test does not depend on
// what an event at the end of time does.
TEST_CASE("a negative delay narrower than 64 bits sign-extends instead of firing early") {
    const std::string out = run_capture(R"(
        module m;
          int i;
          shortint si;
          byte by;
          integer ig;
          logic signed [3:0] l4;
          bit [31:0] u;
          initial begin i = -1;   #(i)     $display("FAIL: int fired at %0d", $time); end
          initial begin si = -1;  #(si)    $display("FAIL: shortint fired at %0d", $time); end
          initial begin by = -1;  #(by)    $display("FAIL: byte fired at %0d", $time); end
          initial begin ig = -1;  #(ig)    $display("FAIL: integer fired at %0d", $time); end
          initial begin l4 = -1;  #(l4)    $display("FAIL: logic signed [3:0] fired at %0d", $time); end
          initial begin i = -2;   #(i + 1) $display("FAIL: int expression fired at %0d", $time); end
          initial begin           #(-1)    $display("FAIL: literal fired at %0d", $time); end
          initial begin u = 32'hFFFF_FFFF; #(u) $display("u32 at %0d", $time); end
          initial begin #(64'd4294967296) $display("t=2**32"); $finish; end
        endmodule
    )");
    CHECK(out == "u32 at 4294967295\nt=2**32\n");
}

// The same through the unit multiplier: the amount is widened before it is
// multiplied by the module's ticks per unit, so the extension must already be right
// there. A real delay in the module drops the design tick to its 1ps precision (an
// integer-only design counts in its unit), so each ns is 1000 ticks; the unsigned
// amount fires at 4294967295 ns.
TEST_CASE("a negative delay sign-extends before the time unit multiplier") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
          int i;
          byte by;
          bit [31:0] u;
          initial #0.001 ;
          initial begin i = -1;  #(i)  $display("FAIL: int fired at %0d", $time); end
          initial begin by = -1; #(by) $display("FAIL: byte fired at %0d", $time); end
          initial begin u = 32'hFFFF_FFFF; #(u) $display("u32 at %0d", $time); end
          initial begin #(64'd4294967296) $display("t=2**32"); $finish; end
        endmodule
    )");
    CHECK(out == "u32 at 4294967295\nt=2**32\n");
}

// LRM 9.4.1: a delay that "evaluates to an unknown or high-impedance value ...
// shall be interpreted as zero delay", and 9.4.5's intra-assignment delay is the
// same delay control. Any x or z bit makes the value unknown (scaled_delay), so
// `#(4'b1x01)` waits 0, not the 9 that its known bits spell: each delay below used
// to wait nine units (a z-only `4'bzzzz` waited 0 already, its known bits being
// zero). A compile-time unknown nonblocking delay also stays a plain `<=` for
// ordering (LRM 10.4.2): `a <= #(1'bx) 1; a <= 2` ends at 2, as it did not when
// only the delay's time was right. Oracle: iverilog 13, byte for byte.
TEST_CASE("a delay with an x or z bit is a zero delay") {
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        module m;
          localparam logic [3:0] D = 4'b1x01;
          logic [3:0] dx = 4'b1x01, dz = 4'bzzzz, dp = 4'b1z01;
          logic       qb, qn, qd, qv;
          logic [7:0] a, b;
          initial begin
            #10;
            #(4'b1x01) $display("literal x at %0t", $time);
            #(D)       $display("parameter x at %0t", $time);
            #(dx)      $display("variable x at %0t", $time);
            #(dz)      $display("variable z at %0t", $time);
            #(dp)      $display("variable z bit at %0t", $time);
            qb = #(dx) 1'b1;
            $display("blocking intra-assignment at %0t qb=%b", $time, qb);
            qn <= #(4'b1x01) 1'b1;
            qd <= #(dx)      1'b1;
            qv <= #(dz)      1'b1;
            #1 $display("nonblocking intra-assignment at %0t qn=%b qd=%b qv=%b", $time, qn, qd, qv);
            a = 0; a <= #(1'bx) 1; a <= 2;
            b = 0; b <= #0 1;      b <= 2;
            #1 $display("ordering a=%0d b=%0d", a, b);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "literal x at 10\n"
                 "parameter x at 10\n"
                 "variable x at 10\n"
                 "variable z at 10\n"
                 "variable z bit at 10\n"
                 "blocking intra-assignment at 10 qb=1\n"
                 "nonblocking intra-assignment at 11 qn=1 qd=1 qv=1\n"
                 "ordering a=2 b=2\n");
}

// The same through the unit multiplier: the unknown amount is zeroed before it is
// multiplied by the module's ticks per unit, in a module whose unit is 1000 ticks.
TEST_CASE("an unknown delay is zero before the time unit multiplier") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
          logic [3:0] dx = 4'b1x01;
          initial #0.001 ;
          initial begin
            #10;
            #(dx)      $display("variable x at %0d", $time);
            #(4'bzz01) $display("literal z bit at %0d", $time);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "variable x at 10\nliteral z bit at 10\n");
}

TEST_CASE("$time rounds the scaled clock to the nearest module time unit") {
    // Global precision is 1ns. fine's #15 lands the wheel on tick 15; top's unit
    // is 10ns, so $time = round(15 / 10) = 2 (1.5 rounds up, LRM §20.3.1).
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        module fine(output reg ping);
            initial begin ping = 0; #15 ping = 1; end
        endmodule
        `timescale 10ns/1ns
        module top;
            wire ping;
            fine f(.ping(ping));
            always @(posedge ping) $display("%0d", $time);
        endmodule
    )");

    CHECK(out == "2\n");
}

TEST_CASE("$printtimescale prints the scope unit and precision") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
            initial $printtimescale;
        endmodule
    )");

    CHECK(out == "Time scale of (m) is 1ns / 1ps\n");
}

// LRM §20.4: the optional argument selects another scope, whose timescale may
// differ from the caller's. Expected text verified against iverilog.
TEST_CASE("$printtimescale with a child instance reports that child's timescale") {
    const std::string out = run_capture(R"(`timescale 1us/1ns
        module sub;
        endmodule
        `timescale 1ns/1ps
        module top;
            sub u1();
            initial $printtimescale(u1);
        endmodule
    )");

    CHECK(out == "Time scale of (top.u1) is 1us / 1ns\n");
}

// The argument may name a scope above the caller, so the lookup is genuinely
// cross-hierarchy, not a downward walk. Verified against iverilog.
TEST_CASE("$printtimescale reaches a scope above the caller") {
    const std::string out = run_capture(R"(`timescale 1us/1ns
        module sub;
            initial $printtimescale(top);
        endmodule
        `timescale 1ns/1ps
        module top;
            sub u1();
        endmodule
    )");

    CHECK(out == "Time scale of (top) is 1ns / 1ps\n");
}

// The argument path comes from slang's hierarchical-path formatter while the
// no-argument path comes from Clotho's own flattened prefix. Naming the same
// generate-nested instance both ways pins the "[i]" formatting of both, and the
// two lines are identical, so the check does not depend on process order.
// Verified against iverilog.
TEST_CASE("$printtimescale spells a generate-nested instance the same way with and without an argument") {
    const std::string out = run_capture(R"(`timescale 1us/1ns
        module sub;
            initial $printtimescale;
        endmodule
        `timescale 1ns/1ps
        module top;
            genvar i;
            generate
                for (i = 0; i < 1; i = i + 1) begin : g
                    sub u();
                end
            endgenerate
            initial $printtimescale(g[0].u);
        endmodule
    )");

    CHECK(out == "Time scale of (top.g[0].u) is 1us / 1ns\n"
                 "Time scale of (top.g[0].u) is 1us / 1ns\n");
}

// A scope with no timescale reports the simulator default rather than failing.
// Clotho's unitless base is one second per tick, which is also what iverilog
// prints for this design.
TEST_CASE("$printtimescale reports the unitless base when the design sets no timescale") {
    const std::string out = run_capture(R"(
        module top;
            initial $printtimescale;
        endmodule
    )");

    CHECK(out == "Time scale of (top) is 1s / 1s\n");
}

// $unit and $root are the two non-instance scopes the argument accepts (LRM
// §20.4). The compilation unit carries the timeunit/timeprecision declared at
// file scope; $root declares none of its own, so it reports the unitless base.
// iverilog rejects both forms, so the text follows Clotho's own shape.
TEST_CASE("$printtimescale names the $unit and $root scopes") {
    const std::string out = run_capture(R"(timeunit 1ns;
        timeprecision 1ps;
        module top;
            initial begin
                $printtimescale($unit);
                $printtimescale($root);
            end
        endmodule
    )");

    CHECK(out == "Time scale of ($unit) is 1ns / 1ps\n"
                 "Time scale of ($root) is 1s / 1s\n");
}

// A `timescale directive does not set `$unit`'s time scale (LRM 3.14.2.3), so a
// task or class declared there with no `timeunit` takes the tool default,
// 1ns/1ns (the default slang and --loose-timescale give a module). Its delays and
// time reads are in that unit whatever tick the rest of the design forces: the
// `#0.5` makes the tick 1ps, and `#3` used to wait 3 ticks. No oracle: iverilog's
// default unit is 1s, a choice 3.14.2.3 leaves to the tool.
TEST_CASE("a $unit task or class with no timeunit runs on the 1ns default in a timed design") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        task automatic ut;
            #3 $display("ut %0.1f", $realtime);
            $printtimescale;
        endtask
        class C;
            static task w;
                #2 $display("C %0.1f", $realtime);
            endtask
        endclass
        module top;
            initial begin
                #0.5;
                ut();
                C::w();
                $display("top %0.1f", $realtime);
                $printtimescale($unit);
            end
        endmodule
    )");

    CHECK(out == "ut 3.5\n"
                 "Time scale of ($unit) is 1ns / 1ns\n"
                 "C 5.5\n"
                 "top 5.5\n"
                 "Time scale of ($unit) is 1ns / 1ns\n");
}

// An instance's path is a borrowed, read-only string (Inst::Tag::InstPath), so a body
// that names its instance on a rare path owns no string for it: no handle to
// initialize at entry and none to release at exit. Both instances share the body
// text, so this is also what keeps the cost off every activation.
TEST_CASE("%m of an instance costs its body no string handle") {
    const std::string ir = emit(R"(
        module leaf(input logic clk, input logic c);
            always @(posedge clk) if (c) $display("at %m");
        endmodule
        module top;
            logic clk, c;
            leaf a(clk, c);
            leaf b(clk, c);
        endmodule
    )");

    CHECK(ir.find("@rt_string_init") == std::string::npos);
    CHECK(ir.find("@rt_string_deinit") == std::string::npos);
    CHECK(ir.find("@rt_string_assign_bytes") == std::string::npos);
}

// The instance's name a covergroup is built under is read from the instance and handed
// to the runtime apart from the text after it, so building one in an instance makes no
// string temporary of the body either.
TEST_CASE("a covergroup built in an instance costs its body no string handle") {
    const std::string ir = emit(R"(
        module leaf;
          bit [1:0] v = 0;
          covergroup cg; coverpoint v; endgroup
          cg c;
          initial begin c = new; c.sample(); end
        endmodule
        module top;
          leaf a();
          leaf b();
        endmodule
    )");

    CHECK(ir.find("@rt_cover_new(") != std::string::npos);
    CHECK(ir.find("@rt_string_init") == std::string::npos);
    CHECK(ir.find("@rt_string_deinit") == std::string::npos);
}

TEST_CASE("%t formats time per $timeformat units, precision, suffix, and width") {
    // Verified against iverilog. $time is 100 ns; changing only the units reprints
    // the same instant in ns then ps, and width right-justifies number + suffix.
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        module m;
            initial begin
                $timeformat(-9, 2, " ns", 10);
                #100 $display("a:%t", $time);
                $timeformat(-12, 0, " ps", 8);
                $display("b:%t", $time);
                $timeformat(-9, 3, " ns", 0);
                $display("c:%t", $time);
            end
        endmodule
    )");

    CHECK(out == "a: 100.00 ns\nb:100000 ps\nc:100.000 ns\n");
}

TEST_CASE("%t default format uses the smallest precision and width 20") {
    // No $timeformat call: units default to the design's smallest precision (1ps),
    // precision 0, empty suffix, field width 20 (LRM Table 20-3). $time is 100 ns
    // == 100000 ps, right-justified in 20 columns. Matches iverilog.
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
            initial #100 $display("d:%t", $time);
        endmodule
    )");

    CHECK(out == "d:              100000\n");
}

TEST_CASE("%t scales to ticks independent of the calling module time unit") {
    // top's unit is 1us; its $time reads 5 (us). With units -9 the same instant
    // prints as 5000 ns, proving %t scales through real time, not the module unit
    // (LRM §20.4.3). The design tick is 1ns (sub's unit). Matches iverilog.
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        module sub; initial #5500 ; endmodule
        `timescale 1us/1ns
        module top;
            sub s();
            initial begin
                $timeformat(-9, 0, " ns", 0);
                #5 $display("t:%t", $time);
            end
        endmodule
    )");

    CHECK(out == "t:5000 ns\n");
}

// LRM 21.2.1.1 (Table 21-1: %t "Display in current time format") and 20.4.3
// ($timeformat: units, precision, suffix and minimum width) say nothing about the
// sign of a %t operand. The argument is a value, so a negative one is a negative
// time, as for %d, and its sign is its signedness, not its top bit: an unsigned
// all-ones operand stays positive (docs/LRM_NOTES.md, note 40). A constant format
// zero-extended a negative operand narrower than 64 bits (`-1` printed 4294967295
// units) and a runtime one sign-extended it and printed 2**64 - 1; a 64-bit, a
// 128-bit and a real operand were unsigned on both. Each pair below is the constant
// format then the runtime one, and both are now iverilog 13's text, byte for byte.
// `#0.001` pins the design tick to 1ps, so the real keeps its fraction.
TEST_CASE("%t of a negative operand prints its sign in a constant and in a runtime format") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
          string f;
          int i;  byte by;  integer ig;  longint lg;  shortint si;
          logic signed [127:0] w;
          bit [31:0] u32;  bit [7:0] u8;  longint unsigned ul;
          real r;
          initial #0.001 ;
          initial begin
            f = "%0t";
            i = -1;  by = -3;  ig = -5;  lg = -7;  si = -9;
            w = -128'sd11;  r = -2.5;
            u32 = 32'hFFFF_FFFF;  u8 = 8'hFF;  ul = 64'd3;
            $display("int      [%0t] [%s]", i,   $sformatf(f, i));
            $display("byte     [%0t] [%s]", by,  $sformatf(f, by));
            $display("integer  [%0t] [%s]", ig,  $sformatf(f, ig));
            $display("longint  [%0t] [%s]", lg,  $sformatf(f, lg));
            $display("shortint [%0t] [%s]", si,  $sformatf(f, si));
            $display("w128     [%0t] [%s]", w,   $sformatf(f, w));
            $display("real     [%0t] [%s]", r,   $sformatf(f, r));
            $display("u32 max  [%0t] [%s]", u32, $sformatf(f, u32));
            $display("u8 0xFF  [%0t] [%s]", u8,  $sformatf(f, u8));
            $display("ulongint [%0t] [%s]", ul,  $sformatf(f, ul));
            $display("lit -1   [%0t] [%s]", -1,  $sformatf(f, -1));
            $display("padded   [%t]", i);
            f = "%t";
            r = -1.5;
            $timeformat(-9, 3, " ns", 14);
            $display("[%t] [%s]", r, $sformatf(f, r));
            $display("[%t] [%s]", i, $sformatf(f, i));
            $display("[%10t]", i);
          end
        endmodule
    )");
    CHECK(out == "int      [-1000] [-1000]\n"
                 "byte     [-3000] [-3000]\n"
                 "integer  [-5000] [-5000]\n"
                 "longint  [-7000] [-7000]\n"
                 "shortint [-9000] [-9000]\n"
                 "w128     [-11000] [-11000]\n"
                 "real     [-2500] [-2500]\n"
                 "u32 max  [4294967295000] [4294967295000]\n"
                 "u8 0xFF  [255000] [255000]\n"
                 "ulongint [3000] [3000]\n"
                 "lit -1   [-1000] [-1000]\n"
                 "padded   [               -1000]\n"
                 "[     -1.500 ns] [     -1.500 ns]\n"
                 "[     -1.000 ns] [     -1.000 ns]\n"
                 "[ -1.000 ns]\n");
}

// LRM 21.2.1.3 gives the display rules for an unknown or high-impedance value only
// for %d, %h/%x/%o and %b, and says nothing for %t (docs/LRM_NOTES.md, note 41). A
// %t operand with an x or z bit used to print its known bits as a time: x as 0,
// `8'b0000_1x01` as 9 units. It now prints the one character %d prints for it, `x`
// when every bit is x, `z` when every bit is z, `X` when some are x, `Z` when some
// are z and none x, followed by the $timeformat suffix and justified to its
// minimum field width, on the constant and the runtime format alike. The 128-bit
// operand has its x above the low word, which a 64-bit tick count could not carry.
// iverilog prints the character inside the scaled number (`x000`, `x.00 ns`) and a
// known `0 ns` for a finer unit than the display unit, so it is not the oracle.
TEST_CASE("%t of an operand with an x or z bit prints one character, in a constant and in a runtime format") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
          string f;
          logic [7:0] ax, px, az, pz, pxz, k;
          logic x1;
          logic [127:0] wide;
          logic signed [7:0] sx;
          initial begin
            f = "%0t";
            ax = 8'bx;  px = 8'b0000_1x01;  az = 8'bz;  pz = 8'b0000_1z01;
            pxz = 8'b0000_xz01;  k = 8'd5;  x1 = 1'bx;  sx = 8'bx;
            wide = 128'd7;  wide[100] = 1'bx;
            $display("all x    [%0t] [%s]", ax,  $sformatf(f, ax));
            $display("some x   [%0t] [%s]", px,  $sformatf(f, px));
            $display("all z    [%0t] [%s]", az,  $sformatf(f, az));
            $display("some z   [%0t] [%s]", pz,  $sformatf(f, pz));
            $display("x and z  [%0t] [%s]", pxz, $sformatf(f, pxz));
            $display("one bit  [%0t] [%s]", x1,  $sformatf(f, x1));
            $display("signed   [%0t] [%s]", sx,  $sformatf(f, sx));
            $display("wide     [%0t] [%s]", wide, $sformatf(f, wide));
            $display("known    [%0t] [%s]", k,   $sformatf(f, k));
            $display("default  [%t] [%t]", ax, pz);
            $timeformat(-9, 2, " ns", 12);
            f = "%t";
            $display("[%t] [%s]", ax, $sformatf(f, ax));
            $display("[%t] [%s]", px, $sformatf(f, px));
            $display("[%t] [%s]", k,  $sformatf(f, k));
            $display("[%5t] [%0t] [%-9t]", az, pz, px);
          end
        endmodule
    )");
    CHECK(out == "all x    [x] [x]\n"
                 "some x   [X] [X]\n"
                 "all z    [z] [z]\n"
                 "some z   [Z] [Z]\n"
                 "x and z  [X] [X]\n"
                 "one bit  [x] [x]\n"
                 "signed   [x] [x]\n"
                 "wide     [X] [X]\n"
                 "known    [5000] [5000]\n"
                 "default  [                   x] [                   Z]\n"
                 "[        x ns] [        x ns]\n"
                 "[        X ns] [        X ns]\n"
                 "[     5.00 ns] [     5.00 ns]\n"
                 "[ z ns] [Z ns] [X ns     ]\n");
}

// A %t time whose tick count does not fit 64 bits cannot be shown exactly, and the
// LRM does not say what it means (docs/LRM_NOTES.md, note 40). A constant-format
// real saturated (26cd52aa), but an integral operand wrapped: 2**61 ns over a 1ps
// tick is 2**61 * 1000 ticks, whose low 64 bits are 0, so it printed 0, as did
// every 128-bit operand whose low word is 0, and a runtime format wrapped a huge
// real into a meaningless count where the constant one saturated. Every kind now
// prints the largest count of its sign, 2**63 - 1 ticks, which the renderer shows
// as 9223372036854775808 (the nearest double), and a count in range is exact.
// Oracle: the in-range lines are iverilog 13's text; for the saturated ones it
// prints the exact, unbounded count, so those expectations are the decision.
// `fine` pins the design tick to 1ps under m's 1ns unit.
TEST_CASE("%t of a time beyond 2**63 ticks saturates in a constant and in a runtime format") {
    const std::string out = run_capture(R"(
        `timescale 1ps/1ps
        module fine;
          initial #1 ;
        endmodule
        `timescale 1ns/1ns
        module m;
          fine u();
          string f;
          longint unsigned big_u, in_u;
          longint big_s;
          logic [127:0] w_u, w_in;
          logic signed [127:0] w_s, w_neg;
          int imax;
          real r;
          initial begin
            f = "%0t";
            big_u = 64'd1 << 61;  big_s = -(64'sd1 << 61);
            w_u = 128'd1 << 64;   w_s = -(128'sd1 << 100);
            w_in = 128'd5;        w_neg = -128'sd5;
            in_u = 64'd9000000000000;  imax = 2147483647;
            $display("2**61 unsigned   [%0t] [%s]", big_u, $sformatf(f, big_u));
            $display("-2**61 signed    [%0t] [%s]", big_s, $sformatf(f, big_s));
            $display("2**64 wide       [%0t] [%s]", w_u,   $sformatf(f, w_u));
            $display("-2**100 wide     [%0t] [%s]", w_s,   $sformatf(f, w_s));
            $display("5 wide           [%0t] [%s]", w_in,  $sformatf(f, w_in));
            $display("-5 wide          [%0t] [%s]", w_neg, $sformatf(f, w_neg));
            $display("9e12 unsigned    [%0t] [%s]", in_u,  $sformatf(f, in_u));
            $display("int max          [%0t] [%s]", imax,  $sformatf(f, imax));
            r = 1.0e30;
            $display("real 1e30        [%0t] [%s]", r,     $sformatf(f, r));
            r = -1.0e30;
            $display("real -1e30       [%0t] [%s]", r,     $sformatf(f, r));
          end
        endmodule
    )");
    CHECK(out == "2**61 unsigned   [9223372036854775808] [9223372036854775808]\n"
                 "-2**61 signed    [-9223372036854775808] [-9223372036854775808]\n"
                 "2**64 wide       [9223372036854775808] [9223372036854775808]\n"
                 "-2**100 wide     [-9223372036854775808] [-9223372036854775808]\n"
                 "5 wide           [5000] [5000]\n"
                 "-5 wide          [-5000] [-5000]\n"
                 "9e12 unsigned    [9000000000000000] [9000000000000000]\n"
                 "int max          [2147483647000] [2147483647000]\n"
                 "real 1e30        [9223372036854775808] [9223372036854775808]\n"
                 "real -1e30       [-9223372036854775808] [-9223372036854775808]\n");
}

TEST_CASE("a later $timeformat changes the format mid-simulation") {
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        module m;
            initial begin
                $timeformat(-9, 0, "ns", 0);
                #10 $display("%t", $time);
                $timeformat(-12, 1, "ps", 0);
                #10 $display("%t", $time);
            end
        endmodule
    )");

    CHECK(out == "10ns\n20000.0ps\n");
}

TEST_CASE("repeated instantiation emits distinct process symbols") {
    // Two instances of one module share AST source locations; the backend must
    // name their processes uniquely (by index) or LLVM would reject duplicate
    // symbol definitions. emit() REQUIREs a well-formed module.
    constexpr std::string_view src = R"(
        module counter(input clk, output reg [3:0] cnt);
            always @(posedge clk) cnt <= cnt + 4'd1;
        endmodule
        module top(input clk, output [3:0] a, output [3:0] b);
            counter u0(.clk(clk), .cnt(a));
            counter u1(.clk(clk), .cnt(b));
        endmodule
    )";
    const std::string          ir  = emit(src);

    // Per instance: 1 always block + 1 input-port copy (clk) + 1 output-port copy
    // (cnt). The four port copies are comb-eligible, so they are top's one comb
    // group (`.f4`); the clocked always blocks watch per-instance clk locals and
    // stay separate. 6 processes emit as 2 distinct units: the group in top and the
    // always block in counter. All are suspension-free, so by default they are
    // thunks, the entries of their schedule groups, which sit in the module of
    // their unit: the two counters' always blocks are one entry named by their
    // unit, and the comb group is `top.p0.f4.entry`; under --no-thunk they are
    // coroutine ramps. Definitions only (split emission re-declares cross-module
    // symbols; declarations and calls print without argument names).
    CHECK(count_defs(ir, "@top.", ".entry(ptr %wake") == 1);
    CHECK(count_defs(ir, "@counter.", ".entry(ptr %wake") == 1);
    CHECK(count_substr(ir, ".f4.entry(ptr %wake") == 1);
    const std::string co = emit(src, { .thunk = false });
    // The two counters run one ramp of their unit, named by it.
    CHECK(count_substr(co, "define ptr @top.") == 1);
    CHECK(count_substr(co, "define ptr @counter.") == 1);
    CHECK(count_substr(co, ".f4(ptr %ctx") == 1);
}

// A fused coroutine is ONE function over ONE frame, so unlike a thunk group it
// cannot be split into per-member functions when its members live in different
// instances: a process that is not a thunk fuses only within its own instance.
// The four clocked blocks below share one sensitivity (the interface's clk) and
// belong to two instances.
TEST_CASE("a coroutine fusion group stays inside one instance") {
    SUBCASE("under --no-thunk every group is a coroutine") {
        constexpr std::string_view src = R"(
            interface bus_if; logic clk = 0; endinterface
            module leaf(bus_if b);
                reg [7:0] x = 0, y = 0;
                always @(posedge b.clk) x <= x + 8'd1;
                always @(posedge b.clk) y <= y + 8'd2;
            endmodule
            module top;
                bus_if bus();
                leaf u0(bus);
                leaf u1(bus);
                initial begin
                    #1 bus.clk = 1; #1 bus.clk = 0; #1 bus.clk = 1;
                    #1 $display("%0d %0d %0d %0d", u0.x, u0.y, u1.x, u1.y);
                end
            endmodule
        )";
        const std::string co = emit(src, { .thunk = false });
        CHECK(count_substr(co, ".f4(ptr noalias %ctx") == 0);
        // One fused ramp for the two instances: each runs it with its own record.
        CHECK(count_substr(co, ".f2(ptr %ctx") == 1);
        CHECK(run_capture(src, { .thunk = false }) == "2 4 2 4\n");
        CHECK(run_capture(src) == "2 4 2 4\n");
    }
    SUBCASE("a process that reaches a draw never joins a thunk group") {
        // The draw is reached through a call, so the process is a coroutine
        // even though its body is suspension-free; its draw-free siblings in
        // both instances still fuse with each other.
        constexpr std::string_view src = R"(
            interface bus_if; logic clk = 0; endinterface
            module leaf(bus_if b);
                reg [7:0] r = 0, c = 0;
                function automatic int rnd(); return $urandom; endfunction
                always @(posedge b.clk) r <= rnd();
                always @(posedge b.clk) c <= c + 8'd1;
            endmodule
            module top;
                bus_if bus();
                leaf u0(bus);
                leaf u1(bus);
                initial begin
                    #1 bus.clk = 1; #1 bus.clk = 0; #1 bus.clk = 1;
                    #1 $display("%0d %0d", u0.c, u1.c);
                end
            endmodule
        )";
        const std::string ir = emit(src);
        CHECK(count_substr(ir, ".f4(ptr %state") == 0);
        CHECK(count_substr(ir, ".f2.thunk(ptr %wake") == 1);
        CHECK(run_capture(src) == "2 2\n");
    }
}

// A group spanning instances runs as one function per member, each handed its
// own instance's record: what a member writes of its own instance (a signal
// with waiters, an NBA target, the dump index) must land in THAT instance, and
// what it writes of another instance's (an interface it is connected to) must
// still reach that one. Fused and unfused agree on every line.
TEST_CASE("members of a group spanning instances address their own instance") {
    constexpr std::string_view src = R"(
        interface bus_if; logic clk = 0; endinterface
        interface sig_if; logic [7:0] v = 0; endinterface
        module leaf(bus_if b, sig_if s, input int id);
            reg [7:0] q = 0, n = 0;
            always @(posedge b.clk) begin
                q = q + 8'd1 + id[7:0];       // blocking: wakes this instance's waiter
                n <= n + 8'd1;                // NBA staged in this instance
                s.v = s.v + id[7:0];          // another instance's signal
            end
            always @(q) $display("leaf%0d q=%0d", id, q);
        endmodule
        module top;
            bus_if bus();
            sig_if s0(), s1();
            leaf u0(bus, s0, 1);
            leaf u1(bus, s1, 10);
            initial begin
                #1 bus.clk = 1; #1 bus.clk = 0; #1 bus.clk = 1;
                #1 $display("n %0d %0d v %0d %0d", u0.n, u1.n, s0.v, s1.v);
            end
        endmodule
    )";
    const std::string expected = "leaf1 q=2\nleaf10 q=11\nleaf1 q=4\nleaf10 q=22\nn 2 2 v 2 20\n";
    CHECK(count_substr(emit(src), ".f2.thunk(ptr %wake") == 1);
    CHECK(run_capture(src) == expected);
    CHECK(run_capture(src, { .fuse = false }) == expected);
    CHECK(run_capture(src, { .thunk = false }) == expected);
}

// Every group spanning instances dispatches: whatever its size (there is no
// member cap) and whether or not emission is split into per-definition modules.
// Twenty instances of one block sharing a clock make one twenty-member group,
// run as twenty rows of one function behind one dispatcher; the schedule is
// untouched, so fused, unfused and unsplit runs print the same lines.
TEST_CASE("a group spanning instances dispatches whatever its size and layout") {
    constexpr std::string_view src = R"(
        interface bus_if; logic clk = 0; endinterface
        module leaf(bus_if b, input int id);
            always @(posedge b.clk) $display("%0d", id);
        endmodule
        module top;
            bus_if bus();
            for (genvar i = 0; i < 20; i++) begin : g
                leaf u(bus, i);
            end
            initial begin #1 bus.clk = 1; #1 bus.clk = 0; #1 bus.clk = 1; end
        endmodule
    )";
    const std::string out = run_capture(src);
    CHECK(std::count(out.begin(), out.end(), '\n') == 40);
    CHECK(run_capture(src, { .fuse = false }) == out);
    CHECK(run_capture(src, { .split = false }) == out);
    for (const bool split : { true, false }) {
        const std::string ir = emit(src, { .split = split });
        CHECK(count_substr(ir, ".f20.thunk(ptr %wake") == 1);
        // The twenty instances run one row function of their unit, each with its
        // own record.
        CHECK(count_substr(ir, "(ptr noalias %ctx, ptr %wheel)") == 1);
    }
}

// A group of one row in an instance runs through an entry emitted beside its row
// (emit_unit_entry). Unsplit, the row is in root, so the entry must be too: it was
// emitted into a unit module whatever the gate said, and called root's row from
// there, which the verifier rejects on every such design. Oracle: the gate's
// contract (SimConfig.h), the same output split or not; the lines are LRM 10.4.2
// (the NBA lands after the posedge, `always @(n)` sees each new value once).
TEST_CASE("unsplit emission keeps the entry of an instance's group in the one module") {
    constexpr std::string_view src = R"(
        module leaf(input logic clk);
            int n = 0;
            always @(posedge clk) n <= n + 1;
            always @(n) $display("n=%0d", n);
        endmodule
        module top;
            logic clk = 0;
            leaf u(clk);
            initial begin #1 clk = 1; #1 clk = 0; #1 clk = 1; #1 $finish; end
        endmodule
    )";
    const std::string expected = "n=1\nn=2\n";
    CHECK(run_capture(src) == expected);
    CHECK(run_capture(src, { .split = false }) == expected);
}

// The shared-code verification lowers a group again for its own instance into a
// scratch module and compares. Unsplit, the shared code is root's, so the scratch
// must lower as root does: a root-only form (the ring mask as an immediate, not a
// load of the global) was taken in one and not the other, and the verification
// reported an internal error on every design with two instances of a unit that
// stages a nonblocking write. Oracle: the gate's contract, the same output; the
// values are LRM 10.4.2 (`q` takes the `n` before this posedge's update).
TEST_CASE("unsplit emission verifies the code instances share against root's forms") {
    constexpr std::string_view src = R"(
        module leaf(input logic clk, output int q);
            int n = 0;
            always @(posedge clk) begin n <= n + 1; q <= n; end
        endmodule
        module top;
            logic clk = 0;
            int q0, q1;
            leaf u0(clk, q0);
            leaf u1(clk, q1);
            initial begin #1 clk = 1; #1 clk = 0; #1 clk = 1; #1 $display("%0d %0d", q0, q1); $finish; end
        endmodule
    )";
    const std::string expected = "1 1\n";
    CHECK(run_capture(src, { .verify_shared_code = true }) == expected);
    CHECK(run_capture(src, { .verify_shared_code = true, .split = false }) == expected);
}

// SimulationConfig::verify_shared_code lowers each group again for every
// instance that shares it, into scratch modules, and must leave nothing behind:
// the emitted modules and the run are the same with it on and off. The design
// has what the lowering registers or names besides code: nonblocking blocks, an
// array and a struct, a string constant, a function
// copy and a name per instance (which keep their groups per instance).
TEST_CASE("verifying shared code changes nothing in the emitted modules or the run") {
    constexpr std::string_view src = R"(
        typedef struct { logic [3:0] lo; logic [3:0] hi; } pair_t;
        module child #(parameter int K = 1)(input logic clk, input logic [7:0] d, output logic [7:0] q);
            logic [7:0] x = 0;
            logic [7:0] mem [4];
            pair_t p;
            string s = "";
            function automatic logic [7:0] twice(input logic [7:0] v); return v + v; endfunction
            always @(posedge clk) begin
                x <= x + K;
                mem[x[1:0]] <= x;
                p.lo <= d[3:0];
                p.hi <= p.lo;
                q <= mem[0] + {p.hi, p.lo} + d;
                s = {s, "a"};
            end
            always @(posedge clk) $display("%m %0d %s", twice(x), s);
        endmodule
        module top;
            logic clk = 0;
            logic [7:0] d = 5;
            wire [7:0] qa, qb, qc;
            child #(1) a(clk, d, qa);
            child #(1) b(clk, 8'd9, qb);
            child #(2) c(clk, d, qc);
            always #5 clk = ~clk;
            initial begin #22 $display("%0d %0d %0d", qa, qb, qc); $finish; end
        endmodule
    )";
    for (const bool thunk : { true, false }) {
        CHECK(emit(src, { .thunk = thunk, .verify_shared_code = true }) ==
              emit(src, { .thunk = thunk, .verify_shared_code = false }));
        CHECK(run_capture(src, { .thunk = thunk, .verify_shared_code = true }) ==
              run_capture(src, { .thunk = thunk, .verify_shared_code = false }));
    }
}
// Regression: a single-operand concat ({x}) and a single replication ({1{x}})
// once shifted the accumulator by the full result width, which is poison in LLVM
// (shift >= bitwidth). Replication wraps its operand in a single-element concat,
// so {N{x}} read garbage. Assert the concrete bit pattern.
TEST_CASE("single-element concat and replication produce correct bits") {
    const std::string out = run_capture(R"(
        module top;
            reg [1:0] a;
            initial begin
                a = 2'b10;
                $display("%b %b %b %b", {a}, {1{a}}, {4{a}}, {4{1'b1}});
            end
        endmodule
    )");
    CHECK(out == "10 10 10101010 1111\n");
}

// $random's global stream is the IEEE 1800-2023 Annex N reference PRNG from an
// unseeded start (seed 0), so the sequence is fully determined. It observes the
// stream from its first value no matter what else in this process drew before
// it, because rt_run_init returns the seed to 0 at every run start -- which is
// the property the next test pins. These exact numbers are produced bit-for-bit
// by iverilog as well (verified), which is the point of using the reference PRNG;
// negatives prove the signed return type and the distinct values prove variation.
TEST_CASE("$random yields the deterministic signed-32 stream") {
    const std::string out = run_capture(R"(
        module top;
            integer i;
            initial
                for (i = 0; i < 8; i = i + 1)
                    $display("%0d", $random);
        endmodule
    )");
    CHECK(out ==
          "303379748\n"
          "-1064739199\n"
          "-2071669239\n"
          "-1309649309\n"
          "112818957\n"
          "1189058957\n"
          "-1295874971\n"
          "-1992863214\n");
}

// The unseeded global $random stream restarts from power-on for EVERY design, not
// merely the first one in the process. rt_random mutates the seed in place
// (runtime/Random.cpp) and nothing else writes it, so before the run-start seam
// existed the determinism g_random_seed's comment (runtime/RuntimeInternal.h)
// claims held only for whichever design happened to draw first in a clotho_test
// process -- and the pinned stream above was silently order-dependent. Two designs in one TEST_CASE because that
// is the whole property: run_jit builds a fresh LLJIT per design, but the seed is
// a runtime global that outlives it.
TEST_CASE("the unseeded $random stream restarts at power-on for every design") {
    const std::string src = R"(
        module top;
            initial $display("%0d", $random);
        endmodule
    )";
    const std::string first  = run_capture(src);
    const std::string second = run_capture(src);
    CHECK(first == second);
    // Anchored to the seed-0 head of the reference stream, so this pins "restarts
    // at power-on" rather than the weaker "restarts somewhere consistent".
    CHECK(first == "303379748\n");
}

// A design that ends in `$finish` with processes parked on waits and reports still queued
// leaves nothing for the next design in the process: no stale wake, strobe or deferred
// report reaches it. Wait queues are state of the design's own JIT module, and the
// runtime's observed, deferred and strobe queues and its string storage are returned to
// power-on when a run ends (sim_teardown) and at the start of the next (rt_run_init).
// Oracle: none needed, the second design's output is its own and nothing else.
TEST_CASE("a design left mid-wait by $finish leaves no wake or report for the next design") {
    const std::string left = R"(
        module top;
            event e;
            int   x;
            string s = "a";
            function automatic bit is_b(); return s == "b"; endfunction
            always @(e) $display("stale event");
            initial begin
                fork
                    begin wait (x == 99); $display("stale wait"); end
                    begin wait (is_b()); $display("stale method wait"); end
                join_none
                $strobe("stale strobe");
                assert #0 (x == 1) else $error("stale deferred report");
                $finish;
            end
        endmodule
    )";
    const std::string next = R"(
        module top;
            event e;
            int   x;
            string s = "a";
            function automatic bit is_b(); return s == "b"; endfunction
            always @(e) $display("event %0t", $time);
            initial begin
                fork
                    begin wait (x == 1); $display("wait %0t", $time); end
                    begin wait (is_b()); $display("method wait %0t", $time); end
                join_none
                #1 -> e;
                #1 x = 1;
                #1 s = "b";
                #1 $display("done %0t", $time);
            end
        endmodule
    )";
    run_capture(left);
    CHECK(run_capture(next) == "event 1\nwait 2\nmethod wait 3\ndone 4\n");
    run_capture(left);
    CHECK(run_capture_stderr(next).empty());
}

TEST_CASE("$random lowers to an rt_random call") {
    constexpr std::string_view src = R"(
        module m;
            integer x;
            initial x = $random;
        endmodule
    )";
    const std::string          ir  = emit(src);

    CHECK(ir.find("call i32 @rt_random(") != std::string::npos);
}

// $random(seed) (LRM §20.15.1): the inout `seed` integer carries the whole PRNG
// state, so the draw and the updated seed after each call are both observable.
// These exact numbers (draw and seed, seed initialized to 1) are produced
// bit-for-bit by iverilog (verified), which validates both the reference stream
// off a nonzero seed and the inout write-back.
TEST_CASE("$random(seed) yields the deterministic seeded stream and writes the seed back") {
    const std::string out = run_capture(R"(
        module top;
            integer seed;
            integer i;
            integer x;
            initial begin
                seed = 1;
                for (i = 0; i < 8; i = i + 1) begin
                    x = $random(seed);
                    $display("%0d seed=%0d", x, seed);
                end
            end
        endmodule
    )");
    CHECK(out ==
          "-2147414528 seed=69070\n"
          "-1671855048 seed=475628535\n"
          "1129920902 seed=-1017563188\n"
          "-1374483364 seed=772999773\n"
          "1730349006 seed=-417135238\n"
          "1674352583 seed=-473131853\n"
          "-485282618 seed=1662200408\n"
          "-103324941 seed=2044158073\n");
}

TEST_CASE("$random(seed) lowers to a seeded rt_dist_uniform call") {
    constexpr std::string_view src = R"(
        module m;
            integer seed;
            integer x;
            initial begin
                seed = 7;
                x = $random(seed);
            end
        endmodule
    )";
    const std::string          ir  = emit(src);

    // $random(seed) == rtl_dist_uniform(seed, INT32_MIN, INT32_MAX): it shares
    // the DistCall path, so the runtime crossing is the packed-i64 dist call.
    CHECK(ir.find("call i64 @rt_dist_uniform(") != std::string::npos);
}

// $clog2 (LRM §20.8.1): ceil(log2(arg)), arg unsigned, $clog2(0) == 0. A
// constant argument folds to a literal; here it drives a localparam width and
// direct literal/parameter arguments. Boundary values (exact powers of two vs
// one past) cross-checked against iverilog.
TEST_CASE("$clog2 folds to the ceiling of log2") {
    const std::string out = run_capture(R"(
        module m;
            parameter DEPTH = 129;
            localparam AW = $clog2(DEPTH);
            initial
                $display("%0d %0d %0d %0d %0d %0d %0d",
                         $clog2(0), $clog2(1), $clog2(2), $clog2(3),
                         $clog2(256), $clog2(257), AW);
        endmodule
    )");
    CHECK(out == "0 0 1 2 8 9 8\n");
}

// A non-constant $clog2 argument lowers to a runtime count-leading-zeros. The
// operand's own width bounds the count (a 100-bit vector reaches 100), and the
// argument is treated as unsigned. Boundary and wide values cross-checked
// against iverilog.
TEST_CASE("$clog2 of a non-constant argument counts leading zeros at runtime") {
    const std::string out = run_capture(R"(
        module m;
            logic [7:0]  x;
            logic [15:0] w;
            logic [99:0] big;
            initial begin
                x = 0;    $display("%0d", $clog2(x));
                x = 1;    $display("%0d", $clog2(x));
                x = 5;    $display("%0d", $clog2(x));
                x = 8;    $display("%0d", $clog2(x));
                x = 255;  $display("%0d", $clog2(x));
                w = 256;  $display("%0d", $clog2(w));
                w = 257;  $display("%0d", $clog2(w));
                big = 100'h8000000000000000000000000; $display("%0d", $clog2(big));
                big = 100'h8000000000000000000000001; $display("%0d", $clog2(big));
            end
        endmodule
    )");
    CHECK(out == "0\n0\n3\n3\n8\n8\n9\n99\n100\n");
}

// An x/z bit anywhere in the operand makes the whole 32-bit result X (iverilog
// oracle; the LRM does not define x/z operands for $clog2).
TEST_CASE("$clog2 propagates X when the operand has unknown bits") {
    const std::string out = run_capture(R"(
        module m;
            logic [3:0] n;
            logic [7:0] u;
            initial begin
                n = 4'b001x;      $display("%b", $clog2(n));
                u = 8'bxxxxxxxx;  $display("%b", $clog2(u));
            end
        endmodule
    )");
    CHECK(out == "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
                 "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n");
}

// LRM 20.8.1 says nothing about an argument with an x or z bit. Clotho gives x, as iverilog
// 13 does, wherever the call is evaluated (docs/LRM_NOTES.md, note 53). The run-time
// operand above and the constants below must agree: slang's evaluator folded x to 0
// until patches/slang-clog2-unknown.patch.
TEST_CASE("$clog2 of a constant with an x or z bit is x in a localparam") {
    const std::string out = run_capture(R"(
        module m #(parameter integer D = 8'bxx10_0000);
            localparam integer PX = $clog2(8'bxxxx_xxxx);
            localparam integer PZ = $clog2(4'bz001);
            localparam integer PM = $clog2(100'b1x0);
            localparam integer PD = $clog2(D);
            localparam integer PK = $clog2(8'b0000_0101);
            initial $display("%b %b %b %b %0d", PX, PZ, PM, PD, PK);
        endmodule
    )");
    const std::string x32(32, 'x');
    CHECK(out == x32 + " " + x32 + " " + x32 + " " + x32 + " 3\n");
}

TEST_CASE("$clog2 of a constant with an x or z bit is x in a procedural statement") {
    const std::string out = run_capture(R"(
        module m;
            integer     r;
            int         i;
            logic [3:0] n;
            initial begin
                r = $clog2(4'b1x01);          $display("%b", r);
                i = $clog2(4'b1x01);          $display("%0d", i);
                $display("%b", $clog2(8'bz));
                if ($clog2(4'bx) === 32'bx)   $display("is x");
                n = 4'b1x01;                  $display("%b", $clog2(n) === $clog2(4'b1x01));
                n = 4'b1001;                  $display("%0d", $clog2(n) + $clog2(4'b1001));
            end
        endmodule
    )");
    CHECK(out == std::string(32, 'x') + "\n0\n" + std::string(32, 'x') + "\nis x\n1\n8\n");
}

// An x where the language needs a known number (a width, a range bound, a count) has no
// value to use, so it is an error where the number is needed: the declaration of the
// vector, array or select. It was silently 0, so `[W-1:0]` was a two-bit vector.
TEST_CASE("an x result of $clog2 where a known value is required is an error at the declaration") {
    const auto unknown_at = [](const LowerResult& r, std::string_view line_and_column) {
        const std::string text = r.diagnostic_text();
        return text.find(std::string(line_and_column) + ": error: value must not have any unknown bits") !=
               std::string::npos;
    };
    SUBCASE("a packed width") {
        const LowerResult r = lower_text(R"(
            module m;
                localparam integer W = $clog2(8'bx);
                logic [W-1:0] v;
            endmodule
        )");
        REQUIRE_FALSE(r.ok);
        CHECK(unknown_at(r, ":4:24"));
    }
    SUBCASE("an unpacked range") {
        const LowerResult r = lower_text(R"(
            module m;
                localparam integer AW = $clog2(4'bz1);
                logic [7:0] mem [0:AW-1];
            endmodule
        )");
        REQUIRE_FALSE(r.ok);
        CHECK(unknown_at(r, ":4:36"));
    }
    SUBCASE("a parameter that carries the x into a submodule") {
        const LowerResult r = lower_text(R"(
            module sub #(parameter integer DEPTH = 4);
                localparam integer AW = $clog2(DEPTH);
                logic [AW-1:0] addr;
            endmodule
            module top;
                sub #(.DEPTH(8'bx)) u();
            endmodule
        )");
        REQUIRE_FALSE(r.ok);
        CHECK(unknown_at(r, ":4:24"));
    }
    SUBCASE("a replication count") {
        const LowerResult r = lower_text(R"(
            module m;
                localparam integer N = $clog2(4'bz1);
                logic [3:0] a;
                logic [8:0] r;
                initial r = {N{a}};
            endmodule
        )");
        REQUIRE_FALSE(r.ok);
        CHECK(unknown_at(r, ":6:30"));
    }
    SUBCASE("a known argument is not an error") {
        const LowerResult r = lower_text(R"(
            module m;
                localparam integer W = $clog2(8'b0001_0000);
                logic [W-1:0] v;
            endmodule
        )");
        CHECK(r.ok);
    }
}

TEST_CASE("unsigned divide and modulo truncate toward zero") {
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [7:0] a, b;
                a = 8'd200; b = 8'd3;
                $display("%0d %0d", a / b, a % b);
            end
        endmodule
    )");
    CHECK(out == "66 2\n");
}

TEST_CASE("divide or modulo by zero yields x") {
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [7:0] a, b;
                a = 8'd17; b = 8'd0;
                $display("%0d %0d", a / b, a % b);
            end
        endmodule
    )");
    CHECK(out == "x x\n");
}

TEST_CASE("an unknown operand makes divide and modulo x") {
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [3:0] a, b;
                a = 4'b001x; b = 4'd2;
                $display("%0d %0d", a / b, a % b);
            end
        endmodule
    )");
    CHECK(out == "x x\n");
}

TEST_CASE("signed divide truncates toward zero and modulo takes the dividend sign") {
    const std::string out = run_capture(R"(
        module m;
            initial begin
                int a, b;
                a = -7; b = 2;
                $display("%0d %0d", a / b, a % b);
            end
        endmodule
    )");
    CHECK(out == "-3 -1\n");
}

TEST_CASE("signed INT_MIN divided by -1 wraps instead of trapping") {
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic signed [7:0] a, b;
                a = -128; b = -1;
                $display("%0d %0d", a / b, a % b);
            end
        endmodule
    )");
    // -128 / -1 overflows the 8-bit signed range and wraps back to -128; the
    // remainder is 0.
    CHECK(out == "-128 0\n");
}

TEST_CASE("unsigned power") {
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [15:0] a, b;
                a = 16'd3; b = 16'd4;
                $display("%0d", a ** b);
            end
        endmodule
    )");
    CHECK(out == "81\n");
}

TEST_CASE("power wraps to the result width and handles the exponent corners") {
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [7:0] a, e, z;
                a = 8'd2; e = 8'd10; z = 8'd0;
                $display("%0d %0d %0d", a ** e, a ** z, z ** e);
            end
        endmodule
    )");
    // 2**10 = 1024 = 0 mod 256; 2**0 = 1; 0**10 = 0.
    CHECK(out == "0 1 0\n");
}

TEST_CASE("an unknown operand makes power x") {
    const std::string out = run_capture(R"(
        module m;
            initial begin
                logic [7:0] a, b;
                a = 8'b0000_001x; b = 8'd3;
                $display("%0d", a ** b);
            end
        endmodule
    )");
    CHECK(out == "x\n");
}

// Wide (>64-bit) multiply, divide, modulo and power compute correctly. The
// result of each is compared against a hand-computed wide literal so the check
// only ever $displays a 1-bit value (the >64-bit display path is loud-fail).
TEST_CASE("wide multiply, divide, modulo, power produce correct values") {
    // 10^12 * 10^12 = 10^24, which exceeds 64 bits and fits in 100.
    CHECK(run_capture(R"(module m; initial begin
        logic [99:0] a, b, c;
        a = 100'd1000000000000; b = 100'd1000000000000;
        c = a * b;
        $display("%0d", c == 100'd1000000000000000000000000);
    end endmodule)") == "1\n");

    CHECK(run_capture(R"(module m; initial begin
        logic [99:0] a, b, c;
        a = 100'd1000000000000000000000000; b = 100'd1000000000000;
        c = a / b;
        $display("%0d", c == 100'd1000000000000);
    end endmodule)") == "1\n");

    CHECK(run_capture(R"(module m; initial begin
        logic [99:0] a, b, c;
        a = 100'd1000000000000000000000007; b = 100'd10;
        c = a % b;
        $display("%0d", c == 100'd7);
    end endmodule)") == "1\n");

    // 2 ** 70 = 1180591620717411303424, also > 64 bits.
    CHECK(run_capture(R"(module m; initial begin
        logic [99:0] a, c; logic [7:0] e;
        a = 100'd2; e = 8'd70;
        c = a ** e;
        $display("%0d", c == 100'd1180591620717411303424);
    end endmodule)") == "1\n");
}

// The compiler-rt/libgcc libcalls (__multi3 / __udivti3 / __umodti3) must
// resolve and execute in the JIT. $random operands are opaque to the optimizer,
// so these multiplies/divides/mods run at runtime rather than constant-folding —
// if the builtins were unresolved the JIT lookup would fail and produce no
// output. Each design asserts a value-independent identity, so the result is 1
// regardless of the drawn operands.
TEST_CASE("wide arithmetic libcalls resolve and run in the JIT") {
    // a*b fits in 100 bits (operands <= 48 bits), so (a*b)/b == a and (a*b)%b == 0.
    CHECK(run_capture(R"(module m; initial begin
        logic [31:0] r0, r1, r2, r3;
        logic [99:0] a, b, c;
        r0 = $random; r1 = $random; r2 = $random; r3 = $random;
        a = {r0[15:0], r1};
        b = {r2[15:0], r3} | 100'd1;
        c = a * b;
        $display("%0d", (c / b == a) && (c % b == 100'd0));
    end endmodule)") == "1\n");

    // Wide power at runtime: base 0..15, exponent runtime, so base**(e+1) fits in
    // 100 bits and equals (base**e) * base.
    CHECK(run_capture(R"(module m; initial begin
        logic [7:0] rb, re; logic [99:0] base;
        rb = $random; re = $random;
        base = rb & 8'hF;
        re = re & 8'h7;
        $display("%0d", (base ** (re + 8'd1)) == ((base ** re) * base));
    end endmodule)") == "1\n");
}

// x86-64 Windows divides i128 through __udivti3, called by its own lowering
// (LowerWin64_i128OP), which needs the libcall tables the code generation pipeline
// registers; without them instruction selection crashed. The object is generated
// for that target on any x86-64 host (only the native target is registered).
TEST_CASE("code generation for x86-64 Windows calls __udivti3 for i128 division") {
    llvm::Triple triple("x86_64-w64-windows-gnu");
    if (llvm::Triple(llvm::sys::getProcessTriple()).getArch() != triple.getArch()) {
        return;
    }
    llvm::InitializeNativeTarget();
    llvm::InitializeNativeTargetAsmPrinter();
    std::string error;
    const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple, error);
    REQUIRE_MESSAGE(target != nullptr, error);
    std::unique_ptr<llvm::TargetMachine> tm(
      target->createTargetMachine(triple, "", "", {}, llvm::Reloc::PIC_, std::nullopt, llvm::CodeGenOptLevel::None));
    llvm::LLVMContext ctx;
    llvm::Module      m("f", ctx);
    m.setTargetTriple(triple);
    m.setDataLayout(tm->createDataLayout());
    llvm::Type* const i128 = llvm::Type::getInt128Ty(ctx);
    llvm::Function*   f    = llvm::Function::Create(
      llvm::FunctionType::get(i128, { i128, i128 }, false), llvm::GlobalValue::ExternalLinkage, "f", m);
    llvm::IRBuilder<> b(llvm::BasicBlock::Create(ctx, "entry", f));
    b.CreateRet(b.CreateUDiv(f->getArg(0), f->getArg(1)));
    auto object = ir::generate_object(m, *tm);
    REQUIRE_MESSAGE(static_cast<bool>(object), llvm::toString(object.takeError()));
    auto file = llvm::object::ObjectFile::createObjectFile(
      llvm::MemoryBufferRef(llvm::StringRef(object->data(), object->size()), "f.obj"));
    REQUIRE_MESSAGE(static_cast<bool>(file), llvm::toString(file.takeError()));
    bool calls_udivti3 = false;
    for (const llvm::object::SymbolRef& sym : (*file)->symbols()) {
        auto name = sym.getName();
        calls_udivti3 |= name && *name == "__udivti3";
    }
    CHECK(calls_udivti3);
}

// Signed power now lowers (LRM Table 11-4); it must emit, not reject. Behavior is
// covered by the Table 11-4 test above.
TEST_CASE("signed power lowers to valid IR") {
    const LowerResult r =
      lower_text(R"(module m; initial begin int a, b, c; a = 2; b = 3; c = a ** b; end endmodule)");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    std::string              text;
    llvm::raw_string_ostream os(text);
    CHECK(ir::emit_llvm(*r.module, os));
}

// Multiple top-level modules are each implicitly instantiated once and
// flattened into the one design, sharing the global timeline (LRM 3.11, 23.3.1).
TEST_CASE("multiple top-level modules each elaborate into the design") {
    const std::string out = run_capture(R"(
        module a;
            initial $display("a");
        endmodule
        module b;
            initial $display("b");
        endmodule
    )");
    // Both tops run; time-zero ordering across tops is nondeterministic (LRM
    // 4.7), so accept either interleaving.
    CHECK((out == "a\nb\n" || out == "b\na\n"));
}

// Same-named signals in separate tops must not collide: each top's instance
// name prefixes its flattened paths, and signals resolve by handle regardless.
// Reused-definition instances: nonblocking assignment through the per-instance
// shadow bases and def-relative block registration (module-dedup prep). A
// design whose every NBA target lives in a reused definition exercises the
// instance shadow path with no root shadow-base consumer at all — the shape
// that once crashed when the per-instance base stores were guarded on the
// (never-created) root base. Values pinned against iverilog.
TEST_CASE("nonblocking assignment across reused module instances") {
    const std::string out = run_capture(R"(
        module leaf(input wire clk, input wire [7:0] d, output reg [7:0] q, output reg [7:0] r);
            initial begin q = 8'h5a; r = 8'ha5; end
            always @(posedge clk) begin q <= d + q; r <= q ^ d; end
        endmodule
        module top;
            reg clk = 0; reg [7:0] d = 1;
            wire [7:0] q0, r0, q1, r1, q2, r2;
            leaf l0(clk, d, q0, r0);
            leaf l1(clk, q0, q1, r1);
            leaf l2(clk, r1, q2, r2);
            initial begin
                repeat (200) begin #5 clk = ~clk; d = d + 3; end
                $display("%h %h %h %h %h %h", q0, r0, q1, r1, q2, r2);
            end
        endmodule
    )");
    CHECK(out == "ee ce b2 82 d3 a3\n");
}

// Body sharing across twin instances (share_twin_groups) must not change
// behavior: the same reused-instance design runs byte-identically with
// sharing disabled. Default config runs WITH sharing; the pinned expected
// value above already covers that side.
TEST_CASE("reused module instances: dedup off matches dedup on") {
    const char* src = R"(
        module leaf(input wire clk, input wire [7:0] d, output reg [7:0] q, output reg [7:0] r);
            initial begin q = 8'h5a; r = 8'ha5; end
            always @(posedge clk) begin q <= d + q; r <= q ^ d; end
        endmodule
        module top;
            reg clk = 0; reg [7:0] d = 1;
            wire [7:0] q0, r0, q1, r1, q2, r2;
            leaf l0(clk, d, q0, r0);
            leaf l1(clk, q0, q1, r1);
            leaf l2(clk, r1, q2, r2);
            initial begin
                repeat (200) begin #5 clk = ~clk; d = d + 3; end
                $display("%h %h %h %h %h %h", q0, r0, q1, r1, q2, r2);
            end
        endmodule
    )";
    const std::string on  = run_capture(src);
    const std::string off = run_capture(src, { .dedup = false });
    CHECK(on == "ee ce b2 82 d3 a3\n");
    CHECK(off == on);
}

TEST_CASE("identically named signals in separate tops stay independent") {
    const std::string out = run_capture(R"(
        module a;
            reg [7:0] x;
            initial begin x = 8'd10; $display("%0d", x); end
        endmodule
        module b;
            reg [7:0] x;
            initial begin x = 8'd20; $display("%0d", x); end
        endmodule
    )");
    CHECK((out == "10\n20\n" || out == "20\n10\n"));
}

// -- Unpacked arrays (memories) --

// Element-addressed storage: blocking writes then reads round-trip per element.
TEST_CASE("unpacked array blocking write and read") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:3];
            integer i;
            initial begin
                for (i = 0; i < 4; i = i + 1) mem[i] = i * 16 + 1;
                for (i = 0; i < 4; i = i + 1) $display("%0d", mem[i]);
            end
        endmodule
    )");
    CHECK(out == "1\n17\n33\n49\n");
}

// Per-element continuous drivers on an unpacked net array (LRM 6.6.1): each
// element is an independent single-driver, so the values are the per-element
// assigns, not a last-write-wins collision. Matches iverilog.
TEST_CASE("unpacked net array driven one element at a time") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] a, b;
            wire [7:0] mem [0:3];
            assign mem[0] = a;
            assign mem[1] = b;
            assign mem[2] = a ^ b;
            initial begin
                a = 8'h0A; b = 8'h05;
                #1 $display("%h %h %h", mem[0], mem[1], mem[2]);
            end
        endmodule
    )");
    CHECK(out == "0a 05 0f\n");
}

// A nested select indexes a bit / part of an element: mem[i][bit] and a
// read-modify-write part-select mem[i][3:0].
TEST_CASE("unpacked array element bit- and part-select") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:3];
            initial begin
                mem[2] = 8'h21;
                $display("%b", mem[2][7]);
                $display("%b", mem[2][0]);
                mem[2][3:0] = 4'h0;
                $display("%0h", mem[2]);
            end
        endmodule
    )");
    CHECK(out == "0\n1\n20\n");
}

// A descending element range [3:0] maps indices to storage by declared
// direction; element selects must honour it.
TEST_CASE("unpacked array descending index range") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [3:0];
            initial begin
                mem[3] = 8'd9;
                mem[0] = 8'd1;
                $display("%0d %0d", mem[3], mem[0]);
            end
        endmodule
    )");
    CHECK(out == "9 1\n");
}

// Multidimensional unpacked arrays nest: mem[a][b] accumulates a byte offset
// across both dimensions.
TEST_CASE("multidimensional unpacked array") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] md [0:1][0:1];
            initial begin
                md[0][0] = 8'd10; md[0][1] = 8'd20;
                md[1][0] = 8'd30; md[1][1] = 8'd40;
                $display("%0d %0d %0d %0d", md[0][0], md[0][1], md[1][0], md[1][1]);
            end
        endmodule
    )");
    CHECK(out == "10 20 30 40\n");
}

// A 4-state memory reads X at power-on, before any element is written.
TEST_CASE("unpacked array elements power on to X") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:3];
            initial $display("%b", mem[1]);
        endmodule
    )");
    CHECK(out == "xxxxxxxx\n");
}

// A dynamically-computed index reads back the element written at that index.
TEST_CASE("unpacked array dynamic index round-trip") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:255];
            integer i;
            initial begin
                for (i = 0; i < 256; i = i + 1) mem[i] = i[7:0];
                $display("%0d", mem[200]);
            end
        endmodule
    )");
    CHECK(out == "200\n");
}

// Efficiency: a large memory must be element-addressed. Element access loads an
// element-width word (i16 for logic[7:0]) via a dynamic GEP; it must NOT
// materialize an array-width integer (here 256*8*2 = i4096) for a single access.
TEST_CASE("large memory uses element-addressed access, not array-width integers") {
    const std::string ir = emit(R"(
        module top;
            logic [7:0] mem [0:255];
            integer i;
            initial begin
                for (i = 0; i < 256; i = i + 1) mem[i] = i[7:0];
                $display("%0d", mem[200]);
            end
        endmodule
    )");
    CHECK(ir.find("i4096") == std::string::npos);
    CHECK(ir.find("i2048") == std::string::npos);
    CHECK(ir.find("getelementptr") != std::string::npos);
}

// -- Unpacked array nonblocking writes (synchronous memories, phase 2) --

// A clocked write commits in the NBA region, so a same-edge read sees the old
// value and the next edge sees the committed one.
TEST_CASE("synchronous memory write defers to the NBA region") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:3];
            logic clk;
            integer i;
            initial begin
                clk = 0;
                for (i = 0; i < 4; i = i + 1) mem[i] = 0;
                for (i = 0; i < 6; i = i + 1) #5 clk = ~clk;
            end
            always @(posedge clk) mem[1] <= mem[1] + 8'd10;
            always @(posedge clk) $display("%0d", mem[1]);
        endmodule
    )");
    // Each posedge: the reader sees the pre-commit value, then mem[1] += 10.
    CHECK(out == "0\n10\n20\n");
}

// Nonblocking writes sample every RHS before any commit, so a paired swap
// exchanges two elements.
TEST_CASE("nonblocking element writes sample RHS before commit (swap)") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:1];
            logic clk;
            initial begin
                clk = 0;
                mem[0] = 8'd1; mem[1] = 8'd2;
                #5 clk = 1;
                #5 $display("%0d %0d", mem[0], mem[1]);
            end
            always @(posedge clk) begin
                mem[0] <= mem[1];
                mem[1] <= mem[0];
            end
        endmodule
    )");
    CHECK(out == "2 1\n");
}

// A loop issues many element NBAs in one instant; all commit.
TEST_CASE("a loop of element nonblocking writes all commit") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:3];
            logic clk;
            integer i;
            initial begin
                clk = 0;
                for (i = 0; i < 4; i = i + 1) mem[i] = i;
                #5 clk = 1;
                #5 $display("%0d %0d %0d %0d", mem[0], mem[1], mem[2], mem[3]);
            end
            always @(posedge clk)
                for (i = 0; i < 4; i = i + 1) mem[i] <= mem[i] + 8'd100;
        endmodule
    )");
    CHECK(out == "100 101 102 103\n");
}

// A nonblocking write to a part-select of an element merges only those bits at
// commit, preserving the rest.
TEST_CASE("nonblocking part-select write to an element merges at commit") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:1];
            logic clk;
            initial begin
                clk = 0;
                mem[1] = 8'h2A;
                #5 clk = 1;
                #5 $display("%0h", mem[1]);
            end
            always @(posedge clk) mem[1][3:0] <= 4'h7;
        endmodule
    )");
    CHECK(out == "27\n");
}

// A combinational read port (sensitive to the whole memory) re-evaluates after a
// nonblocking element write commits.
TEST_CASE("combinational read port wakes after a nonblocking memory write") {
    const std::string out = run_capture(R"(
        module top;
            logic [7:0] mem [0:3];
            logic [7:0] q;
            logic [1:0] raddr;
            logic clk;
            assign q = mem[raddr];
            initial begin
                clk = 0;
                raddr = 0;
                mem[0] = 8'd11;
                #1 $display("%0d", q);
                #5 clk = 1;
                #5 $display("%0d", q);
            end
            always @(posedge clk) mem[0] <= 8'd55;
        endmodule
    )");
    CHECK(out == "11\n55\n");
}

// A top with submodules elaborates alongside a flat top; events on both tops
// advance on the one shared wheel.
TEST_CASE("multiple tops share one timeline") {
    const std::string out = run_capture(R"(
        module a;
            initial begin #5 $display("a@%0d", $time); end
        endmodule
        module b;
            initial begin #10 $display("b@%0d", $time); end
        endmodule
    )");
    CHECK(out == "a@5\nb@10\n");
}

// Concatenation as an assignment target (LRM 11.4.12): the RHS bits partition
// across the operands, leftmost taking the most-significant slice.
TEST_CASE("concatenation lvalue distributes the RHS bits") {
    // Plain split: hi gets the high nibble, lo the low nibble.
    CHECK(run_capture(R"(
        module m;
            logic [3:0] hi, lo;
            initial begin {hi, lo} = 8'hAB; $display("%h%h", hi, lo); end
        endmodule
    )") == "ab\n");

    // Non-contiguous slices of one reg: a nibble swap, the canonical picorv32
    // immediate-swizzle shape.
    CHECK(run_capture(R"(
        module m;
            logic [7:0] r;
            initial begin {r[3:0], r[7:4]} = 8'hAB; $display("%h", r); end
        endmodule
    )") == "ba\n");

    // Uneven widths plus X distribution: each operand keeps the X bits of its slice.
    CHECK(run_capture(R"(
        module m;
            logic x; logic [1:0] y; logic z;
            initial begin {x, y, z} = 4'b10x1; $display("%b%b%b", x, y, z); end
        endmodule
    )") == "10x1\n");
}

// Nonblocking concat assignment samples the RHS once and commits each slice in
// the NBA region; the values are visible after the time step.
TEST_CASE("concatenation lvalue works for nonblocking assignment") {
    CHECK(run_capture(R"(
        module m;
            logic [3:0] hi, lo;
            initial begin {hi, lo} <= 8'hC3; #1 $display("%h%h", hi, lo); end
        endmodule
    )") == "c3\n");
}

// A concatenation operand may itself be a concatenation; the slice recurses.
TEST_CASE("nested concatenation lvalue recurses") {
    CHECK(run_capture(R"(
        module m;
            logic [1:0] a, b; logic [3:0] c;
            initial begin { {a, b}, c } = 8'hD7; $display("%h%h%h", a, b, c); end
        endmodule
    )") == "317\n");
}

// The picorv32 RISC-V J-immediate swizzle (picorv32.v:880): one assignment
// scatters a sign-extended source across non-contiguous fields of one register.
// Reference output cross-checked against iverilog.
TEST_CASE("concatenation lvalue lowers the picorv32 J-immediate swizzle") {
    CHECK(run_capture(R"(
        module m;
            reg [31:0] decoded_imm_j;
            initial begin
                { decoded_imm_j[31:20], decoded_imm_j[10:1], decoded_imm_j[11],
                  decoded_imm_j[19:12], decoded_imm_j[0] } = $signed({20'hABCDE, 1'b0});
                $display("%h", decoded_imm_j);
            end
        endmodule
    )") == "fffde2bc\n");
}

// Indexed part-selects with a runtime base (`[i +: w]` / `[i -: w]`) lower to a
// variable shift + mask over the existing dynamic-offset lvalue path. Read and
// write, both directions; cross-checked against iverilog.
TEST_CASE("dynamic indexed part-select read and write") {
    const std::string out = run_capture(R"(
        module m;
            reg [31:0] x;
            reg [7:0]  r;
            integer i;
            initial begin
                x = 32'hAABBCCDD;
                for (i = 0; i < 4; i = i + 1) begin
                    r = x[i*8 +: 8];
                    $display("up%0d=%02x", i, r);
                end
                $display("dn=%02x", x[31 -: 8]);
                for (i = 0; i < 4; i = i + 1)
                    x[i*8 +: 8] = i;
                $display("wr=%08x", x);
                x = 32'h0;
                x[15 -: 8] = 8'hEF;
                $display("wrdn=%08x", x);
            end
        endmodule
    )");
    CHECK(out == "up0=dd\nup1=cc\nup2=bb\nup3=aa\ndn=aa\nwr=03020100\nwrdn=0000ef00\n");
}

// The picorv32 fast-multiplier carry chain: a runtime-base indexed part-select on
// both sides of an assignment inside a bounded procedural loop (picorv32.v:2264).
// A constant CARRY_CHAIN keeps the loop unrollable so the selects fold, but the
// frontend lowers them dynamically regardless.
TEST_CASE("dynamic part-select carry-chain accumulate") {
    const std::string out = run_capture(R"(
        module m;
            localparam CARRY_CHAIN = 4;
            reg [15:0] a, b_, sum;
            integer j;
            initial begin
                a = 16'h1234; b_ = 16'h5678; sum = 0;
                for (j = 0; j < 16; j = j + CARRY_CHAIN)
                    sum[j +: CARRY_CHAIN] = a[j +: CARRY_CHAIN] + b_[j +: CARRY_CHAIN];
                $display("%04x", sum);
            end
        endmodule
    )");
    CHECK(out == "68ac\n");
}

// A module variable's declaration initializer (LRM 6.8) sets the value at time
// zero, before any procedure runs; it is not dropped (regression) nor modeled as
// a continuous assignment. Reading it from an initial block sees the value.
TEST_CASE("module variable declaration initializers apply at time zero") {
    const std::string out = run_capture(R"(
        module m;
            reg [7:0] v = 8'hA5;
            int n = 42;
            initial $display("%h %0d", v, n);
        endmodule
    )");
    CHECK(out == "a5 42\n");
}

// The core decl-initializer-vs-edge bug: a clock with a declaration initializer
// (`reg clk = 0`) must start at 0 so the toggling `always` produces real posedges.
// Before the fix clk stayed X, ~X stayed X, and the posedge block never fired. The
// clock is driven from an initial (bounded) so the design drains without $finish.
TEST_CASE("declaration-initialized clock produces posedges") {
    const std::string out = run_capture(R"(
        module m;
            reg clk = 0;
            always @(posedge clk) $display("posedge %0d", $time);
            initial repeat (6) #5 clk = ~clk;
        endmodule
    )");
    CHECK(out == "posedge 5\nposedge 15\nposedge 25\n");
}

// Declaration initializers must apply even when the design has more than one top
// module (regression). finalize_preinit ran only for a top with an empty prefix,
// but a multi-top design prefixes every top with "<name>.", so the pre-init
// process was never emitted and every initializer was dropped. This is the
// picorv32 AXI-testbench stall: unreferenced tops (picorv32_wb, ...) made the
// design multi-top, so axi4_memory's `async_axi_transaction = ~0` came up X.
TEST_CASE("declaration initializers apply with multiple top modules") {
    const std::string out = run_capture(R"(
        module other;
        endmodule
        module m;
            reg [4:0] x = ~0;
            initial $display("%b", x);
        endmodule
    )");
    CHECK(out == "11111\n");
}

// A declaration initializer must propagate to continuously-active consumers at
// time zero (regression). A continuous assign / port copy / always_comb subscribes
// to its sources but is event-driven; when a source is written only by the
// non-servicing pre-init pass it generates no edge, so the consumer must instead
// self-start (run once at time zero, LRM 10.3 / 9.2.2.2). Before the fix `y` and
// the child's reset input stayed X, which is what left the native picorv32 core in
// reset with mem_valid = X. Covers a continuous assign, a module-port copy, and the
// posedge reset that reads the copied value.
TEST_CASE("declaration initializers propagate to continuous consumers at time zero") {
    const std::string out = run_capture(R"(
        module dut(input clk, input rstn, output reg valid);
            always @(posedge clk) valid <= rstn ? 1'b1 : 1'b0;
        endmodule
        module m;
            reg  en = 0;
            wire y = en;                 // continuous assign of a decl-init reg
            reg  rstn = 0;               // reaches dut through a port copy
            reg  clk = 0;
            wire dvalid;
            dut u(.clk(clk), .rstn(rstn), .valid(dvalid));
            always #5 clk = ~clk;
            initial begin
                #12 $display("y=%b dvalid=%b", y, dvalid);
                $finish;
            end
        endmodule
    )");
    CHECK(out == "y=0 dvalid=0\n");
}

// An initializer on a variable output port (`output logic x = 1`, ANSI or
// non-ANSI) is the declaration initializer of the variable the port declares:
// LRM 23.2.2.2 (Syntax 23-4, footnote 2) forbids it only on a port that is not a
// variable output port, and 6.8 sets it before any procedure starts. The port
// connection then carries the value out. Expected values from the LRM; iverilog
// 13 prints the same (it leaves a net array connected to the array port at x, so
// the unpacked array is read inside the child).
TEST_CASE("an output variable port's initializer sets the variable at time zero") {
    const std::string out = run_capture(R"(
        module a_logic(output logic [7:0] x = 8'd1);
            initial $display("inside x=%0d", x);
        endmodule
        module a_reg(output reg r = 1'b1);
        endmodule
        module a_int(output int i = 7);
        endmodule
        module a_list(output reg [31:0] p = 1, q = 2);
        endmodule
        module a_arr(output logic [3:0] arr [0:1] = '{4'h3, 4'h5});
        endmodule
        module n_reg(x);
            output reg [7:0] x = 8'd7;
        endmodule
        module top;
            wire [7:0] w1;
            wire       w2;
            int        v3;
            wire [31:0] w4, w5;
            wire [7:0] w6;
            logic [3:0] parr [0:1];
            a_logic u1(w1);
            a_reg   u2(w2);
            a_int   u3(v3);
            a_list  u4(w4, w5);
            a_arr   u5(parr);
            n_reg   u6(w6);
            initial #1 begin
                $display("w1=%0d w2=%b v3=%0d u2.r=%b", w1, w2, v3, u2.r);
                $display("w4=%0d w5=%0d u5.arr=%0d,%0d w6=%0d", w4, w5, u5.arr[0], u5.arr[1], w6);
            end
        endmodule
    )");
    CHECK(out == "inside x=1\n"
                 "w1=1 w2=1 v3=7 u2.r=1\n"
                 "w4=1 w5=2 u5.arr=3,5 w6=7\n");
}

// `always @*` sensitivity includes signals both read and written by the block
// (LRM 9.4.2.2 excludes only identifiers appearing solely as lvalues), unlike
// always_comb's written-exclusion (9.2.2.2.1 b, legal there only because of the
// single-writer rule). Regression: `a` was subtracted from the @* list, so the
// external `a = 100` write at t=1 never re-triggered the block and `y` stayed 0.
// Expected output matches iverilog.
TEST_CASE("always @* re-triggers on external writes to read+written signals") {
    const std::string out = run_capture(R"(
        module m;
            integer a, b, d, y;
            always @* begin
                if (b > 0) a = b;
                y = a + d;
            end
            initial begin
                b = 0; d = 7; a = 0;
                #1 a = 100;
                #1 $display("y=%0d", y);
                #1 b = 5;
                #1 $display("y=%0d", y);
                $finish;
            end
        endmodule
    )");
    CHECK(out == "y=107\ny=12\n");
}

// A net declaration assignment (`wire w = a & b`) is a continuous assignment
// (LRM 6.7.1), re-evaluated when its source changes — not a one-shot init and not
// silently dropped (regression: it previously left the net at X).
TEST_CASE("net declaration assignment is continuous") {
    const std::string out = run_capture(R"(
        module m;
            logic a, b;
            wire w = a & b;
            initial begin
                a = 1; b = 0; #1 $display("%b", w);
                b = 1;        #1 $display("%b", w);
            end
        endmodule
    )");
    CHECK(out == "0\n1\n");
}

// Write `text` to `path` for a $readmem test, replacing any existing file.
// Binary: a text-mode stream rewrites \n as \r\n on Windows, and these fixtures
// are compared byte-for-byte against what the design reads back.
void write_file(const char* path, std::string_view text) {
    std::FILE* f = std::fopen(path, "wb");
    REQUIRE(f != nullptr);
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
}

// `source` with every `token` replaced by `path`: the file a test wrote, named in the
// design that reads it.
std::string with_path(std::string source, std::string_view token, std::string_view path) {
    for (size_t at = source.find(token); at != std::string::npos; at = source.find(token, at + path.size())) {
        source.replace(at, token.size(), path);
    }
    return source;
}

// $readmemh fills the memory from the file, honoring @address jumps and skipping
// // and /* */ comments; untouched words keep their X startup value (LRM §21.4).
// Cross-checked against Icarus Verilog.
TEST_CASE("$readmemh loads a memory with @address and comments") {
    const char* path = "clotho_readmemh_test.hex";
    write_file(path, "// header comment\nDEADBEEF 01234567\n@4 /* jump */ AABBCCDD\n");
    const std::string src = std::string(R"(
        module m;
            reg [31:0] mem [0:5];
            integer k;
            initial begin
                $readmemh(")") + path + R"(", mem);
                for (k = 0; k < 6; k = k + 1) $display("%08x", mem[k]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "deadbeef\n01234567\nxxxxxxxx\nxxxxxxxx\naabbccdd\nxxxxxxxx\n");
    std::remove(path);
}

// A $readmem load is a write of the memory, so it wakes the memory's waiters: an
// always_comb reading an element, an @ on an element and a level wait (LRM 9.4.2).
// A load that changes nothing wakes nobody. Matches Icarus Verilog.
TEST_CASE("$readmemh wakes the memory's waiters only when it changes it") {
    const char* path = "clotho_readmem_wake_test.hex";
    write_file(path, "11 22 33\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] mem [0:2];
            logic [7:0] y;
            integer at0 = -1, again0 = -1, at2 = -1;
            always_comb y = mem[1];
            initial begin
                @(mem[0]) at0 = $time;
                @(mem[0]) again0 = $time;
            end
            initial begin
                wait (mem[2] == 8'h33) at2 = $time;
            end
            initial begin
                #5 $readmemh(")") + path + R"(", mem);
                #1 $display("y=%h at0=%0d at2=%0d", y, at0, at2);
                $readmemh(")" + path + R"(", mem);
                #1 $display("again0=%0d", again0);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "y=22 at0=5 at2=5\nagain0=-1\n");
    std::remove(path);
}

// $readmemb parses binary digits and x/z; a runtime-string filename (a reg holding
// packed ASCII, the picorv32 pattern) resolves to the path at run time.
TEST_CASE("$readmemb parses x/z and a runtime-string filename") {
    const char* path = "clotho_readmemb_test.bin";
    write_file(path, "1010xx01\nzzzz0000\n");
    const std::string src = std::string(R"(
        module m;
            reg [7:0] mem [0:2];
            reg [255:0] fname;
            initial begin
                fname = ")") + path + R"(";
                $readmemb(fname, mem);
                $display("%b %b %b", mem[0], mem[1], mem[2]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1010xx01 zzzz0000 xxxxxxxx\n");
    std::remove(path);
}

// A string-variable filename (LRM §21.4: the filename may be a string data type)
// resolves through the rt_string handle at run time; the bytes are in natural
// order, unlike the reversed packed-ASCII form. Cross-checked against Icarus
// Verilog. Regression: this previously crashed the compiler (null value plane).
TEST_CASE("$readmemh accepts a string-variable filename") {
    const char* path = "clotho_readmemh_strvar_test.hex";
    write_file(path, "de ad be ef\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] mem [0:3];
            string fname;
            initial begin
                fname = ")") + path + R"(";
                $readmemh(fname, mem);
                $display("%h %h %h %h", mem[0], mem[1], mem[2], mem[3]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "de ad be ef\n");
    std::remove(path);
}

// A string-expression filename (a concatenation) is also legal per LRM §21.4:
// "The filename is an expression that is a string literal, string data type, or
// an integral data type". Cross-checked against Icarus Verilog.
TEST_CASE("$readmemh accepts a string-expression filename") {
    const char* path = "clotho_readmemh_strexpr_test.hex";
    write_file(path, "12 34\n");
    const std::string src = R"(
        module m;
            logic [7:0] mem [0:1];
            string base;
            initial begin
                base = "clotho_readmemh_strexpr_test";
                $readmemh({base, ".hex"}, mem);
                $display("%h %h", mem[0], mem[1]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "12 34\n");
    std::remove(path);
}

// A memory whose elements are wider than 64 bits: rt_readmem assembles each
// value across multiple words (the <= 64-bit path stays scalar). Read back
// through 64-bit part-selects. Cross-checked against Icarus Verilog, including
// x/z nibbles, a short (zero-extended) token, and an untouched element.
TEST_CASE("$readmemh into a memory with elements wider than 64 bits") {
    const char* path = "clotho_readmemh_wide_test.hex";
    write_file(path,
               "DEADBEEFCAFEBABE0123456789ABCDEF\n"
               "FEDCBA9876543210zzzzzzzzxxxxxxxx\n"
               "00000000000000000000000000000042\n");
    const std::string src = std::string(R"(
        module m;
            reg [127:0] mem [0:3];
            integer k;
            initial begin
                $readmemh(")") + path + R"(", mem);
                for (k = 0; k < 4; k = k + 1)
                    $display("%h_%h", mem[k][127:64], mem[k][63:0]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "deadbeefcafebabe_0123456789abcdef\n"
                              "fedcba9876543210_zzzzzzzzxxxxxxxx\n"
                              "0000000000000000_0000000000000042\n"
                              "xxxxxxxxxxxxxxxx_xxxxxxxxxxxxxxxx\n");
    std::remove(path);
}

// A 2-state (narrow) wide memory stores only the iW value word; x/z read as 0
// (LRM 6.3.1). Cross-checked against Icarus Verilog.
TEST_CASE("$readmemh into a 2-state memory with elements wider than 64 bits") {
    const char* path = "clotho_readmemh_wide2s_test.hex";
    write_file(path, "DEADBEEFCAFEBABE0123456789ABCDEF\n0000000000000000000000000000002A\n");
    const std::string src = std::string(R"(
        module m;
            bit [127:0] mem [0:1];
            integer k;
            initial begin
                $readmemh(")") + path + R"(", mem);
                for (k = 0; k < 2; k = k + 1)
                    $display("%h_%h", mem[k][127:64], mem[k][63:0]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "deadbeefcafebabe_0123456789abcdef\n"
                              "0000000000000000_000000000000002a\n");
    std::remove(path);
}

// $fread into elements wider than 64 bits: bytes pack MSB-first across words.
// Element 0 is full (16 bytes); element 1 reads 4 bytes then hits EOF, so its
// unread low bytes zero-fill (docs/LRM_NOTES.md, note 34); Icarus shows the prior
// x there. Element 0 and the byte count match Icarus.
TEST_CASE("$fread into a memory with elements wider than 64 bits") {
    const char*       path  = "clotho_fread_wide_test.bin";
    const std::string bytes = { '\x01', '\x23', '\x45', '\x67', '\x89', '\xab', '\xcd',
                                '\xef', '\xfe', '\xdc', '\xba', '\x98', '\x76', '\x54',
                                '\x32', '\x10', '\xaa', '\xbb', '\xcc', '\xdd' };
    write_file(path, bytes);
    const std::string src = std::string(R"(
        module m;
            reg [127:0] mem [0:1];
            integer fd, rc;
            initial begin
                fd = $fopen(")") + path + R"(", "rb");
                rc = $fread(mem, fd);
                $display("rc=%0d", rc);
                $display("%h_%h", mem[0][127:64], mem[0][63:0]);
                $display("%h_%h", mem[1][127:64], mem[1][63:0]);
                $fclose(fd);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "rc=20\n"
                              "0123456789abcdef_fedcba9876543210\n"
                              "aabbccdd00000000_0000000000000000\n");
    std::remove(path);
}

// Default load fills from the lowest address upward regardless of the declared
// range direction; a descending range [3:0] therefore maps the first datum to
// address 0 (storage slot 3). This is the LRM §21.4 rule, which Icarus follows and
// which differs from a naive storage-order fill.
TEST_CASE("$readmemh default fill honors a descending declared range") {
    const char* path = "clotho_readmem_desc_test.hex";
    write_file(path, "F0 0F C3\n");
    const std::string src = std::string(R"(
        module m;
            reg [7:0] mem [3:0];
            initial begin
                $readmemh(")") + path + R"(", mem);
                $display("%h %h %h %h", mem[3], mem[2], mem[1], mem[0]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx c3 0f f0\n");
    std::remove(path);
}

// A memory of several unpacked dimensions is filled row-major, each dimension from its
// lowest address to its highest, whichever way its range is declared (LRM 21.4.3).
// Oracle: iverilog 13, which agrees for a load that names no address. A load that took
// the highest dimension's bounds for the whole memory filled 3 of the 12 words of `a`.
TEST_CASE("$readmemh fills a whole multi-dimensional memory row-major") {
    const char* path = "clotho_readmem_md_test.hex";
    write_file(path, "01 02 03 04 05 06 07 08 09 0a 0b 0c\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] a [0:2][0:3];
            logic [7:0] d [2:0][3:0];
            logic [7:0] x [0:1][1:0][0:2];
            integer i, j;
            initial begin
                $readmemh(")") + path + R"(", a);
                $readmemh(")" + path + R"(", d);
                $readmemh(")" + path + R"(", x);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h | %h %h %h %h", a[i][0], a[i][1], a[i][2], a[i][3],
                             d[i][0], d[i][1], d[i][2], d[i][3]);
                for (i = 0; i < 2; i = i + 1)
                    for (j = 0; j < 2; j = j + 1)
                        $display("%h %h %h", x[i][j][0], x[i][j][1], x[i][j][2]);
                // The last word of every dimension, declared high to low.
                $display("%h %h", d[2][3], x[1][0][2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "01 02 03 04 | 01 02 03 04\n"
                              "05 06 07 08 | 05 06 07 08\n"
                              "09 0a 0b 0c | 09 0a 0b 0c\n"
                              "01 02 03\n"
                              "04 05 06\n"
                              "07 08 09\n"
                              "0a 0b 0c\n"
                              "0c 09\n");
    std::remove(path);
}

// The same fill for the other element kinds: 4-state values with x and z, a 2-state
// memory (x and z read as 0, LRM 21.4.2) and elements wider than 64 bits. Oracle:
// iverilog 13.
TEST_CASE("$readmem fills a multi-dimensional 4-state, 2-state and wide memory") {
    const char* bin  = "clotho_readmem_mdb_test.bin";
    const char* hex2 = "clotho_readmem_md2_test.hex";
    const char* hexw = "clotho_readmem_mdw_test.hex";
    write_file(bin, "01x1 zzzz 1010\n0000 1111 xxxx\n");
    write_file(hex2, "ff a5 zz 3x\n");
    write_file(hexw,
               "DEADBEEFCAFEBABE0123456789ABCDEF\n"
               "FEDCBA9876543210zzzzzzzzxxxxxxxx\n"
               "00000000000000000000000000000042\n"
               "0123456789abcdef0123456789abcdef\n");
    const std::string src = std::string(R"(
        module m;
            logic [3:0]   f [0:1][0:2];
            bit   [7:0]   g [1:0][0:1];
            logic [127:0] w [0:1][1:0];
            integer i, j;
            initial begin
                $readmemb(")") + bin + R"(", f);
                $readmemh(")" + hex2 + R"(", g);
                $readmemh(")" + hexw + R"(", w);
                for (i = 0; i < 2; i = i + 1)
                    $display("%b %b %b", f[i][0], f[i][1], f[i][2]);
                for (i = 0; i < 2; i = i + 1)
                    $display("%h %h", g[i][0], g[i][1]);
                for (i = 0; i < 2; i = i + 1)
                    for (j = 0; j < 2; j = j + 1)
                        $display("%h_%h", w[i][j][127:64], w[i][j][63:0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "01x1 zzzz 1010\n"
                              "0000 1111 xxxx\n"
                              "ff a5\n"
                              "00 30\n"
                              "deadbeefcafebabe_0123456789abcdef\n"
                              "fedcba9876543210_zzzzzzzzxxxxxxxx\n"
                              "0000000000000000_0000000000000042\n"
                              "0123456789abcdef_0123456789abcdef\n");
    std::remove(bin);
    std::remove(hex2);
    std::remove(hexw);
}

// $fread fills a whole multi-dimensional memory the same way, byte by byte MSB-first
// per leaf, and a short file leaves the rest alone. Oracle: iverilog 13.
TEST_CASE("$fread fills a whole multi-dimensional memory row-major") {
    const char* path7 = "clotho_fread_md7_test.bin";
    const char* path8 = "clotho_fread_md8_test.bin";
    const char* path4 = "clotho_fread_md4_test.bin";
    write_file(path7, std::string("\x11\x22\x33\x44\x55\x66\x77", 7));
    write_file(path8, std::string("\x01\x02\x03\x04\x05\x06\x07\x08", 8));
    write_file(path4, std::string("\x11\x22\x33\x44", 4));
    const std::string src = std::string(R"(
        module m;
            logic [7:0]  r [0:1][0:2];
            logic [7:0]  q [1:0][2:0];
            bit   [15:0] h [0:1][1:0];
            logic [7:0]  s [0:1][0:2];
            integer fd, rc;
            initial begin
                fd = $fopen(")") + path7 + R"(", "rb");
                rc = $fread(r, fd);
                $display("rc=%0d %h %h %h %h %h %h", rc, r[0][0], r[0][1], r[0][2], r[1][0], r[1][1], r[1][2]);
                $fclose(fd);
                fd = $fopen(")" + path7 + R"(", "rb");
                rc = $fread(q, fd);
                $display("rc=%0d %h %h %h %h %h %h", rc, q[0][0], q[0][1], q[0][2], q[1][0], q[1][1], q[1][2]);
                $fclose(fd);
                fd = $fopen(")" + path8 + R"(", "rb");
                rc = $fread(h, fd);
                $display("rc=%0d %h %h %h %h", rc, h[0][0], h[0][1], h[1][0], h[1][1]);
                $fclose(fd);
                fd = $fopen(")" + path4 + R"(", "rb");
                rc = $fread(s, fd);
                $display("rc=%0d %h %h %h %h %h %h", rc, s[0][0], s[0][1], s[0][2], s[1][0], s[1][1], s[1][2]);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "rc=6 11 22 33 44 55 66\n"
                              "rc=6 11 22 33 44 55 66\n"
                              "rc=8 0102 0304 0506 0708\n"
                              "rc=4 11 22 33 44 xx xx\n");
    std::remove(path7);
    std::remove(path8);
    std::remove(path4);
}

// An address in a data file names a word of the memory's highest dimension, and the
// words below it follow in order (LRM 21.4.3: "Address entries in the file exclusively
// address the highest dimension's words"). A word the file leaves unfinished keeps its
// other leaves. LRM-derived: iverilog 13 reads `@1` as the flat leaf 1.
TEST_CASE("a data file address names a word of the highest dimension") {
    const char* path_a = "clotho_readmem_mda_test.hex";
    const char* path_b = "clotho_readmem_mdb2_test.hex";
    write_file(path_a, "@1 a1 a2 a3 a4\n@0 b1 b2\n");
    write_file(path_b, "@1 a1 a2 a3 a4 a5 a6\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] a [0:2][0:3];
            logic [7:0] b [0:2][0:3];
            integer i;
            initial begin
                $readmemh(")") + path_a + R"(", a);
                $readmemh(")" + path_b + R"(", b);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", a[i][0], a[i][1], a[i][2], a[i][3]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", b[i][0], b[i][1], b[i][2], b[i][3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "b1 b2 xx xx\n"
                              "a1 a2 a3 a4\n"
                              "xx xx xx xx\n"
                              "xx xx xx xx\n"
                              "a1 a2 a3 a4\n"
                              "a5 a6 xx xx\n");
    std::remove(path_a);
    std::remove(path_b);
}

// start and finish name words of the highest dimension, a finish below the start loads
// downward, and the data runs on into the next word (LRM 21.4, 21.4.3). `d` declares
// the highest dimension high to low. LRM-derived: iverilog 13 takes them as flat leaf
// addresses.
TEST_CASE("$readmem start and finish name words of the highest dimension") {
    const char* path = "clotho_readmem_mds_test.hex";
    write_file(path, "01 02 03 04 05 06 07 08 09 0a 0b 0c\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] m1 [0:2][0:3];
            logic [7:0] m2 [0:2][0:3];
            logic [7:0] m3 [0:2][0:3];
            logic [7:0] d  [2:0][0:3];
            integer i;
            initial begin
                $readmemh(")") + path + R"(", m1, 1);
                $readmemh(")" + path + R"(", m2, 2, 1);
                $readmemh(")" + path + R"(", m3, 1, 1);
                $readmemh(")" + path + R"(", d, 1, 2);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", m1[i][0], m1[i][1], m1[i][2], m1[i][3]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", m2[i][0], m2[i][1], m2[i][2], m2[i][3]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", m3[i][0], m3[i][1], m3[i][2], m3[i][3]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", d[i][0], d[i][1], d[i][2], d[i][3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx xx xx xx\n01 02 03 04\n05 06 07 08\n"
                              "xx xx xx xx\n05 06 07 08\n01 02 03 04\n"
                              "xx xx xx xx\n01 02 03 04\nxx xx xx xx\n"
                              "xx xx xx xx\n01 02 03 04\n05 06 07 08\n");
    std::remove(path);
}

// $fread's start is a word of the highest dimension and its count a number of those
// words (LRM 21.3.4.4, 21.4.3); a file that ends inside a word leaves the word's other
// leaves alone. LRM-derived: iverilog 13 takes both in leaves.
TEST_CASE("$fread start and count are words of the highest dimension") {
    const char* path = "clotho_fread_mds_test.bin";
    write_file(path, std::string("\x11\x22\x33\x44\x55\x66\x77", 7));
    const std::string src = std::string(R"(
        module m;
            logic [7:0] m1 [0:2][0:3];
            logic [7:0] m2 [0:2][0:3];
            logic [7:0] m3 [0:2][0:3];
            logic [7:0] d  [2:0][0:3];
            integer fd, rc, i;
            initial begin
                fd = $fopen(")") + path + R"(", "rb");
                rc = $fread(m1, fd, 1, 1);
                $display("rc=%0d", rc);
                $fclose(fd);
                fd = $fopen(")" + path + R"(", "rb");
                rc = $fread(m2, fd, 2);
                $display("rc=%0d", rc);
                $fclose(fd);
                fd = $fopen(")" + path + R"(", "rb");
                rc = $fread(m3, fd, 0, 2);
                $display("rc=%0d", rc);
                $fclose(fd);
                fd = $fopen(")" + path + R"(", "rb");
                rc = $fread(d, fd, 1);
                $display("rc=%0d", rc);
                $fclose(fd);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", m1[i][0], m1[i][1], m1[i][2], m1[i][3]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", m2[i][0], m2[i][1], m2[i][2], m2[i][3]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", m3[i][0], m3[i][1], m3[i][2], m3[i][3]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h %h %h %h", d[i][0], d[i][1], d[i][2], d[i][3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "rc=4\nrc=4\nrc=7\nrc=7\n"
                              "xx xx xx xx\n11 22 33 44\nxx xx xx xx\n"
                              "xx xx xx xx\nxx xx xx xx\n11 22 33 44\n"
                              "11 22 33 44\n55 66 77 xx\nxx xx xx xx\n"
                              "xx xx xx xx\n11 22 33 44\n55 66 77 xx\n");
    std::remove(path);
}

// A slice of a memory is the array a load fills, and start, finish and @ addresses are
// in the slice's own bounds (LRM 21.4: "any start_addr and finish_addr arguments shall
// fall within the bounds of the slice's range"). The default start is the slice's
// lowest address, so a descending `d[5:2]` fills upward too. iverilog 13 takes no
// slice here ("Array cannot be indexed by a range"); the oracle is its equivalent
// load of the whole memory, `a[2:5]` as `a` with start 2 and finish 5, and so on.
TEST_CASE("$readmemh into a constant slice of a memory") {
    const char* w6 = "clotho_readmem_sl6_test.hex";
    const char* at = "clotho_readmem_slat_test.hex";
    write_file(w6, "01 02 03 04 05 06\n");
    write_file(at, "@3 aa bb\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] a [0:7], b [0:7], c [0:7], e [0:7];
            logic [7:0] d [7:0], g [7:0];
            integer i;
            initial begin
                $readmemh(")") + w6 + R"(", a[2:5]);
                $readmemh(")" + w6 + R"(", b[2:5], 3);
                $readmemh(")" + w6 + R"(", c[2:5], 5, 4);
                $readmemh(")" + w6 + R"(", d[5:2]);
                $readmemh(")" + at + R"(", e[2:5]);
                $readmemh(")" + w6 + R"(", g[5:2], 4, 3);
                for (i = 0; i < 8; i = i + 1)
                    $display("%h %h %h %h %h %h", a[i], b[i], c[i], d[i], e[i], g[i]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx xx xx xx xx xx\n"
                              "xx xx xx xx xx xx\n"
                              "01 xx xx 01 xx xx\n"
                              "02 01 xx 02 aa 02\n"
                              "03 02 02 03 bb 01\n"
                              "04 03 01 04 xx xx\n"
                              "xx xx xx xx xx xx\n"
                              "xx xx xx xx xx xx\n");
    std::remove(w6);
    std::remove(at);
}

// An element of a multidimensional memory that is itself an array is a target, with
// the addresses of the array it names, and so is a slice of it (LRM 21.4: "a partially
// indexed multidimensional unpacked array that resolves to a lesser dimensioned
// unpacked array", its lowest dimension sliceable). The index may be a variable.
// Oracle: iverilog 13 takes none of these shapes, so each is its equivalent load of the
// whole memory by flat leaf numbers (`m[1]` is leaves 4..7), which has the same
// placement when the load names no address, and `start` / `finish` are written there
// as the leaves they come to.
TEST_CASE("$readmemh into an element or a slice of an element of a multi-dimensional memory") {
    const char* w6  = "clotho_readmem_pi6_test.hex";
    const char* w12 = "clotho_readmem_pi12_test.hex";
    write_file(w6, "01 02 03 04 05 06\n");
    write_file(w12, "01 02 03 04 05 06 07 08 09 0a 0b 0c\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] m1 [0:2][0:3], m2 [0:2][0:3], m3 [0:2][0:3], m4 [0:2][0:3];
            logic [7:0] x1 [0:1][1:0][0:2], x2 [0:1][1:0][0:2];
            integer i, j, k;
            initial begin
                $readmemh(")") + w6 + R"(", m1[1]);
                $readmemh(")" + w6 + R"(", m2[1][1:2]);
                k = 2;
                $readmemh(")" + w6 + R"(", m3[k]);
                $readmemh(")" + w6 + R"(", m4[1], 2);
                $readmemh(")" + w12 + R"(", x1[1]);
                $readmemh(")" + w12 + R"(", x2[0][1]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h%h%h%h %h%h%h%h %h%h%h%h %h%h%h%h", m1[i][0], m1[i][1], m1[i][2], m1[i][3],
                             m2[i][0], m2[i][1], m2[i][2], m2[i][3], m3[i][0], m3[i][1], m3[i][2], m3[i][3],
                             m4[i][0], m4[i][1], m4[i][2], m4[i][3]);
                for (i = 0; i < 2; i = i + 1)
                    for (j = 0; j < 2; j = j + 1)
                        $display("%h%h%h %h%h%h", x1[i][j][0], x1[i][j][1], x1[i][j][2], x2[i][j][0], x2[i][j][1],
                                 x2[i][j][2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xxxxxxxx xxxxxxxx xxxxxxxx xxxxxxxx\n"
                              "01020304 xx0102xx xxxxxxxx xxxx0102\n"
                              "xxxxxxxx xxxxxxxx 01020304 xxxxxxxx\n"
                              "xxxxxx xxxxxx\n"
                              "xxxxxx 010203\n"
                              "010203 xxxxxx\n"
                              "040506 xxxxxx\n");
    std::remove(w6);
    std::remove(w12);
}

// A slice whose position is a variable, `a[i +: n]` and `a[i -: n]` (LRM 7.4.5, 11.5.1),
// is the slice `a[i:i+n-1]`, whose addresses are the indices it selects (21.4), so `start`
// is 3 for its second word at i = 2. Its words that lie outside the array
// are dropped where they are, not the rest shifted into them, as a write of a slice
// does (7.4.5: writing through an invalid index is a no-operation), and a load whose
// index has an x or z bit, or whose slice is wholly outside the array, loads nothing.
// Oracle: iverilog 13 for the slices inside the array (the equivalent load of the
// whole memory, `a[i +: 3]` for i = 2 as `a` with start 2 and finish 4); LRM-derived
// for `h`, `z` and `u`.
TEST_CASE("$readmemh into a slice at a variable position") {
    const char* w6 = "clotho_readmem_vs6_test.hex";
    write_file(w6, "01 02 03 04 05 06\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] a [0:7], b [0:7], c [0:7], d [0:7], h [0:7], z [0:7], u [0:7];
            logic [7:0] q [7:0];
            logic [3:0] xi = 4'bx;
            integer i, k;
            initial begin
                i = 2;  $readmemh(")") + w6 + R"(", a[i +: 3]);
                i = 5;  $readmemh(")" + w6 + R"(", b[i -: 3]);
                i = 2;  $readmemh(")" + w6 + R"(", q[i +: 3]);
                i = 6;  $readmemh(")" + w6 + R"(", c[i +: 4]);
                i = 2;  $readmemh(")" + w6 + R"(", d[i +: 3], 3);
                i = 1;  $readmemh(")" + w6 + R"(", h[i -: 3]);
                        $readmemh(")" + w6 + R"(", z[xi +: 3]);
                i = 20; $readmemh(")" + w6 + R"(", u[i +: 3]);
                for (k = 0; k < 8; k = k + 1)
                    $display("%h %h %h %h %h %h %h %h", a[k], b[k], q[k], c[k], d[k], h[k], z[k], u[k]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx xx xx xx xx 02 xx xx\n"
                              "xx xx xx xx xx 03 xx xx\n"
                              "01 xx 01 xx xx xx xx xx\n"
                              "02 01 02 xx 01 xx xx xx\n"
                              "03 02 03 xx 02 xx xx xx\n"
                              "xx 03 xx xx xx xx xx xx\n"
                              "xx xx xx 01 xx xx xx xx\n"
                              "xx xx xx 02 xx xx xx xx\n");
    std::remove(w6);
}

// A variable index that is outside the array, or has an x or z bit, makes an element
// target invalid, and a load through it does nothing (LRM 7.4.5).
TEST_CASE("$readmemh through an invalid index loads nothing") {
    const char* w6 = "clotho_readmem_inv_test.hex";
    write_file(w6, "01 02 03 04 05 06\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] m1 [0:2][0:3];
            logic [3:0] xi = 4'bx;
            integer i;
            initial begin
                i = 3;  $readmemh(")") + w6 + R"(", m1[i]);
                i = -1; $readmemh(")" + w6 + R"(", m1[i]);
                        $readmemh(")" + w6 + R"(", m1[xi]);
                $display("%h %h %h", m1[0][0], m1[1][0], m1[2][0]);
                i = 1;  $readmemh(")" + w6 + R"(", m1[i]);
                $display("%h %h %h", m1[0][0], m1[1][0], m1[2][0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx xx xx\nxx 01 xx\n");
    std::remove(w6);
}

// A load into an element or a slice wakes what waits on the memory, as a load of the
// whole memory does, and only if it changed something.
TEST_CASE("$readmemh into an element wakes the memory's waiters") {
    const char* w4 = "clotho_readmem_wk_test.hex";
    write_file(w4, "01 02 03 04\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] mem [0:2][0:3];
            logic [7:0] y, z;
            integer n = 0;
            always_comb y = mem[1][0];
            always_comb z = mem[2][3];
            always @(mem[1][3]) n = n + 1;
            initial begin
                #5 $readmemh(")") + w4 + R"(", mem[1]);
                #1 $display("%h %h %0d", y, z, n);
                $readmemh(")" + w4 + R"(", mem[1]);
                #1 $display("%h %h %0d", y, z, n);
                $readmemh(")" + w4 + R"(", mem[2][0:3]);
                #1 $display("%h %h %0d", y, z, n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "01 xx 1\n01 xx 1\n01 04 1\n");
    std::remove(w4);
}

// The element kinds in a slice: 4-state values with x and z, a 2-state memory (x and z
// read as 0, LRM 21.4.2) and elements wider than 64 bits. Oracle: iverilog 13, through
// the equivalent load of the whole memory.
TEST_CASE("$readmem into a slice of a 4-state, 2-state and wide memory") {
    const char* bin = "clotho_readmem_sle_test.bin";
    const char* hx2 = "clotho_readmem_sle2_test.hex";
    const char* hxw = "clotho_readmem_slew_test.hex";
    write_file(bin, "0x01 1zzz 1010 xx11 0000\n");
    write_file(hx2, "ff z1 3x 77\n");
    write_file(hxw,
               "DEADBEEFCAFEBABE0123456789ABCDEF\n"
               "FEDCBA9876543210zzzzzzzzxxxxxxxx\n"
               "00000000000000000000000000000042\n");
    const std::string src = std::string(R"(
        module m;
            logic [3:0]   f [0:5];
            bit   [7:0]   g [0:3];
            logic [127:0] w [0:3];
            integer i;
            initial begin
                $readmemb(")") + bin + R"(", f[2:4]);
                $readmemh(")" + hx2 + R"(", g[1:3]);
                $readmemh(")" + hxw + R"(", w[1:2]);
                for (i = 0; i < 6; i = i + 1) $display("%b", f[i]);
                for (i = 0; i < 4; i = i + 1) $display("%h", g[i]);
                for (i = 0; i < 4; i = i + 1) $display("%h_%h", w[i][127:64], w[i][63:0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xxxx\nxxxx\n0x01\n1zzz\n1010\nxxxx\n"
                              "00\nff\n01\n30\n"
                              "xxxxxxxxxxxxxxxx_xxxxxxxxxxxxxxxx\n"
                              "deadbeefcafebabe_0123456789abcdef\n"
                              "fedcba9876543210_zzzzzzzzxxxxxxxx\n"
                              "xxxxxxxxxxxxxxxx_xxxxxxxxxxxxxxxx\n");
    std::remove(bin);
    std::remove(hx2);
    std::remove(hxw);
}

// The same targets through a hierarchical reference and a block-local array.
TEST_CASE("$readmemh into a slice of a hierarchical or block-local memory") {
    const char* w6 = "clotho_readmem_hl_test.hex";
    write_file(w6, "01 02 03 04 05 06\n");
    const std::string src = std::string(R"(
        module sub;
            logic [7:0] mem [0:3];
        endmodule
        module m;
            sub u();
            integer i;
            initial begin
                logic [7:0] loc [0:3];
                $readmemh(")") + w6 + R"(", u.mem[1:2]);
                $readmemh(")" + w6 + R"(", loc[2:3]);
                for (i = 0; i < 4; i = i + 1) $display("%h %h", u.mem[i], loc[i]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx xx\n01 xx\n02 01\nxx 02\n");
    std::remove(w6);
}

// $fread takes the same targets. Its start and count are words of the array it names,
// a target that names no word reads nothing and leaves the file where it was, and an
// index outside the array is such a target. Oracle: iverilog 13 through the equivalent
// $fread of the whole memory (`a[2:5]` as `a` with start 2 and count 4).
TEST_CASE("$fread into a slice or an element of a memory") {
    const char* path = "clotho_fread_sl_test.bin";
    write_file(path, std::string("\x11\x22\x33\x44\x55\x66\x77", 7));
    const std::string src = std::string(R"(
        module m;
            logic [7:0] a [0:7], c [0:7], d [0:7];
            logic [7:0] b [0:2][0:3], b2 [0:2][0:3];
            integer fd, rc, i;
            initial begin
                fd = $fopen(")") + path + R"(", "rb");
                rc = $fread(a[2:5], fd);
                $display("rc=%0d", rc);
                $fclose(fd);
                fd = $fopen(")" + path + R"(", "rb");
                rc = $fread(b[1], fd);
                $display("rc=%0d", rc);
                $fclose(fd);
                fd = $fopen(")" + path + R"(", "rb");
                rc = $fread(b2[1], fd, 2, 1);
                $display("rc=%0d", rc);
                $fclose(fd);
                i = 2;
                fd = $fopen(")" + path + R"(", "rb");
                rc = $fread(c[i +: 3], fd);
                $display("rc=%0d", rc);
                $fclose(fd);
                i = 20;
                fd = $fopen(")" + path + R"(", "rb");
                rc = $fread(d[i +: 3], fd);
                $display("rc=%0d first=%0h", rc, $fgetc(fd));
                $fclose(fd);
                for (i = 0; i < 8; i = i + 1) $display("%h %h %h", a[i], c[i], d[i]);
                for (i = 0; i < 3; i = i + 1)
                    $display("%h%h%h%h %h%h%h%h", b[i][0], b[i][1], b[i][2], b[i][3], b2[i][0], b2[i][1],
                             b2[i][2], b2[i][3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "rc=4\nrc=4\nrc=1\nrc=3\nrc=0 first=11\n"
                              "xx xx xx\nxx xx xx\n11 11 xx\n22 22 xx\n33 33 xx\n44 xx xx\nxx xx xx\nxx xx xx\n"
                              "xxxxxxxx xxxxxxxx\n11223344 xxxx11xx\nxxxxxxxx xxxxxxxx\n");
    std::remove(path);
}

// LRM 21.4.1: "When loading dynamic arrays and queues, the current size of the array is
// fixed; the array shall not be resized", so an address is an index from 0 to size - 1,
// and the words past the end are dropped as they are past the end of a memory (21.4).
// The queue sits in a ring that wraps (`push_front` first puts element 0 on its last
// slot), and the load keeps its order. Oracle: iverilog 13 takes neither as a memory
// argument, so each case is the same load of a fixed memory [0:n-1] there, whose output
// is the expectation.
TEST_CASE("$readmemh into a dynamic array or a queue takes the addresses 0 to size - 1") {
    write_file("clotho_readmem_dq6_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_readmem_dqat_test.hex", "@2 aa bb\n");
    const std::string src = R"(
        module m;
            logic [7:0] d [];
            logic [7:0] q [$];
            logic [7:0] x0, x1, x2, x3;
            integer i;
            task automatic show_d;
                for (i = 0; i < d.size(); i = i + 1) $write("%h ", d[i]);
                $display("size=%0d", d.size());
            endtask
            task automatic show_q;
                for (i = 0; i < q.size(); i = i + 1) $write("%h ", q[i]);
                $display("size=%0d", q.size());
            endtask
            task automatic fresh_q(int n);
                q.delete();
                q.push_front(8'bx);
                repeat (n - 1) q.push_back(8'bx);
            endtask
            initial begin
                d = new[4]; $readmemh("@A6@", d);        show_d;
                d = new[4]; $readmemh("@A6@", d, 1);     show_d;
                d = new[4]; $readmemh("@A6@", d, 1, 2);  show_d;
                d = new[4]; $readmemh("@A6@", d, 3, 1);  show_d;
                d = new[4]; $readmemh("@AT@", d);        show_d;
                d = new[2]; $readmemh("@AT@", d);        show_d;
                fresh_q(4); $readmemh("@A6@", q);        show_q;
                fresh_q(4); $readmemh("@A6@", q, 1);     show_q;
                fresh_q(4); $readmemh("@A6@", q, 1, 2);  show_q;
                fresh_q(4); $readmemh("@A6@", q, 3, 1);  show_q;
                fresh_q(4); $readmemh("@AT@", q);        show_q;
                fresh_q(2); $readmemh("@AT@", q);        show_q;
                fresh_q(4); $readmemh("@A6@", q);
                x0 = q.pop_front(); x1 = q.pop_back(); x2 = q.pop_front(); x3 = q.pop_front();
                $display("%h %h %h %h size=%0d", x0, x1, x2, x3, q.size());
            end
        endmodule
    )";
    const std::string design =
      with_path(with_path(src, "@A6@", "clotho_readmem_dq6_test.hex"), "@AT@", "clotho_readmem_dqat_test.hex");
    const std::string loads = "11 22 33 44 size=4\n"
                              "xx 11 22 33 size=4\n"
                              "xx 11 22 xx size=4\n"
                              "xx 33 22 11 size=4\n"
                              "xx xx aa bb size=4\n"
                              "xx xx size=2\n";
    CHECK(run_capture(design) == loads + loads + "11 44 22 33 size=0\n");
    std::remove("clotho_readmem_dq6_test.hex");
    std::remove("clotho_readmem_dqat_test.hex");
}

// $fread fills a dynamic array or a queue the same way: LRM 21.3.4.4 gives it the
// memory of $readmem, `start` the first address (the lowest by default) and `count` the
// most locations loaded. Oracle: iverilog 13, through the same read of a fixed memory.
TEST_CASE("$fread into a dynamic array or a queue fills the words it holds") {
    write_file("clotho_fread_dq_test.bin", std::string("\x11\x22\x33\x44\x55\x66\x77", 7));
    const std::string src = R"(
        module m;
            logic [7:0]  d [];
            logic [7:0]  q [$];
            logic [15:0] w [];
            integer i, k, fd, rc;
            task automatic show_d;
                for (i = 0; i < d.size(); i = i + 1) $write("%h ", d[i]);
                $display("size=%0d", d.size());
            endtask
            task automatic show_q;
                for (i = 0; i < q.size(); i = i + 1) $write("%h ", q[i]);
                $display("size=%0d", q.size());
            endtask
            task automatic fresh_q;
                q.delete();
                q.push_front(8'bx);
                repeat (3) q.push_back(8'bx);
            endtask
            initial begin
                d = new[4]; fd = $fopen("@B7@", "rb"); rc = $fread(d, fd);       $fclose(fd); $write("rc=%0d ", rc); show_d;
                d = new[4]; fd = $fopen("@B7@", "rb"); rc = $fread(d, fd, 1);    $fclose(fd); $write("rc=%0d ", rc); show_d;
                d = new[4]; fd = $fopen("@B7@", "rb"); rc = $fread(d, fd, 1, 2); $fclose(fd); $write("rc=%0d ", rc); show_d;
                d = new[4]; fd = $fopen("@B7@", "rb"); rc = $fread(d, fd, 0, 3); $fclose(fd); $write("rc=%0d ", rc); show_d;
                fresh_q; fd = $fopen("@B7@", "rb"); rc = $fread(q, fd);       $fclose(fd); $write("rc=%0d ", rc); show_q;
                fresh_q; fd = $fopen("@B7@", "rb"); rc = $fread(q, fd, 1);    $fclose(fd); $write("rc=%0d ", rc); show_q;
                fresh_q; fd = $fopen("@B7@", "rb"); rc = $fread(q, fd, 1, 2); $fclose(fd); $write("rc=%0d ", rc); show_q;
                fresh_q; fd = $fopen("@B7@", "rb"); rc = $fread(q, fd, 0, 3); $fclose(fd); $write("rc=%0d ", rc); show_q;
                d = new[4]; fd = $fopen("@B7@", "rb"); rc = $fread(d[1:2], fd);  $fclose(fd); $write("rc=%0d ", rc); show_d;
                d = new[4]; k = 3; fd = $fopen("@B7@", "rb"); rc = $fread(d[k +: 3], fd); $fclose(fd); $write("rc=%0d ", rc); show_d;
                w = new[3]; fd = $fopen("@B7@", "rb"); rc = $fread(w, fd);       $fclose(fd);
                $display("rc=%0d %h %h %h size=%0d", rc, w[0], w[1], w[2], w.size());
            end
        endmodule
    )";
    const std::string reads = "rc=4 11 22 33 44 size=4\n"
                              "rc=3 xx 11 22 33 size=4\n"
                              "rc=2 xx 11 22 xx size=4\n"
                              "rc=3 11 22 33 xx size=4\n";
    CHECK(run_capture(with_path(src, "@B7@", "clotho_fread_dq_test.bin")) ==
          reads + reads + "rc=2 xx 11 22 xx size=4\nrc=3 xx xx xx 11 size=4\n" + "rc=6 1122 3344 5566 size=3\n");
    std::remove("clotho_fread_dq_test.bin");
}

// The element kinds of a dynamic array or a queue: 4-state values with x and z, a 2-state
// element (x and z read as 0, LRM 21.4.2) and elements wider than 64 bits, the last two
// in a queue whose ring wraps. Oracle: iverilog 13, through the same load of a fixed
// memory (it has no 2-state element: the expectation there is derived from 21.4.2).
TEST_CASE("$readmem into a dynamic array or a queue of 4-state, 2-state and wide elements") {
    write_file("clotho_readmem_dqk4_test.bin", "0x01 1zzz 1010 xx11\n");
    write_file("clotho_readmem_dqk2_test.hex", "ff z1 3x 77\n");
    write_file("clotho_readmem_dqkw_test.hex",
               "DEADBEEFCAFEBABE0123456789ABCDEF\n"
               "FEDCBA9876543210zzzzzzzzxxxxxxxx\n"
               "00000000000000000000000000000042\n");
    const std::string src = R"(
        module m;
            logic [3:0]   f [];
            bit   [7:0]   g [$];
            logic [127:0] w [$];
            integer i;
            initial begin
                f = new[4];
                $readmemb("@K4@", f);
                for (i = 0; i < 4; i = i + 1) $write("%b ", f[i]);
                $write("\n");
                g.push_front(8'hee);
                repeat (3) g.push_back(8'hee);
                $readmemh("@K2@", g);
                for (i = 0; i < 4; i = i + 1) $write("%h ", g[i]);
                $write("\n");
                w.push_front('x);
                repeat (2) w.push_back('x);
                $readmemh("@KW@", w);
                for (i = 0; i < 3; i = i + 1) $display("%h_%h", w[i][127:64], w[i][63:0]);
            end
        endmodule
    )";
    const std::string design = with_path(
      with_path(with_path(src, "@K4@", "clotho_readmem_dqk4_test.bin"), "@K2@", "clotho_readmem_dqk2_test.hex"),
      "@KW@", "clotho_readmem_dqkw_test.hex");
    CHECK(run_capture(design) == "0x01 1zzz 1010 xx11 \n"
                                 "ff 01 30 77 \n"
                                 "deadbeefcafebabe_0123456789abcdef\n"
                                 "fedcba9876543210_zzzzzzzzxxxxxxxx\n"
                                 "0000000000000000_0000000000000042\n");
    std::remove("clotho_readmem_dqk4_test.bin");
    std::remove("clotho_readmem_dqk2_test.hex");
    std::remove("clotho_readmem_dqkw_test.hex");
}

// A slice of a dynamic array: its words are the array's, at the positions of the slice
// (LRM 21.4: the lowest dimension can be sliced, addresses are those of the slice), and
// a word outside the array is dropped as 7.4.5 drops a write through an invalid index.
// The array is 0-based and ascending (7.5), so a load of `d[...]` is the load of a fixed
// memory [0:n-1] of the same size, which the test compares with. iverilog 13 takes no
// slice as a memory argument; the values are derived from the clauses above.
TEST_CASE("$readmemh into a slice of a dynamic array places its words like a fixed memory") {
    write_file("clotho_readmem_dqs_test.hex", "11 22 33 44 55 66\n");
    const std::string src = R"(
        module m;
            logic [7:0] f [0:3];
            logic [7:0] d [];
            integer i, k, same;
            task automatic fresh;
                for (i = 0; i < 4; i = i + 1) f[i] = 8'bx;
                d = new[4];
            endtask
            task automatic show;
                same = 1;
                for (i = 0; i < 4; i = i + 1) begin
                    $write("%h ", d[i]);
                    if (f[i] !== d[i]) same = 0;
                end
                $display("same=%0d", same);
            endtask
            initial begin
                fresh; $readmemh("@A6@", f[1:2]); $readmemh("@A6@", d[1:2]); show;
                fresh; k = 3;  $readmemh("@A6@", f[k +: 2]); $readmemh("@A6@", d[k +: 2]); show;
                fresh; k = 1;  $readmemh("@A6@", f[k -: 3]); $readmemh("@A6@", d[k -: 3]); show;
                fresh; k = -1; $readmemh("@A6@", f[k +: 2]); $readmemh("@A6@", d[k +: 2]); show;
                fresh; k = 'x; $readmemh("@A6@", f[k +: 2]); $readmemh("@A6@", d[k +: 2]); show;
                fresh; $readmemh("@A6@", f[0:3], 2); $readmemh("@A6@", d[0:3], 2); show;
            end
        endmodule
    )";
    CHECK(run_capture(with_path(src, "@A6@", "clotho_readmem_dqs_test.hex")) ==
          "xx 11 22 xx same=1\n"
          "xx xx xx 11 same=1\n"
          "22 33 xx xx same=1\n"
          "22 xx xx xx same=1\n"
          "xx xx xx xx same=1\n"
          "xx xx 11 22 same=1\n");
    std::remove("clotho_readmem_dqs_test.hex");
}

// A slice of a queue, `q[a:b]` (LRM 7.10.1), is the elements from `a`, but not below 0, to `b`,
// but not past `$`; 21.4 lets the lowest dimension of the memory be written "with slice syntax",
// and the load takes the indices of the queue for its addresses, as it takes those of a slice of a
// fixed array (note 68 of docs/LRM_NOTES.md). The queue is never resized (21.4.1). The ring wraps
// (its head is slot 6 of 8, so elements 0 and 1 sit on the last two slots), so a slice crosses
// its end, and starts on its first slot or on a later one. A bound of any width and sign keeps its
// value, `q[i +: n]` is `q[i:i+n-1]` (11.5.1). Oracle: iverilog 13 takes no queue, so each case is
// the load of a memory `s[lo:hi]` of the elements that are left, from the same file with the same
// arguments, laid over the queue by the design that ran it; the cases that clip are derived from 7.10.1.
TEST_CASE("$readmemh into a slice of a queue loads the elements it selects, by queue index") {
    write_file("clotho_readmem_qs6_test.hex", "11 22 33 44 55 66\n");
    const std::string src = R"(
        module m;
            logic [7:0] q [$];
            integer i, k;
            logic [3:0] lo4;
            byte        sb;
            bit  [7:0]  hi8;
            bit  [99:0] w3, wbig;
            task automatic fresh;
                q.delete();
                repeat (6) q.push_back(8'bx);
                repeat (2) q.push_front(q.pop_back());
            endtask
            task automatic show;
                for (i = 0; i < q.size(); i = i + 1) $write("%h ", q[i]);
                $display("size=%0d", q.size());
            endtask
            initial begin
                fresh; $readmemh("@A6@", q[1:3]);    show;
                fresh; $readmemh("@A6@", q[2:$]);    show;
                fresh; $readmemh("@A6@", q[0:$-1]);  show;
                fresh; $readmemh("@A6@", q[$:$]);    show;
                fresh; $readmemh("@A6@", q[-2:1]);   show;
                fresh; $readmemh("@A6@", q[4:9]);    show;
                fresh; $readmemh("@A6@", q[-9:9]);   show;
                fresh; k = 1;  $readmemh("@A6@", q[k +: 3]); show;
                fresh; k = 4;  $readmemh("@A6@", q[k -: 3]); show;
                fresh; k = -1; $readmemh("@A6@", q[k +: 3]); show;
                fresh; k = 4;  $readmemh("@A6@", q[k +: 5]); show;
                fresh; k = 7;  $readmemh("@A6@", q[k -: 3]); show;
                fresh; lo4 = 4'd2;   $readmemh("@A6@", q[lo4:$]);  show;
                fresh; sb = -2;      $readmemh("@A6@", q[sb:1]);   show;
                fresh; hi8 = 8'd200; $readmemh("@A6@", q[1:hi8]);  show;
                fresh; w3 = 100'd3;  $readmemh("@A6@", q[w3:$]);   show;
                fresh; wbig = 100'd1 << 80; $readmemh("@A6@", q[1:wbig]); show;
                fresh; $readmemh("@A6@", q[wbig:$]); show;
            end
        endmodule
    )";
    CHECK(run_capture(with_path(src, "@A6@", "clotho_readmem_qs6_test.hex")) ==
          "xx 11 22 33 xx xx size=6\n"
          "xx xx 11 22 33 44 size=6\n"
          "11 22 33 44 55 xx size=6\n"
          "xx xx xx xx xx 11 size=6\n"
          "11 22 xx xx xx xx size=6\n"
          "xx xx xx xx 11 22 size=6\n"
          "11 22 33 44 55 66 size=6\n"
          "xx 11 22 33 xx xx size=6\n"
          "xx xx 11 22 33 xx size=6\n"
          "11 22 xx xx xx xx size=6\n"
          "xx xx xx xx 11 22 size=6\n"
          "xx xx xx xx xx 11 size=6\n"
          "xx xx 11 22 33 44 size=6\n"
          "11 22 xx xx xx xx size=6\n"
          "xx 11 22 33 44 55 size=6\n"
          "xx xx xx 11 22 33 size=6\n"
          "xx 11 22 33 44 55 size=6\n"
          "xx xx xx xx xx xx size=6\n");
    std::remove("clotho_readmem_qs6_test.hex");
}

// A slice of a queue that selects no element (a > b, wholly before or past the queue, an x or z
// bound, a width of 0, an empty queue) names no word, as an empty queue does (note 68): nothing is
// loaded, and the file is not even opened, which the missing one would report.
TEST_CASE("$readmemh into a slice of a queue that selects no element does nothing") {
    const std::string design = R"(
        module m;
            logic [7:0] q [$];
            integer i, k;
            task automatic fresh;
                q.delete();
                repeat (6) q.push_back(8'bx);
                repeat (2) q.push_front(q.pop_back());
            endtask
            task automatic show;
                for (i = 0; i < q.size(); i = i + 1) $write("%h ", q[i]);
                $display("size=%0d", q.size());
            endtask
            initial begin
                fresh; $readmemh("clotho_readmem_qs_missing.hex", q[3:1]);   show;
                fresh; $readmemh("clotho_readmem_qs_missing.hex", q[7:9]);   show;
                fresh; $readmemh("clotho_readmem_qs_missing.hex", q[-3:-1]); show;
                fresh; k = 'x; $readmemh("clotho_readmem_qs_missing.hex", q[k:3]);  show;
                fresh; k = 'z; $readmemh("clotho_readmem_qs_missing.hex", q[1:k]);  show;
                fresh; k = 'x; $readmemh("clotho_readmem_qs_missing.hex", q[k +: 2]); show;
                fresh; k = 1;  $readmemh("clotho_readmem_qs_missing.hex", q[k +: 0]); show;
                q.delete(); $readmemh("clotho_readmem_qs_missing.hex", q[0:$]); show;
            end
        endmodule
    )";
    const std::string none = "xx xx xx xx xx xx size=6\n";
    CHECK(run_capture(design) == none + none + none + none + none + none + none + "size=0\n");
    CHECK(count_substr(run_capture_stderr(design), "cannot open file") == 0);
}

// A slice's range bounds the addresses of a load as a fixed slice's does (21.4: "any start_addr and
// finish_addr arguments shall fall within the bounds of the slice's range", note 67), and for a
// queue slice that range is what is left of it after the queue has clipped it: `q[3:9]` of six is
// [3:5]. Oracle: iverilog 13, through the load of a memory `s[lo:hi]` for the cases inside the
// range (it has no slice, so a start or finish outside one is derived from 21.4).
TEST_CASE("$readmemh into a slice of a queue takes start, finish and file addresses inside the slice") {
    write_file("clotho_readmem_qsa6_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_readmem_qsat_test.hex", "@2 aa bb\n");
    write_file("clotho_readmem_qsa2_test.hex", "a1 a2\n");
    const std::string src = R"(
        module m;
            logic [7:0] q [$];
            integer i;
            task automatic fresh;
                q.delete();
                repeat (6) q.push_back(8'bx);
                repeat (2) q.push_front(q.pop_back());
            endtask
            task automatic show;
                for (i = 0; i < q.size(); i = i + 1) $write("%h ", q[i]);
                $display("size=%0d", q.size());
            endtask
            initial begin
                fresh; $readmemh("@AT@", q[1:4]);        show;
                fresh; $readmemh("@AT@", q[3:5]);        show;
                fresh; $readmemh("@A6@", q[1:4], 2);     show;
                fresh; $readmemh("@A6@", q[1:4], 3, 2);  show;
                fresh; $readmemh("@A6@", q[1:4], 2, 4);  show;
                fresh; $readmemh("@A6@", q[1:4], 5);     show;
                fresh; $readmemh("@A6@", q[1:4], 2, 5);  show;
                fresh; $readmemh("@A6@", q[3:9], 8);     show;
                fresh; $readmemh("@A6@", q[3:9], 4);     show;
                fresh; $readmemh("@A2@", q[1:3]);        show;
            end
        endmodule
    )";
    const std::string design =
      with_path(with_path(with_path(src, "@A6@", "clotho_readmem_qsa6_test.hex"), "@AT@", "clotho_readmem_qsat_test.hex"),
                "@A2@", "clotho_readmem_qsa2_test.hex");
    const std::string none = "xx xx xx xx xx xx size=6\n";
    CHECK(run_capture(design) == "xx xx aa bb xx xx size=6\n" + none +
                                   "xx xx 11 22 33 xx size=6\n"
                                   "xx xx 22 11 xx xx size=6\n"
                                   "xx xx 11 22 33 xx size=6\n" +
                                   none + none + none +
                                   "xx xx xx xx 11 22 size=6\n"
                                   "xx a1 a2 xx xx xx size=6\n");
    const std::string err = run_capture_stderr(design);
    CHECK(count_substr(err, "error: $readmemh: address 2 in 'clotho_readmem_qsat_test.hex' is outside the address "
                            "range [3:5] of the load") == 1);
    CHECK(count_substr(err, "error: $readmemh: start address 5 is outside the slice range [1:4]") == 1);
    CHECK(count_substr(err, "error: $readmemh: finish address 5 is outside the slice range [1:4]") == 1);
    CHECK(count_substr(err, "error: $readmemh: start address 8 is outside the slice range [3:5]") == 1);
    CHECK(count_substr(err, "error:") == 4);
    CHECK(count_substr(err, "holds fewer words than the range [1:3]") == 1);
    std::remove("clotho_readmem_qsa6_test.hex");
    std::remove("clotho_readmem_qsat_test.hex");
    std::remove("clotho_readmem_qsa2_test.hex");
}

// $fread fills the slice the same way (21.3.4.4: `start` is the address of the first element, in the
// array the memory argument names, and `count` the most locations loaded): from the lowest address
// of the slice by default, never past its highest, and a start outside it reads nothing, warns and
// leaves the file where it was, as for a memory. A slice that selects no element names no word, so it
// returns 0 and leaves the file too. Oracle: iverilog 13, through the same read of a memory `s[lo:hi]`.
TEST_CASE("$fread into a slice of a queue fills the elements it selects") {
    write_file("clotho_fread_qs_test.bin", std::string("\x11\x22\x33\x44\x55\x66\x77", 7));
    const std::string src = R"(
        module m;
            logic [7:0] q [$];
            integer i, k, fd, rc;
            task automatic fresh;
                q.delete();
                repeat (6) q.push_back(8'bx);
                repeat (2) q.push_front(q.pop_back());
            endtask
            task automatic show;
                for (i = 0; i < q.size(); i = i + 1) $write("%h ", q[i]);
                $display("size=%0d", q.size());
            endtask
            initial begin
                fresh; fd = $fopen("@B7@", "rb"); rc = $fread(q[1:3], fd);       $write("rc=%0d first=%0h ", rc, $fgetc(fd)); $fclose(fd); show;
                fresh; fd = $fopen("@B7@", "rb"); rc = $fread(q[2:$], fd, 3);    $write("rc=%0d first=%0h ", rc, $fgetc(fd)); $fclose(fd); show;
                fresh; fd = $fopen("@B7@", "rb"); rc = $fread(q[1:4], fd, 2, 2); $write("rc=%0d first=%0h ", rc, $fgetc(fd)); $fclose(fd); show;
                fresh; fd = $fopen("@B7@", "rb"); rc = $fread(q[1:3], fd, 4);    $write("rc=%0d first=%0h ", rc, $fgetc(fd)); $fclose(fd); show;
                fresh; fd = $fopen("@B7@", "rb"); rc = $fread(q[-2:9], fd);      $write("rc=%0d first=%0h ", rc, $fgetc(fd)); $fclose(fd); show;
                fresh; k = 'x; fd = $fopen("@B7@", "rb"); rc = $fread(q[k:3], fd);     $write("rc=%0d first=%0h ", rc, $fgetc(fd)); $fclose(fd); show;
                fresh; k = 3;  fd = $fopen("@B7@", "rb"); rc = $fread(q[k -: 2], fd);  $write("rc=%0d first=%0h ", rc, $fgetc(fd)); $fclose(fd); show;
            end
        endmodule
    )";
    const std::string design = with_path(src, "@B7@", "clotho_fread_qs_test.bin");
    CHECK(run_capture(design) == "rc=3 first=44 xx 11 22 33 xx xx size=6\n"
                                 "rc=3 first=44 xx xx xx 11 22 33 size=6\n"
                                 "rc=2 first=33 xx xx 11 22 xx xx size=6\n"
                                 "rc=0 first=11 xx xx xx xx xx xx size=6\n"
                                 "rc=6 first=77 11 22 33 44 55 66 size=6\n"
                                 "rc=0 first=11 xx xx xx xx xx xx size=6\n"
                                 "rc=2 first=33 xx xx 11 22 xx xx size=6\n");
    CHECK(count_substr(run_capture_stderr(design), "warning: $fread start address 4 is outside the memory range [1:3]") ==
          1);
    std::remove("clotho_fread_qs_test.bin");
}

// The element kinds of a queue slice: 4-state values with x and z, a 2-state element (x and z read as
// 0, LRM 21.4.2), elements wider than 64 bits, and a queue of fixed arrays, whose words are rows
// (21.4.3, note 66 of docs/LRM_NOTES.md) addressed by their index in the queue. Every ring wraps (its
// first element is on its last slot). Oracle: iverilog 13, through the same load of a memory
// `s[lo:hi]` (it has no 2-state element: derived from 21.4.2).
TEST_CASE("$readmem into a slice of a queue of 4-state, 2-state, wide and array elements") {
    write_file("clotho_readmem_qsk4_test.bin", "0x01 1zzz 1010 xx11\n");
    write_file("clotho_readmem_qsk2_test.hex", "ff z1 3x 77\n");
    write_file("clotho_readmem_qskw_test.hex",
               "DEADBEEFCAFEBABE0123456789ABCDEF\n"
               "FEDCBA9876543210zzzzzzzzxxxxxxxx\n"
               "00000000000000000000000000000042\n");
    write_file("clotho_readmem_qskn_test.hex", "01 02 03 04 05 06 07 08 09 0a 0b 0c\n");
    const std::string src = R"(
        module m;
            logic [3:0]   f [$];
            bit   [7:0]   g [$];
            logic [127:0] w [$];
            logic [7:0]   qn [$][0:2];
            logic [7:0]   row [0:2];
            integer i, j;
            initial begin
                f.push_front(4'bx);
                repeat (3) f.push_back(4'bx);
                $readmemb("@K4@", f[1:3]);
                for (i = 0; i < 4; i = i + 1) $write("%b ", f[i]);
                $write("\n");
                g.push_front(8'hee);
                repeat (3) g.push_back(8'hee);
                $readmemh("@K2@", g[1:2]);
                for (i = 0; i < 4; i = i + 1) $write("%h ", g[i]);
                $write("\n");
                w.push_front('x);
                repeat (3) w.push_back('x);
                $readmemh("@KW@", w[1:$]);
                for (i = 0; i < 4; i = i + 1) $display("%h_%h", w[i][127:64], w[i][63:0]);
                row = '{default: 8'bx};
                qn.push_front(row);
                repeat (3) qn.push_back(row);
                $readmemh("@KN@", qn[1:2]);
                for (i = 0; i < 4; i = i + 1) begin
                    for (j = 0; j < 3; j = j + 1) $write("%h", qn[i][j]);
                    $write(" ");
                end
                $display("size=%0d", qn.size());
            end
        endmodule
    )";
    const std::string design = with_path(
      with_path(with_path(with_path(src, "@K4@", "clotho_readmem_qsk4_test.bin"), "@K2@",
                          "clotho_readmem_qsk2_test.hex"),
                "@KW@", "clotho_readmem_qskw_test.hex"),
      "@KN@", "clotho_readmem_qskn_test.hex");
    CHECK(run_capture(design) == "xxxx 0x01 1zzz 1010 \n"
                                 "ee ff 01 ee \n"
                                 "xxxxxxxxxxxxxxxx_xxxxxxxxxxxxxxxx\n"
                                 "deadbeefcafebabe_0123456789abcdef\n"
                                 "fedcba9876543210_zzzzzzzzxxxxxxxx\n"
                                 "0000000000000000_0000000000000042\n"
                                 "xxxxxx 010203 040506 xxxxxx size=4\n");
    std::remove("clotho_readmem_qsk4_test.bin");
    std::remove("clotho_readmem_qsk2_test.hex");
    std::remove("clotho_readmem_qskw_test.hex");
    std::remove("clotho_readmem_qskn_test.hex");
}

// A load into a slice is a write of the queue, so it wakes what waits on an element, as a load of the
// whole queue does, and only if it changed a leaf (LRM 9.4.2, 9.4.3): an element the slice does not
// select is not changed, so its waiter sleeps on. Oracle: the same waits on a fixed memory in iverilog
// 13 (see "$readmemh wakes the memory's waiters only when it changes it"); iverilog has no queue slice.
TEST_CASE("a load into a slice of a queue wakes the waiters of its elements") {
    write_file("clotho_readmem_qsw_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_fread_qsw_test.bin", "\xaa\xbb\xcc\xdd");
    const std::string src = R"(
        module m;
            logic [7:0] q [$];
            integer at2 = -1, again2 = -1, atw = -1, at_far = -1, at_f = -1, fd, rc;
            initial begin
                repeat (6) q.push_back(8'bx);
                repeat (2) q.push_front(q.pop_back());
            end
            initial begin #1; @(q[2]) at2 = $time; @(q[2]) again2 = $time; end
            initial begin #1; wait (q[3] == 8'h22) atw = $time; end
            initial begin #1; @(q[5]) at_far = $time; end
            initial begin #8; @(q[1]) at_f = $time; end
            initial begin
                #5 $readmemh("@A6@", q[2:3]);
                #1 $display("%0d %0d %0d", at2, atw, at_far);
                $readmemh("@A6@", q[2:3]);
                #1 $display("%0d", again2);
                #3 fd = $fopen("@AA@", "rb");
                rc = $fread(q[1:2], fd);
                $fclose(fd);
                #1 $display("rc=%0d at_f=%0d %h", rc, at_f, q[1]);
            end
        endmodule
    )";
    CHECK(run_capture(with_path(with_path(src, "@A6@", "clotho_readmem_qsw_test.hex"), "@AA@",
                                "clotho_fread_qsw_test.bin")) == "5 5 -1\n-1\nrc=2 at_f=10 aa\n");
    std::remove("clotho_readmem_qsw_test.hex");
    std::remove("clotho_fread_qsw_test.bin");
}

// A queue that is a member of an unpacked struct (alone or in an array of them), a property of a
// class object (static too), a member of the interface a virtual interface handle names, a queue
// of another instance, a `ref` argument, a local of a task, an element of a queue of queues or an
// entry of an associative array is a queue like any other, and a slice of it is loaded where the
// queue is. An entry of an associative array is created by the load as by a store (LRM 7.8.7).
// Oracle: the same loads of a fixed memory `s[lo:hi]` in iverilog 13 for the placement (it has none
// of these homes for a queue).
TEST_CASE("$readmem and $fread into a slice of a queue held by a struct, a class, a ref argument or another "
          "container") {
    write_file("clotho_readmem_qsh_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_fread_qsh_test.bin", std::string("\x11\x22\x33\x44\x55\x66\x77", 7));
    const std::string src = R"(
        interface bus_if;
            logic [7:0] q [$];
        endinterface
        module sub;
            logic [7:0] q [$];
        endmodule
        module m;
            typedef struct { logic [7:0] pad; logic [7:0] q [$]; } s_t;
            class C;
                logic [7:0] q [$];
                static logic [7:0] sq [$];
            endclass
            bus_if bi();
            virtual bus_if vi;
            sub u();
            s_t s, sa [0:1];
            C c;
            logic [7:0] qq [$][$];
            logic [7:0] aa [int][$];
            logic [7:0] loc [$];
            integer i, fd, rc;
            task automatic fresh(ref logic [7:0] r [$]);
                r.delete();
                repeat (6) r.push_back(8'bx);
                repeat (2) r.push_front(r.pop_back());
            endtask
            task automatic show(ref logic [7:0] r [$]);
                for (i = 0; i < r.size(); i = i + 1) $write("%h ", r[i]);
                $display("size=%0d", r.size());
            endtask
            task automatic load(ref logic [7:0] r [$]);
                $readmemh("@A6@", r[1:3]);
            endtask
            task automatic local_load;
                logic [7:0] l [$];
                fresh(l);
                $readmemh("@A6@", l[2:$]);
                show(l);
            endtask
            initial begin
                c = new;
                fresh(s.q);     $readmemh("@A6@", s.q[1:3]);     show(s.q);
                fresh(sa[1].q); $readmemh("@A6@", sa[1].q[2:$]); show(sa[1].q);
                fresh(c.q);     $readmemh("@A6@", c.q[1:3]);     show(c.q);
                fresh(C::sq);   $readmemh("@A6@", C::sq[0:1]);   show(C::sq);
                fresh(loc);     load(loc);                       show(loc);
                local_load;
                qq.delete(); qq.push_back(loc); qq.push_back(loc); fresh(qq[1]);
                $readmemh("@A6@", qq[1][1:3]); show(qq[1]);
                fresh(aa[3]);   $readmemh("@A6@", aa[3][1:3]);   show(aa[3]);
                $display("%0d", aa.num());
                aa.delete(); $readmemh("@A6@", aa[5][0:1]); show(aa[5]);
                $display("%0d %0d", aa.num(), aa[5].size());
                fd = $fopen("@B7@", "rb"); rc = $fread(c.q[4:$], fd); $fclose(fd);
                $write("rc=%0d ", rc); show(c.q);
                bi.q.push_front(8'bx); repeat (3) bi.q.push_back(8'bx);
                u.q.push_front(8'bx);  repeat (3) u.q.push_back(8'bx);
                vi = bi;
                $readmemh("@A6@", vi.q[1:2]);
                for (i = 0; i < 4; i = i + 1) $write("%h ", bi.q[i]);
                $display("size=%0d", bi.q.size());
                $readmemh("@A6@", u.q[2:$]);
                for (i = 0; i < 4; i = i + 1) $write("%h ", u.q[i]);
                $display("size=%0d", u.q.size());
                fd = $fopen("@B7@", "rb"); rc = $fread(vi.q[0:1], fd); $fclose(fd);
                for (i = 0; i < 4; i = i + 1) $write("%h ", bi.q[i]);
                $display("rc=%0d", rc);
            end
        endmodule
    )";
    CHECK(run_capture(with_path(with_path(src, "@A6@", "clotho_readmem_qsh_test.hex"), "@B7@",
                                "clotho_fread_qsh_test.bin")) == "xx 11 22 33 xx xx size=6\n"
                                                                  "xx xx 11 22 33 44 size=6\n"
                                                                  "xx 11 22 33 xx xx size=6\n"
                                                                  "11 22 xx xx xx xx size=6\n"
                                                                  "xx 11 22 33 xx xx size=6\n"
                                                                  "xx xx 11 22 33 44 size=6\n"
                                                                  "xx 11 22 33 xx xx size=6\n"
                                                                  "xx 11 22 33 xx xx size=6\n"
                                                                  "1\n"
                                                                  "size=0\n"
                                                                  "1 0\n"
                                                                  "rc=2 xx 11 22 33 11 22 size=6\n"
                                                                  "xx 11 22 xx size=4\n"
                                                                  "xx xx 11 22 size=4\n"
                                                                  "11 22 22 xx rc=2\n");
    std::remove("clotho_readmem_qsh_test.hex");
    std::remove("clotho_fread_qsh_test.bin");
}

// A dynamic array of fixed arrays is a memory of two dimensions whose highest has the
// array's size: the file fills it row-major and an address names a row (21.4.3, note 66
// of docs/LRM_NOTES.md). The first load has the same output in iverilog 13 for a fixed
// `m[0:1][0:2]`; the others are derived from 21.4.3 (iverilog takes addresses as leaf
// indices).
TEST_CASE("$readmemh into a dynamic array of fixed arrays, an element or a slice of one") {
    write_file("clotho_readmem_dqn_test.hex", "01 02 03 04 05 06 07 08 09 0a 0b 0c\n");
    const std::string src = R"(
        module m;
            logic [7:0] d [][0:2];
            integer i, j;
            task automatic show;
                for (i = 0; i < d.size(); i = i + 1) begin
                    for (j = 0; j < 3; j = j + 1) $write("%h", d[i][j]);
                    $write(" ");
                end
                $display("size=%0d", d.size());
            endtask
            initial begin
                d = new[2]; $readmemh("@T12@", d);         show;
                d = new[2]; $readmemh("@T12@", d[1]);      show;
                d = new[2]; $readmemh("@T12@", d, 1);      show;
                d = new[2]; $readmemh("@T12@", d[0][1:2]); show;
                d = new[2]; $readmemh("@T12@", d[5]);      show;
            end
        endmodule
    )";
    CHECK(run_capture(with_path(src, "@T12@", "clotho_readmem_dqn_test.hex")) ==
          "010203 040506 size=2\n"
          "xxxxxx 010203 size=2\n"
          "xxxxxx 010203 size=2\n"
          "xx0102 xxxxxx size=2\n"
          "xxxxxx xxxxxx size=2\n");
    std::remove("clotho_readmem_dqn_test.hex");
}

// An empty dynamic array or queue has no address, so the load names no word: nothing is
// opened or read, and `$fread` returns 0 and leaves the file where it was (note 67 of
// docs/LRM_NOTES.md gives a fixed array the same rule for a target that names no word).
TEST_CASE("a load into an empty dynamic array or queue does nothing") {
    write_file("clotho_readmem_dqe_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_fread_dqe_test.bin", std::string("\x11\x22\x33\x44\x55\x66\x77", 7));
    const std::string src = R"(
        module m;
            logic [7:0] d [];
            logic [7:0] q [$];
            integer fd, rc;
            initial begin
                $readmemh("@A6@", d);
                $readmemh("@A6@", q);
                fd = $fopen("@B7@", "rb");
                rc = $fread(d, fd);
                $display("%0d %0d %0d first=%0h", d.size(), q.size(), rc, $fgetc(fd));
                rc = $fread(q, fd);
                $display("rc=%0d first=%0h", rc, $fgetc(fd));
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(with_path(with_path(src, "@A6@", "clotho_readmem_dqe_test.hex"), "@B7@",
                                "clotho_fread_dqe_test.bin")) == "0 0 0 first=11\nrc=0 first=22\n");
    std::remove("clotho_readmem_dqe_test.hex");
    std::remove("clotho_fread_dqe_test.bin");
}

// A load is a write of the dynamic array or queue, so it wakes what waits on an
// element: an event control, a level wait, whichever the load, and only if it changed a
// leaf (LRM 9.4.2, 9.4.3). The wake is the container's, as an element store's. Oracle:
// the same waits on a fixed memory in iverilog 13 (see "$readmemh wakes the memory's
// waiters only when it changes it"); iverilog has no dynamic array to wait on.
TEST_CASE("a load into a dynamic array or a queue wakes the waiters of its elements") {
    write_file("clotho_readmem_dqw_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_fread_dqw_test.bin", "\xaa\xbb\xcc\xdd");
    const std::string src = R"(
        module m;
            logic [7:0] d [];
            logic [7:0] q [$];
            integer at_d = -1, again_d = -1, at_q = -1, again_q = -1, at_wd = -1, at_wq = -1, at_f = -1, fd, rc;
            initial begin
                d = new[3];
                q.push_front(8'bx);
                q.push_back(8'bx);
                q.push_back(8'bx);
            end
            initial begin #1; @(d[1]) at_d = $time; @(d[1]) again_d = $time; end
            initial begin #1; @(q[1]) at_q = $time; @(q[1]) again_q = $time; end
            initial begin #1; wait (d[2] == 8'h33) at_wd = $time; end
            initial begin #1; wait (q[2] == 8'h33) at_wq = $time; end
            initial begin #8; @(d[0]) at_f = $time; end
            initial begin
                #5 $readmemh("@A6@", d);
                $readmemh("@A6@", q);
                #1 $display("%0d %0d %0d %0d", at_d, at_q, at_wd, at_wq);
                $readmemh("@A6@", d);
                $readmemh("@A6@", q);
                #1 $display("%0d %0d", again_d, again_q);
                #3 fd = $fopen("@AA@", "rb");
                rc = $fread(d, fd);
                $fclose(fd);
                #1 $display("rc=%0d at_f=%0d %h", rc, at_f, d[0]);
            end
        endmodule
    )";
    CHECK(run_capture(with_path(with_path(src, "@A6@", "clotho_readmem_dqw_test.hex"), "@AA@",
                                "clotho_fread_dqw_test.bin")) == "5 5 5 5\n-1 -1\nrc=3 at_f=10 aa\n");
    std::remove("clotho_readmem_dqw_test.hex");
    std::remove("clotho_fread_dqw_test.bin");
}

// A dynamic array that is a local of a task is a target like any other.
TEST_CASE("a load into a dynamic array local to a task") {
    write_file("clotho_readmem_dql_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_fread_dql_test.bin", std::string("\x11\x22\x33\x44\x55\x66\x77", 7));
    const std::string src = R"(
        module m;
            task automatic load(string f);
                logic [7:0] loc [];
                int fd, rc;
                loc = new[3];
                $readmemh(f, loc);
                $display("%h %h %h", loc[0], loc[1], loc[2]);
                fd = $fopen("@B7@", "rb");
                rc = $fread(loc, fd);
                $fclose(fd);
                $display("rc=%0d %h %h %h", rc, loc[0], loc[1], loc[2]);
            endtask
            initial load("@A6@");
        endmodule
    )";
    CHECK(run_capture(with_path(with_path(src, "@A6@", "clotho_readmem_dql_test.hex"), "@B7@",
                                "clotho_fread_dql_test.bin")) == "11 22 33\nrc=3 11 22 33\n");
    std::remove("clotho_readmem_dql_test.hex");
    std::remove("clotho_fread_dql_test.bin");
}

// A queue of fixed arrays is a memory of two dimensions whose highest is the queue: the
// runtime walks the ring a row at a time (note 66 and 68 of docs/LRM_NOTES.md). The first
// row is on the ring's last slot, the others start again at its first. Derived from
// 21.4.3 (iverilog 13 has no queue to load).
TEST_CASE("$readmemh into a queue of fixed arrays walks its ring a row at a time") {
    write_file("clotho_readmem_qn_test.hex", "01 02 03 04 05 06 07 08 09 0a 0b 0c\n");
    const std::string src = R"(
        module m;
            logic [7:0] qn [$][0:2];
            logic [7:0] row [0:2];
            integer i, j;
            task automatic show;
                for (i = 0; i < qn.size(); i = i + 1) begin
                    for (j = 0; j < 3; j = j + 1) $write("%h", qn[i][j]);
                    $write(" ");
                end
                $display("size=%0d", qn.size());
            endtask
            task automatic fresh;
                qn.delete();
                row = '{default: 8'bx};
                qn.push_front(row);
                qn.push_back(row);
                qn.push_back(row);
            endtask
            initial begin
                fresh; $readmemh("@T12@", qn);         show;
                fresh; $readmemh("@T12@", qn, 2);      show;
                fresh; $readmemh("@T12@", qn[1]);      show;
                fresh; $readmemh("@T12@", qn[2][1:2]); show;
            end
        endmodule
    )";
    CHECK(run_capture(with_path(src, "@T12@", "clotho_readmem_qn_test.hex")) ==
          "010203 040506 070809 size=3\n"
          "xxxxxx xxxxxx 010203 size=3\n"
          "xxxxxx 010203 xxxxxx size=3\n"
          "xxxxxx xxxxxx xx0102 size=3\n");
    std::remove("clotho_readmem_qn_test.hex");
}

// An array that is a local of a task, or is bound to a `ref` argument, is loaded where it
// is; a waiter on the actual of a `ref` argument hears the load, as it hears a store
// through the argument. Oracle: iverilog 13 for the local (it has no `ref` array).
TEST_CASE("a load into a fixed array local to a task or bound to a ref argument") {
    write_file("clotho_readmem_ref_test.hex", "11 22 33 44 55 66\n");
    const std::string src = R"(
        module m;
            logic [7:0] mem [0:3];
            logic [7:0] watched [0:3];
            integer at = -1;
            task automatic local_load;
                logic [7:0] loc [0:3];
                $readmemh("@A6@", loc);
                $display("%h %h %h %h", loc[0], loc[1], loc[2], loc[3]);
            endtask
            task automatic load(ref logic [7:0] a [0:3]);
                $readmemh("@A6@", a);
            endtask
            initial begin #1; @(watched[1]) at = $time; end
            initial begin
                local_load;
                load(mem);
                $display("%h %h %h %h", mem[0], mem[1], mem[2], mem[3]);
                #5 load(watched);
                #1 $display("%h %h %h %h at=%0d", watched[0], watched[1], watched[2], watched[3], at);
            end
        endmodule
    )";
    CHECK(run_capture(with_path(src, "@A6@", "clotho_readmem_ref_test.hex")) ==
          "11 22 33 44\n11 22 33 44\n11 22 33 44 at=5\n");
    std::remove("clotho_readmem_ref_test.hex");
}

// A member of an unpacked struct, or of an element of an array of them, is an array like
// any other, laid out inside the struct: the load must leave the neighbouring members
// alone, and the waiters of the struct hear it. Oracle: the same load of a fixed memory in
// iverilog 13 (it has no unpacked struct), compared in the design; z digits are read back
// to pin the may-z seed of a struct signal.
TEST_CASE("$readmem and $fread into a struct member or a member of an array of structs") {
    write_file("clotho_readmem_st_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_readmem_stz_test.bin", "0x01 1zzz\n");
    write_file("clotho_fread_st_test.bin", std::string("\x11\x22\x33\x44\x55", 5));
    const std::string src = R"(
        module m;
            typedef struct { int a; logic [7:0] mem [0:3]; shortint b; } s_t;
            typedef struct { int a; logic [3:0] z [0:1]; } z_t;
            s_t s;
            s_t sa [0:2];
            z_t zs;
            logic [7:0] f [0:3];
            integer i, k, same, fd, rc, at_e = -1, at_w = -1, at_sa = -1;
            task automatic fresh;
                s.a = 'haaaa5555; s.b = 16'h1234;
                for (i = 0; i < 3; i = i + 1) begin sa[i].a = int'(i + 1); sa[i].b = 16'(i + 10); end
                for (i = 0; i < 4; i = i + 1) begin s.mem[i] = 8'bx; f[i] = 8'bx; sa[0].mem[i] = 8'bx; sa[1].mem[i] = 8'bx; sa[2].mem[i] = 8'bx; end
            endtask
            task automatic show_s;
                same = 1;
                for (i = 0; i < 4; i = i + 1) begin
                    $write("%h ", s.mem[i]);
                    if (f[i] !== s.mem[i]) same = 0;
                end
                $display("same=%0d a=%h b=%h", same, s.a, s.b);
            endtask
            task automatic show_sa;
                for (k = 0; k < 3; k = k + 1) begin
                    for (i = 0; i < 4; i = i + 1) $write("%h", sa[k].mem[i]);
                    $write("/%0d/%0d ", sa[k].a, sa[k].b);
                end
                $display("");
            endtask
            initial begin #1; @(s.mem[1]) at_e = $time; end
            initial begin #1; @(sa[2].mem[3]) at_w = $time; end
            initial begin
                #5;
                fresh; $readmemh("@A6@", s.mem); $readmemh("@A6@", f); show_s;
                fresh; $readmemh("@A6@", s.mem, 1, 2); $readmemh("@A6@", f, 1, 2); show_s;
                fresh; $readmemh("@A6@", s.mem, 3, 1); $readmemh("@A6@", f, 3, 1); show_s;
                fresh; k = 3; $readmemh("@A6@", s.mem[k +: 2]); $readmemh("@A6@", f[k +: 2]); show_s;
                fresh; $readmemh("@A6@", sa[2].mem); show_sa;
                fresh; k = 7; $readmemh("@A6@", sa[k].mem); show_sa;
                fresh; fd = $fopen("@B5@", "rb"); rc = $fread(s.mem, fd); $fclose(fd); $write("rc=%0d ", rc); show_s;
                $readmemb("@Z@", zs.z);
                $display("%b %b", zs.z[0], zs.z[1]);
                $readmemh("@A6@", sa[2].mem);
                #1 $display("%0d %0d", at_e, at_w);
            end
        endmodule
    )";
    const std::string design = with_path(with_path(with_path(src, "@A6@", "clotho_readmem_st_test.hex"), "@Z@",
                                                   "clotho_readmem_stz_test.bin"),
                                         "@B5@", "clotho_fread_st_test.bin");
    CHECK(run_capture(design) ==
          "11 22 33 44 same=1 a=aaaa5555 b=1234\n"
          "xx 11 22 xx same=1 a=aaaa5555 b=1234\n"
          "xx 33 22 11 same=1 a=aaaa5555 b=1234\n"
          "xx xx xx 11 same=1 a=aaaa5555 b=1234\n"
          "xxxxxxxx/1/10 xxxxxxxx/2/11 11223344/3/12 \n"
          "xxxxxxxx/1/10 xxxxxxxx/2/11 xxxxxxxx/3/12 \n"
          "rc=4 11 22 33 44 same=0 a=aaaa5555 b=1234\n"
          "0x01 1zzz\n"
          "5 5\n");
    std::remove("clotho_readmem_st_test.hex");
    std::remove("clotho_readmem_stz_test.bin");
    std::remove("clotho_fread_st_test.bin");
}

// A class property is an array in the object's body, reached through the handle (a derived
// class's handle and a method's implicit `this` included), or a shared slot when static.
// A dynamic array or queue property wakes `wait` through its change notifier. Oracle: the
// same load of a fixed memory in iverilog 13 (it has no class), compared by value.
TEST_CASE("$readmem and $fread into a class property, static or not") {
    write_file("clotho_readmem_cl_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_readmem_cl2_test.hex", "@2 aa bb\n");
    write_file("clotho_fread_cl_test.bin", std::string("\x11\x22\x33\x44\x55", 5));
    const std::string src = R"(
        class C;
            int a;
            logic [7:0] mem [0:3];
            logic [7:0] d [];
            logic [7:0] q [$];
            static logic [7:0] smem [0:3];
            int b;
            function new();
                a = 32'h11111111; b = 32'h22222222;
                d = new[4];
                q.push_front(8'bx); q.push_back(8'bx); q.push_back(8'bx); q.push_back(8'bx);
            endfunction
            function void load(string f);
                $readmemh(f, mem);
            endfunction
        endclass
        class D extends C;
            int c;
        endclass
        module m;
            C obj;
            D dobj;
            integer i, fd, rc, at_d = -1, at_s = -1;
            task automatic show(C o);
                for (i = 0; i < 4; i = i + 1) $write("%h ", o.mem[i]);
                $write("| ");
                for (i = 0; i < 4; i = i + 1) $write("%h ", o.d[i]);
                $write("| ");
                for (i = 0; i < 4; i = i + 1) $write("%h ", o.q[i]);
                $display("| a=%h b=%h", o.a, o.b);
            endtask
            initial begin #1; wait (obj.d[2] == 8'h33) at_d = $time; end
            initial begin #1; @(C::smem[1]) at_s = $time; end
            initial begin
                obj = new;
                #5;
                $readmemh("@A6@", obj.mem);
                $readmemh("@A6@", obj.d);
                $readmemh("@A6@", obj.q, 1, 2);
                show(obj);
                $readmemh("@A2@", obj.mem);
                show(obj);
                obj = new; obj.load("@A6@"); show(obj);
                dobj = new; $readmemh("@A6@", dobj.mem); $readmemh("@A2@", dobj.d, 1); show(dobj);
                obj = dobj; $readmemh("@A2@", obj.mem); show(dobj);
                fd = $fopen("@B5@", "rb"); rc = $fread(obj.d, fd); $fclose(fd);
                $display("rc=%0d", rc);
                $readmemh("@A6@", C::smem);
                $readmemh("@A2@", obj.smem, 1);
                for (i = 0; i < 4; i = i + 1) $write("%h ", C::smem[i]);
                $display("");
                #1 $display("%0d %0d", at_d, at_s);
            end
        endmodule
    )";
    const std::string design = with_path(with_path(with_path(src, "@A6@", "clotho_readmem_cl_test.hex"), "@A2@",
                                                   "clotho_readmem_cl2_test.hex"),
                                         "@B5@", "clotho_fread_cl_test.bin");
    CHECK(run_capture(design) == "11 22 33 44 | 11 22 33 44 | xx 11 22 xx | a=11111111 b=22222222\n"
                                 "11 22 aa bb | 11 22 33 44 | xx 11 22 xx | a=11111111 b=22222222\n"
                                 "11 22 33 44 | xx xx xx xx | xx xx xx xx | a=11111111 b=22222222\n"
                                 "11 22 33 44 | xx xx aa bb | xx xx xx xx | a=11111111 b=22222222\n"
                                 "11 22 aa bb | xx xx aa bb | xx xx xx xx | a=11111111 b=22222222\n"
                                 "rc=4\n"
                                 "11 22 aa bb \n"
                                 "5 5\n");
    std::remove("clotho_readmem_cl_test.hex");
    std::remove("clotho_readmem_cl2_test.hex");
    std::remove("clotho_fread_cl_test.bin");
}

// A member of an interface instance reached through a virtual interface handle (LRM 25.9)
// is loaded in the instance the handle names, and only there: a waiter that named the
// instance directly and one that waits through a handle both hear the load, the twin's
// does not. Whole memory, start and finish, a slice at a variable position, a row of a
// two-dimensional memory, a dynamic array, a queue, an array inside a struct member and
// `$fread` take the words a fixed memory takes (LRM 21.4, 21.3.4.4; iverilog 13 has no
// interface, so the values are those of the same load of a fixed memory). A container
// member's waiter hears the load as it hears a mutation (9.4.3).
TEST_CASE("$readmem and $fread into a member through a virtual interface") {
    write_file("clotho_readmem_vif_test.hex", "11 22 33 44 55 66\n");
    write_file("clotho_fread_vif_test.bin", std::string("\x11\x22\x33\x44\x55", 5));
    const std::string src = R"(
        interface ifc;
            int a;
            logic [7:0] mem [0:3];
            int b;
            logic [7:0] mm [0:1][0:2];
            logic [7:0] d [];
            logic [7:0] q [$];
            typedef struct { int x; logic [7:0] sm [0:1]; } s_t;
            s_t st;
        endinterface
        module m;
            ifc u1(), u2();
            virtual ifc v, v2;
            integer at_d = -1, at_v = -1, at_o = -1, at_w = -1, fd, rc, k;
            task automatic show(string s, virtual ifc h);
                $display("%s %h %h %h %h a=%0d b=%0d", s, h.mem[0], h.mem[1], h.mem[2], h.mem[3], h.a, h.b);
            endtask
            initial begin u1.a = 1; u1.b = 2; u2.a = 3; u2.b = 4; u2.d = new[3]; u2.q = {8'bx, 8'bx, 8'bx}; end
            initial begin v2 = u2; #1; @(v2.mem[1]) at_v = $time; end
            initial begin #1; @(u2.mem[1]) at_d = $time; end
            initial begin #1; @(u1.mem[1]) at_o = $time; end
            initial begin #1; wait (u2.d[1] == 8'h22) at_w = $time; end
            initial begin
                v = u2; #5;
                $readmemh("@A6@", v.mem);
                #1 show("u1", u1); show("u2", v);
                $display("at %0d %0d %0d", at_d, at_v, at_o);
                $readmemh("@A6@", v.mem, 1, 2); show("u2s", v);
                k = 2; $readmemh("@A6@", v.mem[k +: 2]); show("u2k", v);
                $readmemh("@A6@", v.mm[1]); $display("mm %h %h %h %h", u2.mm[1][0], u2.mm[1][1], u2.mm[1][2], u2.mm[0][0]);
                $readmemh("@A6@", v.d); #1 $display("d %h %h %h at_w=%0d", u2.d[0], u2.d[1], u2.d[2], at_w);
                $readmemh("@A6@", v.q, 1); $display("q %h %h %h", u2.q[0], u2.q[1], u2.q[2]);
                $readmemh("@A6@", v.st.sm); $display("sm %h %h x=%0d", u2.st.sm[0], u2.st.sm[1], u2.st.x);
                fd = $fopen("@B5@", "rb"); rc = $fread(v.mem, fd, 1, 2); $fclose(fd);
                $display("rc=%0d", rc); show("fr", v);
                #2 v = u1; $readmemh("@A6@", v.mem); show("u1", u1);
                #1 $display("at %0d %0d %0d", at_d, at_v, at_o);
            end
        endmodule
    )";
    CHECK(run_capture(with_path(with_path(src, "@A6@", "clotho_readmem_vif_test.hex"), "@B5@",
                                "clotho_fread_vif_test.bin")) ==
          "u1 xx xx xx xx a=1 b=2\n"
          "u2 11 22 33 44 a=3 b=4\n"
          "at 5 5 -1\n"
          "u2s 11 11 22 44 a=3 b=4\n"
          "u2k 11 11 11 22 a=3 b=4\n"
          "mm 11 22 33 xx\n"
          "d 11 22 33 at_w=6\n"
          "q xx 11 22\n"
          "sm 11 22 x=0\n"
          "rc=2\n"
          "fr 11 11 22 22 a=3 b=4\n"
          "u1 11 22 33 44 a=1 b=2\n"
          "at 5 5 9\n");
    std::remove("clotho_readmem_vif_test.hex");
    std::remove("clotho_fread_vif_test.bin");
}

// An `@` address of the file outside the range the task names is an error that ends the load,
// the words before it staying loaded (LRM 21.4: "the addresses in the data file shall be within
// the address range specified by the system task arguments; otherwise, an error message is
// issued, and the load operation is terminated"). The range is `start` through `finish`,
// `start` through the highest address when only `start` is given, else the whole memory.
// Oracle: iverilog 13 loads the same words and names the same addresses and ranges, for a
// descending task range, a descending declaration and a memory that starts above 0 too.
TEST_CASE("$readmem ends the load at a file address outside the range the task names") {
    write_file("clotho_readmem_ar1.hex", "aa bb\n@1 cc dd\n");
    write_file("clotho_readmem_ar2.hex", "aa bb\n@6 cc dd\n");
    write_file("clotho_readmem_ar3.hex", "aa bb\n@9 cc dd\n@3 ee\n");
    write_file("clotho_readmem_ar4.hex", "@5 aa @2 bb cc\n");
    write_file("clotho_readmem_ar5.hex", "aa bb\n@1\n");
    write_file("clotho_readmem_ar6.hex", "@1 aa bb\n");
    std::string design = R"(
        module m;
            logic [7:0] mem [0:7];
            logic [7:0] desc [7:0];
            logic [7:0] off [2:9];
            integer i;
            task automatic fresh;
                for (i = 0; i < 8; i = i + 1) begin mem[i] = 8'hxx; desc[i] = 8'hxx; end
                for (i = 2; i < 10; i = i + 1) off[i] = 8'hxx;
            endtask
            task automatic show;
                for (i = 0; i < 8; i = i + 1) $write("%h ", mem[i]);
                $display("");
            endtask
            initial begin
                fresh; $readmemh("@R1@", mem, 2, 5); show;
                fresh; $readmemh("@R2@", mem, 2, 5); show;
                fresh; $readmemh("@R1@", mem, 2); show;
                fresh; $readmemh("@R2@", desc, 5, 2);
                for (i = 0; i < 8; i = i + 1) $write("%h ", desc[i]);
                $display("");
                fresh; $readmemh("@R3@", mem); show;
                fresh; $readmemh("@R4@", mem, 2, 5); show;
                fresh; $readmemh("@R5@", mem, 2, 5); show;
                fresh; $readmemh("@R6@", off);
                for (i = 2; i < 10; i = i + 1) $write("%h ", off[i]);
                $display("");
            end
        endmodule
    )";
    for (int k = 1; k <= 6; ++k) {
        design = with_path(design, "@R" + std::to_string(k) + "@", "clotho_readmem_ar" + std::to_string(k) + ".hex");
    }
    CHECK(run_capture(design) == "xx xx aa bb xx xx xx xx \n"
                                 "xx xx aa bb xx xx xx xx \n"
                                 "xx xx aa bb xx xx xx xx \n"
                                 "xx xx xx xx bb aa xx xx \n"
                                 "aa bb xx xx xx xx xx xx \n"
                                 "xx xx bb cc xx aa xx xx \n"
                                 "xx xx aa bb xx xx xx xx \n"
                                 "xx xx xx xx xx xx xx xx \n");
    const std::string err = run_capture_stderr(design);
    const auto        has = [&](const char* file, int addr, const char* range) {
        return err.find("error: $readmemh: address " + std::to_string(addr) + " in 'clotho_readmem_" + file +
                        ".hex' is outside the address range " + range + " of the load") != std::string::npos;
    };
    CHECK(has("ar1", 1, "[2:5]"));
    CHECK(has("ar2", 6, "[2:5]"));
    CHECK(has("ar1", 1, "[2:7]"));
    CHECK(has("ar2", 6, "[5:2]"));
    CHECK(has("ar3", 9, "[0:7]"));
    CHECK(has("ar5", 1, "[2:5]"));
    CHECK(has("ar6", 1, "[2:9]"));
    CHECK(count_substr(err, "error:") == 7);
    // A load that an error ended, or whose file has addresses, is not short of words.
    CHECK(err.find("holds fewer") == std::string::npos);
    for (int k = 1; k <= 6; ++k) {
        std::remove(("clotho_readmem_ar" + std::to_string(k) + ".hex").c_str());
    }
}

// A slice's own range bounds the addresses of a load (LRM 21.4: "When slice syntax is used in
// the memory_name argument, any start_addr and finish_addr arguments shall fall within the
// bounds of the slice's range"), so a start or finish outside it loads nothing and is reported.
// iverilog 13 has no slice (it errors and loads nothing for a start or finish outside a whole
// memory); the words a start and finish inside the slice place are those of the same load of a
// whole memory.
TEST_CASE("$readmem into a slice with a start or finish outside its range loads nothing") {
    write_file("clotho_readmem_sl1.hex", "11 22\n");
    const std::string src = R"(
        module m;
            logic [7:0] a [0:7];
            logic [7:0] b [7:0];
            logic [7:0] d [];
            integer i, k;
            task automatic fresh;
                d = new[8];
                for (i = 0; i < 8; i = i + 1) begin a[i] = 8'hxx; b[i] = 8'hxx; d[i] = 8'hxx; end
            endtask
            task automatic show;
                for (i = 0; i < 8; i = i + 1) $write("%h%h%h ", a[i], b[i], d[i]);
                $display("");
            endtask
            initial begin
                fresh; $readmemh("@S@", a[2:5], 6); show;
                fresh; $readmemh("@S@", a[2:5], 1, 4); show;
                fresh; $readmemh("@S@", a[2:5], 2, 6); show;
                fresh; k = 1; $readmemh("@S@", a[k +: 3], 4); show;
                fresh; $readmemh("@S@", b[5:2], 6); show;
                fresh; $readmemh("@S@", d[2:5], 6); show;
                fresh; $readmemh("@S@", a[2:5], 3, 4); $readmemh("@S@", b[5:2], 4, 3); $readmemh("@S@", d[2:5], 3, 4);
                show;
            end
        endmodule
    )";
    const std::string design = with_path(src, "@S@", "clotho_readmem_sl1.hex");
    const std::string none   = "xxxxxx xxxxxx xxxxxx xxxxxx xxxxxx xxxxxx xxxxxx xxxxxx \n";
    CHECK(run_capture(design) == none + none + none + none + none + none +
                                   "xxxxxx xxxxxx xxxxxx 112211 221122 xxxxxx xxxxxx xxxxxx \n");
    const std::string err = run_capture_stderr(design);
    CHECK(count_substr(err, "error: $readmemh: start address 6 is outside the slice range [2:5]") == 2);
    CHECK(count_substr(err, "error: $readmemh: start address 1 is outside the slice range [2:5]") == 1);
    CHECK(count_substr(err, "error: $readmemh: finish address 6 is outside the slice range [2:5]") == 1);
    CHECK(count_substr(err, "error: $readmemh: start address 4 is outside the slice range [1:3]") == 1);
    CHECK(count_substr(err, "error: $readmemh: start address 6 is outside the slice range [5:2]") == 1);
    CHECK(count_substr(err, "error:") == 6);
    std::remove("clotho_readmem_sl1.hex");
}

// One rule for the addresses of a slice: `a[2 +: 4]` is `a[2:5]` (LRM 11.5.1) and 21.4 has start
// and finish "fall within the bounds of the slice's range", so both spellings are addressed 2 to 5
// (for a descending array `b[5 -: 4]` is `b[5:2]`), for a fixed array and a dynamic array alike.
// Oracle: iverilog 13 has no slice; each case is the load of the whole memory with the same start
// and finish, and a start or finish outside the range is derived from 21.4.
TEST_CASE("$readmem into an indexed slice is addressed by the indices it selects") {
    write_file("clotho_readmem_ix_test.hex", "01 02 03 04 05 06\n");
    const std::string src = R"(
        module m;
            logic [7:0] a [0:7];
            logic [7:0] b [7:0];
            logic [7:0] d [];
            integer i, k;
            task automatic fresh;
                d = new[8];
                for (i = 0; i < 8; i = i + 1) begin a[i] = 8'hxx; b[i] = 8'hxx; d[i] = 8'hxx; end
            endtask
            task automatic show;
                for (i = 0; i < 8; i = i + 1) $write("%h%h%h ", a[i], b[i], d[i]);
                $display("");
            endtask
            initial begin
                fresh; k = 2; $readmemh("@F@", a[k +: 4], 4);    show;
                fresh; k = 2; $readmemh("@F@", a[k +: 4], 5, 3); show;
                fresh; k = 5; $readmemh("@F@", b[k -: 4], 3);    show;
                fresh; k = 2; $readmemh("@F@", d[k +: 4], 4);    show;
                fresh; k = 2; $readmemh("@F@", a[k +: 4], 1);    show;
                fresh; k = 2; $readmemh("@F@", d[k +: 4], 2, 6); show;
            end
        endmodule
    )";
    const std::string design = with_path(src, "@F@", "clotho_readmem_ix_test.hex");
    const std::string none = "xxxxxx xxxxxx xxxxxx xxxxxx xxxxxx xxxxxx xxxxxx xxxxxx \n";
    CHECK(run_capture(design) == "xxxxxx xxxxxx xxxxxx xxxxxx 01xxxx 02xxxx xxxxxx xxxxxx \n"
                                 "xxxxxx xxxxxx xxxxxx 03xxxx 02xxxx 01xxxx xxxxxx xxxxxx \n"
                                 "xxxxxx xxxxxx xxxxxx xx01xx xx02xx xx03xx xxxxxx xxxxxx \n"
                                 "xxxxxx xxxxxx xxxxxx xxxxxx xxxx01 xxxx02 xxxxxx xxxxxx \n" +
                                   none + none);
    const std::string err = run_capture_stderr(design);
    CHECK(count_substr(err, "error: $readmemh: start address 1 is outside the slice range [2:5]") == 1);
    CHECK(count_substr(err, "error: $readmemh: finish address 6 is outside the slice range [2:5]") == 1);
    CHECK(count_substr(err, "error:") == 2);
    std::remove("clotho_readmem_ix_test.hex");
}

// 21.4 has start and finish within the range of a slice; a whole memory takes the rule by analogy
// (docs/LRM_NOTES.md note 73): a start or finish outside its bounds, in either direction, is a located
// error, nothing is loaded and the simulation goes on. Oracle: iverilog 13 ("Start|Finish address N is
// out of bounds") for the memory, and the same words for a dynamic array. `$fread` keeps note 55.
TEST_CASE("$readmem with a start or finish outside a whole memory loads nothing") {
    write_file("clotho_readmem_wm_test.hex", "11 22 33 44 55 66\n");
    const std::string src = R"(
        module m;
            logic [7:0] s [0:7];
            logic [7:0] d [];
            integer i;
            task automatic fresh;
                d = new[8];
                for (i = 0; i < 8; i = i + 1) begin s[i] = 8'bx; d[i] = 8'bx; end
            endtask
            task automatic show;
                for (i = 0; i < 8; i = i + 1) $write("%h%h ", s[i], d[i]);
                $display("");
            endtask
            initial begin
                fresh; $readmemh("@F@", s, 2, 10); $readmemh("@F@", d, 2, 10); show;
                fresh; $readmemh("@F@", s, -1, 3); $readmemh("@F@", d, -1, 3); show;
                fresh; $readmemh("@F@", s, 10, 2); $readmemh("@F@", d, 10, 2); show;
                fresh; $readmemh("@F@", s, 3, -1); $readmemh("@F@", d, 3, -1); show;
                fresh; $readmemh("@F@", s, 9);     $readmemh("@F@", d, 9);     show;
                fresh; $readmemh("@F@", s, 2, 4);  $readmemh("@F@", d, 2, 4);  show;
            end
        endmodule
    )";
    const std::string design = with_path(src, "@F@", "clotho_readmem_wm_test.hex");
    const std::string none   = "xxxx xxxx xxxx xxxx xxxx xxxx xxxx xxxx \n";
    CHECK(run_capture(design) == none + none + none + none + none +
                                   "xxxx xxxx 1111 2222 3333 xxxx xxxx xxxx \n");
    const std::string err = run_capture_stderr(design);
    CHECK(count_substr(err, "error: $readmemh: finish address 10 is outside the memory range [0:7]") == 2);
    CHECK(count_substr(err, "error: $readmemh: start address -1 is outside the memory range [0:7]") == 2);
    CHECK(count_substr(err, "error: $readmemh: start address 10 is outside the memory range [0:7]") == 2);
    CHECK(count_substr(err, "error: $readmemh: finish address -1 is outside the memory range [0:7]") == 2);
    CHECK(count_substr(err, "error: $readmemh: start address 9 is outside the memory range [0:7]") == 2);
    std::remove("clotho_readmem_wm_test.hex");
}

// A warning "shall be issued if the number of data words in the file differs from the number
// of words in the range implied by the start through finish addresses and no address
// specifications appear within the data file" (LRM 21.4). Oracle: iverilog 13 warns in the same
// cases for a memory, and names the same range. It does not for a memory of several
// dimensions, whose words it counts as flat leaves; here a word of the file is a number, so
// the range of a row of three holds three (note 66 of docs/LRM_NOTES.md).
TEST_CASE("$readmem warns of a file with fewer or more words than its range unless it has addresses") {
    write_file("clotho_readmem_wc1.hex", "a1 a2\n");
    write_file("clotho_readmem_wc2.hex", "a1 a2 a3 a4 a5 a6 a7 a8 a9\n");
    write_file("clotho_readmem_wc3.hex", "@1 a1 a2\n");
    write_file("clotho_readmem_wc4.hex", "a1 a2 a3 a4 a5 a6\n");
    std::string design = R"(
        module m;
            logic [7:0] mem [0:7];
            logic [7:0] a [0:7];
            logic [7:0] m2 [0:1][0:2];
            initial begin
                $readmemh("@W1@", mem);
                $readmemh("@W2@", mem);
                $readmemh("@W1@", mem, 3);
                $readmemh("@W2@", mem, 3);
                $readmemh("@W3@", mem, 0, 7);
                $readmemh("@W1@", mem, 4, 5);
                $readmemh("@W1@", mem, 5, 2);
                $readmemh("@W1@", a[2:5]);
                $readmemh("@W4@", m2);
                $readmemh("@W1@", m2);
            end
        endmodule
    )";
    for (int k = 1; k <= 4; ++k) {
        design = with_path(design, "@W" + std::to_string(k) + "@", "clotho_readmem_wc" + std::to_string(k) + ".hex");
    }
    const std::string err = run_capture_stderr(design);
    const auto        has = [&](const char* kind, const char* file, const char* range) {
        return err.find(std::string("warning: $readmemh: 'clotho_readmem_") + file + ".hex' holds " + kind +
                        " words than the range " + range) != std::string::npos;
    };
    CHECK(has("fewer", "wc1", "[0:7]"));
    CHECK(has("more", "wc2", "[0:7]"));
    CHECK(has("fewer", "wc1", "[3:7]"));
    CHECK(has("more", "wc2", "[3:7]"));
    CHECK(has("fewer", "wc1", "[5:2]"));
    CHECK(has("fewer", "wc1", "[2:5]"));
    CHECK(has("fewer", "wc1", "[0:1]"));
    CHECK(count_substr(err, "warning:") == 7);
    CHECK(count_substr(err, "holds fewer") == 5);
    CHECK(count_substr(err, "holds more") == 2);
    for (int k = 1; k <= 4; ++k) {
        std::remove(("clotho_readmem_wc" + std::to_string(k) + ".hex").c_str());
    }
}

// LRM 21.4.1: "Loading an address creates an element of that index, if it does not already
// exist". The number at address n goes to the element of index n, a load that names no address
// starts at 0 (note 70 of docs/LRM_NOTES.md), and start, finish and `@` work as for a memory.
// iverilog 13 cannot parse an associative array; its load of the fixed memory [0:31] with the
// same file, start and finish is the oracle for the words, compared in the design.
TEST_CASE("$readmemh into an associative array creates the elements the addresses name") {
    write_file("clotho_readmem_as1.hex", "11 22 33\n@10 aa bb\n@5 cc\n");
    write_file("clotho_readmem_as2.hex", "01 02 03 04 05 06\n");
    write_file("clotho_readmem_as3.hex", "01 02 03\n");
    std::string design = R"(
        module m;
            logic [7:0] aa [int];
            logic [7:0] f [0:31];
            int k, same;
            task automatic fresh;
                aa.delete();
                for (k = 0; k < 32; k = k + 1) f[k] = 8'hxx;
            endtask
            task automatic show;
                same = 1;
                foreach (aa[i]) begin
                    $write("%0d:%h ", i, aa[i]);
                    if (f[i] !== aa[i]) same = 0;
                end
                $display("n=%0d same=%0d", aa.num(), same);
            endtask
            initial begin
                fresh; $readmemh("@A1@", aa);        $readmemh("@A1@", f);         show;
                fresh; $readmemh("@A2@", aa, 3, 8);  $readmemh("@A2@", f, 3, 8);  show;
                fresh; $readmemh("@A3@", aa, 9);     $readmemh("@A3@", f, 9, 11); show;
                fresh; $readmemh("@A3@", aa, 5, 3);  $readmemh("@A3@", f, 5, 3);  show;
                fresh; $readmemh("@A1@", aa, 0, 20); $readmemh("@A1@", f, 0, 20); show;
                fresh; aa[1] = 8'h77; aa[40] = 8'h88; $readmemh("@A3@", aa);
                foreach (aa[i]) $write("%0d:%h ", i, aa[i]);
                $display("n=%0d", aa.num());
            end
        endmodule
    )";
    for (int k = 1; k <= 3; ++k) {
        design = with_path(design, "@A" + std::to_string(k) + "@", "clotho_readmem_as" + std::to_string(k) + ".hex");
    }
    CHECK(run_capture(design) == "0:11 1:22 2:33 5:cc 16:aa 17:bb n=6 same=1\n"
                                 "3:01 4:02 5:03 6:04 7:05 8:06 n=6 same=1\n"
                                 "9:01 10:02 11:03 n=3 same=1\n"
                                 "3:03 4:02 5:01 n=3 same=1\n"
                                 "0:11 1:22 2:33 5:cc 16:aa 17:bb n=6 same=1\n"
                                 "0:01 1:02 2:03 40:88 n=4\n");
    CHECK(run_capture_stderr(design).empty());
    for (int k = 1; k <= 3; ++k) {
        std::remove(("clotho_readmem_as" + std::to_string(k) + ".hex").c_str());
    }
}

// The addresses are the values of the index type (note 70): the negative ones of a signed index,
// counting up to the largest of an unsigned one, the numeric values of an enumerated index, the
// 128-bit values of a wide one and the unsigned values of a wildcard. iverilog 13's load of the
// fixed memory [-2:5] with the same file gives the words at negative addresses; an address
// past the index type is the error of note 69 and a number past its largest the warning.
TEST_CASE("$readmemh into an associative array addresses the values of its index type") {
    write_file("clotho_readmem_at1.hex", "11 22 33 44\n");
    write_file("clotho_readmem_at2.hex", "01 02 03 04 05 06 07 08 09 0a 0b 0c 0d 0e 0f 10 11 12\n");
    write_file("clotho_readmem_at3.hex", "@1f aa\n");
    write_file("clotho_readmem_at4.hex", "@1 aa @2 bb @4 cc\n");
    std::string design = R"(
        module m;
            typedef enum { A = 1, B = 2, C = 4 } e_t;
            int ai [int];
            byte ab [byte];
            bit [3:0] au [bit [3:0]];
            logic [7:0] aw [bit [127:0]];
            int ae [e_t];
            int an [*];
            initial begin
                $readmemh("@T1@", ai, -2, 1);
                foreach (ai[k]) $write("%0d:%h ", k, ai[k]);
                $display("| ai n=%0d", ai.num());
                $readmemh("@T1@", ab, -1, 2);
                foreach (ab[k]) $write("%0d:%h ", k, ab[k]);
                $display("| ab n=%0d", ab.num());
                $readmemh("@T2@", au, 14);
                foreach (au[k]) $write("%0d:%h ", k, au[k]);
                $display("| au n=%0d", au.num());
                $readmemh("@T1@", au);
                $readmemh("@T3@", au);
                foreach (au[k]) $write("%0d:%h ", k, au[k]);
                $display("| au n=%0d", au.num());
                $readmemh("@T1@", aw);
                foreach (aw[k]) $write("%0d:%h ", k, aw[k]);
                $display("| aw n=%0d", aw.num());
                $readmemh("@T4@", ae);
                foreach (ae[k]) $write("%0d:%h ", int'(k), ae[k]);
                $display("| ae n=%0d", ae.num());
                $readmemh("@T1@", an);
                $display("an %h %h n=%0d", an[0], an[1], an.num());
            end
        endmodule
    )";
    for (int k = 1; k <= 4; ++k) {
        design = with_path(design, "@T" + std::to_string(k) + "@", "clotho_readmem_at" + std::to_string(k) + ".hex");
    }
    CHECK(run_capture(design) == "-2:00000011 -1:00000022 0:00000033 1:00000044 | ai n=4\n"
                                 "-1:11 0:22 1:33 2:44 | ab n=4\n"
                                 "14:1 15:2 | au n=2\n"
                                 "0:1 1:2 2:3 3:4 14:1 15:2 | au n=6\n"
                                 "0:11 1:22 2:33 3:44 | aw n=4\n"
                                 "1:000000aa 2:000000bb 4:000000cc | ae n=3\n"
                                 "an 00000011 00000022 n=4\n");
    const std::string err = run_capture_stderr(design);
    CHECK(err.find("warning: $readmemh: 'clotho_readmem_at2.hex' holds more words than the range [14:15]") !=
          std::string::npos);
    CHECK(err.find("error: $readmemh: address 31 in 'clotho_readmem_at3.hex' is outside the address range [0:15] "
                   "of the load") != std::string::npos);
    CHECK(count_substr(err, "warning:") == 1);
    CHECK(count_substr(err, "error:") == 1);
    for (int k = 1; k <= 4; ++k) {
        std::remove(("clotho_readmem_at" + std::to_string(k) + ".hex").c_str());
    }
}

// The element is the word of a load (21.4.1, 21.4.3): 4-state digits stay, a 2-state element
// reads x and z as 0 (21.4.2), a wide one takes its digits in full, and an element that is an
// unpacked array takes the numbers of a row-major run of its leaves, each dimension from its
// lowest address; a row the data leaves unfinished keeps its other leaves.
TEST_CASE("$readmem into an associative array of 4-state, 2-state, wide and array elements") {
    write_file("clotho_readmem_ae1.hex", "x1 z2 3f\n");
    write_file("clotho_readmem_ae2.hex",
               "0123456789abcdef0123456789abcdef fedcba9876543210fedcba9876543210\n");
    write_file("clotho_readmem_ae3.hex", "01 02 03 04 05 06 @5 07 08\n");
    std::string design = R"(
        module m;
            logic [7:0] a4 [int];
            bit [7:0] a2 [int];
            logic [127:0] aw [int];
            bit [127:0] bw [int];
            logic [7:0] am [int][0:2];
            logic [7:0] ad [int][2:0];
            logic [7:0] m2 [int][0:1][0:2];
            initial begin
                $readmemh("@E1@", a4);
                $readmemh("@E1@", a2);
                foreach (a4[k]) $write("%0d:%h/%h ", k, a4[k], a2[k]);
                $display("");
                $readmemh("@E2@", aw);
                $readmemh("@E2@", bw);
                foreach (aw[k]) $write("%0d:%h/%h ", k, aw[k], bw[k]);
                $display("");
                $readmemh("@E3@", am);
                foreach (am[k]) $write("%0d:%h%h%h ", k, am[k][0], am[k][1], am[k][2]);
                $display("n=%0d", am.num());
                $readmemh("@E3@", ad);
                foreach (ad[k]) $write("%0d:%h%h%h ", k, ad[k][0], ad[k][1], ad[k][2]);
                $display("n=%0d", ad.num());
                $readmemh("@E3@", m2);
                foreach (m2[k])
                    $write("%0d:%h%h%h%h%h%h ", k, m2[k][0][0], m2[k][0][1], m2[k][0][2], m2[k][1][0], m2[k][1][1],
                           m2[k][1][2]);
                $display("n=%0d", m2.num());
            end
        endmodule
    )";
    for (int k = 1; k <= 3; ++k) {
        design = with_path(design, "@E" + std::to_string(k) + "@", "clotho_readmem_ae" + std::to_string(k) + ".hex");
    }
    CHECK(run_capture(design) ==
          "0:x1/01 1:z2/02 2:3f/3f \n"
          "0:0123456789abcdef0123456789abcdef/0123456789abcdef0123456789abcdef "
          "1:fedcba9876543210fedcba9876543210/fedcba9876543210fedcba9876543210 \n"
          "0:010203 1:040506 5:0708xx n=3\n"
          "0:010203 1:040506 5:0708xx n=3\n"
          "0:010203040506 5:0708xxxxxxxx n=2\n");
    CHECK(run_capture_stderr(design).empty());
    for (int k = 1; k <= 3; ++k) {
        std::remove(("clotho_readmem_ae" + std::to_string(k) + ".hex").c_str());
    }
}

// An entry of an associative array that is itself an array or an associative array is loaded as
// the array it is, and created by the load as a store to it would be (7.8.7); its slice
// is a slice of that array. An x or z key names no array: nothing is created, and the file is
// not even opened.
TEST_CASE("$readmemh into an entry of an associative array of arrays or of associative arrays") {
    write_file("clotho_readmem_ap1.hex", "01 02 03\n");
    write_file("clotho_readmem_ap2.hex", "11 22\n");
    std::string design = R"(
        module m;
            logic [7:0] am [integer][0:2];
            int nn [integer][integer];
            integer k;
            initial begin
                $readmemh("@P1@", am[7]);
                $display("am7 %h %h %h n=%0d", am[7][0], am[7][1], am[7][2], am.num());
                $readmemh("@P2@", am[9][1:2]);
                $display("am9 %h %h %h n=%0d", am[9][0], am[9][1], am[9][2], am.num());
                k = 'x;
                $readmemh("clotho_readmem_ap_absent.hex", am[k]);
                $display("n=%0d", am.num());
                $readmemh("@P1@", nn[3]);
                foreach (nn[j, i]) $write("%0d.%0d:%0h ", j, i, nn[j][i]);
                $display("n=%0d inner=%0d", nn.num(), nn[3].num());
                $readmemh("clotho_readmem_ap_absent.hex", nn[k]);
                $display("n=%0d", nn.num());
            end
        endmodule
    )";
    design = with_path(with_path(design, "@P1@", "clotho_readmem_ap1.hex"), "@P2@", "clotho_readmem_ap2.hex");
    CHECK(run_capture(design) == "am7 01 02 03 n=1\n"
                                 "am9 xx 11 22 n=2\n"
                                 "n=2\n"
                                 "3.0:1 3.1:2 3.2:3 n=1 inner=3\n"
                                 "n=1\n");
    CHECK(run_capture_stderr(design).empty());
    std::remove("clotho_readmem_ap1.hex");
    std::remove("clotho_readmem_ap2.hex");
}

// An associative array is a target wherever it lives: a class property (static or not), a
// member of an unpacked struct or of an element of an array of them, an element of an array
// or a queue of associative arrays, and a member of an interface a virtual interface handle
// names, where only that instance gets the elements. A waiter on the array of a class
// property wakes. A target that is invalid (an index out of range, or with an x) names
// no array: nothing is loaded. iverilog 13 has no associative array, class or interface: the
// words are those of the same load of a fixed memory.
TEST_CASE("$readmemh into an associative array that is a property, a member, an element or an interface member") {
    write_file("clotho_readmem_ash1.hex", "11 22 33 44\n");
    write_file("clotho_readmem_ash2.hex", "@1 aa @2 bb @4 cc\n");
    std::string design = R"(
        class C;
            int a;
            logic [7:0] m [int];
            static logic [7:0] sm [int];
            function new(); a = 5; endfunction
            function void load(string f); $readmemh(f, m); endfunction
        endclass
        interface ifc;
            logic [7:0] m [int];
        endinterface
        module m;
            typedef struct { int a; logic [7:0] m [int]; int b; } s_t;
            s_t s;
            s_t sa [0:1];
            logic [7:0] fa [0:2][int];
            logic [7:0] qa [$][int];
            C obj;
            ifc u1(), u2();
            virtual ifc v;
            integer k, at_c = -1;
            initial begin obj = new; #1; wait (obj.m.num() == 4) at_c = $time; end
            initial begin
                #3;
                $readmemh("@H1@", obj.m);
                #1;
                foreach (obj.m[i]) $write("%0d:%h ", i, obj.m[i]);
                $display("| obj a=%0d at=%0d", obj.a, at_c);
                $readmemh("@H2@", C::sm);
                foreach (C::sm[i]) $write("%0d:%h ", i, C::sm[i]);
                $display("| static");
                obj = new;
                obj.load("@H1@");
                $display("method n=%0d", obj.m.num());
                s.a = 7; s.b = 9;
                $readmemh("@H1@", s.m);
                foreach (s.m[i]) $write("%0d:%h ", i, s.m[i]);
                $display("| s a=%0d b=%0d", s.a, s.b);
                $readmemh("@H1@", sa[1].m, 2);
                foreach (sa[1].m[i]) $write("%0d:%h ", i, sa[1].m[i]);
                $display("| n0=%0d", sa[0].m.num());
                $readmemh("@H1@", fa[1]);
                foreach (fa[j, i]) $write("%0d.%0d:%h ", j, i, fa[j][i]);
                $display("|");
                k = 7;
                $readmemh("@H1@", fa[k]);
                k = 'x;
                $readmemh("@H1@", fa[k]);
                $display("n=%0d", fa[0].num() + fa[1].num() + fa[2].num());
                qa.push_back(fa[0]);
                qa.push_back(fa[0]);
                $readmemh("@H1@", qa[1]);
                foreach (qa[j, i]) $write("%0d.%0d:%h ", j, i, qa[j][i]);
                $display("|");
                v = u2;
                $readmemh("@H1@", v.m);
                foreach (u2.m[i]) $write("%0d:%h ", i, u2.m[i]);
                $display("| u1 n=%0d", u1.m.num());
            end
        endmodule
    )";
    design = with_path(with_path(design, "@H1@", "clotho_readmem_ash1.hex"), "@H2@", "clotho_readmem_ash2.hex");
    CHECK(run_capture(design) == "0:11 1:22 2:33 3:44 | obj a=5 at=3\n"
                                 "1:aa 2:bb 4:cc | static\n"
                                 "method n=4\n"
                                 "0:11 1:22 2:33 3:44 | s a=7 b=9\n"
                                 "2:11 3:22 4:33 5:44 | n0=0\n"
                                 "1.0:11 1.1:22 1.2:33 1.3:44 |\n"
                                 "n=4\n"
                                 "1.0:11 1.1:22 1.2:33 1.3:44 |\n"
                                 "0:11 1:22 2:33 3:44 | u1 n=0\n");
    CHECK(run_capture_stderr(design).empty());
    std::remove("clotho_readmem_ash1.hex");
    std::remove("clotho_readmem_ash2.hex");
}

// A load that creates or changes an element wakes whoever waits on the array or on an element,
// as a store to it does (9.4.2, 9.4.3); one that changes nothing wakes nobody. A `$fread`
// into an associative array wakes the same way. Oracle: the same waits on a fixed memory in
// iverilog 13 (see "$readmemh wakes the memory's waiters only when it changes it"); it has
// no associative array to wait on.
TEST_CASE("a load into an associative array wakes the waiters of its elements") {
    write_file("clotho_readmem_aw3.hex", "11 22 33\n");
    write_file("clotho_readmem_aw4.hex", "11 22 33 44\n");
    write_file("clotho_fread_aw.bin", "\xaa\xbb\xcc");
    std::string design = R"(
        module m;
            logic [7:0] aa [int];
            logic [7:0] bb [int];
            integer at_e = -1, again_e = -1, at_w = -1, at_n = -1, at_n2 = -1, at_f = -1, fd, rc;
            initial begin #1; @(aa[1]) at_e = $time; @(aa[1]) again_e = $time; end
            initial begin #1; wait (aa[2] == 8'h33) at_w = $time; end
            initial begin #1; wait (aa.num() == 3) at_n = $time; end
            initial begin #7; wait (aa.num() == 4) at_n2 = $time; end
            initial begin #2; wait (bb[2] == 8'hcc) at_f = $time; end
            initial begin
                #5 $readmemh("@W3@", aa);
                #1 $display("e=%0d w=%0d n=%0d again=%0d", at_e, at_w, at_n, again_e);
                $readmemh("@W3@", aa);
                #1 $display("again=%0d n2=%0d", again_e, at_n2);
                #1 $readmemh("@W4@", aa);
                #1 $display("n2=%0d aa3=%h again=%0d", at_n2, aa[3], again_e);
                fd = $fopen("@FB@", "rb");
                rc = $fread(bb, fd);
                $fclose(fd);
                #1 $display("rc=%0d f=%0d", rc, at_f);
            end
        endmodule
    )";
    design = with_path(with_path(with_path(design, "@W3@", "clotho_readmem_aw3.hex"), "@W4@",
                                 "clotho_readmem_aw4.hex"),
                       "@FB@", "clotho_fread_aw.bin");
    CHECK(run_capture(design) == "e=5 w=5 n=5 again=-1\n"
                                 "again=-1 n2=-1\n"
                                 "n2=8 aa3=44 again=-1\n"
                                 "rc=3 f=9\n");
    std::remove("clotho_readmem_aw3.hex");
    std::remove("clotho_readmem_aw4.hex");
    std::remove("clotho_fread_aw.bin");
}

// $fread into an associative array (note 70): the bytes of an element are read MSB-first and
// the elements are those of the addresses from `start` (0 when it is not given), up to `count`
// of them, never past the largest index, and none is created for the end of the file. An index of
// a signed type has negative addresses; a start the index type does not have reads nothing and
// warns, as for a memory.
TEST_CASE("$fread into an associative array creates the elements the bytes fill") {
    write_file("clotho_fread_af.bin", "\x11\x22\x33\x44\x55");
    std::string design = R"(
        module m;
            logic [7:0] aa [int];
            logic [15:0] a16 [int];
            int ai [int];
            bit [3:0] au [bit [3:0]];
            integer fd, rc;
            initial begin
                fd = $fopen("@F@", "rb"); rc = $fread(aa, fd); $fclose(fd);
                foreach (aa[k]) $write("%0d:%h ", k, aa[k]);
                $display("rc=%0d", rc);
                fd = $fopen("@F@", "rb"); rc = $fread(ai, fd); $fclose(fd);
                foreach (ai[k]) $write("%0d:%h ", k, ai[k]);
                $display("rc=%0d", rc);
                fd = $fopen("@F@", "rb"); rc = $fread(a16, fd, 10, 2); $fclose(fd);
                foreach (a16[k]) $write("%0d:%h ", k, a16[k]);
                $display("rc=%0d", rc);
                fd = $fopen("@F@", "rb"); rc = $fread(a16, fd, -3); $fclose(fd);
                foreach (a16[k]) $write("%0d:%h ", k, a16[k]);
                $display("rc=%0d", rc);
                fd = $fopen("@F@", "rb"); rc = $fread(au, fd, 16);
                $display("rc=%0d n=%0d next=%h", rc, au.num(), $fgetc(fd));
                $fclose(fd);
            end
        endmodule
    )";
    design = with_path(design, "@F@", "clotho_fread_af.bin");
    CHECK(run_capture(design) == "0:11 1:22 2:33 3:44 4:55 rc=5\n"
                                 "0:11223344 1:55000000 rc=5\n"
                                 "10:1122 11:3344 rc=4\n"
                                 "-3:1122 -2:3344 -1:5500 10:1122 11:3344 rc=5\n"
                                 "rc=0 n=0 next=00000011\n");
    CHECK(run_capture_stderr(design).find("warning: $fread start address 16 is outside the memory range [0:15]") !=
          std::string::npos);
    std::remove("clotho_fread_af.bin");
}

// A load that names no array or no file creates nothing: an invalid target (an index out of
// range or with an x) does not open the file, a file that is empty or cannot be opened has no
// number to create an element for.
TEST_CASE("a memory load into an associative array that names no element or no file creates none") {
    write_file("clotho_readmem_ax1.hex", "");
    std::string design = R"(
        module m;
            logic [7:0] fa [0:2][int];
            logic [7:0] aa [int];
            integer k;
            initial begin
                k = 7;
                $readmemh("clotho_readmem_ax_absent.hex", fa[k]);
                k = 'x;
                $readmemh("clotho_readmem_ax_absent.hex", fa[k]);
                $readmemh("@X1@", aa);
                $display("n=%0d", aa.num() + fa[0].num() + fa[1].num() + fa[2].num());
                $readmemh("clotho_readmem_ax_absent.hex", aa);
                $display("n=%0d", aa.num());
            end
        endmodule
    )";
    design                = with_path(design, "@X1@", "clotho_readmem_ax1.hex");
    const std::string err = run_capture_stderr(design);
    CHECK(run_capture(design) == "n=0\nn=0\n");
    CHECK(count_substr(err, "cannot open file 'clotho_readmem_ax_absent.hex'") == 1);
    std::remove("clotho_readmem_ax1.hex");
}

// What a memory load still refuses, loudly: an associative array whose index is not integral,
// which a `$fread` has no address for (21.4.1; slang rejects it itself for a `$readmem`).
TEST_CASE("a $fread into an associative array without an integral index is refused") {
    const LowerResult r = lower_text("module m;\nlogic [7:0] a[string]; integer fd, rc; initial rc = $fread(a, fd);\nendmodule\n");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("needs an integral index type") != std::string::npos);
}

// Slurp a file written by a file-I/O test.
std::string read_file(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    REQUIRE(f != nullptr);
    std::string out;
    char        buf[256];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    std::fclose(f);
    return out;
}

// Two-argument $fopen returns an FD; $fdisplay / $fwrite route to it and the
// trailing newline distinguishes them (LRM §21.3).
TEST_CASE("$fopen FD form: $fdisplay and $fwrite") {
    const char* path = "clotho_fd_test.txt";
    std::remove(path);
    const std::string src = std::string(R"(
        module m;
            integer fd;
            initial begin
                fd = $fopen(")") + path + R"(", "w");
                $fdisplay(fd, "line %0d", 1);
                $fwrite(fd, "no-newline ");
                $fwrite(fd, "tail\n");
                $fclose(fd);
            end
        endmodule
    )";
    run_capture(src);
    CHECK(read_file(path) == "line 1\nno-newline tail\n");
    std::remove(path);
}

// %u writes the 2-value projection, %z vpi aval/bval word pairs, both as
// 32-bit words LSB-first (LRM §21.2.1.1). Byte-exact against Icarus Verilog:
// 8'b1x0z101z has aval 0xca (x reads 1, z reads 0) and bval 0x51 (the xz mask).
TEST_CASE("$fwrite %u and %z emit unformatted words") {
    const char* path = "clotho_ufmt_test.bin";
    std::remove(path);
    const std::string src = std::string(R"(
        module m;
            integer fd;
            initial begin
                fd = $fopen(")") + path + R"(", "wb");
                $fwrite(fd, "%u", 32'h01020304);
                $fwrite(fd, "%z", 8'b1x0z_101z);
                $fclose(fd);
            end
        endmodule
    )";
    run_capture(src);
    CHECK(read_file(path) == std::string("\x04\x03\x02\x01\xca\x00\x00\x00\x51\x00\x00\x00", 12));
    std::remove(path);
}

// One-argument $fopen returns a multichannel descriptor opened for writing.
TEST_CASE("$fopen MCD form writes to its channel") {
    const char* path = "clotho_mcd_test.txt";
    std::remove(path);
    const std::string src = std::string(R"(
        module m;
            integer mcd;
            initial begin
                mcd = $fopen(")") + path + R"(");
                $fdisplay(mcd, "hello %0d", 42);
                $fclose(mcd);
            end
        endmodule
    )";
    run_capture(src);
    CHECK(read_file(path) == "hello 42\n");
    std::remove(path);
}

// OR-ing two MCDs fans a single write out to every set channel (LRM §21.3.4).
TEST_CASE("$fdisplay to a combined MCD writes both files") {
    const char* p1 = "clotho_mcd_a.txt";
    const char* p2 = "clotho_mcd_b.txt";
    std::remove(p1);
    std::remove(p2);
    const std::string src = "module m;\n"
                            "  integer a, b;\n"
                            "  initial begin\n"
                            "    a = $fopen(\"" +
                            std::string(p1) +
                            "\");\n"
                            "    b = $fopen(\"" +
                            std::string(p2) +
                            "\");\n"
                            "    $fdisplay(a | b, \"both %0d\", 7);\n"
                            "    $fclose(a);\n"
                            "    $fclose(b);\n"
                            "  end\n"
                            "endmodule\n";
    run_capture(src);
    CHECK(read_file(p1) == "both 7\n");
    CHECK(read_file(p2) == "both 7\n");
    std::remove(p1);
    std::remove(p2);
}

// The MCD channel space is 30 wide and process-global, so a design that leaks its
// channels must not spend the next design's. rt_run_init closes whatever a run
// left open at the START of the following run (runtime/Scheduler.cpp) -- the only
// seam that also covers a design ending in $finish or a fatal exit, neither of
// which reaches rt_sim_run's tail. Two designs in one TEST_CASE because that is
// the whole property: the file tables outlive the LLJIT that used them.
TEST_CASE("a design's leaked $fopen channels do not exhaust the next design's") {
    const char* leaky = "clotho_mcd_exhaust.txt";
    const char* after = "clotho_mcd_after.txt";
    std::remove(leaky);
    std::remove(after);
    // Thirty opens and no $fclose spends every channel in [1, 30]. The same path
    // thirty times is deliberate: each $fopen claims a channel of its own, and one
    // file keeps the test from littering thirty. Requiring all thirty to succeed
    // also pins that this design started from a clean table itself.
    const std::string leak_src = std::string(R"(
        module m;
            integer mcd, i, got;
            initial begin
                got = 0;
                for (i = 0; i < 30; i = i + 1) begin
                    mcd = $fopen(")") + leaky + R"(");
                    if (mcd != 0) got = got + 1;
                end
                $display("opened %0d", got);
            end
        endmodule
    )";
    CHECK(run_capture(leak_src) == "opened 30\n");

    const std::string after_src = std::string(R"(
        module m;
            integer mcd;
            initial begin
                mcd = $fopen(")") + after + R"(");
                $display("reopened %0d", mcd != 0);
                $fclose(mcd);
            end
        endmodule
    )";
    CHECK(run_capture(after_src) == "reopened 1\n");
    std::remove(leaky);
    std::remove(after);
}

// $fflush forces buffered output to disk without closing: the file is readable
// mid-run, before any $fclose (LRM §21.3.6).
TEST_CASE("$fflush(fd) flushes before close") {
    const char* path = "clotho_fflush_test.txt";
    std::remove(path);
    const std::string src = std::string(R"(
        module m;
            integer fd;
            initial begin
                fd = $fopen(")") + path + R"(", "w");
                $fwrite(fd, "flushed");
                $fflush(fd);
            end
        endmodule
    )";
    run_capture(src);
    CHECK(read_file(path) == "flushed");
    std::remove(path);
}

// $display / $write still reach stdout after the merge onto rt_fwrite (the
// standard-output MCD, bit 0).
TEST_CASE("$display still targets stdout after the fwrite merge") {
    CHECK(run_capture(R"(
        module m;
            initial $display("to stdout %0d", 9);
        endmodule
    )") == "to stdout 9\n");
}

// $fgets reads a line (through the newline) into a packed vector, stored
// right-justified, and returns the character count. The %h layout is
// cross-checked against Icarus Verilog (n=6, 0x...68656c6c6f0a for "hello\n").
TEST_CASE("$fgets reads a line right-justified") {
    const char* path = "clotho_fgets_test.txt";
    write_file(path, "hello\nworld\n");
    const std::string src = std::string(R"(
        module m;
            integer fd, n;
            reg [8*8-1:0] line;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                n = $fgets(line, fd);
                $display("%0d %h", n, line);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "6 000068656c6c6f0a\n");
    std::remove(path);
}

// $fgets into a `string` destination (LRM §21.3.4): no fixed width to
// right-justify into, so the destination is assigned exactly the bytes read
// (through the newline).
TEST_CASE("$fgets into a string variable") {
    const char* path = "clotho_fgets_str_test.txt";
    write_file(path, "hello\nworld\n");
    const std::string src = std::string(R"(
        module m;
            integer fd, n;
            string line;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                n = $fgets(line, fd);
                $display("%0d %s", n, line);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "6 hello\n\n");
    std::remove(path);
}

// Unlike the packed-vector destination (capped at its declared width), a
// string destination has no capacity limit: a line longer than any
// reasonable fixed-width reg is still read in full.
TEST_CASE("$fgets into a string variable is not width-capped") {
    const char* path = "clotho_fgets_str_long_test.txt";
    const std::string long_line(100, 'x');
    write_file(path, long_line + "\n");
    const std::string src = std::string(R"(
        module m;
            integer fd, n;
            string line;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                n = $fgets(line, fd);
                $display("%0d", n);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "101\n"); // 100 'x' + the newline
    std::remove(path);
}

// $fgets into a string variable at EOF (nothing read) leaves the destination
// unchanged and returns 0, mirroring the packed-vector destination's
// behavior on a 0-byte read.
TEST_CASE("$fgets into a string variable at EOF leaves it unchanged") {
    const char* path = "clotho_fgets_str_eof_test.txt";
    write_file(path, "");
    const std::string src = std::string(R"(
        module m;
            integer fd, n;
            string line;
            initial begin
                line = "untouched";
                fd = $fopen(")") + path + R"(", "r");
                n = $fgets(line, fd);
                $display("%0d %s", n, line);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 untouched\n");
    std::remove(path);
}

// $fgetc returns bytes then -1 at EOF; $ungetc pushes a byte back for the next
// read; $feof reports the end condition (LRM §21.3.4).
TEST_CASE("$fgetc / $ungetc / $feof") {
    const char* path = "clotho_fgetc_test.txt";
    write_file(path, "AB");
    const std::string src = std::string(R"(
        module m;
            integer fd, c1, c2, c3, c4, eof;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                c1 = $fgetc(fd);        // 'A'
                c2 = $ungetc(c1, fd);   // -> 'A'
                c2 = $fgetc(fd);        // 'A' again
                c3 = $fgetc(fd);        // 'B'
                c4 = $fgetc(fd);        // EOF
                eof = $feof(fd);
                $display("%0d %0d %0d %0d %0d", c1, c2, c3, c4, eof);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "65 65 66 -1 1\n");
    std::remove(path);
}

// $sformat renders an explicit format into a string variable, stored
// right-justified. %h layout cross-checked against Icarus (0x..6465633d37).
TEST_CASE("$sformat into a string variable") {
    CHECK(run_capture(R"(
        module m;
            reg [8*8-1:0] s;
            initial begin
                $sformat(s, "hex=%0h dec=%0d", 255, 7);
                $display("%h", s);
            end
        endmodule
    )") == "6666206465633d37\n"); // "ff dec=7" (low 8 bytes of "hex=ff dec=7")
}

// An oversized $sformat result keeps its low (rightmost) bytes, matching a
// string-to-narrower-reg assignment. Cross-checked against Icarus.
TEST_CASE("$sformat truncates to the low bytes on overflow") {
    CHECK(run_capture(R"(
        module m;
            reg [8*4-1:0] s;
            initial begin
                $sformat(s, "abcdef");
                $display("%h", s);
            end
        endmodule
    )") == "63646566\n"); // "cdef"
}

// $swrite concatenates $write-style; a bare value uses the auto-sized decimal
// default (LRM §21.2.1.1), so "v" + 10-wide "         5" keeps its low 8 bytes.
TEST_CASE("$swrite concatenates into a string variable") {
    CHECK(run_capture(R"(
        module m;
            reg [8*8-1:0] s;
            initial begin
                $swrite(s, "v", 5);
                $display("%h", s);
            end
        endmodule
    )") == "2020202020202035\n"); // "       5"
}

// $ferror reports a clear stream as code 0 (the message write-back path).
TEST_CASE("$ferror on a clear stream returns 0") {
    const char* path = "clotho_ferror_test.txt";
    const std::string src = std::string(R"(
        module m;
            integer fd, code;
            reg [8*80-1:0] msg;
            initial begin
                fd = $fopen(")") + path + R"(", "w");
                code = $ferror(fd, msg);
                $display("%0d", code);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0\n");
    std::remove(path);
}

// $ferror into a `string` destination reports a clear stream as code 0 with
// an empty message, mirroring the packed-vector destination's behavior.
TEST_CASE("$ferror into a string variable on a clear stream returns 0") {
    const char* path = "clotho_ferror_str_test.txt";
    const std::string src = std::string(R"(
        module m;
            integer fd, code;
            string msg;
            initial begin
                fd = $fopen(")") + path + R"(", "w");
                code = $ferror(fd, msg);
                $display("%0d :%s:", code, msg);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 ::\n");
    std::remove(path);
}

// An invalid descriptor (never opened) reports code -1 with a diagnostic
// message, same as the packed-vector destination.
TEST_CASE("$ferror into a string variable on an invalid descriptor") {
    const std::string src = R"(
        module m;
            integer code;
            string msg;
            initial begin
                code = $ferror(32'h8000_0063, msg);
                $display("%0d %s", code, msg);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "-1 invalid file descriptor\n");
}

// $fscanf parses fields into integer lvalues and returns the conversion count.
// Values cross-checked against Icarus Verilog.
TEST_CASE("$fscanf parses integer fields") {
    const char* path = "clotho_fscanf_test.txt";
    write_file(path, "42 -7 ff\n");
    const std::string src = std::string(R"(
        module m;
            integer fd, n, a, b, c;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                n = $fscanf(fd, "%d %d %h", a, b, c);
                $display("%0d %0d %0d %0d", n, a, b, c);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 42 -7 255\n");
    std::remove(path);
}

// %s reads a whitespace-delimited token (right-justified), and $fscanf resumes at
// the next field. Cross-checked against Icarus.
TEST_CASE("$fscanf with %s and a trailing field") {
    const char* path = "clotho_fscanf_s_test.txt";
    write_file(path, "hello 255\n");
    const std::string src = std::string(R"(
        module m;
            integer fd, n, v;
            reg [8*8-1:0] word;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                n = $fscanf(fd, "%s %d", word, v);
                $display("%0d %h %0d", n, word, v);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 00000068656c6c6f 255\n"); // "hello"
    std::remove(path);
}

// $sscanf parses a literal string; the `*` flag suppresses a field (no arg).
// Cross-checked against Icarus.
TEST_CASE("$sscanf with a suppressed field") {
    CHECK(run_capture(R"(
        module m;
            integer n, a, b;
            initial begin
                n = $sscanf("10 20 30", "%d %*d %d", a, b);
                $display("%0d %0d %0d", n, a, b);
            end
        endmodule
    )") == "2 10 30\n");
}

// $fscanf returns -1 (EOF) when the input is exhausted before the first
// conversion (LRM §21.3.4).
TEST_CASE("$fscanf returns -1 at end of file") {
    const char* path = "clotho_fscanf_eof_test.txt";
    write_file(path, "");
    const std::string src = std::string(R"(
        module m;
            integer fd, n, a;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                n = $fscanf(fd, "%d", a);
                $display("%0d", n);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "-1\n");
    std::remove(path);
}

// $sscanf %s into a `string` object (LRM 21.3.4.3: "The string format specifier
// %s (or %S) may be used to read into a variable of integral, unpacked array of
// byte, or string data types"). The token is assigned verbatim — no width cap,
// no right-justification — and an input field is "a string of nonspace
// characters", so %s stops at whitespace, not at a format literal like ','.
// This is UVM's +UVM_TIMEOUT shape (uvm_root.svh:916,
// `$sscanf(timeout, "%d,%s", timeout_int, override_spec)`). Output
// cross-checked against Icarus Verilog.
TEST_CASE("$sscanf %s into a string object, mixed with an integral field") {
    CHECK(run_capture(R"(
        module m;
            string s;
            int i, n;
            initial begin
                n = $sscanf("1000,YES", "%d,%s", i, s);
                $display("%0d %0d %s", n, i, s);
                n = $sscanf("2000,NO", "%d,%s", i, s);
                $display("%0d %0d %s", n, i, s);
                // Trailing whitespace is left unread, not folded into the token.
                n = $sscanf("3000,YES  ", "%d,%s", i, s);
                $display("%0d %0d [%s]", n, i, s);
            end
        endmodule
    )") == "2 1000 YES\n2 2000 NO\n2 3000 [YES]\n");
}

// %s delimiter behavior into a string: whitespace-delimited (leading whitespace
// skipped), a %5s field width caps the token, and with the string FIRST a bare
// %s swallows the whole nonspace field — including a ',' the format then fails
// to match, so "%s,%d" over "YES,1000" is ONE conversion. Cross-checked against
// Icarus Verilog.
TEST_CASE("$sscanf %s string-destination delimiters and ordering") {
    CHECK(run_capture(R"(
        module m;
            string s;
            int i, n;
            initial begin
                n = $sscanf("42 hello", "%d %s", i, s);
                $display("%0d %0d %s", n, i, s);
                n = $sscanf("   tok", "%s", s);
                $display("%0d [%s]", n, s);
                n = $sscanf("abcdefgh", "%5s", s);
                $display("%0d %s", n, s);
                // String destination first, whitespace-separated: both convert.
                n = $sscanf("YES 1000", "%s %d", s, i);
                $display("%0d %s %0d", n, s, i);
                // String destination first, comma format: %s eats "YES,1000".
                i = -1;
                n = $sscanf("YES,1000", "%s,%d", s, i);
                $display("%0d %s %0d", n, s, i);
            end
        endmodule
    )") == "2 42 hello\n1 [tok]\n1 abcde\n2 YES 1000\n1 YES,1000 -1\n");
}

// The clause's two zero-store outcomes (LRM 21.3.4.3): a matching failure on a
// conflicting character returns the count so far (possibly 0) and leaves every
// unconverted destination untouched; EOF (-1) is returned only when input ends
// before the first matching failure or conversion. A matched literal is
// neither, so "a" against "a%d" is still -1 (glibc agrees; Icarus returns 0
// here and deviates from the clause's own words). All other rows cross-checked
// against Icarus Verilog.
TEST_CASE("$sscanf mismatch and end-of-input results with a string destination") {
    CHECK(run_capture(R"(
        module m;
            string s;
            int i, n;
            initial begin
                // 'a' conflicts with %d: matching failure, both untouched.
                s = "keep"; i = 7;
                n = $sscanf("abc", "%d,%s", i, s);
                $display("%0d %0d %s", n, i, s);
                // Empty input: input ends before anything, EOF.
                n = $sscanf("", "%d,%s", i, s);
                $display("%0d %0d %s", n, i, s);
                // %s against an empty remainder is an input failure, not an
                // empty-string store: the %d already converted still counts.
                n = $sscanf("5,", "%d,%s", i, s);
                $display("%0d %0d %s", n, i, s);
                // A matched literal is not a conversion: EOF at %d wins.
                n = $sscanf("a", "a%d", i);
                $display("%0d", n);
                // A literal-only format that matches in full converts nothing: 0.
                n = $sscanf("abc", "abc");
                $display("%0d", n);
            end
        endmodule
    )") == "0 7 keep\n-1 7 keep\n1 5 keep\n-1\n0\n");
}

// $fscanf shares the descriptor path: a string destination reads from a real
// file, mixed with an integral field. Cross-checked against Icarus Verilog.
TEST_CASE("$fscanf %s into a string object from a file") {
    const char* path = "clotho_fscanf_str_test.txt";
    write_file(path, "321,MAYBE trail\n");
    const std::string src = std::string(R"(
        module m;
            string s;
            int fd, i, n;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                n = $fscanf(fd, "%d,%s", i, s);
                $display("%0d %0d %s", n, i, s);
                n = $fscanf(fd, "%s", s);
                $display("%0d %s", n, s);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 321 MAYBE\n1 trail\n");
    std::remove(path);
}

// A numeric conversion into a string destination stores its value cast to string
// (LRM 6.16), sized like an unsized literal (docs/LRM_NOTES.md): at least 32 bits,
// signed for %d. LRM-derived (iverilog 13 asserts on this): 16706 is 0x4142, "AB";
// %c of 'A' is "A"; -5 is FF FF FF FB.
TEST_CASE("a non-%s conversion into a string destination stores the value cast to string") {
    CHECK(run_capture(R"(
        module m;
            string a, b, c, d;
            int n;
            initial begin
                n = $sscanf("16706", "%d", a);
                n = $sscanf("4142", "%h", b);
                n = $sscanf("A", "%c", c);
                n = $sscanf("-5", "%d", d);
                $display("[%s] [%s] [%s] %0d %h", a, b, c, d.len(), {d[0], d[1], d[2], d[3]});
            end
        endmodule
    )") == "[AB] [AB] [A] 4 fffffffb\n");
}

// An unpacked aggregate destination: the integer specifiers "shall not be used
// with any unpacked aggregate data type" (LRM 21.3.4.3), and the flat plane
// store would land a %s token right-justified — reversed across the elements
// of the clause's sanctioned "unpacked array of byte" form ($sscanf("hello",
// "%s", b) put 'o' in b[0]) — so both pairings refuse instead of storing a
// silently wrong answer.
TEST_CASE("an unpacked aggregate scan destination is rejected") {
    const LowerResult r = lower_text(
      R"(module m; byte b[8]; int n; initial n = $sscanf("hello", "%s", b); endmodule)");
    CHECK(!r.ok);
    CHECK(r.diagnostic_text().find(
            "$fscanf / $sscanf into an unpacked aggregate destination is not supported") !=
          std::string::npos);
}

// The file-io write-backs are blocking writes: each must service the target
// signal's wait queues like an ordinary assignment. Verified against iverilog.
TEST_CASE("$sscanf / $sformat / $fgets / scalar $fread wake waiting processes") {
    const char* path = "clotho_fio_wake_test.txt";
    // 4 bytes so the scalar $fread fills its target exactly (a short read's
    // low-byte fill is LRM-unpinned).
    write_file(path, "hi!\n");
    const std::string src = R"sv(
        module m;
            int r, n, fd;
            logic [31:0] s;
            always @(r) $display("r woke %h", r);
            always @(s) $display("s woke %h", s);
            initial begin
                #1 n = $sscanf("5", "%d", r);
                #1 $sformat(s, "AB");
                #1 fd = $fopen(")sv" + std::string(path) + R"sv(", "r");
                n = $fgets(s, fd);
                $fclose(fd);
                #1 fd = $fopen(")sv" + std::string(path) + R"sv(", "rb");
                n = $fread(r, fd);
                $fclose(fd);
                #1 $finish;
            end
        endmodule
    )sv";
    CHECK(run_capture(src) == "r woke 00000005\ns woke 00004142\ns woke 6869210a\nr woke 6869210a\n");
    std::remove(path);
}

// $fread into a memory wakes the array's Any-edge waiters (here the implicit
// sensitivity of a continuous assign reading an element). The time-0 line is
// the assign's initial x -> 00 transition on the 4-state wire. Verified
// against iverilog (which schedules the time-0 evaluation before the @(y)
// registration and so skips the first line — both orders are legal).
TEST_CASE("$fread into a memory wakes array readers") {
    const char* path = "clotho_fread_wake_test.bin";
    write_file(path, std::string("\xAA\xBB\xCC\xDD", 4));
    const std::string src = std::string(R"(
        module m;
            bit [7:0] mem [0:3];
            wire [7:0] y = mem[1];
            int fd, n;
            always @(y) $display("y woke %h", y);
            initial begin
                #1 fd = $fopen(")") + path + R"(", "rb");
                n = $fread(mem, fd);
                $fclose(fd);
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "y woke 00\ny woke bb\n");
    std::remove(path);
}

// $fread packs raw bytes MSB-first into a scalar and then a memory, sharing the
// $readmem geometry. Cross-checked against Icarus Verilog.
TEST_CASE("$fread into a scalar and a memory") {
    const char* path = "clotho_fread_test.bin";
    write_file(path, std::string("\xDE\xAD\xBE\xEF\x11\x22\x33\x44", 8));
    const std::string src = std::string(R"(
        module m;
            integer fd, n1, n2;
            reg [31:0] r;
            reg [7:0] mem [0:3];
            initial begin
                fd = $fopen(")") + path + R"(", "rb");
                n1 = $fread(r, fd);
                n2 = $fread(mem, fd);
                $display("%0d %h %0d %h %h %h %h", n1, r, n2, mem[0], mem[1], mem[2], mem[3]);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "4 deadbeef 4 11 22 33 44\n");
    std::remove(path);
}

// $fread(mem, fd, start, count) fills a bounded address window. Cross-checked
// against Icarus.
TEST_CASE("$fread with start and count into a memory") {
    const char* path = "clotho_fread_sc_test.bin";
    write_file(path, std::string("\xAA\xBB\xCC", 3));
    const std::string src = std::string(R"(
        module m;
            integer fd, n;
            reg [7:0] mem [0:5];
            integer k;
            initial begin
                for (k = 0; k < 6; k = k + 1) mem[k] = 0;
                fd = $fopen(")") + path + R"(", "rb");
                n = $fread(mem, fd, 2, 3);
                $display("%0d %h %h %h %h %h %h", n, mem[0], mem[1], mem[2], mem[3], mem[4], mem[5]);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 00 00 aa bb cc 00\n");
    std::remove(path);
}

// LRM 21.3.4.4 says only that `start` is the address of the first element to load.
// One outside the memory's declared range names no element: nothing is read, the
// result is 0, the file position does not move and a warning is issued (LRM_NOTES
// 55; iverilog 13 does the same). It used to wrap into the memory: start -1 on
// mem[0:7] consumed 8 bytes, dropped the one for address -1 and returned 8.
TEST_CASE("$fread with a start address outside the memory reads nothing and warns") {
    const char* path = "clotho_fread_range_test.bin";
    write_file(path, std::string("ABCDEFGHIJ", 10));
    const std::string src = std::string(R"(
        module m;
            integer fd, a, b, c, d, e;
            reg [7:0] up [0:7];
            reg [7:0] down [7:0];
            reg [7:0] off [17:10];
            reg [15:0] wide [0:3];
            integer k;
            initial begin
                for (k = 0; k < 8; k = k + 1) begin up[k] = 8'h55; down[k] = 8'h55; end
                fd = $fopen(")") + path + R"(", "rb");
                a = $fread(up, fd, -1);
                b = $fread(up, fd, 8);
                c = $fread(down, fd, -1);
                d = $fread(off, fd, 9);
                e = $fread(wide, fd, 4);
                $display("%0d %0d %0d %0d %0d pos=%0d", a, b, c, d, e, $ftell(fd));
                $display("%h %h %h %h", up[0], up[7], down[0], down[7]);
                // The position did not move, so a legal start still reads from byte 0.
                a = $fread(up, fd, 7);
                $display("%0d %h %h", a, up[0], up[7]);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 0 0 0 0 pos=0\n55 55 55 55\n1 55 41\n");
    const std::string err = run_capture_stderr(src);
    CHECK(err.find("warning: $fread start address -1 is outside the memory range [0:7]") != std::string::npos);
    CHECK(err.find("warning: $fread start address 8 is outside the memory range [0:7]") != std::string::npos);
    CHECK(err.find("warning: $fread start address -1 is outside the memory range [7:0]") != std::string::npos);
    CHECK(err.find("warning: $fread start address 9 is outside the memory range [17:10]") != std::string::npos);
    CHECK(err.find("warning: $fread start address 4 is outside the memory range [0:3]") != std::string::npos);
    std::remove(path);
}

// A start inside the range is an address, not an index: it counts up from the
// lowest address whichever way the range is written, and `count` is a maximum that
// the end of the range clips (LRM 21.3.4.4: "the maximum number of locations in mem
// that shall be loaded"), without a warning.
TEST_CASE("$fread start and count follow the declared address range") {
    const char* path = "clotho_fread_addr_test.bin";
    write_file(path, std::string("ABCDEFGH", 8));
    const std::string src = std::string(R"(
        module m;
            integer fd, a, b, c, d;
            reg [7:0] down [7:0];
            reg [7:0] off [17:10];
            reg [7:0] up [0:7];
            integer k;
            initial begin
                for (k = 0; k < 8; k = k + 1) begin up[k] = 0; end
                fd = $fopen(")") + path + R"(", "rb");
                a = $fread(down, fd, 3, 2);       // down[3] = A, down[4] = B
                b = $fread(off, fd, 12, 3);       // off[12..14] = C D E
                c = $fread(up, fd, 6, 5);         // only up[6], up[7] fit: F G
                d = $fread(up, fd, 7, 0);         // count 0 loads nothing
                $display("%0d %0d %0d %0d", a, b, c, d);
                $display("%h %h %h %h %h %h %h", down[3], down[4], off[12], off[14], off[15], up[6], up[7]);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 3 2 0\n41 42 43 45 xx 46 47\n");
    CHECK(run_capture_stderr(src).empty());
    std::remove(path);
}

// An x or z bit in start or count reads as 0, as iverilog 13 does: the clause says
// nothing about it. An unsigned operand is not sign-extended: `reg [7:0] s = 200`
// is address 200 for $fread and for $readmemh, where it used to read as -56.
TEST_CASE("$fread and $readmem take an unsigned start as an address") {
    const char* path = "clotho_fread_uns_test.bin";
    write_file(path, std::string("ABCDEF", 6));
    const char* hex = "clotho_fread_uns_test.hex";
    write_file(hex, "aa\nbb\n");
    const std::string src = std::string(R"(
        module m;
            integer fd, a, b, c;
            reg [7:0] big [0:255];
            reg [7:0] sm [0:7];
            reg [7:0] s;
            initial begin
                s  = 200;
                fd = $fopen(")") + path + R"(", "rb");
                a  = $fread(big, fd, s, 2);
                $readmemh(")" + hex + R"(", big, s + 8'd10);
                $display("%0d %h %h %h %h", a, big[200], big[201], big[210], big[211]);
                b  = $fread(sm, fd, 32'bx, 2);             // start x reads as 0
                c  = $fread(sm, fd, 4, 32'b1x);            // count x bit reads as 0: 2
                $display("%0d %0d %h %h %h %h %h", b, c, sm[0], sm[1], sm[2], sm[4], sm[5]);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 41 42 aa bb\n2 2 43 44 xx 45 46\n");
    std::remove(path);
    std::remove(hex);
}

// $ftell reports the offset, $fseek repositions (operation 0 = SEEK_SET), and
// $rewind returns to the start (LRM §21.3.5).
TEST_CASE("$ftell / $fseek / $rewind") {
    const char* path = "clotho_fseek_test.txt";
    write_file(path, "0123456789");
    const std::string src = std::string(R"(
        module m;
            integer fd, p1, s, p2, c, r, c2;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                c  = $fgetc(fd); c = $fgetc(fd); c = $fgetc(fd);
                p1 = $ftell(fd);        // 3
                s  = $fseek(fd, 7, 0);  // 0
                p2 = $ftell(fd);        // 7
                c  = $fgetc(fd);        // '7'
                r  = $rewind(fd);       // 0
                c2 = $fgetc(fd);        // '0'
                $display("%0d %0d %0d %c %0d %c", p1, s, p2, c, r, c2);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 0 7 7 0 0\n");
    std::remove(path);
}

// -- Z elision --
//
// Signals the may-z analysis proves z-free store no z word (%logic.nz.W slots);
// signals that can carry z keep the full slot and must round-trip z bit-exact.

TEST_CASE("a z-carrying signal keeps its z word and round-trips z through copies") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] v = 4'bz01x;
            logic [3:0] y;
            logic [3:0] clean = 4'b1010;
            assign y = v;
            initial begin
                #1 $display("%b %b %b", v, y, clean);
                $display("%b %b", v === 4'bz01x, y === 4'bz01x);
                casez (y)
                    4'bz01?: $display("casez hit");
                    default: $display("casez miss");
                endcase
            end
        endmodule
    )";
    const std::string raw = emit_raw(src);
    // v and y carry z (full slot); clean is proven never-z (elided slot).
    // Named-type layout survives only in the raw IR (the optimizer drops it).
    CHECK(raw.find("%logic.4 = type { i8, i4 }") != std::string::npos);
    CHECK(raw.find("%logic.nz.4 = type { i8 }") != std::string::npos);
    CHECK(run_capture(src) == "z01x z01x 1010\n1 1\ncasez hit\n");
}

TEST_CASE("NBA of a z value round-trips a static-select block commit (z and never-z targets)") {
    constexpr std::string_view src = R"(
        module m;
            reg clk = 0;
            logic [3:0] zq;
            logic [3:0] nq;
            logic [3:0] zsrc = 4'bzz01;
            always @(posedge clk) begin
                zq[3:0] <= zsrc;
                nq[3:0] <= nq === 4'bxxxx ? 4'd5 : nq + 1;
            end
            initial begin
                #1 clk = 1;
                #1 $display("%b %b", zq, nq);
                $finish;
            end
        endmodule
    )";
    // Static bit-range NBA targets commit through the block path with a compile-time
    // mask; no per-signal bucket globals form. zq carries z (full slot), nq is
    // proven never-z, and both round-trip their shadow commit.
    const std::string ir = emit(src);
    CHECK(count_defs(ir, "@m.p", ".nba0(ptr %desc)") == 1);
    CHECK(ir.find("clotho.nba.w4") == std::string::npos);
    CHECK(run_capture(src) == "zz01 0101\n");
}

TEST_CASE("whole-scalar NBAs lower to the block-commit path by default") {
    constexpr std::string_view src = R"(
        module m;
            reg clk = 0;
            logic [3:0] zq;
            logic [3:0] nq;
            logic [3:0] zsrc = 4'bzz01;
            always @(posedge clk) begin
                zq <= zsrc;
                nq <= nq === 4'bxxxx ? 4'd5 : nq + 1;
            end
            initial begin
                #1 clk = 1;
                #1 $display("%b %b", zq, nq);
                $finish;
            end
        endmodule
    )";
    const std::string ir = emit(src);
    // One straight-line block: a single enqueue registration and one commit
    // function; no per-signal w4 bucket worklists form.
    CHECK(ir.find("clotho.nba_block_enqueue") != std::string::npos);
    CHECK(count_defs(ir, "@m.p", ".nba0(ptr %desc)") == 1);
    CHECK(count_defs(ir, "@m.p", ".nba1(ptr %desc)") == 0);
    CHECK(ir.find("clotho.nba.w4.full") == std::string::npos);
    // Shadow accesses go through the base pointer the writer's record holds, not
    // state-relative constant offsets (memory-dependence mis-speculation defense;
    // see shadow_ptr), and the commit function names no instance's global.
    const std::string commit = function_text(ir, "@m.p0.nba0(ptr %desc)");
    CHECK(commit.find("%rec = load ptr") != std::string::npos);
    CHECK(commit.find("@clotho.inst.") == std::string::npos);
    CHECK(run_capture(src) == "zz01 0101\n");
}

TEST_CASE("partial NBA merges z bits into a z-carrying target") {
    constexpr std::string_view src = R"(
        module m;
            reg clk = 0;
            logic [3:0] q = 4'b0000;
            always @(posedge clk) q[2:1] <= 2'bz0;
            initial begin
                #1 clk = 1;
                #1 $display("%b", q);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0z00\n");
}

TEST_CASE("array NBA works against a never-z memory and keeps z in a 4-state one") {
    constexpr std::string_view src = R"(
        module m;
            reg clk = 0;
            bit   [7:0] mem2 [0:1];
            logic [7:0] mem4 [0:1];
            always @(posedge clk) begin
                mem2[0] <= 8'hA5;
                mem4[1] <= 8'bzz01zz10;
            end
            initial begin
                #1 clk = 1;
                #1 $display("%h %h %b", mem2[0], mem2[1], mem4[1]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a5 00 zz01zz10\n");
}

TEST_CASE("$readmem with z digits into a 2-state memory reads 0 and spares neighbors") {
    const char* path = "clotho_readmem_2state_z.hex";
    write_file(path, "zz 5a z1\n");
    const std::string src = std::string(R"(
        module m;
            bit [7:0] mem [0:2];
            initial begin
                $readmemh(")") + path + R"(", mem);
                $display("%h %h %h", mem[0], mem[1], mem[2]);
                $finish;
            end
        endmodule
    )";
    // z reads as 0 in a 2-state memory (elided z plane, null z_base); the
    // neighboring elements' must|may words must be untouched by the skipped
    // z writes.
    CHECK(run_capture(src) == "00 5a 01\n");
    std::remove(path);
}

// %h accepts z / ? digits (LRM Table 21-7); the scan target must keep its z
// plane under z elision (the Scanf seed in the may-z analysis), and a 2-state
// target drops the z digits to 0 (LRM 6.3.1).
TEST_CASE("$sscanf z digits survive z elision; a 2-state target reads 0") {
    constexpr std::string_view src = R"(
        module m;
            logic [31:0] r4;
            int r2, n;
            initial begin
                n = $sscanf("zzzzzzzz", "%h", r4);
                $display("%h", r4);
                n = $sscanf("z1x0zz1?", "%h", r4);
                $display("%h", r4);
                n = $sscanf("zzzzzzzz", "%h", r2);
                $display("%h", r2);
                $finish;
            end
        endmodule
    )";
    // Verified against iverilog except the ? digit, which iverilog reads as x;
    // ? is an alternative for z in the LRM (5.7.1), so z is kept.
    CHECK(run_capture(src) == "zzzzzzzz\nz1x0zz1z\n00000000\n");
}

// $sscanf into a target wider than 64 bits: the runtime scanner assembles the
// value multi-word (hex shift, decimal 1e0-base multiply-add, %s byte pack, two's
// complement for a negative %d). Read back through 64-bit part-selects.
// Cross-checked against Icarus Verilog.
TEST_CASE("$sscanf into a target wider than 64 bits") {
    constexpr std::string_view src = R"(
        module m;
            logic [127:0] a;
            logic signed [95:0] s;
            int rc;
            initial begin
                rc = $sscanf("deadbeefcafebabe0123456789abcdef", "%h", a);
                $display("%0d %h_%h", rc, a[127:64], a[63:0]);
                rc = $sscanf("340282366920938463463374607431768211455", "%d", a);
                $display("%0d %h_%h", rc, a[127:64], a[63:0]);
                rc = $sscanf("-170141183460469231731", "%d", s);
                $display("%0d %h_%h", rc, s[95:64], s[63:0]);
                rc = $sscanf("HelloWideWorld!!", "%s", a);
                $display("%0d %h_%h", rc, a[127:64], a[63:0]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 deadbeefcafebabe_0123456789abcdef\n"
                              "1 ffffffffffffffff_ffffffffffffffff\n"
                              "1 fffffff6_c6d11716de2a2f8d\n"
                              "1 48656c6c6f576964_65576f726c642121\n");
}

TEST_CASE("a task output formal carries z back to the caller") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] zdst;
            logic [3:0] cdst;
            task automatic zt(output logic [3:0] o);
                o = 4'bz111;
            endtask
            task automatic ct(input logic [3:0] a, output logic [3:0] o);
                o = a + 1;
            endtask
            initial begin
                zt(zdst);
                ct(4'd6, cdst);
                $display("%b %d", zdst, cdst);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "z111  7\n"); // %d of a 4-bit value auto-sizes to 2
}

TEST_CASE("a function returning z feeds a z-capable target") {
    constexpr std::string_view src = R"(
        module m;
            function automatic logic [3:0] zfn(input logic [3:0] x);
                return { 2'bz0, x[1:0] };
            endfunction
            logic [3:0] r;
            initial begin
                r = zfn(4'b0011);
                $display("%b", r);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "z011\n");
}

TEST_CASE("--no-z-elision keeps every 4-state slot's z word") {
    constexpr std::string_view src = R"(
        module m(input logic [3:0] x, output logic [3:0] y);
            bit [3:0] two;
            initial begin y = x + 1; two = x[3:0]; end
        endmodule
    )";
    const LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    std::string              text;
    llvm::raw_string_ostream os(text);
    REQUIRE(ir::emit_llvm(*r.module, os, { .lower_coro = false, .z_elision = false }));
    CHECK(text.find("%logic.4 = type { i8, i4 }") != std::string::npos);
    CHECK(text.find(".nz.") == std::string::npos);
    // A 2-state signal has no z word to keep.
    CHECK(text.find("%bit.4 = type { i4 }") != std::string::npos);
}

TEST_CASE("an undriven 4-state net powers up z, an undriven variable x (LRM 6.6)") {
    constexpr std::string_view src = R"(
        module m;
            wire  [3:0] w;
            logic [3:0] v;
            wire  eqz = w === 4'bzzzz;
            initial #1 $display("%b %b %b", w, v, eqz);
        endmodule
    )";
    // Verified against iverilog: undriven net z, undriven variable x.
    CHECK(run_capture(src) == "zzzz xxxx 1\n");
}

TEST_CASE("undriven top-level input ports read z") {
    constexpr std::string_view src = R"(
        module m(input [3:0] a, input [3:0] b);
            wire r = a === b;
            initial #1 $display("%b %b", a, r);
        endmodule
    )";
    CHECK(run_capture(src) == "zzzz 1\n");
}

TEST_CASE("an unconnected child input port reads z inside the child") {
    constexpr std::string_view src = R"(
        module child(input [3:0] i);
            initial #1 $display("%b", i);
        endmodule
        module top;
            child c();
        endmodule
    )";
    CHECK(run_capture(src) == "zzzz\n");
}

// LRM 22.9: every unconnected input port of a module declared between
// `unconnected_drive and `nounconnected_drive is pulled up (pull1) or down (pull0)
// instead of floating at z. The directive belongs to the declaration, so a module
// before or after it floats as ever; a connected port, a port with a default
// value and an inout port are not unconnected input ports. Expected values from
// the LRM; iverilog 13 prints the same.
TEST_CASE("unconnected_drive pulls an unconnected input port (LRM 22.9)") {
    constexpr std::string_view src = R"(
        module plain(input in);
        endmodule
        `unconnected_drive pull0
        module lo(input [3:0] in, input a, input b = 1'b1, inout io);
        endmodule
        `unconnected_drive pull1
        module hi(input [3:0] in, input [15:0] w16, input e);
        endmodule
        `nounconnected_drive
        module after(input in);
        endmodule
        module top;
            reg drv = 1'b1;
            plain p();
            lo    l(.a(drv), .io());
            hi    h();
            after f();
            initial #1 $display("%b %b %b %b %b %b %h %b %b", p.in, l.in, l.a, l.b, l.io, h.in, h.w16, h.e, f.in);
        endmodule
    )";
    CHECK(run_capture(src) == "z 0000 1 1 z 1111 ffff 1 z\n");
}

// A pull is a Pull-strength driver, so a driver of the child's own beats it
// (here the port is coerced to inout, LRM 23.3.3.1) and the drivers resolve.
TEST_CASE("an unconnected_drive pull loses to a stronger driver of the port net") {
    constexpr std::string_view src = R"(
        `unconnected_drive pull1
        module m(input in, input in2);
            assign in2 = 1'b0;
        endmodule
        `nounconnected_drive
        module top;
            m u();
            initial #1 $display("%b %b", u.in, u.in2);
        endmodule
    )";
    CHECK(run_capture(src) == "1 0\n");
}

// An input variable has no net to pull, and LRM 22.9 does not say what pulling it
// means (23.3.3.2 gives it its data type's default), so it is refused; an event
// is not driven at all and has nothing to pull.
TEST_CASE("unconnected_drive on an unconnected input variable port fails loudly") {
    SUBCASE("a variable") {
        const LowerResult r = lower_text(R"(
            `unconnected_drive pull1
            module m(input var logic v);
            endmodule
            `nounconnected_drive
            module top;
                m u();
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("unconnected_drive") != std::string::npos);
    }
    SUBCASE("a select port") {
        const LowerResult r = lower_text(R"(
            `unconnected_drive pull1
            module m(a[1:0]);
                input [3:0] a;
            endmodule
            `nounconnected_drive
            module top;
                m u();
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("unconnected_drive") != std::string::npos);
    }
    SUBCASE("an aggregate port") {
        const LowerResult r = lower_text(R"(
            `unconnected_drive pull1
            module m(input wire [3:0] a [0:1]);
            endmodule
            `nounconnected_drive
            module top;
                m u();
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("unconnected_drive") != std::string::npos);
    }
    SUBCASE("an event port is left alone") {
        const LowerResult r = lower_text(R"(
            `unconnected_drive pull1
            module m(input event e);
            endmodule
            `nounconnected_drive
            module top;
                m u();
            endmodule
        )");
        CHECK_MESSAGE(r.ok, r.diagnostic_text());
    }
}

TEST_CASE("unmodeled net kinds fail loudly") {
    // wire/tri/uwire/wand/wor/tri0/tri1 are modeled; trireg/supply* carry charge
    // or strength semantics clotho does not implement.
    const LowerResult r = lower_text(R"(
        module m;
            trireg w;
        endmodule
    )");
    CHECK(!r.ok);
    CHECK(r.diagnostic_text().find("unsupported net type") != std::string::npos);
}

// The frontend cannot produce string IR yet, so build a module by hand: a
// string signal assigned a literal, then len / toupper / getc observed through
// $display. Exercises the string slot layout, startup init / teardown deinit,
// temps, and the rt_string_* call lowering end to end.
TEST_CASE("backend lowers string signals, constants, and string ops (hand-built IR)") {
    using namespace clotho::ir;

    auto mod  = std::make_unique<Module>();
    mod->name = "m";
    const Signal s =
      mod->add_signal({ .name = "s", .type = mod->pool.string_type, .dir = SignalInfo::Direction::Internal });

    Builder         b(*mod);
    const SourceLoc loc{ 1 };
    const auto      chars = std::string_view{ "Hello" };
    const Ref       lit   = mod->pool.put_value(
      mod->pool.string_type, { reinterpret_cast<const uint8_t*>(chars.data()), chars.size() });
    const Ref int_ty =
      mod->pool.put(Type{ .kind = Type::Kind::PackedArray, .element = mod->pool.bit_type, .left = 31, .right = 0 });

    const Index sig = b.signal(s, loc);
    const Index k   = b.constant(lit, loc);
    b.binary(Inst::Tag::Store, sig, k, loc);
    const Index v   = b.unary(Inst::Tag::Load, sig, loc);
    const Index len = b.unary(Inst::Tag::StrLen, v, loc);
    const FmtArg len_arg{ len, /*is_signed=*/true };
    b.display("%0d", true, std::span<const FmtArg>{ &len_arg, 1 }, loc);
    const Index up  = b.unary(Inst::Tag::StrUpper, v, loc);
    const Index idx = b.constant(mod->pool.put_int(int_ty, 4), loc);
    const Index ch  = b.binary(Inst::Tag::StrGetc, up, idx, loc);
    const FmtArg ch_arg{ ch, /*is_signed=*/true };
    b.display("%c", true, std::span<const FmtArg>{ &ch_arg, 1 }, loc);

    mod->add_process(Process{ .activation = Activation::Initial, .ir = b.finish() });

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);
    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));
    run_jit(*mod);
    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::rewind(tmp);
    std::string out;
    char        buf[64];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);
    CHECK(out == "5\nO\n");
}

TEST_CASE("a signal written by a called task stays in always_comb sensitivity") {
    // Regression: the sensitivity walk used to descend into task bodies, so
    // the task's write of `a` subtracted the block-level read and a change to
    // `a` never re-triggered the comb process (LRM 9.2.2.2.1: task contents
    // contribute nothing).
    const std::string_view src = R"(
        module m;
            reg a, b, y;
            task automatic t;
                a = 1'b1;
            endtask
            always_comb begin
                y = a | b;
                if (b) t();
            end
            initial begin
                a = 1'b0; b = 1'b0;
                #1 a = 1'b1;
                #1 $display("%b", y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1\n");
}

TEST_CASE("always @* re-triggers on a read+written intermediate") {
    // Regression: @* subtracted written signals like always_comb, so another
    // process's write to `t` never woke the block (LRM 9.4.2.2 Example 2
    // keeps a read intermediate sensitive).
    const std::string_view src = R"(
        module m;
            reg a, b, c, t, y;
            always @* begin
                y = t | c;
                if (c) t = a & b;
            end
            initial begin
                a = 1'b0; b = 1'b0; c = 1'b0; t = 1'b0;
                #1 t = 1'b1;
                #1 $display("%b", y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1\n");
}

TEST_CASE("posedge/negedge classify x/z transitions per LRM Table 9-2") {
    // Regression: edge detection read only the must-plane LSB, so a 0->x
    // posedge (and its mirrors) never fired. Sequence below has two posedges
    // (0->x, x->1); x->0 and 1->z are negedges and z->x is no edge.
    const std::string_view src = R"(
        module m;
            reg clk;
            integer n;
            initial n = 0;
            always @(posedge clk) n = n + 1;
            initial begin
                #1 clk = 1'b0;
                #1 clk = 1'bx;
                #1 clk = 1'b1;
                #1 clk = 1'bz;
                #1 clk = 1'bx;
                #1 $display("%0d", n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2\n");
}

TEST_CASE("a level wait wakes on a z-only value change") {
    // Regression: the any-change compare covered only the must/may planes, so
    // x<->z transitions (visible only in the z word) never woke @(s).
    const std::string_view src = R"(
        module m;
            reg s;
            integer n;
            initial n = 0;
            always @(s) n = n + 1;
            initial begin
                #1 s = 1'bz;
                #1 s = 1'bx;
                #1 s = 1'b0;
                #1 $display("%0d", n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3\n");
}

TEST_CASE("the edge keyword fires on posedge or negedge, not x<->z") {
    // `edge` = posedge|negedge (LRM 9.4.2): the x->z step is no edge; z->1 is
    // a posedge and 1->x a negedge.
    const std::string_view src = R"(
        module m;
            reg s;
            integer n;
            initial n = 0;
            always @(edge s) n = n + 1;
            initial begin
                #1 s = 1'bz;
                #1 s = 1'b1;
                #1 s = 1'bx;
                #1 $display("%0d", n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2\n");
}

TEST_CASE("NBA commits classify x/z edges and z-only changes the same way") {
    // The nonblocking commit path has its own edge-fact emission; the clock
    // sequence has two posedges (0->x, x->1), and the level wait on s must
    // wake for the x->z NBA commit.
    const std::string_view src = R"(
        module m;
            reg clk, s;
            integer n, k;
            initial begin n = 0; k = 0; end
            always @(posedge clk) n = n + 1;
            always @(s) k = k + 1;
            initial begin
                #1 clk <= 1'b0;
                #1 clk <= 1'bx;
                #1 clk <= 1'b1;
                #1 s <= 1'bz;
                #1 $display("%0d %0d", n, k);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 1\n");
}

// -- Real (floating-point) backend tests --
//
// The frontend does not lower real expressions yet, so these build the process
// IR by hand and observe results through integer $display of converted values.

namespace {

// JIT-run a hand-built module and capture its stdout.
std::string run_module(ir::Module& m) {
    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(m);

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

// A 32-bit signed two-state type (int).
ir::Ref int_type(ir::InternPool& pool) {
    return pool.put(ir::Type{ .kind = ir::Type::Kind::PackedArray, .element = pool.bit_type, .left = 31, .right = 0 });
}

constexpr auto kLoc = static_cast<ir::SourceLoc>(0);

// Append an initial process that %0d-displays `v` (an int-typed value in `b`).
void display_int(ir::Builder& b, ir::Index v) {
    const std::array<ir::FmtArg, 1> args{ ir::FmtArg{ v, /*is_signed=*/true } };
    b.display("%0d", true, args, kLoc);
}

} // namespace

TEST_CASE("real arithmetic, rounding, and truncation") {
    ir::Module  m;
    ir::Builder   b(m);
    const ir::Ref i32  = int_type(m.pool);
    const auto    real = [&](double v) { return b.constant(m.pool.put_real(m.pool.real_type, v), kLoc); };
    const auto    ftoi = [&](ir::Index v) { return b.float_cvt(ir::Inst::Tag::FtoI, v, i32, kLoc); };

    // (2.0 * 1.25 + 0.5) == 3.0.
    const ir::Index prod = b.binary(ir::Inst::Tag::FMul, real(2.0), real(1.25), kLoc);
    const ir::Index sum  = b.binary(ir::Inst::Tag::FAdd, prod, real(0.5), kLoc);
    display_int(b, ftoi(sum));

    // LRM 6.12.1: assignment conversion rounds half away from zero.
    display_int(b, ftoi(real(2.5)));
    display_int(b, ftoi(real(-1.5)));
    // LRM 20.5: $rtoi truncates toward zero.
    display_int(b, b.float_cvt(ir::Inst::Tag::FtoITrunc, real(-15.7), i32, kLoc));
    display_int(b, b.float_cvt(ir::Inst::Tag::FtoITrunc, real(123.45), i32, kLoc));

    // 2.0 ** -1 == 0.5 -> FPow with real operands; 0.5 rounds to 1.
    const ir::Index p = b.binary(ir::Inst::Tag::FPow, real(2.0), real(-1.0), kLoc);
    display_int(b, ftoi(p));

    // FNeg keeps sign: -(2.5) rounds to -3.
    display_int(b, ftoi(b.unary(ir::Inst::Tag::FNeg, real(2.5), kLoc)));

    m.add_process(ir::Process{ .activation = ir::Activation::Initial, .span = { kLoc, kLoc }, .ir = b.finish() });
    CHECK(run_module(m) == "3\n3\n-2\n-15\n123\n1\n-3\n");
}

TEST_CASE("real compares are definite and NaN-correct") {
    ir::Module  m;
    ir::Builder b(m);
    // Widen the 1-bit compare result with a zero extension (a sign extension
    // would turn 1'b1 into -1).
    const ir::Ref u32 = m.pool.put(
      ir::Type{ .kind = ir::Type::Kind::PackedArray, .element = m.pool.bit_type, .left = 31, .right = 0 });
    const auto real = [&](double v) { return b.constant(m.pool.put_real(m.pool.real_type, v), kLoc); };
    const auto show = [&](ir::Index bit) { display_int(b, b.zext(bit, u32, kLoc)); };

    const double    qnan = std::numeric_limits<double>::quiet_NaN();
    const ir::Index nan  = b.constant(m.pool.put_real(m.pool.real_type, qnan), kLoc);

    show(b.binary(ir::Inst::Tag::FEq, nan, nan, kLoc));         // 0: NaN == NaN is false
    show(b.binary(ir::Inst::Tag::FNe, nan, nan, kLoc));         // 1: NaN != NaN is true
    show(b.binary(ir::Inst::Tag::FLt, real(1.5), real(2.5), kLoc)); // 1
    show(b.binary(ir::Inst::Tag::FGe, real(1.5), real(2.5), kLoc)); // 0
    show(b.binary(ir::Inst::Tag::FEq, real(0.0), real(-0.0), kLoc)); // 1: +0.0 == -0.0

    m.add_process(ir::Process{ .activation = ir::Activation::Initial, .span = { kLoc, kLoc }, .ir = b.finish() });
    CHECK(run_module(m) == "0\n1\n1\n0\n1\n");
}

TEST_CASE("real mux: definite select and the ambiguous-condition rule") {
    ir::Module  m;
    ir::Builder   b(m);
    const ir::Ref i32  = int_type(m.pool);
    const auto    real = [&](double v) { return b.constant(m.pool.put_real(m.pool.real_type, v), kLoc); };
    const auto    ftoi = [&](ir::Index v) { return b.float_cvt(ir::Inst::Tag::FtoI, v, i32, kLoc); };

    // A definite-1 and a definite-0 1-bit condition.
    const ir::Index c1 = b.constant(m.pool.put_int(m.pool.logic_type, 1), kLoc);
    const ir::Index c0 = b.constant(m.pool.put_int(m.pool.logic_type, 0), kLoc);
    // A 1-bit X condition: logic canonical planes are val, xz.
    const std::array<uint8_t, 2> xbytes{ 0x01, 0x01 };
    const ir::Index cx = b.constant(m.pool.put_value(m.pool.logic_type, xbytes), kLoc);

    display_int(b, ftoi(b.select(c1, real(3.0), real(5.0), kLoc))); // 3
    display_int(b, ftoi(b.select(c0, real(3.0), real(5.0), kLoc))); // 5
    // LRM 11.4.11: ambiguous condition -> equal alternatives give that value,
    // unequal alternatives give the real default 0.0.
    display_int(b, ftoi(b.select(cx, real(3.0), real(3.0), kLoc))); // 3
    display_int(b, ftoi(b.select(cx, real(3.0), real(5.0), kLoc))); // 0

    m.add_process(ir::Process{ .activation = ir::Activation::Initial, .span = { kLoc, kLoc }, .ir = b.finish() });
    CHECK(run_module(m) == "3\n5\n3\n0\n");
}

TEST_CASE("real signal storage round-trips, defaults to 0.0, and wakes waiters") {
    ir::Module      m;
    const ir::Signal r = m.add_signal(ir::SignalInfo{ .name = "r",
                                                      .type = m.pool.real_type,
                                                      .dir  = ir::SignalInfo::Direction::Internal });
    const ir::Ref    i32 = int_type(m.pool);

    // Watcher: @(r) $display("%0d", FtoI(r)).
    {
        ir::Builder     b(m);
        const ir::Index sig  = b.signal(r, kLoc);
        const ir::Index load = b.unary(ir::Inst::Tag::Load, sig, kLoc);
        display_int(b, b.float_cvt(ir::Inst::Tag::FtoI, load, i32, kLoc));
        m.add_process(
          ir::Process{ .activation = ir::Activation::Always, .wait_events = { { r, ir::Edge::Any } }, .span = { kLoc, kLoc }, .ir = b.finish() });
    }

    // Driver: default is 0.0 (2-state zero pattern), then blocking-store 2.25,
    // then NBA-store 4.5 (commits after the active drain and wakes the watcher).
    {
        ir::Builder     b(m);
        const auto      real = [&](double v) { return b.constant(m.pool.put_real(m.pool.real_type, v), kLoc); };
        const ir::Index sig  = b.signal(r, kLoc);
        const ir::Index ld0  = b.unary(ir::Inst::Tag::Load, sig, kLoc);
        display_int(b, b.float_cvt(ir::Inst::Tag::FtoI, ld0, i32, kLoc)); // 0 (default 0.0)
        b.binary(ir::Inst::Tag::Store, sig, real(2.25), kLoc);            // wakes watcher: 2
        b.binary(ir::Inst::Tag::StoreNb, sig, real(4.5), kLoc);           // commits later: 5 (4.5 rounds)
        m.add_process(ir::Process{ .activation = ir::Activation::Initial, .span = { kLoc, kLoc }, .ir = b.finish() });
    }

    CHECK(run_module(m) == "0\n2\n5\n");
}

TEST_CASE("real bitcasts and integral conversions") {
    ir::Module  m;
    ir::Builder   b(m);
    const ir::Ref i32 = int_type(m.pool);
    const ir::Ref u64 = m.pool.put(
      ir::Type{ .kind = ir::Type::Kind::PackedArray, .element = m.pool.bit_type, .left = 63, .right = 0 });
    const auto real = [&](double v) { return b.constant(m.pool.put_real(m.pool.real_type, v), kLoc); };

    // $realtobits(1.0) is the IEEE-754 pattern of 1.0.
    const ir::Index bits = b.float_cvt(ir::Inst::Tag::FBitcast, real(1.0), u64, kLoc);
    display_int(b, bits); // 4607182418800017408

    // $bitstoreal round-trip: pattern -> real -> FtoI.
    const ir::Index back = b.float_cvt(ir::Inst::Tag::FBitcast, bits, m.pool.real_type, kLoc);
    display_int(b, b.float_cvt(ir::Inst::Tag::FtoI, back, i32, kLoc)); // 1

    // UItoF reads x/z bits as 0 (LRM 6.12.1): 8'b1x1x -> 8'b1010 -> 10.0.
    const ir::Ref                logic8 = m.pool.put(
      ir::Type{ .kind = ir::Type::Kind::PackedArray, .element = m.pool.logic_type, .left = 7, .right = 0 });
    const std::array<uint8_t, 2> vbytes{ 0b1111, 0b0101 }; // val, xz planes
    const ir::Index              vx = b.constant(m.pool.put_value(logic8, vbytes), kLoc);
    const ir::Index              fv = b.float_cvt(ir::Inst::Tag::UItoF, vx, m.pool.real_type, kLoc);
    display_int(b, b.float_cvt(ir::Inst::Tag::FtoI, fv, i32, kLoc)); // 10

    // real <-> shortreal: FResize keeps the value for exactly-representable
    // numbers; 3.5 survives the f32 round-trip.
    const ir::Index sr  = b.float_cvt(ir::Inst::Tag::FResize, real(3.5), m.pool.shortreal_type, kLoc);
    const ir::Index rr  = b.float_cvt(ir::Inst::Tag::FResize, sr, m.pool.real_type, kLoc);
    display_int(b, b.float_cvt(ir::Inst::Tag::FtoI, rr, i32, kLoc)); // 4 (3.5 rounds away from zero)

    m.add_process(ir::Process{ .activation = ir::Activation::Initial, .span = { kLoc, kLoc }, .ir = b.finish() });
    CHECK(run_module(m) == "4607182418800017408\n1\n10\n4\n");
}

TEST_CASE("real math ops lower to intrinsics and libm calls") {
    ir::Module  m;
    ir::Builder   b(m);
    const ir::Ref i32  = int_type(m.pool);
    const auto    real = [&](double v) { return b.constant(m.pool.put_real(m.pool.real_type, v), kLoc); };
    const auto    show = [&](ir::Index v) { display_int(b, b.float_cvt(ir::Inst::Tag::FtoI, v, i32, kLoc)); };
    const auto    m1   = [&](ir::RealMathOp op, ir::Index x) {
        const std::array<ir::Index, 1> a{ x };
        return b.real_math(op, a, kLoc);
    };
    const auto m2 = [&](ir::RealMathOp op, ir::Index x, ir::Index y) {
        const std::array<ir::Index, 2> a{ x, y };
        return b.real_math(op, a, kLoc);
    };

    show(m1(ir::RealMathOp::Sqrt, real(9.0)));                  // 3
    show(m1(ir::RealMathOp::Floor, real(2.9)));                 // 2
    show(m1(ir::RealMathOp::Ceil, real(2.1)));                  // 3
    show(m2(ir::RealMathOp::Pow, real(2.0), real(10.0)));       // 1024
    show(m1(ir::RealMathOp::Exp, real(0.0)));                   // 1
    show(m1(ir::RealMathOp::Ln, real(1.0)));                    // 0
    show(m1(ir::RealMathOp::Log10, real(1000.0)));              // 3
    show(m2(ir::RealMathOp::Hypot, real(3.0), real(4.0)));      // 5
    show(m2(ir::RealMathOp::Atan2, real(0.0), real(1.0)));      // 0
    // Pure-libm entries (no LLVM intrinsic): JIT symbol resolution risk.
    show(m1(ir::RealMathOp::Tanh, real(0.0)));                  // 0
    show(m1(ir::RealMathOp::Asinh, real(0.0)));                 // 0
    show(m1(ir::RealMathOp::Acosh, real(1.0)));                 // 0

    m.add_process(ir::Process{ .activation = ir::Activation::Initial, .span = { kLoc, kLoc }, .ir = b.finish() });
    CHECK(run_module(m) == "3\n2\n3\n1024\n1\n0\n3\n5\n0\n0\n0\n0\n");
}

TEST_CASE("real display marshals through rt_fwrite with %g / %f") {
    ir::Module  m;
    ir::Builder b(m);
    const auto real = [&](double v) { return b.constant(m.pool.put_real(m.pool.real_type, v), kLoc); };

    const std::array<ir::FmtArg, 2> args{ ir::FmtArg{ real(3.6) }, ir::FmtArg{ real(0.25) } };
    b.display("%g %f", true, args, kLoc);

    // A shortreal marshals by widening to double.
    const ir::Index sr = b.float_cvt(ir::Inst::Tag::FResize, real(1.5), m.pool.shortreal_type, kLoc);
    const std::array<ir::FmtArg, 1> args2{ ir::FmtArg{ sr } };
    b.display("%g", true, args2, kLoc);

    m.add_process(ir::Process{ .activation = ir::Activation::Initial, .span = { kLoc, kLoc }, .ir = b.finish() });
    CHECK(run_module(m) == "3.6 0.250000\n1.5\n");
}

// -- V1 static process fusion --

TEST_CASE("identical-sensitivity clocked processes fuse and stay correct") {
    // Three same-clock NBA processes with cross-reads: every read must observe
    // the pre-edge value regardless of the fused member order (NBA semantics),
    // so the settled values after two edges are order-independent and any
    // divergence from the unfused schedule is a fusion bug.
    constexpr std::string_view src = R"(
        module top;
            reg clk = 0;
            reg [7:0] a = 1, b = 10, c = 100;
            always @(posedge clk) a <= a + c;
            always @(posedge clk) b <= a + b;
            always @(posedge clk) c <= b + c;
            initial begin
                #5 clk = 1;
                #5 clk = 0;
                #5 clk = 1;
                #1 $display("%0d %0d %0d", a, b, c);
                $finish;
            end
        endmodule
    )";
    // Edge 1: a=101, b=11, c=110. Edge 2: a=211, b=112, c=121.
    CHECK(run_capture(src) == "211 112 121\n");
    // All three lower into one fused unit: a thunk by default (suspension-free),
    // a coroutine under --no-thunk.
    CHECK(count_substr(emit(src), ".f3.entry(ptr %wake") == 1);
    CHECK(count_substr(emit(src, { .thunk = false }), ".f3(ptr %ctx") == 1);
}

TEST_CASE("thunk lowering: eligibility matrix and coroutine equivalence") {
    // A suspension-free always-with-sensitivity (no #delay / intra-body @wait /
    // task call, and no blocking write to its own sensitivity) elides its
    // coroutine and lowers to a plain per-activation thunk. Constructs that can
    // suspend, or self-wake, must stay coroutines.
    constexpr std::string_view src = R"(
        module top;
            reg clk = 0;
            reg [7:0] a = 0, b = 0, x = 0, y = 0, w = 0;
            always @(posedge clk) a <= a + 8'd1;          // clocked NBA -> thunk
            always @(b)           x = b + 8'd1;           // level comb   -> thunk
            always @(posedge clk) begin #1 y <= y + 8'd1; end // #delay   -> coroutine
            always @(w) if (w < 8'd3) w = w + 8'd1;       // self-write   -> coroutine
            initial begin #5 clk = 1; b = 8'd7; #5 clk = 0; #5 $finish; end
        endmodule
    )";
    // Exactly the two simple always blocks become thunks; the two non-elidable
    // always blocks and the initial stay coroutines.
    CHECK(count_substr(emit(src), ".entry(ptr %wake") == 2);
    // Under --no-thunk nothing elides, and there are strictly more coroutine
    // frames (the two simple procs are coroutines again).
    CHECK(count_substr(emit(src, { .thunk = false }), ".entry(") == 0);
    CHECK(count_substr(emit_raw(src), "call ptr @llvm.coro.begin")
          < count_substr(emit_raw(src, { .thunk = false }), "call ptr @llvm.coro.begin"));
    // Elision is behavior-preserving: the same design produces byte-identical
    // output with thunks on and off.
    CHECK(run_capture(src) == run_capture(src, { .thunk = false }));
}

TEST_CASE("suspension points and self-sensitivity writes block fusion") {
    // p1/p2 share @(posedge clk) but p2 contains a #delay: a suspended fused
    // body would stall its sibling, so it must stay a separate coroutine.
    // p3/p4 share @(a or b) but p4 blocking-writes b, a signal in its own
    // sensitivity set: fused, the self-wake the unfused schedule performs
    // would be lost under the held sched flag.
    constexpr std::string_view src = R"(
        module top;
            reg clk = 0;
            reg [7:0] a = 0, b = 0, x = 0, y = 0;
            always @(posedge clk) x <= x + 8'd1;
            always @(posedge clk) begin #1 y <= y + 8'd1; end
            always @(a or b) x = a;
            always @(a or b) b = a;
        endmodule
    )";
    const std::string ir = emit(src);
    CHECK(count_substr(ir, ".f2(") == 0);
    CHECK(count_substr(ir, ".f3(") == 0);
}

TEST_CASE("time-zero stores do not overflow the active queue via self-start re-wakes") {
    // Regression: the seed loop pushed self-start processes (port copies /
    // continuous assigns) without setting their scheduled flag, so an initial
    // block draining first at time zero re-woke the still-queued copies and the
    // duplicate entries overflowed the fixed-capacity active queue (a segfault
    // at millions-of-entries scale designs; corruption here).
    // Cross-checked against iverilog.
    const std::string out = run_capture(R"(
        module sub(input a, input b, output y);
            assign y = a & b;
        endmodule
        module top;
            reg a, b;
            wire y;
            sub u(a, b, y);
            initial begin
                a = 1; b = 1;
                #1 $display("y=%b", y);
            end
        endmodule
    )");
    CHECK(out == "y=1\n");
}

// ---- The `ref` ABI: one shape, whoever the callers are.

// A callee's signature must not depend on any caller, or a unit's code would
// change with the units that call it. A `ref` formal is its storage pointer and a
// witness chain, null for a place that cannot move; these assert the emitted
// shape directly, alongside the behaviour, because a caller and callee that
// disagree about the arity write past each other's arguments and no test that
// only checks values would notice.

TEST_CASE("a ref to a place that cannot move passes no witness chain") {
    // A plain variable's storage never moves, so there is nothing to witness: the
    // chain is a null pointer and the callee's guard is one compare against it.
    constexpr std::string_view src = R"(
        module m;
            int v;
            function automatic void f(ref int r); r = r + 1; endfunction
            initial begin v = 5; f(v); $display("%0d", v); end
        endmodule
    )";
    const std::string ir = emit_raw(src);
    // state, rng, proc, home, the storage pointer and the chain.
    CHECK(call_arity(ir, ".fn.f") == 6);
    CHECK(ir.find("%ref.epoch.at.call") == std::string::npos);
    CHECK(run_capture(src) == "6\n");
}

TEST_CASE("a ref to a whole container handle passes no witness chain") {
    // The handle POD is design state: it never moves, only the buffer it points at
    // does. So a `ref` to the WHOLE queue needs no epoch even though a ref to one of
    // its elements does -- the two cases differ by which allocation is aliased.
    const std::string ir = emit_raw(R"(
        module m;
            int q[$];
            function automatic void f(ref int r[$]); r.push_back(9); endfunction
            initial begin q.push_back(5); f(q); $display("%0d", q.size()); end
        endmodule
    )");
    // state, rng, proc, home, slot, chain and the actual's queue bound.
    CHECK(call_arity(ir, ".fn.f") == 7);
    CHECK(ir.find("%ref.epoch.at.call") == std::string::npos);
}

TEST_CASE("a ref to a container element passes the epoch it was formed at") {
    // The one shape that earns a chain: `slot` is an interior pointer into the heap
    // ring, and the epoch it is checked against lives in the handle -- a different
    // allocation, which is exactly why a stale pointer cannot reach its own witness.
    const std::string ir = emit_raw(R"(
        module m;
            int q[$];
            function automatic void f(ref int r); r = r + 1; endfunction
            initial begin q.push_back(5); f(q[0]); $display("%0d", q[0]); end
        endmodule
    )");
    CHECK(call_arity(ir, ".fn.f") == 6);
    CHECK(ir.find("i64 %ref.epoch.at.call") != std::string::npos);
    // The site record is the callee's, built at the guard, so it is not an operand
    // of the call; the container's name reaches the report through the epoch table.
    CHECK(ir.find("@clotho.ref.names") != std::string::npos);
    CHECK(ir.find("@clotho.ref.site") != std::string::npos);
}

TEST_CASE("a ref formal's signature is the same whatever its callers bind it to") {
    // The callee takes the same parameters whether every caller passes a variable,
    // every caller a container element, or both. (It used to widen to the deepest
    // caller's depth, so one unit's call changed another unit's signature.)
    const auto sig = [](std::string_view call) {
        const std::string src = std::string(R"(
            module m;
                int q[$]; int v;
                function automatic void f(ref int r); r = r + 1; endfunction
                initial begin q.push_back(5); v = 1; )") + std::string(call) + R"( $display("%0d %0d", v, q[0]); end
            endmodule
        )";
        const std::vector<std::string> sigs = define_params(emit_raw(src), "fn.f");
        REQUIRE(sigs.size() == 1);
        return sigs[0];
    };
    const std::string by_var = sig("f(v);");
    CHECK(by_var == "(ptr noalias %ctx, ptr %rng, ptr %proc, i8 %home, ptr %0, ptr %1)");
    CHECK(sig("f(q[0]);") == by_var);
    CHECK(sig("f(v); f(q[0]);") == by_var);
    CHECK(run_capture(R"(
        module m;
            int q[$]; int v;
            function automatic void f(ref int r); r = r + 1; endfunction
            initial begin q.push_back(5); v = 1; f(v); f(q[0]); $display("%0d %0d", v, q[0]); end
        endmodule
    )") == "2 6\n");
}

TEST_CASE("twin instances calling their own tasks and functions keep their statics apart") {
    // Each instance of one module has its own copy of a subroutine's static
    // locals (LRM 13.4.2), whichever instance's code runs. Staggered by a
    // parameter so the output order does not depend on the scheduler.
    CHECK(run_capture(R"(
        module m #(parameter int D = 1, parameter int K = 1);
            task automatic bump(output int r);
                static int calls = 0;
                calls++;
                r = calls * K;
            endtask
            function int f(int x);
                static int fc = 0;
                fc++;
                return x + fc * K;
            endfunction
            initial begin
                int r;
                #D;
                bump(r); $display("%m %0d", r);
                bump(r); $display("%m %0d", r);
                $display("%m f %0d", f(10));
                $display("%m f %0d", f(10));
            end
        endmodule
        module top;
            m #(.D(1), .K(1)) a ();
            m #(.D(5), .K(10)) b ();
            initial #20 $finish;
        endmodule
    )") == "top.a 1\ntop.a 2\ntop.a f 11\ntop.a f 12\ntop.b 10\ntop.b 20\ntop.b f 20\ntop.b f 30\n");
}

TEST_CASE("twin instances read their own name from a task and a function") {
    // `%m` in a subroutine names that subroutine of the instance it runs for (LRM
    // 21.2.1.6) whichever instance's code runs, also through a string built of it;
    // the twins' calls are one function each (cli_test: --stat=unit-code).
    CHECK(run_capture(R"(
        module m (input int D);
            function string who();
                return $sformatf("<%m>");
            endfunction
            task automatic say(input int v);
                $display("%m says %0d", v);
            endtask
            initial begin
                #D;
                say(D);
                $display("%s", who());
            end
        endmodule
        module top;
            m a (.D(1));
            m b (.D(5));
        endmodule
    )") == "top.a.say says 1\n<top.a.who>\ntop.b.say says 5\n<top.b.who>\n");
}

TEST_CASE("a subroutine its parent calls by hierarchical name reads the name of its own instance") {
    CHECK(run_capture(R"(
        module m (input int D);
            function string who();
                return $sformatf("<%m>");
            endfunction
            task automatic say(input int v);
                $display("%m says %0d", v);
            endtask
            initial begin
                #D;
                say(D);
                $display("%s", who());
            end
        endmodule
        module top;
            m a (.D(1));
            m b (.D(5));
            initial begin
                #10;
                $display("%s %s", a.who(), b.who());
                b.say(9);
            end
        endmodule
    )") == "top.a.say says 1\n<top.a.who>\ntop.b.say says 5\n<top.b.who>\n<top.a.who> <top.b.who>\ntop.b.say says 9\n");
}

TEST_CASE("a subroutine its parent calls by hierarchical name keeps the statics of its own instance") {
    // `a.bump` and `b.f` run in the parent's code but belong to the instances that
    // declare them: each has its own `calls` / `fc` (LRM 13.3.1, 13.4.2), however
    // the calls interleave, and neither lands in the parent.
    CHECK(run_capture(R"(
        module m (input logic clk);
            task automatic bump(output int r);
                static int calls = 0;
                calls++;
                r = calls;
            endtask
            function int f(int x);
                static int fc = 0;
                fc++;
                return x + fc;
            endfunction
        endmodule
        module top;
            logic clk = 0;
            m a (clk);
            m b (clk);
            initial begin
                int r;
                #1;
                a.bump(r); $display("a.bump %0d", r);
                a.bump(r); $display("a.bump %0d", r);
                b.bump(r); $display("b.bump %0d", r);
                $display("a.f %0d", a.f(10));
                $display("a.f %0d", a.f(10));
                $display("b.f %0d", b.f(10));
                $finish;
            end
        endmodule
    )") == "a.bump 1\na.bump 2\nb.bump 1\na.f 11\na.f 12\nb.f 11\n");
}

TEST_CASE("twin parents calling their own child's subroutine keep its statics and their initializers apart") {
    // The child's static starts at its declared value in every instance, and each
    // parent instance drives its own child's copy.
    CHECK(run_capture(R"(
        module m;
            task automatic bump(output int r);
                static int calls = 100;
                calls++;
                r = calls;
            endtask
        endmodule
        module mid #(parameter int D = 1);
            m c ();
            initial begin
                int r;
                #D;
                c.bump(r); $display("%m %0d", r);
                c.bump(r); $display("%m %0d", r);
            end
        endmodule
        module top;
            mid #(.D(1)) x ();
            mid #(.D(5)) y ();
            initial #20 $finish;
        endmodule
    )") == "top.x 101\ntop.x 102\ntop.y 101\ntop.y 102\n");
}

TEST_CASE("an interface task's statics are per instance, however the instance was reached") {
    // The statics of an interface subroutine belong to each instance (LRM 13.4.2) and
    // start at their declared value there. A handle runs one body against any
    // instance's record, so an instance that only handles reached has the storage
    // and the initializer its twin got from a direct call.
    constexpr std::string_view decl = R"(
        interface bus_if;
            int last;
            task automatic put(input int v);
                static int n = 100;
                n++;
                last = v + n;
            endtask
        endinterface
    )";
    CHECK(run_capture(std::string(decl) + R"(
        module top;
            bus_if b0 ();
            bus_if b1 ();
            virtual bus_if vi0 = b0;
            virtual bus_if vi1 = b1;
            initial begin
                vi0.put(10); vi0.put(20); vi1.put(1000);
                $display("%0d %0d", b0.last, b1.last);
            end
        endmodule
    )") == "122 1101\n");
    CHECK(run_capture(std::string(decl) + R"(
        module top;
            bus_if b0 ();
            bus_if b1 ();
            virtual bus_if vi0 = b0;
            virtual bus_if vi1 = b1;
            initial begin
                vi0.put(10); vi0.put(20); vi1.put(1000);
                $display("%0d %0d", b0.last, b1.last);
                b0.put(5);
                b1.put(6);
                $display("%0d %0d", b0.last, b1.last);
            end
        endmodule
    )") == "122 1101\n108 108\n");
}

TEST_CASE("twin modules calling an interface task through their port keep each interface instance's state") {
    // The task belongs to the interface instance the port names, and so do its
    // statics (LRM 13.4.2): each parent drives its own bus, whichever instance's
    // code runs.
    CHECK(run_capture(R"(
        interface bus_if;
            int last;
            task automatic put(input int v);
                static int n = 100;
                n++;
                last = v + n;
            endtask
        endinterface
        module drv #(parameter int D = 1, parameter int K = 1) (bus_if b);
            initial begin
                #D;
                b.put(10 * K);
                b.put(20 * K);
                $display("%m last %0d", b.last);
            end
        endmodule
        module top;
            bus_if b0 ();
            bus_if b1 ();
            drv #(.D(1), .K(1)) d0 (b0);
            drv #(.D(5), .K(2)) d1 (b1);
            initial #20 $finish;
        endmodule
    )") == "top.d0 last 122\ntop.d1 last 142\n");
}

TEST_CASE("an interface task called through a virtual interface acts on the instance the handle names") {
    // One body serves every handle; the instance it runs on comes from the handle,
    // so twin interface instances keep their own variables.
    CHECK(run_capture(R"(
        interface bus_if;
            int last;
            int hits;
            task automatic put(input int v);
                last = v;
                hits++;
            endtask
            function int twice();
                return last * 2;
            endfunction
        endinterface
        module top;
            bus_if b0 ();
            bus_if b1 ();
            virtual bus_if vi0 = b0;
            virtual bus_if vi1 = b1;
            initial begin
                vi0.put(10); vi0.put(20); vi1.put(300);
                $display("%0d %0d %0d %0d %0d", b0.last, b0.hits, b1.last, b1.hits, vi1.twice());
            end
        endmodule
    )") == "20 2 300 1 600\n");
}

TEST_CASE("a fork child of a task in a twin instance runs on its own instance") {
    // Each child is a body of the instance that forked it: it adds to that
    // instance's `total`, scaled by that instance's parameter.
    CHECK(run_capture(R"(
        module m #(parameter int D = 1, parameter int K = 1);
            int total;
            task automatic add(int v);
                #1 total += v * K;
            endtask
            initial begin
                #D;
                fork
                    add(1);
                    add(2);
                join_none
                #5;
                $display("%m total %0d", total);
            end
        endmodule
        module top;
            m #(.D(1), .K(1)) a ();
            m #(.D(2), .K(10)) b ();
            initial #20 $finish;
        endmodule
    )") == "top.a total 3\ntop.b total 30\n");
}

// The twins below are one specialization each (the same body, ports apart), so
// their code is compiled once and each instance runs it with its own record.
// Which instance a call lands in is data the record holds, never code.

TEST_CASE("twin callers of one instance's subroutines each call into it") {
    // Both drivers run one body and call `top.m` by name: its record is the
    // callee's, whichever driver's code makes the call.
    CHECK(run_capture(R"(
        module mon;
            int log_n;
            int log_sum;
            task automatic log(input int who, input int v);
                log_n++;
                log_sum += who * 100 + v;
                #1;
            endtask
            function int total();
                return log_sum;
            endfunction
        endmodule
        module drv (input int id, input int v);
            initial begin
                #1; #(id * 10);
                top.m.log(id, v);
                top.m.log(id, v + 1);
                $display("drv %0d sees %0d", id, top.m.total());
            end
        endmodule
        module top;
            mon m ();
            drv d0 (.id(1), .v(10));
            drv d1 (.id(2), .v(20));
            initial #50 $display("n=%0d sum=%0d", m.log_n, m.log_sum);
        endmodule
    )") == "drv 1 sees 221\ndrv 2 sees 662\nn=4 sum=662\n");
}

TEST_CASE("twin modules calling their interface instance's subroutines share them") {
    // The interface instances are twins and so are the modules that drive them:
    // one `put` and one `get`, and one driver body, run against the record each
    // instance passes. The static of `put` is its instance's.
    CHECK(run_capture(R"(
        interface bus_if;
            int last;
            task automatic put(input int v);
                static int n = 100;
                n++;
                last = v + n;
            endtask
            function int get();
                return last;
            endfunction
        endinterface
        module drv (bus_if b, input int k);
            initial begin
                #1; #(k);
                b.put(10 * k);
                b.put(20 * k);
                $display("drv %0d last %0d get %0d", k, b.last, b.get());
            end
        endmodule
        module top;
            bus_if b0 ();
            bus_if b1 ();
            drv d0 (b0, 1);
            drv d1 (b1, 2);
            initial #20 $display("%0d %0d", b0.last, b1.last);
        endmodule
    )") == "drv 1 last 122 get 122\ndrv 2 last 142 get 142\n122 142\n");
}

TEST_CASE("fork children of one task body run on the twin that forked them") {
    // The children, the task that forks them and the process that calls it are
    // one body for both instances: each child adds to its own instance's total,
    // scaled by that instance's port.
    CHECK(run_capture(R"(
        module m (input int k);
            int total;
            int res;
            task automatic add(int v);
                #1 total += v * k;
            endtask
            task automatic run(output int r);
                fork
                    add(1);
                    add(2);
                    begin #5 add(3); end
                join_none
                #10;
                r = total;
            endtask
            initial begin #1; #(k); run(res); end
        endmodule
        module top;
            m a (.k(1));
            m b (.k(10));
            initial begin #30; $display("%0d %0d", a.res, b.res); end
        endmodule
    )") == "6 60\n");
}

TEST_CASE("a resolved net's fold, forced and released, is one function for twin instances") {
    // The fold of a forceable net is a function of its instance that `release`
    // reaches too. Twins share it: each folds its own drivers (the second pair
    // conflicts, so its fold keeps x bits) and its own force value.
    CHECK(run_capture(R"(
        module m (input logic [3:0] a, input logic [3:0] b, input logic [3:0] f, input int id);
            wire [3:0] w;
            assign w = a;
            assign w = b;
            initial begin
                #1; #(id);
                $display("%0d %b", id, w);
                force w = f;
                #1 $display("%0d forced %b", id, w);
                release w;
                #1 $display("%0d released %b", id, w);
            end
        endmodule
        module top;
            m x (.a(4'd3), .b(4'bzzzz), .f(4'd9), .id(1));
            m y (.a(4'd5), .b(4'd6), .f(4'd2), .id(10));
            initial #30 $finish;
        endmodule
    )") == "1 0011\n1 forced 1001\n1 released 0011\n10 01xx\n10 forced 0010\n10 released 01xx\n");
}

TEST_CASE("virtual overrides sharing a vtable slot agree on the ref ABI") {
    // Dispatch picks the body at run time, so the caller cannot know which override
    // it reaches: every override of a slot takes the same parameter list, with no
    // analysis to keep them so, whichever of them is passed a queue element.
    constexpr std::string_view src = R"(
        class B; virtual function void g(ref int r); r = r + 1; endfunction endclass
        class D extends B; virtual function void g(ref int r); r = r + 2; endfunction endclass
        module m;
            int q[$]; int v;
            initial begin
                B b; D d;
                q.push_back(5); v = 1;
                b = new; d = new;
                b.g(v);
                d.g(q[0]);
                $display("%0d %0d", v, q[0]);
            end
        endmodule
    )";
    const std::string ir = emit_raw(src);
    // Compared as lists rather than as whole symbol names -- LLVM's uniquing suffix
    // on the second `g` shifts as the module gains unrelated functions, and that is
    // not what this case is about.
    const std::vector<std::string> sigs = define_params(ir, "fn.g");
    REQUIRE(sigs.size() == 2);
    CHECK(sigs[0] == sigs[1]);
    // state, rng, proc, home, the object handle (one i64: a 2-state scalar crosses
    // as one word), then the storage pointer and the witness chain.
    CHECK(sigs[0] == "(ptr noalias %state, ptr %rng, ptr %proc, i8 %home, i64 %0, ptr %1, ptr %2)");
    CHECK(run_capture(src) == "2 7\n");
}

namespace {

// Two definitions, so the design is more than one module.
constexpr const char* kObjectDesign = R"(
    module child(input logic clk, output logic [7:0] q);
        always_ff @(posedge clk) q <= q + 1;
    endmodule
    module top;
        logic clk = 0;
        logic [7:0] q;
        child c(.clk(clk), .q(q));
        initial begin #1 clk = 1; #1 $display("%0d", q); end
    endmodule
)";

// The objects link into a program the user writes, so a definition spelled as a
// C identifier could collide with one of theirs or their C library's. These are
// the global definitions of `bytes`, an object file, that are spelled as one.
std::vector<std::string> c_identifier_definitions(std::string_view bytes) {
    auto object = llvm::object::ObjectFile::createObjectFile(llvm::MemoryBufferRef(bytes, "design.o"));
    REQUIRE(static_cast<bool>(object));
    const llvm::Triple host(llvm::sys::getProcessTriple());
    CHECK((*object)->isRelocatableObject());
    CHECK((*object)->getArch() == host.getArch());

    std::vector<std::string> c_names;
    for (const llvm::object::SymbolRef& sym : (*object)->symbols()) {
        auto flags = sym.getFlags();
        REQUIRE(static_cast<bool>(flags));
        if ((*flags & llvm::object::SymbolRef::SF_Global) == 0 ||
            (*flags & llvm::object::SymbolRef::SF_Undefined) != 0) {
            continue;
        }
        auto name = sym.getName();
        REQUIRE(static_cast<bool>(name));
        llvm::StringRef c_name = *name;
        if (host.isOSBinFormatMachO()) {
            c_name.consume_front("_");
        }
        const bool identifier =
          !c_name.empty() && (std::isalpha(static_cast<unsigned char>(c_name.front())) != 0 || c_name.front() == '_') &&
          llvm::all_of(c_name, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; });
        if (identifier) {
            c_names.push_back(c_name.str());
        }
    }
    return c_names;
}

} // namespace

TEST_CASE("emitted per-module objects together define clotho_main and clotho_design and no other name a C program "
          "could use") {
    const LowerResult result = lower_text(kObjectDesign);
    REQUIRE(result.ok);
    auto target = ir::host_target();
    REQUIRE(static_cast<bool>(target));

    llvm::SmallString<128> dir;
    REQUIRE_FALSE(llvm::sys::fs::createUniqueDirectory("clotho-objects-test", dir));
    const struct Remove {
        const llvm::SmallString<128>& dir;
        ~Remove() {
            llvm::sys::fs::remove_directories(dir);
        }
    } remove{ dir };

    std::vector<std::string> paths;
    REQUIRE(ir::emit_objects(*result.module, std::string(dir), paths, *target));
    // The root and a module for each definition.
    CHECK(paths.size() > 1);

    // A name two of them defined would be a link error, which the sorted list shows
    // as a repeat.
    std::vector<std::string> c_names;
    for (const std::string& path : paths) {
        auto buffer = llvm::MemoryBuffer::getFile(path);
        REQUIRE(static_cast<bool>(buffer));
        for (std::string& name : c_identifier_definitions((*buffer)->getBuffer())) {
            c_names.push_back(std::move(name));
        }
    }
    std::ranges::sort(c_names);
    CHECK(c_names == std::vector<std::string>{ "clotho_design", "clotho_main" });
}

// A delay that would land past the end of time (2**64 - 1 ticks) is not wrapped
// into the past: at time 5 the wheel used to compute 5 + (2**64 - 1) = 4 and fire
// the event there (here it was hashed into a slot and fired at 1028, the next time
// the wheel came round to that slot). It saturates to the last instant instead and
// fires there, after everything else. A deadline of exactly the last instant fired
// nowhere: the clock jumped to it and the timer stayed in the overflow heap. A
// further delay from the last instant has no later time to go to, so it never fires.
// Oracle: none for the saturating cases, since the LRM does not say what a time past
// the end means (iverilog wraps and fires at 4); iverilog 13 fires the exact one at
// 18446744073709551615.
TEST_CASE("a delay past the end of time saturates to the last instant instead of wrapping") {
    const std::string out = run_capture(R"(
        module m;
          initial begin
            #5;
            #(64'hFFFF_FFFF_FFFF_FFFF) $display("saturated at %0d", $time);
            #1 $display("FAIL: a delay past the last instant fired at %0d", $time);
          end
          initial #10 $display("t=10");
          initial begin
            #6;
            #(64'hFFFF_FFFF_FFFF_FFFF - 6) $display("exact at %0d", $time);
          end
        endmodule
    )");
    // The two events at the last instant run in the same time step, in no order
    // the LRM defines, so the output is compared as a set of lines.
    CHECK((out == "t=10\nsaturated at 18446744073709551615\nexact at 18446744073709551615\n" ||
           out == "t=10\nexact at 18446744073709551615\nsaturated at 18446744073709551615\n"));
}

// The delays that arm the wheel from generated code rather than through a process
// body's #delay: a nonblocking intra-assignment, an inertial continuous assignment
// and a delayed event trigger each computed `now + delay` inline and wrapped too.
TEST_CASE("intra-assignment and continuous-assignment and event delays saturate too") {
    const std::string out = run_capture(R"(
        module m;
          logic [7:0] q = 8'h00;
          logic [7:0] a = 8'h00;
          wire  [7:0] w;
          event e;
          localparam longint unsigned BIG = 64'hFFFF_FFFF_FFFF_FFFF;
          assign #BIG w = a;
          initial begin
            #5;
            q <= #(64'hFFFF_FFFF_FFFF_FFFF) 8'h55;
            a = 8'h77;
            ->> #(64'hFFFF_FFFF_FFFF_FFFF) e;
          end
          initial @(e) $display("e at %0d", $time);
          initial #10 $display("t=10 q=%h w=%h", q, w);
          final $display("final at %0d q=%h w=%h", $time, q, w);
        endmodule
    )");
    CHECK(out == "t=10 q=00 w=xx\ne at 18446744073709551615\nfinal at 18446744073709551615 q=55 w=77\n");
}

// An integral delay times the module's time unit saturates instead of wrapping,
// like a real delay's: in a 1ns/1ps module (with a real delay, so the tick is 1ps)
// `2**61 + 1` ns is (2**61 + 1) * 1000 ps, whose low 64 bits are 1000, so it fired
// at 1 ns. A negative amount is 2**64 - 1 ns. Neither may fire before the finish at
// 5 ns.
TEST_CASE("an integral delay saturates through the time unit multiplier instead of wrapping early") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
          longint unsigned d;
          int i;
          initial #0.001 ;
          initial begin d = 64'h2000_0000_0000_0001; #(d) $display("FAIL: wrapped delay fired at %0t", $time); end
          initial begin i = -1; #(i) $display("FAIL: negative delay fired at %0t", $time); end
          initial begin #5 $display("t=5"); $finish; end
        endmodule
    )");
    CHECK(out == "t=5\n");
}

// `--stop-time` ends the run at the stop tick even when the only timer left is at
// the last instant. next_tick reports that as `never`, which is also what an idle
// wheel reports, so the stop check used to take it for an idle wheel and ran the
// event at 2**64 - 1 instead of stopping.
TEST_CASE("--stop-time stops before a timer at the last instant") {
    ir::SimulationConfig config;
    config.stop_time_fs = 100'000'000; // 100 ns, 100 ticks of the 1ns design
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        module m;
          initial #(64'hFFFF_FFFF_FFFF_FFFF) $display("FAIL: ran past the stop time at %0d", $time);
          final $display("final at %0d", $time);
        endmodule
    )", config);
    CHECK(out == "final at 100\n");
}


// `build --emit llvm` writes one file, so it must be one module: each distinct
// module definition gets its own llvm::Module, and printing them back to back
// gave a file llvm-as rejects at the second `; ModuleID` ("expected top-level
// entity"). An executable's link joins the modules' objects; the text path links
// the modules into one. Oracle:
// none; `; ModuleID` opens exactly one module in textual IR.
TEST_CASE("--emit llvm of a design with several definitions is one module") {
    for (const bool lower_coro : { true, false }) {
        CAPTURE(lower_coro);
        ir::SimulationConfig config;
        config.lower_coro = lower_coro;
        const std::string text = emit(R"(
            module leaf_a(input logic [3:0] x, output logic [3:0] y);
              assign y = x + 1;
            endmodule
            module leaf_b(input logic [3:0] x, output logic [3:0] y);
              assign y = x ^ 4'hf;
            endmodule
            module top;
              logic [3:0] a, b;
              leaf_a ua(.x(4'd2), .y(a));
              leaf_b ub(.x(4'd5), .y(b));
              initial #1 $display("%0d %0d", a, b);
            endmodule
        )", config);

        size_t ids = 0;
        for (size_t at = text.find("; ModuleID"); at != std::string::npos; at = text.find("; ModuleID", at + 1)) {
            ++ids;
        }
        CHECK(ids == 1);
        CHECK(text.find("\nsource_filename") == text.rfind("\nsource_filename"));
    }
}

TEST_CASE("twin instances stage nonblocking writes into the interface their port names") {
    // One body for both drivers (cli_test: --stat=unit-code); each commits into the
    // signal of its own interface instance, in order.
    CHECK(run_capture(R"(
        interface bus;
          logic [7:0] d;
        endinterface
        module drv(bus b, input int k);
          initial begin
            #k;
            b.d <= 8'd10 + k[7:0];
            #1 b.d <= 8'd20 + k[7:0];
          end
        endmodule
        module top;
          bus b0();
          bus b1();
          drv u0(b0, 1);
          drv u1(b1, 2);
          initial #10 $display("%0d %0d", b0.d, b1.d);
        endmodule
    )") == "21 22\n");
}

TEST_CASE("twin instances stage nonblocking writes from their tasks and functions") {
    // One lowering of the task and the function for both instances (cli_test:
    // --stat=unit-code); each commits into the `n` of the instance whose call it is,
    // across the task's delay as well.
    CHECK(run_capture(R"(
        module drv(input int k);
          int n = 0;
          task automatic put(input int v);
            n <= v;
            #1;
            n <= n + v;
          endtask
          function void set(input int v);
            n <= v * 2;
          endfunction
          initial begin
            #k;
            put(10 * k);
            #3 $display("%m n=%0d", n);
            set(k);
            #1 $display("%m n=%0d", n);
          end
        endmodule
        module top;
          drv u0(1);
          drv u1(5);
        endmodule
    )") == "top.u0 n=20\ntop.u1 n=100\ntop.u1 n=10\ntop.u0 n=2\n");
}

// LRM 7.4.2: an unpacked dimension's bounds may be negative. One check for each
// kind of reader of the declared bounds, for an ascending and a descending range.
// The designs and expected lines come from the LRM-derived oracle of issue 66.
TEST_CASE("unpacked arrays with negative bounds (LRM 7.4.2)") {
    constexpr std::string_view access = R"sv(
module t;
  int a[-1:1], d[1:-1], ao[-1:1] = '{1, 2, 3}, b[-3:-1] = '{4, 5, 6}, n2[-1:-3];
  int m[-1:1][-2:0], m2[1:-1][0:-2], fm[-1:0][1:-1], r[0:2];
  logic [7:0] l[-1:1];
  integer ix;
  int i, j, sum, neg;
`define Q(x) $display("%s: L=%0d R=%0d lo=%0d hi=%0d size=%0d inc=%0d", `"x`", $left(x), $right(x), $low(x), $high(x), $size(x), $increment(x))
  initial begin
    // element select, constant and run-time index, both directions
    a[-1] = 10; a[0] = 20; a[1] = 30;
    d[1] = 1;  d[0] = 2;  d[-1] = 3;
    $display("a: %0d %0d %0d", a[-1], a[0], a[1]);
    $display("d: %0d %0d %0d", d[1], d[0], d[-1]);
    for (i = -1; i <= 1; i++) a[i] = a[i] + i;
    for (i = 1; i >= -1; i--) d[i] = d[i] * 10;
    $display("a+i: %0d %0d %0d", a[-1], a[0], a[1]);
    $display("d*10: %0d %0d %0d", d[1], d[0], d[-1]);
    // array query functions
    `Q(a); `Q(d);
    $display("m2,2: L=%0d R=%0d lo=%0d hi=%0d size=%0d inc=%0d", $left(m2, 2), $right(m2, 2), $low(m2, 2), $high(m2, 2), $size(m2, 2), $increment(m2, 2));
    // foreach: from the left bound to the right bound
    $write("a:");  foreach (a[i])  $write(" %0d", i); $display("");
    $write("d:");  foreach (d[i])  $write(" %0d", i); $display("");
    $write("n2:"); foreach (n2[i]) $write(" %0d", i); $display("");
    $write("m:");  foreach (fm[i, j]) $write(" (%0d,%0d)", i, j); $display("");
    foreach (a[i]) begin a[i] = i * i; if (i < 0) neg++; end
    foreach (a[i]) sum += a[i];
    $display("sum=%0d neg=%0d a: %0d %0d %0d", sum, neg, a[-1], a[0], a[1]);
    // two dimensions, row copy
    for (i = -1; i <= 1; i++) for (j = -2; j <= 0; j++) m[i][j] = i * 10 + j;
    r = m[0];
    $display("r: %0d %0d %0d", r[0], r[1], r[2]);
    $display("m[1][-1]=%0d m[-1][0]=%0d", m[1][-1], m[-1][0]);
    // an index outside the range: Table 7-1 value on read, no write
    l[-1] = 8'h11; l[0] = 8'h22; l[1] = 8'h33;
    $display("const: a[-2]=%0d a[2]=%0d", ao[-2], ao[2]);
    i = -2; $display("a[-2]=%0d l[-2]=%h", ao[i], l[i]);
    i = 2;  $display("a[2]=%0d l[2]=%h", ao[i], l[i]);
    i = 0;  $display("a[0]=%0d l[0]=%h b[0]=%0d", ao[i], l[i], b[i]);
    ix = 'x; $display("a[x]=%0d l[x]=%h", ao[ix], l[ix]);
    i = -2; ao[i] = 99; l[i] = 8'hff;
    i = 2;  ao[i] = 99; l[i] = 8'hff;
    ix = 'x; ao[ix] = 99; l[ix] = 8'hff;
    i = 0;  b[i] = 99;
    $display("a: %0d %0d %0d", ao[-1], ao[0], ao[1]);
    $display("l: %h %h %h", l[-1], l[0], l[1]);
    $display("b: %0d %0d %0d", b[-3], b[-2], b[-1]);
  end
endmodule
)sv";
    CHECK(run_capture(access) == R"sv(a: 10 20 30
d: 1 2 3
a+i: 9 20 31
d*10: 10 20 30
a: L=-1 R=1 lo=-1 hi=1 size=3 inc=-1
d: L=1 R=-1 lo=-1 hi=1 size=3 inc=1
m2,2: L=0 R=-2 lo=-2 hi=0 size=3 inc=1
a: -1 0 1
d: 1 0 -1
n2: -1 -2 -3
m: (-1,1) (-1,0) (-1,-1) (0,1) (0,0) (0,-1)
sum=2 neg=1 a: 1 0 1
r: -2 -1 0
m[1][-1]=9 m[-1][0]=-10
const: a[-2]=0 a[2]=0
a[-2]=0 l[-2]=xx
a[2]=0 l[2]=xx
a[0]=2 l[0]=22 b[0]=0
a[x]=0 l[x]=xx
a: 1 2 3
l: 11 22 33
b: 4 5 6
)sv");

    constexpr std::string_view copies = R"sv(
module t;
  task automatic fill_out(output int arr[-1:1]);
    arr[-1] = 100; arr[0] = 200; arr[1] = 300;
  endtask
  task automatic ref_inc(ref int arr[-1:1]);
    foreach (arr[i]) arr[i]++;
  endtask
  function automatic int first(int arr[-1:1]);
    return arr[-1];
  endfunction

  int b[0:2] = '{7, 8, 9};      // different range, same size: argument compatible (6.22.2 d)
  int ab[0:2] = '{1, 2, 3};
  int a[-1:1], a2[-1:1], d[1:-1], k2[0:1][0:1];
  int m[-1:0][-1:0] = '{'{1, 2}, '{3, 4}};
  int pa[-1:1] = '{5, 6, 7};
  int pd[1:-1] = '{1, 2, 3};
  int ka[-1:1] = '{-1: 5, default: 0};
  int q[1:-1] = '{7, 8, 9};
  int s[-1:1];
  int nm[-1:0][-1:0] = '{-1: '{1, 2}, 0: '{-1: 3, default: 4}};
  int sa[-1:1] = '{10, 20, 30};
  int sd[1:-1] = '{1, 2, 3};      // d[1]=1 d[0]=2 d[-1]=3
  int ss[0:1];
  int t2[0:1] = '{5, 6};
  int i;
  initial begin
    int la[-1:1];               // local in an initial block
    la = '{1, 2, 3};
    $display("local: %0d %0d %0d", la[-1], la[0], la[1]);
    $display("first(b)=%0d", first(b));
    fill_out(b);  $display("fill_out: %0d %0d %0d", b[0], b[1], b[2]);
    ref_inc(la);  $display("ref_inc: %0d %0d %0d", la[-1], la[0], la[1]);
    // array assignment is left to right; equality
    a = ab;
    $display("a: %0d %0d %0d", a[-1], a[0], a[1]);
    d = a;
    $display("d (index -1,0,1): %0d %0d %0d", d[-1], d[0], d[1]);
    a2 = a;
    $display("a==a2: %0d a!=a2: %0d", a == a2, a != a2);
    a2[0] = 99;
    $display("a==a2: %0d a!=a2: %0d", a == a2, a != a2);
    k2 = m;
    $display("k: %0d %0d %0d %0d", k2[0][0], k2[0][1], k2[1][0], k2[1][1]);
    // assignment patterns
    $display("a: %0d %0d %0d", ka[-1], ka[0], ka[1]);
    $display("q: %0d %0d %0d", q[1], q[0], q[-1]);
    s = '{0: 4, default: 1};
    $display("s: %0d %0d %0d", s[-1], s[0], s[1]);
    $display("m: %0d %0d %0d %0d", nm[-1][-1], nm[-1][0], nm[0][-1], nm[0][0]);
    // slices: constant and indexed, both directions
    ss = sa[-1:0];          $display("a[-1:0]  -> %0d %0d", ss[0], ss[1]);
    i = -1; ss = sa[i+:2];  $display("a[-1+:2] -> %0d %0d", ss[0], ss[1]);
    i = 1;  ss = sa[i-:2];  $display("a[1-:2]  -> %0d %0d", ss[0], ss[1]);
    ss = sd[0:-1];          $display("d[0:-1]  -> %0d %0d", ss[0], ss[1]);
    i = -1; ss = sd[i+:2];  $display("d[-1+:2] -> %0d %0d", ss[0], ss[1]);
    i = 1;  ss = sd[i-:2];  $display("d[1-:2]  -> %0d %0d", ss[0], ss[1]);
    sa[-1:0] = '{7, 8};    $display("a: %0d %0d %0d", sa[-1], sa[0], sa[1]);
    sd[0:-1] = t2;         $display("d: %0d %0d %0d", sd[1], sd[0], sd[-1]);
    i = 0; sa[i+:2] = '{1, 2}; $display("a: %0d %0d %0d", sa[-1], sa[0], sa[1]);
    // %p
    $display("a=%p", pa);
    $display("d=%p", pd);
  end
endmodule
)sv";
    const std::string out = run_capture(copies);
    const size_t      at  = out.find("a='{");
    REQUIRE(at != std::string::npos);
    CHECK(out.substr(0, at) == R"sv(local: 1 2 3
first(b)=7
fill_out: 100 200 300
ref_inc: 2 3 4
a: 1 2 3
d (index -1,0,1): 3 2 1
a==a2: 1 a!=a2: 0
a==a2: 0 a!=a2: 1
k: 1 2 3 4
a: 5 0 0
q: 7 8 9
s: 1 4 1
m: 1 2 3 4
a[-1:0]  -> 10 20
a[-1+:2] -> 10 20
a[1-:2]  -> 20 30
d[0:-1]  -> 2 3
d[-1+:2] -> 2 3
d[1-:2]  -> 1 2
a: 7 8 30
d: 1 5 6
a: 7 1 2
)sv");
    // LRM 21.2.1.6: `%p` of an array is an assignment pattern, positional or with
    // the declared indices as labels; the white space is free.
    std::string pattern;
    for (const char c : out.substr(at)) {
        if (c != ' ') {
            pattern += c;
        }
    }
    CHECK((pattern == "a='{5,6,7}\nd='{1,2,3}\n" || pattern == "a='{-1:5,0:6,1:7}\nd='{1:1,0:2,-1:3}\n"));
}

// LRM 21.4: $readmem addresses are indices of the memory; no address argument
// starts at the lowest index. Two designs because the whole in one fails twin
// mode with or without negative bounds (issue 174).
TEST_CASE("$readmemh into a memory with negative bounds follows the declared addresses") {
    constexpr std::string_view memory = R"sv(
module t;
  reg [7:0] m[-2:1];
  task automatic clear; for (int i = -2; i <= 1; i = i + 1) m[i] = 8'hxx; endtask
  task automatic show(string tag); $display("%s: %h %h %h %h", tag, m[-2], m[-1], m[0], m[1]); endtask
  initial begin
    clear; $readmemh("readmem_d4.hex", m);                show("A  d4 none      ");
    clear; $readmemh("readmem_d3.hex", m, -1);            show("C  d3 -1        ");
    clear; $readmemh("readmem_d4.hex", m, 1, -2);         show("D  d4 1,-2      ");
    clear; $readmemh("readmem_at0.hex", m);               show("G  @0 none      ");
    clear; $readmemh("readmem_at0.hex", m, 1, -2);        show("J  @0 1,-2      ");
  end
endmodule
)sv";
    constexpr std::string_view descending = R"sv(
module t;
  reg [7:0] r[1:-2];
  initial begin
    for (int i = -2; i <= 1; i = i + 1) r[i] = 8'hxx;
    $readmemh("readmem_d4.hex", r);
    $display("K  r[1:-2] d4 none: r[-2]=%h r[-1]=%h r[0]=%h r[1]=%h", r[-2], r[-1], r[0], r[1]);
  end
endmodule
)sv";
    const std::pair<const char*, const char*> data[] = {
        { "readmem_d4.hex", "11 22 33 44\n" },
        { "readmem_d3.hex", "11 22 33\n" },
        { "readmem_at0.hex", "@0 aa bb\n" },
    };
    for (const auto& [path, text] : data) {
        write_file(path, text);
    }
    CHECK(run_capture(memory) == R"sv(A  d4 none      : 11 22 33 44
C  d3 -1        : xx 11 22 33
D  d4 1,-2      : 44 33 22 11
G  @0 none      : xx xx aa bb
J  @0 1,-2      : xx bb aa xx
)sv");
    CHECK(run_capture(descending) == R"sv(K  r[1:-2] d4 none: r[-2]=11 r[-1]=22 r[0]=33 r[1]=44
)sv");
    for (const auto& [path, text] : data) {
        std::remove(path);
    }
}

// -- $writememh / $writememb (LRM 21.5) --
//
// The designs and the expected output are the oracle's (#58), derived from the LRM and the
// layout the maintainer decided (one word per line, zero-padded, no header, `@<hex>` lines for an
// associative array): `dump` prints each file written between bars, and the designs read it back
// with $readmem, which is how 21.5 defines the file ("readable by $readmemb and $readmemh").
// They run in a fresh directory, where the relative file names land.

namespace {

const char* const kDumpTask = R"(  task automatic dump(input string fn);
    int fd; string line; int cnt;
    cnt = 0;
    fd = $fopen(fn, "r");
    if (fd == 0) $display("  cannot open");
    while (fd != 0 && $fgets(line, fd) != 0) begin
      if (line.len() > 0 && line[line.len()-1] == 8'h0a) line = line.substr(0, line.len()-2);
      $display("  |%s|", line.tolower());
      cnt++;
    end
    $display("  %0d lines", cnt);
    if (fd != 0) $fclose(fd);
  endtask)";

std::string run_in_temp_dir(std::string_view source) {
    namespace fs         = std::filesystem;
    const fs::path dir   = fs::temp_directory_path() / clotho::test::detail::unique_stem();
    const fs::path saved = fs::current_path();
    fs::create_directory(dir);
    fs::current_path(dir);
    const std::string out = run_capture(with_path(std::string(source), "@DUMP@", kDumpTask));
    fs::current_path(saved);
    fs::remove_all(dir);
    return out;
}

} // namespace

TEST_CASE("$writemem: a fixed array of 4-state words, hex and binary, reads back through $readmem") {
    CHECK(run_in_temp_dir(R"(
module t;
  logic [11:0] m [0:3];
  logic [11:0] r [0:3];
  integer k;
@DUMP@
  initial begin
    m[0] = 12'h00a; m[1] = 12'h0x5; m[2] = 12'hz01; m[3] = 12'h123;
    $writememh("t01_h.mem", m); $writememb("t01_b.mem", m);
    $display("== hex file");
    dump("t01_h.mem");
    $display("== bin file");
    dump("t01_b.mem");
    foreach (r[k]) r[k] = 12'h555; $readmemh("t01_h.mem", r);
    $display("readh %b%b%b%b", r[0]===m[0], r[1]===m[1], r[2]===m[2], r[3]===m[3]);
    foreach (r[k]) r[k] = 12'h555; $readmemb("t01_b.mem", r);
    $display("readb %b%b%b%b", r[0]===m[0], r[1]===m[1], r[2]===m[2], r[3]===m[3]);
  end
endmodule
)") ==
          R"(== hex file
  |00a|
  |0x5|
  |z01|
  |123|
  4 lines
== bin file
  |000000001010|
  |0000xxxx0101|
  |zzzz00000001|
  |000100100011|
  4 lines
readh 1111
readb 1111
)");
}

TEST_CASE("$writemem: start and finish, ascending and descending, and a single word") {
    CHECK(run_in_temp_dir(R"(
module t;
  logic [7:0] m [0:7];
  logic [7:0] r [0:7];
  integer k;
  task automatic fill(); foreach (r[k]) r[k] = 8'hee; endtask
  task automatic show(input string l); $display("%s %h %h %h %h %h %h %h %h", l, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]); endtask
@DUMP@
  initial begin
    foreach (m[k]) m[k] = 8'h10 + k;
    $display("== start only (5)");
    $writememh("t02_a.mem", m, 5);
    dump("t02_a.mem");
    fill(); $readmemh("t02_a.mem", r, 5); show("rd");
    $display("== start 2 finish 4");
    $writememh("t02_b.mem", m, 2, 4);
    dump("t02_b.mem");
    fill(); $readmemh("t02_b.mem", r, 2, 4); show("rd");
    $display("== start 6 finish 3 (descending)");
    $writememh("t02_c.mem", m, 6, 3);
    dump("t02_c.mem");
    fill(); $readmemh("t02_c.mem", r, 6, 3); show("rd");
    $display("== start 3 finish 3");
    $writememh("t02_d.mem", m, 3, 3);
    dump("t02_d.mem");
    $display("== binary, start 2 finish 4");
    $writememb("t02_e.mem", m, 2, 4);
    dump("t02_e.mem");
    fill(); $readmemb("t02_e.mem", r, 2, 4); show("rd");
  end
endmodule
)") ==
          R"(== start only (5)
  |15|
  |16|
  |17|
  3 lines
rd ee ee ee ee ee 15 16 17
== start 2 finish 4
  |12|
  |13|
  |14|
  3 lines
rd ee ee 12 13 14 ee ee ee
== start 6 finish 3 (descending)
  |16|
  |15|
  |14|
  |13|
  4 lines
rd ee ee ee 13 14 15 16 ee
== start 3 finish 3
  |13|
  1 lines
== binary, start 2 finish 4
  |00010010|
  |00010011|
  |00010100|
  3 lines
rd ee ee 12 13 14 ee ee ee
)");
}

TEST_CASE("$writemem: a memory declared [3:0] is written from its lowest address") {
    CHECK(run_in_temp_dir(R"(
module t;
  logic [7:0] m [3:0];
  logic [7:0] r [3:0];
  integer k;
  task automatic fill(); foreach (r[k]) r[k] = 8'hee; endtask
  task automatic show(input string l); $display("%s %h %h %h %h", l, r[0], r[1], r[2], r[3]); endtask
@DUMP@
  initial begin
    foreach (m[k]) m[k] = 8'hA0 + k;
    $display("== whole");
    $writememh("t03_a.mem", m);
    dump("t03_a.mem");
    fill(); $readmemh("t03_a.mem", r); show("rd");
    $display("== start 3 finish 1");
    $writememh("t03_b.mem", m, 3, 1);
    dump("t03_b.mem");
    fill(); $readmemh("t03_b.mem", r, 3, 1); show("rd");
    $display("== start 1 finish 2");
    $writememh("t03_c.mem", m, 1, 2);
    dump("t03_c.mem");
    $display("== start 2 only");
    $writememh("t03_d.mem", m, 2);
    dump("t03_d.mem");
  end
endmodule
)") ==
          R"(== whole
  |a0|
  |a1|
  |a2|
  |a3|
  4 lines
rd a0 a1 a2 a3
== start 3 finish 1
  |a3|
  |a2|
  |a1|
  3 lines
rd ee a1 a2 a3
== start 1 finish 2
  |a1|
  |a2|
  2 lines
== start 2 only
  |a2|
  |a3|
  2 lines
)");
}

TEST_CASE("$writemem: a dynamic array and a queue, with no @ lines") {
    CHECK(run_in_temp_dir(R"(
module t;
  logic [7:0] d [];
  logic [7:0] dr [];
  logic [7:0] q [$];
  logic [7:0] qr [$];
  int k;
@DUMP@
  initial begin
    d = new[4]; d[0] = 8'h01; d[1] = 8'h02; d[2] = 8'hxF; d[3] = 8'h04; q = '{8'h0A, 8'h0B, 8'h0C};
    $display("== dynamic array whole");
    $writememh("t04_d.mem", d);
    dump("t04_d.mem");
    $display("== dynamic array 1..2");
    $writememh("t04_d2.mem", d, 1, 2);
    dump("t04_d2.mem");
    dr = new[4]; foreach (dr[k]) dr[k] = 8'hee; $readmemh("t04_d.mem", dr); $display("rd %h %h %h %h size=%0d", dr[0], dr[1], dr[2], dr[3], dr.size());
    dr = new[6]; foreach (dr[k]) dr[k] = 8'hee; $readmemh("t04_d.mem", dr); $display("rdlarge %h %h %h %h %h %h size=%0d", dr[0], dr[1], dr[2], dr[3], dr[4], dr[5], dr.size());
    $display("== queue whole");
    $writememb("t04_q.mem", q);
    dump("t04_q.mem");
    $display("== queue start 1");
    $writememh("t04_q2.mem", q, 1);
    dump("t04_q2.mem");
    qr = '{8'hee, 8'hee, 8'hee}; $readmemb("t04_q.mem", qr); $display("rdq %h %h %h size=%0d", qr[0], qr[1], qr[2], qr.size());
  end
endmodule
)") ==
          R"(== dynamic array whole
  |01|
  |02|
  |xf|
  |04|
  4 lines
== dynamic array 1..2
  |02|
  |xf|
  2 lines
rd 01 02 xf 04 size=4
rdlarge 01 02 xf 04 ee ee size=6
== queue whole
  |00001010|
  |00001011|
  |00001100|
  3 lines
== queue start 1
  |0b|
  |0c|
  2 lines
rdq 0a 0b 0c size=3
)");
}

TEST_CASE("$writemem: an associative array has @ lines, in ascending index order, for the indices in range") {
    CHECK(run_in_temp_dir(R"(
module t;
  bit [7:0] a [int];
  bit [7:0] ar [int];
  logic [7:0] b [int];
  logic [7:0] br [int];
  int k;
@DUMP@
  initial begin
    a[5] = 8'h0a; a[2] = 8'hff; a[100] = 8'h01;
    $display("== 2-state whole, hex");
    $writememh("t05_a.mem", a);
    dump("t05_a.mem");
    $display("== 2-state whole, bin");
    $writememb("t05_b.mem", a);
    dump("t05_b.mem");
    ar.delete(); $readmemh("t05_a.mem", ar); $display("rd n=%0d a2=%h a5=%h a100=%h", ar.num(), ar[2], ar[5], ar[100]);
    $display("== 2-state start 3 finish 50");
    $writememh("t05_c.mem", a, 3, 50);
    dump("t05_c.mem");
    $display("== 2-state start 2 finish 100");
    $writememh("t05_d.mem", a, 2, 100);
    dump("t05_d.mem");
    b[1] = 8'hx5; b[16] = 8'hz0;
    $display("== 4-state hex");
    $writememh("t05_e.mem", b);
    dump("t05_e.mem");
    $display("== 4-state bin");
    $writememb("t05_f.mem", b);
    dump("t05_f.mem");
    br.delete(); $readmemb("t05_f.mem", br); $display("rd n=%0d %b%b", br.num(), br[1]===b[1], br[16]===b[16]);
  end
endmodule
)") ==
          R"(== 2-state whole, hex
  |@2|
  |ff|
  |@5|
  |0a|
  |@64|
  |01|
  6 lines
== 2-state whole, bin
  |@2|
  |11111111|
  |@5|
  |00001010|
  |@64|
  |00000001|
  6 lines
rd n=3 a2=ff a5=0a a100=01
== 2-state start 3 finish 50
  |@5|
  |0a|
  2 lines
== 2-state start 2 finish 100
  |@2|
  |ff|
  |@5|
  |0a|
  |@64|
  |01|
  6 lines
== 4-state hex
  |@1|
  |x5|
  |@10|
  |z0|
  4 lines
== 4-state bin
  |@1|
  |xxxx0101|
  |@10|
  |zzzz0000|
  4 lines
rd n=2 11
)");
}

TEST_CASE("$writemem: a multidimensional array, a partial index and a slice, in row-major order") {
    CHECK(run_in_temp_dir(R"(
module t;
  logic [7:0] mem [0:1][0:2];
  logic [7:0] mr [0:1][0:2];
  logic [3:0] rv [1:0][0:1];
  logic [3:0] rr [1:0][0:1];
  int i, j;
  task automatic fill(); foreach (mr[i,j]) mr[i][j] = 8'hee; endtask
  task automatic show(input string l); $display("%s %h %h %h | %h %h %h", l, mr[0][0], mr[0][1], mr[0][2], mr[1][0], mr[1][1], mr[1][2]); endtask
@DUMP@
  initial begin
    foreach (mem[i,j]) mem[i][j] = 16*i + j + 1; rv[0][0] = 4'h1; rv[0][1] = 4'h2; rv[1][0] = 4'h3; rv[1][1] = 4'h4;
    $display("== whole");
    $writememh("t06_a.mem", mem);
    dump("t06_a.mem");
    fill(); $readmemh("t06_a.mem", mr); show("rd");
    $display("== descending highest dimension [1:0]");
    $writememh("t06_b.mem", rv);
    dump("t06_b.mem");
    foreach (rr[i,j]) rr[i][j] = 4'hf; $readmemh("t06_b.mem", rr); $display("rd %h %h %h %h", rr[0][0], rr[0][1], rr[1][0], rr[1][1]);
    $display("== start 1 finish 1 (highest dimension)");
    $writememh("t06_c.mem", mem, 1, 1);
    dump("t06_c.mem");
    $display("== partially indexed mem[1]");
    $writememh("t06_d.mem", mem[1]);
    dump("t06_d.mem");
    fill(); $readmemh("t06_d.mem", mr[1]); show("rd");
    $display("== slice mem[1][0:1]");
    $writememh("t06_e.mem", mem[1][0:1]);
    dump("t06_e.mem");
    $display("== slice mem[1][0:2] start 1 finish 2");
    $writememh("t06_f.mem", mem[1][0:2], 1, 2);
    dump("t06_f.mem");
  end
endmodule
)") ==
          R"(== whole
  |01|
  |02|
  |03|
  |11|
  |12|
  |13|
  6 lines
rd 01 02 03 | 11 12 13
== descending highest dimension [1:0]
  |1|
  |2|
  |3|
  |4|
  4 lines
rd 1 2 3 4
== start 1 finish 1 (highest dimension)
  |11|
  |12|
  |13|
  3 lines
== partially indexed mem[1]
  |11|
  |12|
  |13|
  3 lines
rd ee ee ee | 11 12 13
== slice mem[1][0:1]
  |11|
  |12|
  2 lines
== slice mem[1][0:2] start 1 finish 2
  |12|
  |13|
  2 lines
)");
}

TEST_CASE("$writemem: 2-state 32-bit, wider than 64 bits and odd widths") {
    CHECK(run_in_temp_dir(R"(
module t;
  int e [0:1];
  int er [0:1];
  logic [99:0] w [0:1];
  logic [99:0] wr [0:1];
  logic [9:0] n [0:2];
  logic [9:0] nr [0:2];
  int k;
@DUMP@
  initial begin
    e[0] = 32'h1; e[1] = -1; w[0] = 100'hf_0123456789abcdef01234567; w[1] = 100'h1; n[0] = 10'h3ff; n[1] = 10'h001; n[2] = 10'b11_zzzz_0101;
    $display("== int hex");
    $writememh("t07_a.mem", e);
    dump("t07_a.mem");
    $display("== int bin");
    $writememb("t07_b.mem", e);
    dump("t07_b.mem");
    er[0] = 0; er[1] = 0; $readmemh("t07_a.mem", er); $display("rd %0d %0d", er[0], er[1]);
    $display("== 100-bit hex");
    $writememh("t07_c.mem", w);
    dump("t07_c.mem");
    $display("== 100-bit bin");
    $writememb("t07_d.mem", w);
    dump("t07_d.mem");
    wr[0] = 0; wr[1] = 0; $readmemh("t07_c.mem", wr); $display("rd %b%b", wr[0]===w[0], wr[1]===w[1]);
    $display("== 10-bit hex");
    $writememh("t07_e.mem", n);
    dump("t07_e.mem");
    $display("== 10-bit bin");
    $writememb("t07_f.mem", n);
    dump("t07_f.mem");
    foreach (nr[k]) nr[k] = 10'h0; $readmemb("t07_f.mem", nr); $display("rd %b%b%b", nr[0]===n[0], nr[1]===n[1], nr[2]===n[2]);
    foreach (nr[k]) nr[k] = 10'h0; $readmemh("t07_e.mem", nr); $display("rdh %b%b%b", nr[0]===n[0], nr[1]===n[1], nr[2]===n[2]);
  end
endmodule
)") ==
          R"(== int hex
  |00000001|
  |ffffffff|
  2 lines
== int bin
  |00000000000000000000000000000001|
  |11111111111111111111111111111111|
  2 lines
rd 1 -1
== 100-bit hex
  |f0123456789abcdef01234567|
  |0000000000000000000000001|
  2 lines
== 100-bit bin
  |1111000000010010001101000101011001111000100110101011110011011110111100000001001000110100010101100111|
  |0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001|
  2 lines
rd 11
== 10-bit hex
  |3ff|
  |001|
  |3z5|
  3 lines
== 10-bit bin
  |1111111111|
  |0000000001|
  |11zzzz0101|
  3 lines
rd 111
rdh 111
)");
}

TEST_CASE("$writemem: enumerated elements are written as their values") {
    CHECK(run_in_temp_dir(R"(
module t;
  typedef enum bit [3:0] {A, B, C} e_t;
  typedef enum {P0, P1, P2} p_t;
  e_t e [0:2];
  e_t er [0:2];
  p_t p [0:1];
  p_t pr [0:1];
@DUMP@
  initial begin
    e[0] = C; e[1] = A; e[2] = B; p[0] = P2; p[1] = P1;
    $display("== enum bit [3:0] hex");
    $writememh("t08_a.mem", e);
    dump("t08_a.mem");
    $display("== enum bit [3:0] bin");
    $writememb("t08_b.mem", e);
    dump("t08_b.mem");
    er[0] = A; er[1] = A; er[2] = A; $readmemh("t08_a.mem", er); $display("rd %s %s %s", er[0].name(), er[1].name(), er[2].name());
    $display("== enum (int base) hex");
    $writememh("t08_c.mem", p);
    dump("t08_c.mem");
    $display("== enum (int base) bin");
    $writememb("t08_d.mem", p);
    dump("t08_d.mem");
    pr[0] = P0; pr[1] = P0; $readmemh("t08_c.mem", pr); $display("rd %s %s", pr[0].name(), pr[1].name());
  end
endmodule
)") ==
          R"(== enum bit [3:0] hex
  |2|
  |0|
  |1|
  3 lines
== enum bit [3:0] bin
  |0010|
  |0000|
  |0001|
  3 lines
rd C A B
== enum (int base) hex
  |00000002|
  |00000001|
  2 lines
== enum (int base) bin
  |00000000000000000000000000000010|
  |00000000000000000000000000000001|
  2 lines
rd P2 P1
)");
}

TEST_CASE("$writemem: the file name as a literal, a string and an integral variable") {
    CHECK(run_in_temp_dir(R"(
module t;
  logic [7:0] m [0:1];
  string sfn;
  reg [8*11:1] ifn;
@DUMP@
  initial begin
    m[0] = 8'h12; m[1] = 8'h34; sfn = "t09_str.mem"; ifn = "t09_reg.mem";
    $display("== literal");
    $writememh("t09_lit.mem", m);
    dump("t09_lit.mem");
    $display("== string variable");
    $writememh(sfn, m);
    dump("t09_str.mem");
    $display("== integral variable");
    $writememb(ifn, m);
    dump("t09_reg.mem");
  end
endmodule
)") ==
          R"(== literal
  |12|
  |34|
  2 lines
== string variable
  |12|
  |34|
  2 lines
== integral variable
  |00010010|
  |00110100|
  2 lines
)");
}

TEST_CASE("$writemem: an unwritable path is reported and the run continues; an existing file is replaced") {
    CHECK(run_in_temp_dir(R"(
module t;
  logic [7:0] m [0:3];
@DUMP@
  initial begin
    m[0] = 8'h01; m[1] = 8'h02; m[2] = 8'h03; m[3] = 8'h04;
    $display("== unwritable");
    $writememh("/nonexistent_dir_58/x.mem", m);
    $display("after unwritable");
    $writememb("/nonexistent_dir_58/x.mem", m, 1, 2); $display("after unwritable bin");
    $display("== overwrite");
    $writememh("t10_a.mem", m);
    dump("t10_a.mem");
    $writememh("t10_a.mem", m, 1, 2);
    dump("t10_a.mem");
  end
endmodule
)") ==
          R"(== unwritable
after unwritable
after unwritable bin
== overwrite
  |01|
  |02|
  |03|
  |04|
  4 lines
  |02|
  |03|
  2 lines
)");
}
