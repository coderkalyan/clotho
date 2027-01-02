#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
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

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "Subprocess.h"
#include "ir/Builder.h"
#include "ir/Codegen.h"
#include "ir/Jit.h"
#include "ir/Module.h"

using namespace clotho;
using test::check_backend_rejected;
using test::run_capture;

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
    // single-iW slot `%bit.4 = <{ i4 }>`; the 4-state z keeps the i(2W) must|may
    // word. Named-type layout survives only in the raw IR (the optimizer drops it).
    CHECK(raw.find("%m.state = type <{ %logic.nz.8, %bit.4, %bit.4 }>") != std::string::npos);
    CHECK(raw.find("%bit.4 = type <{ i4 }>") != std::string::npos);
    CHECK(raw.find("%logic.nz.8 = type <{ i16 }>") != std::string::npos);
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
    CHECK(raw.find("%leaf.state = type <{ %logic.nz.8, %logic.nz.8, %logic.nz.1, [1 x i8] }>") != std::string::npos);
    CHECK(raw.find("%top.state = type <{ %logic.nz.8, %logic.nz.8, %logic.nz.1, [1 x i8] }>") != std::string::npos);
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
    // bucket. `m` parks at an intra-body @(posedge done), which arms its wake word, so
    // its leading control cannot be a static entry that would wake it there: it waits for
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

// LRM Table 20-1: the level of $finish and $stop is read at run time when it is not a
// constant. 0 prints nothing, 2 adds the resource line, and any other value, x included,
// takes 1 (docs/LRM_NOTES.md, note 248).
TEST_CASE("$finish and $stop read a run-time level: 0 prints nothing, 2 adds statistics, others take 1") {
    const auto finish_err = [](std::string_view decl, std::string_view arg) {
        return run_capture_stderr("module m; " + std::string(decl) + " initial #1 $finish(" + std::string(arg) +
                                  "); endmodule");
    };
    CHECK(finish_err("int lv = 0;", "lv").empty());
    CHECK(finish_err("int lv = 1;", "lv - 1").empty());
    CHECK(finish_err("int lv = 1;", "lv").find("$finish called at 1 s\n") != std::string::npos);
    CHECK(finish_err("int lv = 1;", "lv").find("Memory:") == std::string::npos);
    CHECK(finish_err("int lv = 1;", "lv + 1").find("$finish called at 1 s\n  Memory: ") != std::string::npos);
    CHECK(finish_err("int lv = 1;", "lv + 2").find("$finish called at 1 s\n") != std::string::npos);
    CHECK(finish_err("int lv = 1;", "lv + 2").find("Memory:") == std::string::npos);
    CHECK(finish_err("logic [1:0] lv = 2'bx0;", "lv").find("$finish called at 1 s\n") != std::string::npos);
    CHECK(finish_err("logic [1:0] lv = 2'bx0;", "lv").find("Memory:") == std::string::npos);
    CHECK(run_capture_stderr("module m; int lv = 0; initial #1 $stop(lv); endmodule").empty());
    CHECK(run_capture_stderr("module m; int lv = 1; initial #1 $stop(lv); endmodule").find("$stop called at 1 s\n") !=
          std::string::npos);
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

TEST_CASE("$time lowers to an rt_wheel_now call") {
    constexpr std::string_view src = R"(
        module m;
            initial $display("%0d", $time);
        endmodule
    )";
    const std::string          ir  = emit(src);

    CHECK(ir.find("call i64 @rt_wheel_now(") != std::string::npos);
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
// file scope. $root reports the global precision, the smallest timeprecision of the design, as its
// unit and precision (LRM 3.14.3, 20.4.2); the module here inherits $unit's 1ps. iverilog rejects
// both forms, so the text follows Clotho's own shape.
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
                 "Time scale of ($root) is 1ps / 1ps\n");
}

// $root shows the simulation time unit, which is the global time precision, as both the unit and
// the precision (LRM 20.4.2, 3.14.3). The precision is the smallest of the design's, whichever
// module it comes from, and it may be a 1, 10 or 100 multiple of its unit.
TEST_CASE("$printtimescale($root) shows the global precision as unit and precision") {
    CHECK(run_capture(R"(`timescale 1ns / 1ps
        module top;
            initial $printtimescale($root);
        endmodule
    )") == "Time scale of ($root) is 1ps / 1ps\n");
    CHECK(run_capture(R"(`timescale 1ns / 100ps
        module top;
            initial $printtimescale($root);
        endmodule
    )") == "Time scale of ($root) is 100ps / 100ps\n");
    CHECK(run_capture(R"(`timescale 1ns / 1ns
        module top;
            leaf u ();
            initial $printtimescale($root);
        endmodule
        `timescale 1us / 10ps
        module leaf;
        endmodule
    )") == "Time scale of ($root) is 10ps / 10ps\n");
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
// LRM Table 20-3, 3.14.3, 20.4.3: constant $sformatf("%t", ...) uses the global time
// precision, width 20 (unless overridden), 0 fractional digits, and rounds once ties away from zero.
TEST_CASE("constant $sformatf %t uses scope unit and global precision") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ps
        module t;
          localparam string C = $sformatf("%t", 1.0625);
          localparam string CN = $sformatf("%0t", -1.0625);
          localparam string CZ = $sformatf("%0t", -0.0004);
          localparam string CL = $sformatf("%-8t", 2);
          localparam string CI = $sformatf("%0t", -5);
          localparam string CU = $sformatf("%0t", 4'hf);
          localparam string CX = $sformatf("%0t", 4'bxxxx);
          localparam string CPX = $sformatf("%0t", 4'b1x01);
          localparam string CPZ = $sformatf("%0t", 4'b1z01);
          localparam string CO = $sformatf("%0t", 64'h8000_0000_0000_0000);
          localparam string CS = $sformatf("%0t", 64'sh8000_0000_0000_0000);
          initial begin
            $display("[%s]", C);
            $display("[%t]", 1.0625);
            $display("[%s] [%0t]", CN, -1.0625);
            $display("[%s] [%0t]", CZ, -0.0004);
            $display("[%s] [%-8t]", CL, 2);
            $display("[%s] [%0t]", CI, -5);
            $display("[%s] [%0t]", CU, 4'hf);
            $display("[%s] [%0t]", CX, 4'bxxxx);
            $display("[%s] [%0t]", CPX, 4'b1x01);
            $display("[%s] [%0t]", CPZ, 4'b1z01);
            $display("[%s] [%0t]", CO, 64'h8000_0000_0000_0000);
            $display("[%s] [%0t]", CS, 64'sh8000_0000_0000_0000);
          end
        endmodule
    )");
    CHECK(out == "[                1063]\n"
                 "[                1063]\n"
                 "[-1063] [-1063]\n"
                 "[0] [0]\n"
                 "[2000    ] [2000    ]\n"
                 "[-5000] [-5000]\n"
                 "[15000] [15000]\n"
                 "[x] [x]\n"
                 "[X] [X]\n"
                 "[Z] [Z]\n"
                 "[9223372036854775807000] [9223372036854775807000]\n"
                 "[-9223372036854775807000] [-9223372036854775807000]\n");

    const std::string wide_scale = run_capture(R"(
        `timescale 100s/1fs
        module t;
          localparam string C = $sformatf("%0t", 93);
          localparam string CR = $sformatf("%0t", 93.0);
          initial $display("[%s] [%0t] [%s] [%0t]", C, 93, CR, 93.0);
        endmodule
    )");
    CHECK(wide_scale == "[9300000000000000000] [9300000000000000000] "
                        "[9300000000000000000] [9300000000000000000]\n");

    const std::string single_round = run_capture(R"(
        `timescale 1ns/1ps
        module t;
          localparam string CT = $sformatf("%0t", 1.0005);
          initial $display("[%s] [%0t]", CT, 1.0005);
        endmodule
    )");
    CHECK(single_round == "[1000] [1000]\n");
}

TEST_CASE("constant $sformatf %t uses global precision from another module and unitless mode") {
    const std::string timed = run_capture(R"(
        `timescale 1ns/1ns
        module a;
          localparam string C = $sformatf("%0t", 1.0625);
          initial $display("[%s] [%0t]", C, 1.0625);
        endmodule
        `timescale 1ns/1ps
        module b;
        endmodule
    )");
    CHECK(timed == "[1063] [1063]\n");

    const std::string unitless = run_capture(R"(
        module u;
          localparam string C = $sformatf("%0t", 2.5);
          initial $display("[%s] [%0t]", C, 2.5);
        endmodule
    )");
    CHECK(unitless == "[3] [3]\n");
}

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

// A tick count above 2**53 keeps every digit. The renderer used to scale the count as a double,
// which holds 53 bits, so 2**53 + 1 printed as 2**53. This design has no time scale, so a tick is
// the display unit, and the text is the count itself (LRM 20.4.3).
TEST_CASE("%t prints every digit of a tick count above 2**53") {
    const std::string out = run_capture(R"(
        module m;
          time t;
          string f;
          initial begin
            t = 64'd9007199254740993;
            f = "%0t";
            $display("%0t %0d", t, t);
            $display("%s", $sformatf(f, t));
          end
        endmodule
    )");
    CHECK(out == "9007199254740993 9007199254740993\n"
                 "9007199254740993\n");
}

// The same count scaled to a display unit: a time variable holds 9007199254740993 ns, which is
// 9007199254740993000 ps, under a 1ps tick. Scaling and the three digits shown are exact, so the
// text is the count with the decimals written out (LRM 20.4.3, 3.14.1).
TEST_CASE("%t scales a tick count above 2**53 to the display unit exactly") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
          time t;
          string f;
          initial #0.001 ;
          initial begin
            t = 64'd9007199254740993;
            f = "%t";
            $timeformat(-9, 3, " ns", 0);
            $display("[%t] [%s]", t, $sformatf(f, t));
          end
        endmodule
    )");
    CHECK(out == "[9007199254740993.000 ns] [9007199254740993.000 ns]\n");
}

// A tie in the last digit shown rounds away from zero, as a real converted to an integer does
// (LRM 6.12.1), for a real, a negative real and an integral time, under a constant and a runtime
// format (docs/LRM_NOTES.md, note 246). The digit that decides is the first one dropped.
TEST_CASE("%t rounds a tie in the last digit away from zero") {
    CHECK(run_capture(R"(`timescale 1ns / 1ps
        module t;
          initial begin
            $timeformat(-9, 1, " ns", 0);
            #1.25 $display("%t", $realtime);
            $display("%t %t", 2.25, -1.25);
          end
        endmodule
    )") == "1.3 ns\n2.3 ns -1.3 ns\n");
    CHECK(run_capture(R"(`timescale 1ns / 1ps
        module t;
          string f;
          initial begin
            f = "%t";
            $timeformat(-9, 1, " ns", 0);
            #1.25 $display("[%s]", $sformatf(f, $realtime));
            $display("[%s]", $sformatf(f, -1.25));
          end
        endmodule
    )") == "[1.3 ns]\n[-1.3 ns]\n");
    CHECK(run_capture(R"(`timescale 1ps / 1ps
        module t;
          time q;
          initial begin
            q = 1250;
            $timeformat(-9, 1, " ns", 0);
            $display("%t", q);
            $timeformat(-9, 0, " ns", 0);
            $display("%t", 2500);
          end
        endmodule
    )") == "1.3 ns\n3 ns\n");
}

// A real %t operand keeps the digits below the tick: 1.0625 ns under a 1ns tick and 3 digits shows
// 1.063 ns, a tie rounded away from zero (LRM 20.4.3, docs/LRM_NOTES.md, note 40). The exact binary
// values here make the tie exact. A 1ns module under a 1ps tick scales the real by its ticks per unit
// and reaches the same text.
TEST_CASE("%t of a real keeps the digits below the tick") {
    CHECK(run_capture(R"(`timescale 1ns / 1ps
        module t;
          string f;
          initial begin
            f = "%t";
            $timeformat(-9, 3, " ns", 0);
            $display("%t %t", 1.0625, -1.0625);
            $display("[%s]", $sformatf(f, 1.0625));
          end
        endmodule
    )") == "1.063 ns -1.063 ns\n[1.063 ns]\n");
    CHECK(run_capture(R"(`timescale 1ps / 1ps
        module u;
        endmodule
        `timescale 1ns / 1ps
        module t;
          initial begin
            $timeformat(-9, 3, " ns", 0);
            $display("%t", 1.0625);
          end
        endmodule
    )") == "1.063 ns\n");
}

// LRM Syntax 20-5: $timeformat takes four arguments or none.
TEST_CASE("$timeformat rejects wrong argument counts (LRM 20.4.3)") {
    for (const char* call : { "$timeformat(-9);", "$timeformat(-9, 2);", "$timeformat(-9, 2, \" ns\");" }) {
        CAPTURE(call);
        const LowerResult r = lower_text(std::string("module m; initial ") + call + " endmodule");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(!clotho::test::reports_unsupported(r), r.diagnostic_text());
        CHECK_MESSAGE(r.diagnostic_text().find("four arguments") != std::string::npos, r.diagnostic_text());
    }
    {
        const LowerResult r = lower_text("module m; initial $timeformat(-9, 2, \" ns\", 10, 0); endmodule");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("too many arguments") != std::string::npos, r.diagnostic_text());
    }
    CHECK(run_capture(R"(
        `timescale 1ns/1ns
        module m;
            initial begin
                $timeformat(-9, 1, " ns", 0);
                #5 $display("%t", $realtime);
                $timeformat;
                $display("[%0t]", $realtime);
            end
        endmodule
    )") == "5.0 ns\n[5]\n");
}

// LRM 20.4.3: the units number "shall be integers in the range from 2 to -15", and a precision number
// below 0 is an error too (docs/LRM_NOTES.md, note 246). Out of range, the call reports an error at run
// time and changes nothing: the format set before it stays, and the run goes on. The units bounds
// themselves are legal.
TEST_CASE("$timeformat with a units or precision number out of range reports an error and changes nothing") {
    const test::DesignRun run = test::run_design_captured(R"(`timescale 1ns/1ps
        module m;
          initial begin
            $timeformat(-9, 3, " ns", 0);
            $timeformat(-400, 2, "x", 5);
            $display("%t", 2);
            $timeformat(5, 2, "x", 5);
            $timeformat(-9, -1, "x", 5);
            $display("%t", 2);
          end
        endmodule
    )");
    CHECK(run.out == "2.000 ns\n2.000 ns\n");
    CHECK(run.err.find("$timeformat: units or precision number out of range") != std::string::npos);
    CHECK(test::run_design_captured(R"(`timescale 1ns/1ps
        module m;
          initial begin
            $timeformat(2, 0, "x", 0);
            $display("%t", 2);
            $timeformat(-15, 0, "x", 0);
            $display("%t", 2);
          end
        endmodule
    )")
            .out == "0x\n2000000x\n");
}

// LRM 3.14.3: the global time precision is the smallest of all the timescale directives in the design,
// whether or not an element follows each one, and of the timeprecision and timeunit declarations. The
// default %t unit is that precision (Table 20-3). Each design below has a 1ps precision that only a
// directive or a package declaration gives, and no element uses it.
TEST_CASE("the global precision counts a timescale that no element follows (LRM 3.14.3)") {
    CHECK(run_capture(R"(`timescale 1ns / 1ps
`timescale 1ns / 1ns
module t;
  initial #1 $display("%0t", $time);
endmodule
)") == "1000\n");
    CHECK(run_capture(R"(package p;
  timeunit 1ns;
  timeprecision 1ps;
endpackage
`timescale 1ns / 1ns
module t;
  initial #1 $display("%0t", $time);
endmodule
)") == "1000\n");
    CHECK(run_capture(R"(`timescale 1ns / 1ns
module t;
  initial #1 $display("%0t", $time);
endmodule
)") == "1\n");
}

// LRM 20.4.1: $timeunit and $timeprecision return the exponent of the time unit and of the precision of
// the scope they name, the current scope without an argument, $unit, or, for $root, the global precision
// (LRM 3.14.3). The example is the one in LRM 20.4.1; its results are the ones the LRM gives.
TEST_CASE("$timeunit and $timeprecision follow LRM 20.4.1 for every argument form") {
    CHECK(run_capture(R"(timeunit 100ps / 10fs;
        module a_dat;
           timeunit 1ms / 1us;
           initial begin
              $display("Simulation time unit: %0d, precision: %0d", $timeunit($root), $timeprecision($root));
              $display("Compilation time unit: %0d, precision: %0d", $timeunit($unit), $timeprecision($unit));
              $display("a_dat time unit: %0d, precision: %0d", $timeunit, $timeprecision);
              $display("b_dat.c1 time unit: %0d, precision: %0d", $timeunit(b_dat.c1), $timeprecision(b_dat.c1));
           end
        endmodule
        `timescale 10 fs / 1 fs
        module b_dat;
           c_dat c1 ();
        endmodule
        `timescale 1 ns / 1 ns
        module c_dat;
        endmodule
    )") == "Simulation time unit: -15, precision: -15\n"
           "Compilation time unit: -10, precision: -14\n"
           "a_dat time unit: -3, precision: -6\n"
           "b_dat.c1 time unit: -9, precision: -9\n");
    CHECK(run_capture(R"(`timescale 1ns / 1ps
        module t;
          initial $display("%0d %0d", $timeunit, $timeprecision);
        endmodule
    )") == "-9 -12\n");
}

// A %t time whose tick count does not fit 64 bits cannot be shown exactly, and the
// LRM does not say what it means (docs/LRM_NOTES.md, note 40). A constant-format
// real saturated (26cd52aa), but an integral operand wrapped: 2**61 ns over a 1ps
// tick is 2**61 * 1000 ticks, whose low 64 bits are 0, so it printed 0, as did
// every 128-bit operand whose low word is 0, and a runtime format wrapped a huge
// real into a meaningless count where the constant one saturated. Every kind now
// prints the largest count of its sign, 2**63 - 1 ticks, and a count in range is exact.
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
    CHECK(out == "2**61 unsigned   [9223372036854775807] [9223372036854775807]\n"
                 "-2**61 signed    [-9223372036854775807] [-9223372036854775807]\n"
                 "2**64 wide       [9223372036854775807] [9223372036854775807]\n"
                 "-2**100 wide     [-9223372036854775807] [-9223372036854775807]\n"
                 "5 wide           [5000] [5000]\n"
                 "-5 wide          [-5000] [-5000]\n"
                 "9e12 unsigned    [9000000000000000] [9000000000000000]\n"
                 "int max          [2147483647000] [2147483647000]\n"
                 "real 1e30        [9223372036854775807] [9223372036854775807]\n"
                 "real -1e30       [-9223372036854775807] [-9223372036854775807]\n");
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

// Annex N's C code converts a real draw to a 32-bit integer, and a draw over a range that
// ends near the largest one can exceed it. This seed's first draw does, in each of the
// three branches of rtl_dist_uniform.
TEST_CASE("a seeded draw above the largest integer gives the largest integer") {
    const std::string out = run_capture(R"(
        module top;
            integer s1 = -1271221770, s2 = -1271221770, s3 = -1271221770, s4 = -1271221770;
            initial
                $display("%0d %0d %0d %0d", $random(s1), $dist_uniform(s2, -2147483647, 2147483647),
                         $dist_uniform(s3, 0, 2147483647),
                         $dist_uniform(s4, -2147483647 - 1, 2147483646));
        endmodule
    )");
    CHECK(out == "2147483647 2147483647 2147483647 2147483646\n");
}

// The other distribution functions round a real to the nearest integer, and saturate
// too. $dist_erlang's product of 800 draws underflows to 0, whose logarithm is
// infinite, and a mean of 0 then gives no number at all.
TEST_CASE("a $dist_ result outside the integers saturates") {
    const std::string out = run_capture(R"(
        module top;
            integer a = 1, b = 1, c = 1, d = 1, e = 1;
            initial
                $display("%0d %0d %0d %0d %0d", $dist_erlang(a, 800, 100), $dist_erlang(b, 800, -100),
                         $dist_erlang(c, 800, 0), $dist_normal(d, 2147483647, 1000000),
                         $dist_normal(e, -2147483647, -1000000));
        endmodule
    )");
    CHECK(out == "2147483647 -2147483648 0 2147483647 -2147483648\n");
}

// The unseeded stream makes the same conversion. Its draw 3378266 is the first that
// exceeds the largest integer.
TEST_CASE("an unseeded $random above the largest integer gives the largest integer") {
    const std::string out = run_capture(R"(
        module top;
            integer v;
            initial begin
                repeat (3378265) v = $random;
                $display("%0d", $random);
            end
        endmodule
    )");
    CHECK(out == "2147483647\n");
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

// Body sharing across twin instances (share_twin_groups) must not change
// behavior: the same reused-instance design runs byte-identically with
// sharing disabled. Default config runs WITH sharing; the pinned expected
// value above already covers that side.
TEST_CASE("reused module instances: dedup off matches dedup on") {
    const char*       src = R"(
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

// -- Unpacked arrays (memories) --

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

std::string read_file(const char* path);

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

TEST_CASE("$readmemh into a memory of 33-bit elements loads x and z") {
    // LRM 21.4, 21.4.1: each number may hold x and z. The runtime writes the element's z
    // plane itself, and at this width padding lies before it.
    const char* path = "clotho_readmemh_33_test.hex";
    write_file(path, "z00000001\n1zzzzzzzz\n0xxxxxxxx\n");
    const std::string src = std::string(R"(
        module m;
            logic [32:0] mem [0:2];
            initial begin
                $readmemh(")") +
                            path + R"(", mem);
                foreach (mem[k]) $display("%h", mem[k]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "z00000001\n1zzzzzzzz\n0xxxxxxxx\n");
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
                fd = $fopen(")") +
                            path + R"(", "rb");
                rc = $fread(m1, fd, 1, 1);
                $display("rc=%0d", rc);
                $fclose(fd);
                fd = $fopen(")" +
                            path + R"(", "rb");
                rc = $fread(m2, fd, 2);
                $display("rc=%0d", rc);
                $fclose(fd);
                fd = $fopen(")" +
                            path + R"(", "rb");
                rc = $fread(m3, fd, 0, 2);
                $display("rc=%0d", rc);
                $fclose(fd);
                fd = $fopen(")" +
                            path + R"(", "rb");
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
    const std::string design =
      with_path(with_path(with_path(src, "@A6@", "clotho_readmem_st_test.hex"), "@Z@", "clotho_readmem_stz_test.bin"),
                "@B5@",
                "clotho_fread_st_test.bin");
    CHECK(run_capture(design) == "11 22 33 44 same=1 a=aaaa5555 b=1234\n"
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

// LRM 21.5: the task reads the array, and an existing file is overwritten. A slice or row without
// storage reads as x (7.4.5, Table 7-1), an absent container as empty; neither creates an entry.
// A start or finish outside the array, or unknown, is an error that leaves the file alone.
TEST_CASE("$writemem writes what a read of its array gives") {
    const std::string                         design  = R"(
        module m;
            logic [7:0] d [];
            logic [7:0] mem [0:3] = '{8'h10, 8'h11, 8'h12, 8'h13};
            logic [7:0] rows [0:1][0:1] = '{default: 8'h07};
            logic [7:0] nest [int][2];
            int         queues [int][$];
            string      name = "clotho_writemem_slice.hex";
            logic [8*23-1:0] packed_name = "clotho_writemem_row.hex";
            int at = 1, r = 5;
            logic [3:0] unknown = 'x;
            initial begin
                $writememh("clotho_writemem_empty.hex", d);
                $writememh("clotho_writemem_entry.hex", queues[5]);
                $writememh(name, mem[at -: 3]);
                $writememh("clotho_writemem_base.hex", mem[unknown +: 2]);
                $writememh(packed_name, rows[r]);
                $writememh("clotho_writemem_absent.hex", nest[5]);
                $writememh("clotho_writemem_kept.hex", mem, 0, 4);
                $writememh("clotho_writemem_kept.hex", mem, unknown);
                $writememh("clotho_writemem_kept.hex", rows[r], 2);
                $writememh("clotho_writemem_kept.hex", d, 0);
                $writememh("clotho_writemem_kept.hex", mem[1:3], 0);
                $writememh("clotho_writemem_kept.hex", mem[1:3], 1, 4);
                $writememh("/nonexistent/clotho.hex", mem);
                $display("%0d %0d", nest.num(), queues.num());
            end
        endmodule
    )";
    const std::pair<const char*, const char*> files[] = {
        { "clotho_writemem_empty.hex", "" },
        { "clotho_writemem_entry.hex", "" },
        { "clotho_writemem_slice.hex", "xx\n10\n11\n" },
        { "clotho_writemem_base.hex", "xx\nxx\n" },
        { "clotho_writemem_row.hex", "xx\nxx\n" },
        { "clotho_writemem_absent.hex", "xx\nxx\n" },
        { "clotho_writemem_kept.hex", "stale\n" },
    };
    for (const auto& [path, text] : files) {
        write_file(path, "stale\n");
    }
    CHECK(run_capture(design) == "0 0\n");
    for (const auto& [path, text] : files) {
        CAPTURE(std::string_view(path));
        CHECK(read_file(path) == text);
    }
    const std::string err = run_capture_stderr(design);
    CHECK(err.find("$writememh: finish address 4 is outside the memory range [0:3]") != std::string::npos);
    CHECK(err.find("$writememh: start address 0 is outside the slice range [1:3]") != std::string::npos);
    CHECK(err.find("$writememh: finish address 4 is outside the slice range [1:3]") != std::string::npos);
    CHECK(err.find("$writememh: the start or finish address has an x or z bit") != std::string::npos);
    CHECK(err.find("$writememh: start address 2 is outside the memory range [0:1]") != std::string::npos);
    CHECK(err.find("$writememh: cannot open file '/nonexistent/clotho.hex'") != std::string::npos);
    for (const auto& [path, text] : files) {
        std::remove(path);
    }
}

// The addresses of a load bound a write of the same call: in both orders, of rows, of a slice and
// of an associative array, whose `@` addresses are hexadecimal for $writememb too (LRM 21.4).
TEST_CASE("$writemem with addresses loads back through $readmem") {
    CHECK(run_capture(R"(
        module m;
            class C; logic [4:0] w [0:1]; endclass
            logic [7:0] rows [0:3][0:1], rows_back [0:3][0:1];
            logic [7:0] mem [0:4] = '{8'h00, 8'h11, 8'h22, 8'h33, 8'h44};
            logic [7:0] back [0:4] = '{default: 8'hee};
            logic [7:0] aa [int], aa_back [int];
            C c, c2;
            initial begin
                foreach (rows[i, j]) rows[i][j] = 8'(16 * i + j);
                $writememh("clotho_writemem_rt.hex", rows, 2, 1);
                $readmemh("clotho_writemem_rt.hex", rows_back, 2, 1);
                $display("%h %h %h %h", rows_back[0][0], rows_back[1][1], rows_back[2][0], rows_back[3][0]);
                $writememh("clotho_writemem_rt.hex", mem[1:3], 2, 3);
                $readmemh("clotho_writemem_rt.hex", back[1:3], 2, 3);
                $display("%h %h %h %h %h", back[0], back[1], back[2], back[3], back[4]);
                aa[1] = 1; aa[5] = 5; aa[26] = 26;
                $writememb("clotho_writemem_rt.bin", aa, 26, 5);
                $readmemb("clotho_writemem_rt.bin", aa_back, 26, 5);
                foreach (aa_back[i]) $display("%0d %0d", i, aa_back[i]);
                c = new; c2 = new;
                c.w = '{5'bz0101, 5'bx0101};
                $writememh("clotho_writemem_rt.hex", c.w);
                $readmemh("clotho_writemem_rt.hex", c2.w);
                $display("%b %b", c2.w[0], c2.w[1]);
            end
        endmodule
    )") == "xx 11 20 xx\nee ee 22 33 ee\n5 5\n26 26\nz0101 x0101\n");
    std::remove("clotho_writemem_rt.hex");
    std::remove("clotho_writemem_rt.bin");
}

// The addresses of an unsigned index order as unsigned numbers, and one its type lacks is an error.
TEST_CASE("$writemem orders the addresses of an associative array as its index does") {
    write_file("clotho_writemem_kept.hex", "stale\n");
    const std::string err = run_capture_stderr(R"(
        module m;
            logic [7:0] a [bit [63:0]], by [byte], w [bit [31:0]];
            initial begin
                a[64'h1000] = 8'h11;
                a[64'hffff_ffff_8000_0000] = 8'h22;
                $writememh("clotho_writemem_high.hex", a, 64'h2000, 64'hffff_ffff_ffff_ffff);
                by[1] = 1;
                $writememh("clotho_writemem_kept.hex", by, 300);
                $writememh("clotho_writemem_kept.hex", w, 64'hffff_ffff_ffff_fff0);
            end
        endmodule
    )");
    CHECK(read_file("clotho_writemem_high.hex") == "@ffffffff80000000\n22\n");
    CHECK(read_file("clotho_writemem_kept.hex") == "stale\n");
    CHECK(err.find("$writememh: start address 300 is outside the index type of the array") != std::string::npos);
    CHECK(err.find("start address 18446744073709551600 is outside the index type") != std::string::npos);
    std::remove("clotho_writemem_high.hex");
    std::remove("clotho_writemem_kept.hex");
}

// A queue slice is clipped to the queue (LRM 7.10.1), unlike a slice of a fixed array, and a digit
// with only some bits unknown is written as %h shows it (21.2.1.3). The task reads its array, so a
// net array, a parameter and a memory another process drives are all legal.
TEST_CASE("$writemem writes a clipped queue slice and arrays that nothing may assign") {
    CHECK(run_capture(R"(
        module m;
            logic [7:0] q [$] = '{8'h11, 8'h22, 8'h33};
            localparam logic [3:0] P [0:1] = '{4'b1x0z, 4'h2};
            wire [3:0] net [0:1];
            assign net[0] = 4'h3, net[1] = 4'h4;
            task automatic show();
                int fd;
                string line;
                fd = $fopen("clotho_writemem_q.hex", "r");
                while ($fgets(line, fd) != 0) $write("%s", line);
                $fclose(fd);
                $display("-");
            endtask
            initial begin
                #1;
                $writememh("clotho_writemem_q.hex", q[1:5]);
                show();
                $writememh("clotho_writemem_q.hex", q[2:1]);
                show();
                $writememh("clotho_writemem_q.hex", P);
                show();
                $writememh("clotho_writemem_q.hex", net);
                show();
            end
        endmodule
    )") == "22\n33\n-\n-\nX\n2\n-\n3\n4\n-\n");
    std::remove("clotho_writemem_q.hex");
}

// $writemem takes the arrays $readmem does (LRM 21.5, 7.4.3).
TEST_CASE("$writemem rejects a packed variable and an array of reals") {
    CHECK_FALSE(lower_text(R"(module m; logic [7:0] v; initial $writememh("f", v); endmodule)").ok);
    CHECK_FALSE(lower_text(R"(module m; real r [0:1]; initial $writememh("f", r); endmodule)").ok);
}

// An address is judged as the whole argument, with its own width and sign: cut to 64 bits it
// would select other words.
TEST_CASE("$writemem rejects an address that 64 bits do not hold") {
    write_file("clotho_writemem_kept.hex", "stale\n");
    const std::string err = run_capture_stderr(R"(
        module m;
            logic [7:0] mem [0:3], n [-2:2];
            logic [7:0] a [bit [71:0]], s [bit signed [71:0]];
            initial begin
                $writememh("clotho_writemem_kept.hex", mem, 65'h1_0000_0000_0000_0001);
                $writememh("clotho_writemem_kept.hex", mem, 2.0**65);
                $writememh("clotho_writemem_kept.hex", mem, $bitstoreal(64'h7ff8_0000_0000_0000));
                $writememh("clotho_writemem_kept.hex", n, 64'hffff_ffff_ffff_ffff);
                $writememh("clotho_writemem_kept.hex", mem, {1'bx, 64'h2});
                a[1] = 1;
                $writememh("clotho_writemem_kept.hex", a, 0, 72'h10_0000_0000_0000_0001);
                s[72'h80_0000_0000_0000_0000] = 9;
                s[4] = 4;
                $writememh("clotho_writemem_high.hex", s, 0);
            end
        endmodule
    )");
    CHECK(read_file("clotho_writemem_kept.hex") == "stale\n");
    CHECK(read_file("clotho_writemem_high.hex") == "@4\n04\n");
    CHECK(count_substr(err, "has an x or z bit or is outside the addresses of the array") == 6);
    CHECK(err.find("has no 64-bit address") == std::string::npos);
    std::remove("clotho_writemem_kept.hex");
    std::remove("clotho_writemem_high.hex");
}

// Clotho's `@` addresses are 64-bit numbers (#973): an index without one is warned of and left
// out rather than written as another.
TEST_CASE("$writemem warns of an associative index that no address holds") {
    const std::string design = R"(
        module m;
            logic [7:0] a [bit signed [71:0]], b [bit signed [71:0]];
            initial begin
                a[-1] = 8'h5a;
                a[72'h10_0000_0000_0000_0000] = 8'h07;
                $writememh("clotho_writemem_wide.hex", a);
                $readmemh("clotho_writemem_wide.hex", b);
                $display("%0d %h", b.num(), b[-1]);
            end
        endmodule
    )";
    CHECK(run_capture(design) == "1 5a\n");
    const std::string err = run_capture_stderr(design);
    CHECK(err.find("$writememh: an index of the array has no 64-bit address") != std::string::npos);
    std::remove("clotho_writemem_wide.hex");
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

// Unsigned 64-bit associative indices order as unsigned numbers (LRM 21.4, 21.4.1),
// zero-extend into wider unsigned indices, and stop at UINT64_MAX without wrapping.
TEST_CASE("memory loads handle unsigned 64-bit associative addresses above 2^63-1") {
    write_file("clotho_readmem_u64_1.hex", "11 22 33\n");
    write_file("clotho_readmem_u64_2.hex", "@8000000000000000 aa\n@ffffffffffffffff bb\n");
    write_file("clotho_fread_u64.bin", "\x41\x42\x43");
    std::string design = R"(
        module m;
            logic [7:0] a [bit [63:0]], d [bit [63:0]], rt [bit [63:0]], w [bit [127:0]];
            logic [7:0] fa [bit [63:0]];
            integer fd, rc;
            initial begin
                $readmemh("@U1@", a, 5, 64'hffff_ffff_ffff_ffff);
                $display("up %0d %h %h %h", a.num(), a[5], a[6], a[7]);
                $readmemh("@U1@", d, 64'hffff_ffff_ffff_ffff, 5);
                $display("down %0d %h %h %h",
                          d.num(),
                          d[64'hffff_ffff_ffff_ffff],
                          d[64'hffff_ffff_ffff_fffe],
                          d[64'hffff_ffff_ffff_fffd]);
                $readmemh("@U2@", a);
                $display("at %h %h", a[64'h8000_0000_0000_0000], a[64'hffff_ffff_ffff_ffff]);
                $writememh("clotho_readmem_u64_rt.hex", a, 64'h8000_0000_0000_0000, 64'hffff_ffff_ffff_ffff);
                $readmemh("clotho_readmem_u64_rt.hex", rt);
                $display("rt %0d %h %h", rt.num(), rt[64'h8000_0000_0000_0000], rt[64'hffff_ffff_ffff_ffff]);
                $readmemh("@U2@", w);
                $display("wide %0d %h", w.num(), w[128'h0000_0000_0000_0000_8000_0000_0000_0000]);
                $readmemh("@U1@", fa, 64'hffff_ffff_ffff_fffe);
                $display("cap %0d %h %h", fa.num(), fa[64'hffff_ffff_ffff_fffe], fa[64'hffff_ffff_ffff_ffff]);
                fa.delete();
                fd = $fopen("@FB@", "rb");
                rc = $fread(fa, fd, 64'hffff_ffff_ffff_fffe);
                $display("fread %0d %0d %h %h next=%h",
                         rc,
                         fa.num(),
                         fa[64'hffff_ffff_ffff_fffe],
                         fa[64'hffff_ffff_ffff_ffff],
                         $fgetc(fd));
                $fclose(fd);
            end
        endmodule
    )";
    design = with_path(design, "@U1@", "clotho_readmem_u64_1.hex");
    design = with_path(design, "@U2@", "clotho_readmem_u64_2.hex");
    design = with_path(design, "@FB@", "clotho_fread_u64.bin");
    CHECK(run_capture(design) == "up 3 11 22 33\n"
                                 "down 3 11 22 33\n"
                                 "at aa bb\n"
                                 "rt 2 aa bb\n"
                                 "wide 2 aa\n"
                                 "cap 2 11 22\n"
                                 "fread 2 2 41 42 next=00000043\n");
    std::remove("clotho_readmem_u64_1.hex");
    std::remove("clotho_readmem_u64_2.hex");
    std::remove("clotho_readmem_u64_rt.hex");
    std::remove("clotho_fread_u64.bin");
}

// LRM 21.4.1: diagnostics for an unsigned associative index format addresses and ranges as unsigned.
TEST_CASE("$readmemh reports unsigned associative addresses with unsigned formatting") {
    write_file("clotho_readmem_u64_diag1.hex", "@ffffffffffffffff 1 @5 6\n");
    write_file("clotho_readmem_u64_diag2.hex", "11 22 33\n");
    std::string design = R"(
        module m;
            logic [7:0] lu [longint unsigned];
            logic [7:0] ls [longint];
            initial begin
                $readmemh("@D1@", lu);
                $display("%0d", lu.num());
                $readmemh("@D1@", lu, 5, 10);
                $readmemh("@D2@", lu, 64'hffff_ffff_ffff_fffe);
                $readmemh("@D1@", ls, 5, 10);
            end
        endmodule
    )";
    design = with_path(design, "@D1@", "clotho_readmem_u64_diag1.hex");
    design = with_path(design, "@D2@", "clotho_readmem_u64_diag2.hex");
    CHECK(run_capture(design) == "2\n");
    const std::string err = run_capture_stderr(design);
    CHECK(err.find("error: $readmemh: address 18446744073709551615 in 'clotho_readmem_u64_diag1.hex' is outside the "
                   "address range [5:10] of the load") != std::string::npos);
    CHECK(err.find("warning: $readmemh: 'clotho_readmem_u64_diag2.hex' holds more words than the range "
                   "[18446744073709551614:18446744073709551615]") != std::string::npos);
    CHECK(err.find("error: $readmemh: address -1 in 'clotho_readmem_u64_diag1.hex' is outside the address range "
                   "[5:10] of the load") != std::string::npos);
    std::remove("clotho_readmem_u64_diag1.hex");
    std::remove("clotho_readmem_u64_diag2.hex");
}

// LRM 21.4 (docs/LRM_NOTES.md note 69): a later @ address starts a new run even after
// an earlier run passed the end of the memory; syntax errors and out-of-range addresses
// after an overflow still terminate the load.
TEST_CASE("$readmemh resumes at a later @ address after reaching the end of the range") {
    write_file("clotho_readmem_after1.hex", "@2 22 33 44 55 @0 00 11\n");
    write_file("clotho_readmem_after2.hex", "@1 11 22 33 @3 99\n");
    write_file("clotho_readmem_after3.hex", "@1 aa bb cc @0 dd ee\n");
    write_file("clotho_readmem_after4.hex", "@2 22 33 1g @0 00 11\n");
    write_file("clotho_readmem_after5.hex", "@2 22 33 44 @9 00\n");
    std::string design = R"(
        module m;
            logic [7:0] mem [0:3] = '{default: 8'hee};
            logic [7:0] dn [0:3] = '{default: 8'hee};
            logic [7:0] m2 [0:1][0:1] = '{default: '{default: 8'hee}};
            logic [7:0] bad [0:3] = '{default: 8'hee};
            logic [7:0] oor [0:3] = '{default: 8'hee};
            initial begin
                $readmemh("@A1@", mem);
                $display("up %h %h %h %h", mem[0], mem[1], mem[2], mem[3]);
                $readmemh("@A2@", dn, 3, 0);
                $display("dn %h %h %h %h", dn[0], dn[1], dn[2], dn[3]);
                $readmemh("@A3@", m2);
                $display("m2 %h %h %h %h", m2[0][0], m2[0][1], m2[1][0], m2[1][1]);
                $readmemh("@A4@", bad);
                $display("bad %h %h %h %h", bad[0], bad[1], bad[2], bad[3]);
                $readmemh("@A5@", oor);
                $display("oor %h %h %h %h", oor[0], oor[1], oor[2], oor[3]);
            end
        endmodule
    )";
    for (int k = 1; k <= 5; ++k) {
        design = with_path(design, "@A" + std::to_string(k) + "@", "clotho_readmem_after" + std::to_string(k) + ".hex");
    }
    CHECK(run_capture(design) == "up 00 11 22 33\n"
                                 "dn 22 11 ee 99\n"
                                 "m2 dd ee aa bb\n"
                                 "bad ee ee 22 33\n"
                                 "oor ee ee 22 33\n");
    const std::string err = run_capture_stderr(design);
    CHECK(count_substr(err, "holds more words than the range") == 4);
    CHECK(count_substr(err, "which is no number, address or comment") == 1);
    CHECK(count_substr(err, "outside the address range") == 1);
    for (int k = 1; k <= 5; ++k) {
        std::remove(("clotho_readmem_after" + std::to_string(k) + ".hex").c_str());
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

// $fgetc returns bytes then -1 at EOF; $ungetc pushes a byte back for the next
// read and returns 0 on success (LRM 21.3.4.1); $feof reports the end condition.
TEST_CASE("$fgetc / $ungetc / $feof") {
    const char* path = "clotho_fgetc_test.txt";
    write_file(path, "AB");
    const std::string src = std::string(R"(
        module m;
            integer fd, c1, r1, r2, r3, c2, c3, c4, eof;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                c1 = $fgetc(fd);        // 'A'
                r1 = $ungetc(c1, fd);   // -> 0
                c2 = $fgetc(fd);        // 'A' again
                r2 = $ungetc(0, fd);    // NUL byte -> 0
                c3 = $fgetc(fd);        // 0
                r3 = $ungetc(-1, fd);   // EOF -> -1
                $display("%0d %0d %0d %0d %0d %0d", c1, r1, c2, r2, c3, r3);
                c3 = $fgetc(fd);        // 'B'
                c4 = $fgetc(fd);        // EOF
                eof = $feof(fd);
                $display("%0d %0d %0d", c3, c4, eof);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "65 0 65 0 0 -1\n66 -1 1\n");
    std::remove(path);
}

// LRM 21.3.5: a file has one position, the byte read or written next, and $ungetc
// moves it back by one.
TEST_CASE("reads, writes and $ungetc share one file position") {
    const char* path = "clotho_position_test.txt";
    write_file(path, "12 abcdef");
    const std::string src = std::string(R"(
        module m;
            integer fd, code, n;
            string s;
            initial begin
                fd = $fopen(")") + path + R"(", "r+");
                code = $fscanf(fd, "%d", n);   // the scan stops before the space
                $display("%0d %0d", n, $ftell(fd));
                code = $fseek(fd, 1, 1);
                code = $ungetc("_", fd);
                $fwrite(fd, "-");              // over the space, where $ftell is
                code = $fgetc(fd);
                $display("%c %0d", code, $ftell(fd));
                code = $ungetc("x", fd);
                $display("%0d", $ftell(fd));
                $fflush;                       // keeps the pushed back character
                code = $fseek(fd, 1, 1);       // 1 past where $ftell is now
                code = $fgetc(fd);
                $display("%c", code);
                code = $fseek(fd, 0, 2);
                code = $fgetc(fd);
                code = $ungetc("z", fd);
                $display("%0d", $feof(fd));
                $fclose(fd);

                fd = $fopen(")" + path + R"(", "a+");
                code = $rewind(fd);
                code = $fgetc(fd);
                $fwrite(fd, "g");              // appended, wherever the position was
                $display("%c %0d", code, $ftell(fd));
                code = $rewind(fd);
                code = $fgets(s, fd);
                $display("%s", s);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "12 2\na 4\n3\nb\n0\n1 10\n12-abcdefg\n");
    std::remove(path);
}

// Only output moves the position (LRM 21.3.5): a write of nothing, and one that
// fails, leave it and the pushed back character. A file opened for append starts at
// its end (Table 21-6).
TEST_CASE("only a successful output moves a file's position") {
    const char* path = "clotho_no_output_test.txt";
    write_file(path, "abc");
    const std::string src = std::string(R"(
        module m;
            integer fd, code;
            string s, empty;
            initial begin
                fd = $fopen(")") + path + R"(", "r");
                code = $ungetc("Z", fd);
                $fwrite(fd, "q");
                code = $fgetc(fd);
                $display("%c", code);
                $fclose(fd);
                fd = $fopen(")" + path + R"(", "a+");
                $display("%0d", $ftell(fd));
                code = $rewind(fd);
                code = $ungetc("Z", fd);
                $fwrite(fd, "%s", empty);
                code = $fgetc(fd);
                $display("%c %0d", code, $ftell(fd));
                $fwrite(fd, "d");
                code = $rewind(fd);
                code = $fgets(s, fd);
                $display("%s", s);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "Z\n3\nZ 0\nabcd\n");
    std::remove(path);
}

// LRM 21.3.5: output to a file opened for append moves the position to the end of
// the output, which drops a pushed back character. A write is no $fseek, so $feof
// stays (LRM 21.3.8).
TEST_CASE("output drops a pushed back character and keeps the end of file") {
    const char* path = "clotho_append_unget_test.txt";
    std::remove(path);
    const std::string src = std::string(R"(
        module m;
            integer fd, code;
            initial begin
                fd = $fopen(")") + path + R"(", "a+");
                code = $fgetc(fd);
                $fwrite(fd, "ab");
                $display("%0d", $feof(fd) != 0);
                code = $ungetc("Z", fd);
                $fwrite(fd, "c");
                $write("%0d ", $ftell(fd));
                $display("%0d", $fgetc(fd));
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1\n3 -1\n");
    std::remove(path);
}

// Table 21-6 opens "a" and "a+" at EOF, and "r+" at the start.
TEST_CASE("$fopen leaves a file at the position its type says") {
    struct Row {
        const char* type;
        const char* text; // of the file beforehand, or no file
        const char* printed;
    };
    const char* path = "clotho_open_position_test.txt";
    for (const Row& row : { Row{ "a", "abc", "3 -1\n" },
                            Row{ "a", "", "0 -1\n" },
                            Row{ "a", nullptr, "0 -1\n" },
                            Row{ "a+", "abc", "3 -1\n" },
                            Row{ "a+", "", "0 -1\n" },
                            Row{ "a+", nullptr, "0 -1\n" },
                            Row{ "r+", "abc", "0 97\n" },
                            Row{ "r+", "", "0 -1\n" },
                            Row{ "r+", nullptr, "-1 -1\n" } }) {
        CAPTURE(row.type);
        CAPTURE(row.printed);
        std::remove(path);
        if (row.text != nullptr) {
            write_file(path, row.text);
        }
        const std::string src = std::string(R"(
            module m;
                integer fd;
                initial begin
                    fd = $fopen(")") +
                                path + R"(", ")" + row.type + R"(");
                    $write("%0d ", $ftell(fd));
                    $display("%0d", $fgetc(fd));
                    $fclose(fd); // Windows cannot remove an open file
                end
            endmodule
        )";
        CHECK(run_capture(src) == row.printed);
    }
    std::remove(path);
}

// LRM 21.3.4: only a file opened for reading can be read, so there is nothing to
// push a character back onto.
TEST_CASE("$ungetc fails on a file opened for writing only") {
    const char* path = "clotho_ungetc_write_test.txt";
    const std::string src = std::string(R"(
        module m;
            integer fd, code;
            string s;
            initial begin
                fd = $fopen(")") + path + R"(", "w");
                $fwrite(fd, "ab");
                code = $ungetc("X", fd);
                $display("%0d %0d", code, $ftell(fd));
                $fwrite(fd, "c");
                $fclose(fd);
                fd = $fopen(")" + path + R"(", "r");
                code = $fgets(s, fd);
                $display("%s", s);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "-1 2\nabc\n");
    std::remove(path);
}

// LRM 21.3.6: $fflush(0) names no stream and does not flush other streams or clear
// their error status; no-argument $fflush() flushes every open stream.
TEST_CASE("$fflush(0) leaves other streams untouched while $fflush() flushes all") {
    const char* path = "clotho_fflush_zero_test.txt";
    const std::string src = std::string(R"(
        module m;
            integer a, bad, c, n0, n1, n2, n3;
            string s;
            initial begin
                a = $fopen(")") + path + R"(", "w");
                bad = $fopen("/nonexistent/clotho_missing_file", "r");
                c = $fgetc(a);
                n0 = $ferror(a, s);
                $fflush(0);
                n1 = $ferror(a, s);
                $fflush(bad);
                n2 = $ferror(a, s);
                $fflush();
                n3 = $ferror(a, s);
                $display("%0d %0d %0d %0d", n0 != 0, n1 == n0, n2 == n0, n3 == 0);
                $fclose(a);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1 1 1\n");
    std::remove(path);
}

// LRM 6.16: converting a literal or packed vector to string removes every "\0".
TEST_CASE("file names with embedded NUL bytes drop them") {
    const char* short_path = "clotho_nul_a";
    const char* full_path  = "clotho_nul_ab.hex";
    const char* out_path   = "clotho_nul_ab.out";
    const char* mcd_path   = "clotho_nul_ab.mcd";
    write_file(short_path, "11\n");
    write_file(full_path, "22\n");
    std::remove(out_path);
    std::remove(mcd_path);
    const std::string src = R"(
        module m;
            reg [7:0] m1 [0:0], m2 [0:0], m3 [0:0];
            reg [143:0] pv = "clotho_nul_a\000b.hex";
            string s;
            int fd, mcd;
            initial begin
                $readmemh("clotho_nul_a\000b.hex", m1);
                s = "clotho_nul_a\000b.hex";
                $readmemh(s, m2);
                $readmemh(pv, m3);
                $display("%h %h %h", m1[0], m2[0], m3[0]);
                fd = $fopen("clotho_nul_a\000b.hex", "r\000b");
                void'($fgets(s, fd));
                $fclose(fd);
                $display("fopen %s", s);
                $writememh("clotho_nul_a\000b.out", m1);
                mcd = $fopen("clotho_nul_a\000b.mcd");
                $fwrite(mcd, "ok");
                $fclose(mcd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "22 22 22\nfopen 22\n\n");
    CHECK(read_file(out_path).find("22") != std::string::npos);
    CHECK(read_file(mcd_path) == "ok");
    std::remove(short_path);
    std::remove(full_path);
    std::remove(out_path);
    std::remove(mcd_path);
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
                fd = $fopen(")") +
                            path + R"(", "r");
                n = $fscanf(fd, "%d %d %h", a, b, c);
                $display("%0d %0d %0d %0d", n, a, b, c);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 42 -7 255\n");
    std::remove(path);
}

// A width past 32 bits does not wrap to a small one or to none.
TEST_CASE("$sscanf with a field width of more than 32 bits") {
    CHECK(run_capture(R"(
module t;
  int n, a = 0, b = 0;
  initial begin
    n = $sscanf("123 456", "%4294967297d%d", a, b);
    $display("%0d %0d %0d", n, a, b);
  end
endmodule
)") == "2 123 456\n");
}

// LRM Table 21-7, and docs/LRM_NOTES.md note 88 for what it leaves open.
TEST_CASE("$sscanf numeric fields take every character of their set") {
    CHECK(run_capture(R"(
        module m;
            integer n, i, j;
            logic [15:0] h;
            logic [71:0] w;
            bit [15:0] b = '1;
            initial begin
                n = $sscanf("1_000", "%d", i);      $display("%0d %0d", n, i);
                n = $sscanf("_12", "%d", i);        $display("%0d %0d", n, i);
                n = $sscanf("ab_cd", "%h", h);      $display("%0d %h", n, h);
                n = $sscanf("1_0", "%o", h);        $display("%0d %h", n, h);
                n = $sscanf("1_0", "%b", h);        $display("%0d %h", n, h);
                n = $sscanf("1_23", "%3d%d", i, j); $display("%0d %0d %0d", n, i, j);
                n = $sscanf("-12", "%2d%d", i, j);  $display("%0d %0d %0d", n, i, j);
                n = $sscanf("x", "%d", i);          $display("%0d %b", n, i);
                n = $sscanf("Z", "%d", i);          $display("%0d %b", n, i);
                n = $sscanf("?", "%d", w);          $display("%0d %b", n, w);
                n = $sscanf("-z", "%d", i);         $display("%0d %b", n, i);
                n = $sscanf("x", "%d", b);          $display("%0d %b", n, b);
                n = $sscanf("x5", "%d%d", i, j);    $display("%0d %0d %0d", n, i, j);
                n = $sscanf("5x", "%d%d", i, j);    $display("%0d %0d %0d", n, i, j);
                n = $sscanf("+5", "%d", i);         $display("%0d %0d", n, i);
                n = $sscanf("  12", "%1d", i);      $display("%0d %0d", n, i);
                n = $sscanf("18", "%o%d", i, j);    $display("%0d %0d %0d", n, i, j);
                n = $sscanf("12", "%b%d", i, j);    $display("%0d %0d %0d", n, i, j);
                n = $sscanf("1x", "%o", h);         $display("%0d %b", n, h);
                n = $sscanf("10000000000000000000000", "%o", w); $display("%0d %h", n, w);
            end
        endmodule
    )") == "1 1000\n1 12\n1 abcd\n1 0008\n1 0002\n2 12 3\n2 -1 2\n1 " + std::string(32, 'x') + "\n1 " +
             std::string(32, 'z') + "\n1 " + std::string(72, 'z') + "\n1 " + std::string(32, 'x') +
             "\n1 0000000000000000\n2 x 5\n2 5 x\n"
             "1 5\n1 1\n2 1 8\n2 1 2\n1 0000000000001xxx\n1 040000000000000000\n");
}

TEST_CASE("$sscanf of a numeric field with no digit is a matching failure") {
    CHECK(run_capture(R"(
        module m;
            integer n, i;
            initial begin
                i = 7;
                n = $sscanf("_", "%d", i);    $display("%0d %0d", n, i);
                n = $sscanf("-", "%d", i);    $display("%0d %0d", n, i);
                n = $sscanf("_12", "%1d", i); $display("%0d %0d", n, i);
                n = $sscanf("  ", "%d", i);   $display("%0d %0d", n, i);
            end
        endmodule
    )") == "0 7\n0 7\n0 7\n-1 7\n");
}

// LRM 21.3.4.3: "For $sscanf, null characters shall also be considered white space."
TEST_CASE("$sscanf takes a null character as white space") {
    CHECK(run_capture(R"(
        module m;
            integer n, i, j;
            reg [31:0] s = {"1", 8'h00, "2", " "};
            reg [31:0] t = {"a", 8'h00, "b", " "};
            reg [23:0] w = {"1", 8'h00, "A"};
            byte c;
            string u, v;
            initial begin
                n = $sscanf(s, "%d %d", i, j); $display("%0d %0d %0d", n, i, j);
                n = $sscanf(t, "%s%s", u, v);  $display("%0d %s %s", n, u, v);
                n = $sscanf(w, "%d %c", i, c); $display("%0d %0d %c", n, i, c);
            end
        endmodule
    )") == "2 1 2\n2 a b\n2 1 A\n");
}

// LRM 21.3.4.3: "For all descriptors except the character c, white space leading an input field
// is ignored", and Table 21-7 lists % among the descriptors.
TEST_CASE("$sscanf skips white space before a % in the format") {
    CHECK(run_capture(R"(
        module m;
            integer n, a;
            initial begin
                a = 0; n = $sscanf(" %7", "%%%d", a);      $display("%0d %0d", n, a);
                a = 0; n = $sscanf("\t\n\f%7", "%%%d", a); $display("%0d %0d", n, a);
                a = 0; n = $sscanf("%7", "%%%d", a);      $display("%0d %0d", n, a);
                a = 0; n = $sscanf("  x", "%%");          $display("%0d %0d", n, a);
                a = 0; n = $sscanf("  ", "%%%d", a);      $display("%0d %0d", n, a);
            end
        endmodule
    )") == "1 7\n1 7\n1 7\n0 0\n-1 0\n");
}

// LRM 21.3.4.3 a): white space is blanks, tabs, newlines and formfeeds. A vertical tab is none of
// them, so it is a character of the field.
TEST_CASE("$sscanf does not skip a vertical tab as white space") {
    CHECK(run_capture(R"(
        module m;
            integer n, i;
            reg [23:0] s;
            initial begin
                i = 7; n = $sscanf("\v5", "%d", i);    $display("%0d %0d", n, i);
                i = 7; n = $sscanf("\f5", "%d", i);    $display("%0d %0d", n, i);
                i = 7; n = $sscanf("\t\n 5", "%d", i); $display("%0d %0d", n, i);
                i = 7; n = $sscanf(" \v5", "%d", i);   $display("%0d %0d", n, i);
                n = $sscanf("\vab", "%s", s);          $display("%0d %h", n, s);
            end
        endmodule
    )") == "0 7\n1 5\n1 5\n0 7\n1 0b6162\n");
}

// LRM 21.3.4.3: "If the format is exhausted while arguments remain, the excess arguments are ignored."
// A suppressed conversion is no argument, so its position does not count.
TEST_CASE("$sscanf ignores output arguments beyond the conversions") {
    CHECK(run_capture(R"(
        module m;
            integer n, a, b;
            initial begin
                b = 99; n = $sscanf("5 6", "%d", a, b);    $display("%0d %0d %0d", n, a, b);
                b = 99; n = $sscanf("5 6", "%*d%d", a, b); $display("%0d %0d %0d", n, a, b);
                b = 99; n = $sscanf("5 6", "%d%*d", a, b); $display("%0d %0d %0d", n, a, b);
                a = 7; b = 99; n = $sscanf("5", "", a, b); $display("%0d %0d %0d", n, a, b);
            end
        endmodule
    )") == "1 5 99\n1 6 99\n1 5 99\n0 7 99\n");
}

TEST_CASE("$fscanf ignores output arguments beyond the conversions") {
    const char* path = "clotho_fscanf_excess_test.txt";
    write_file(path, "5 6\n");
    const std::string src = std::string(R"(
        module m;
            integer fd, n, a, b;
            initial begin
                fd = $fopen(")") +
                            path + R"(", "r");
                b = 99;
                n = $fscanf(fd, "%d", a, b); $display("%0d %0d %0d", n, a, b);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 5 99\n");
    std::remove(path);
}

// LRM 21.3.4.3: "If there are insufficient arguments for the format, the behavior is undefined",
// so the lowering still refuses fewer output arguments than conversions.
TEST_CASE("$sscanf with fewer output arguments than conversions is refused") {
    const LowerResult r = lower_text(R"(module m; int a, n; initial n = $sscanf("5 6", "%d %d", a); endmodule)");
    CHECK(!r.ok);
    CHECK(r.diagnostic_text().find("$fscanf / $sscanf has 2 conversion(s) but 1 output argument(s)") !=
          std::string::npos);
}

// The offending character is left unread (LRM 21.3.4.3), and a null in a file is no white space.
TEST_CASE("$fscanf leaves the character after a number and reads a null into a token") {
    const char* path = "clotho_fscanf_rest_test.txt";
    write_file(path, std::string("5x a\0b\n", 7));
    const std::string src = std::string(R"(
        module m;
            integer fd, n, i, j;
            reg [23:0] w;
            initial begin
                fd = $fopen(")") +
                            path + R"(", "r");
                n = $fscanf(fd, "%d", i); $display("%0d %0d", n, i);
                n = $fscanf(fd, "%d", j); $display("%0d %0d", n, j);
                n = $fscanf(fd, "%s", w); $display("%0d %h", n, w);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 5\n1 x\n1 610062\n");
    std::remove(path);
}

// docs/LRM_NOTES.md note 64: as wide as its digits need, and every 0 byte is dropped.
TEST_CASE("$sscanf of a long number into a string") {
    const std::string zeros(160, '0');
    const std::string xs(160, 'x');
    CHECK(run_capture("module m; string s; int n; initial begin n = $sscanf(\"" + zeros +
                      "41\", \"%h\", s); $display(\"%0d %0d %s\", n, s.len(), s); n = $sscanf(\"" + xs +
                      "\", \"%h\", s); $display(\"%0d %0d\", n, s.len()); "
                      "n = $sscanf(\"-9999999999999999999\", \"%d\", s); $display(\"%0d %0d\", n, s.len()); "
                      "end endmodule") == "1 1 A\n1 0\n1 8\n");
}

// LRM 21.4: an address is a hexadecimal number, in which `_` is ignored (5.7.1).
TEST_CASE("$readmemh ignores an underscore in an address and in a number") {
    const char* path = "clotho_readmem_underscore_test.txt";
    write_file(path, "@1_0 a_b\n");
    const std::string src = std::string(R"(
        module m;
            logic [7:0] mem [0:31];
            initial begin
                $readmemh(")") +
                            path + R"(", mem);
                $display("%h %h %h", mem[1], mem[16], mem[17]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx ab xx\n");
    std::remove(path);
}

// LRM 21.4: $readmem files allow x, X, z, Z and _, not ?. Scan functions keep ? (Table 21-7).
TEST_CASE("$readmem rejects ? as a digit while $sscanf accepts it") {
    write_file("clotho_readmem_q1.hex", "11 1? 33\n");
    write_file("clotho_readmem_q2.hex", "11 ?1 33\n");
    write_file("clotho_readmem_q3.bin", "00000001 0000001? 00000010\n");
    write_file("clotho_readmem_q4.hex", "1x 1X 1z 1Z 1_2\n");
    std::string design = R"(
        module m;
            logic [7:0] a [0:2] = '{default: 8'hee};
            logic [7:0] b [0:2] = '{default: 8'hee};
            logic [7:0] c [0:2] = '{default: 8'hee};
            logic [7:0] ok [0:4];
            logic [7:0] sh, sb;
            initial begin
                $readmemh("@Q1@", a);
                $readmemh("@Q2@", b);
                $readmemb("@Q3@", c);
                $readmemh("@Q4@", ok);
                void'($sscanf("1?", "%h", sh));
                void'($sscanf("1?", "%b", sb));
                $display("a %h %h %h", a[0], a[1], a[2]);
                $display("b %h %h %h", b[0], b[1], b[2]);
                $display("c %h %h %h", c[0], c[1], c[2]);
                $display("ok %h %h %h %h %h", ok[0], ok[1], ok[2], ok[3], ok[4]);
                $display("scan %h %b", sh, sb);
            end
        endmodule
    )";
    for (int k = 1; k <= 4; ++k) {
        const char* ext = k == 3 ? ".bin" : ".hex";
        design = with_path(design, "@Q" + std::to_string(k) + "@", "clotho_readmem_q" + std::to_string(k) + ext);
    }
    CHECK(run_capture(design) == "a 11 ee ee\n"
                                 "b 11 ee ee\n"
                                 "c 01 ee ee\n"
                                 "ok 1x 1x 1z 1z 12\n"
                                 "scan 1z 0000001z\n");
    const std::string err = run_capture_stderr(design);
    CHECK(count_substr(err, "which is no number, address or comment") == 3);
    for (int k = 1; k <= 4; ++k) {
        const char* ext = k == 3 ? ".bin" : ".hex";
        std::remove(("clotho_readmem_q" + std::to_string(k) + ext).c_str());
    }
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

// LRM 21.3.4.3 lists integral, string, real and array-of-byte targets.
TEST_CASE("a scan destination that holds neither a number nor text is rejected") {
    for (const char* target : { "C t;", "event t;", "chandle t;", "virtual I t;", "mailbox #(int) t;", "CG t;" }) {
        for (const char* call : { "$sscanf(\"1\", \"%d\", t)", "$fscanf(1, \"%s\", t)" }) {
            CAPTURE(target);
            CAPTURE(call);
            const LowerResult r =
              lower_text(std::string("interface I; endinterface module m; class C; endclass covergroup CG; endgroup ") +
                         target + " int n; initial n = " + call + "; endmodule");
            CHECK_FALSE(r.ok);
            CHECK(r.diagnostic_text().find("$fscanf / $sscanf shall not read into a variable of type '") !=
                  std::string::npos);
        }
    }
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

// LRM 21.3.4.4: start and count are ignored when $fread loads an integral variable.
TEST_CASE("$fread into an integral variable ignores start and count") {
    const char* path = "clotho_fread_integral_args_test.bin";
    write_file(path, std::string("ABCDEFGH", 8));
    const std::string src = std::string(R"(
        module m;
            integer fd, a, b, c, d, sx;
            logic [15:0] v;
            logic [15:0] w;
            initial begin
                fd = $fopen(")") + path + R"(", "rb");
                a = $fread(v, fd, 2, 1);
                b = $fread(w, fd, 99);
                $display("%0d %h %0d %h", a, v, b, w);
                c = $fread(v, fd, , 1);
                d = $fread(w, fd, sx, 0);
                $display("%0d %h %0d %h", c, v, d, w);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 4142 2 4344\n2 4546 2 4748\n");
    std::remove(path);
}

// LRM 21.3.4.4: $fread(mem, fd, , count) leaves start omitted and begins at the lowest address.
TEST_CASE("$fread accepts omitted start and count arguments") {
    const char* path = "clotho_fread_empty_args_test.bin";
    write_file(path, std::string("ABCDEFGH", 8));
    const std::string src = std::string(R"(
        module m;
            integer fd, a, b, c, d, e;
            logic [7:0] up [0:3];
            logic [7:0] off [5:2];
            logic [7:0] dyn [];
            logic [7:0] aa [int];
            initial begin
                up = '{default: "."};
                off = '{default: "."};
                dyn = '{".", ".", "."};
                fd = $fopen(")") + path + R"(", "rb");
                a = $fread(up, fd, , 1);
                b = $fread(off, fd, , 2);
                c = $fread(dyn, fd, , 1);
                d = $fread(aa, fd, , 1);
                e = $fread(up, fd, 2);
                $display("%0d %c%c%c%c | %0d %c%c%c%c | %0d %c%c%c | %0d %c | %0d",
                         a, up[0], up[1], up[2], up[3],
                         b, off[2], off[3], off[4], off[5],
                         c, dyn[0], dyn[1], dyn[2],
                         d, aa[0], e);
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 A.FG | 2 BC.. | 1 D.. | 1 E | 2\n");
    std::remove(path);
}

// docs/LRM_NOTES.md note 55: an x or z bit in $fread's start names no element (loads nothing,
// returns 0, leaves the file position unmoved); an x or z bit in count reads as 0.
TEST_CASE("$fread with an x or z start or count loads nothing") {
    const char* path = "clotho_fread_xz_test.bin";
    write_file(path, std::string("ABCD", 4));
    const std::string src = std::string(R"(
        module m;
            integer fd, a, b, c, d, e, f, g;
            logic [7:0] mem [0:1];
            logic [7:0] aa [int];
            logic [3:0] sx, sz, px, pz;
            initial begin
                mem = '{default: "."};
                sx = 4'bxxxx;
                sz = 4'bzzzz;
                px = 4'b001x;
                pz = 4'b001z;
                fd = $fopen(")") + path + R"(", "rb");
                a = $fread(mem, fd, sx);
                b = $fread(mem, fd, sz);
                c = $fread(mem, fd, px);
                d = $fread(mem, fd, pz);
                e = $fread(aa, fd, sx);
                f = $fread(mem, fd, 0, px);
                g = $fread(mem, fd, 0, pz);
                $display("%0d %0d %0d %0d %0d %0d %0d %c%c %0d %c",
                         a, b, c, d, e, f, g, mem[0], mem[1], aa.num(), $fgetc(fd));
                $fclose(fd);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 0 0 0 0 0 0 .. 0 A\n");
    CHECK(run_capture_stderr(src).empty());
    std::remove(path);
}

// LRM 21.3.1 and 21.3.5: STDOUT, STDERR, and append-mode files cannot have earlier
// output overwritten after $rewind or $fseek.
TEST_CASE("$rewind on STDOUT, STDERR, and append files preserves earlier output") {
    constexpr std::string_view stdout_src = R"(
        module m;
            integer c;
            initial begin
                $fwrite(32'h8000_0001, "first\n");
                c = $rewind(32'h8000_0001);
                $fwrite(32'h8000_0001, "second\n");
                c = $rewind(32'h8000_0001);
                $display("disp1");
                c = $rewind(32'h8000_0001);
                $display("disp2");
                c = $fseek(32'h8000_0001, 0, 0);
                $fwrite(1, "mcd\n");
                $fwrite(32'h8000_0002, "err1\n");
                c = $rewind(32'h8000_0002);
                $fwrite(32'h8000_0002, "err2\n");
            end
        endmodule
    )";
    const LowerResult r = lower_text(stdout_src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* out_tmp = std::tmpfile();
    std::FILE* err_tmp = std::tmpfile();
    REQUIRE(out_tmp != nullptr);
    REQUIRE(err_tmp != nullptr);
    std::fflush(stdout);
    std::fflush(stderr);
    const int saved_out = dup(fileno(stdout));
    const int saved_err = dup(fileno(stderr));
    dup2(fileno(out_tmp), fileno(stdout));
    dup2(fileno(err_tmp), fileno(stderr));

    ir::run_jit(*r.module);

    std::fflush(stdout);
    std::fflush(stderr);
    dup2(saved_out, fileno(stdout));
    dup2(saved_err, fileno(stderr));
    close(saved_out);
    close(saved_err);

    auto slurp = [](std::FILE* f) {
        std::rewind(f);
        std::string s;
        char        buf[256];
        size_t      n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
            s.append(buf, n);
        }
        std::fclose(f);
        return s;
    };
    CHECK(slurp(out_tmp) == "first\nsecond\ndisp1\ndisp2\nmcd\n");
    CHECK(slurp(err_tmp) == "err1\nerr2\n");

    const char* path = "clotho_rewind_append_test.txt";
    for (const char* mode : { "a", "ab", "a+", "a+b", "ab+" }) {
        CAPTURE(mode);
        std::remove(path);
        const std::string src = std::string(R"(
            module m;
                integer fd, c;
                initial begin
                    fd = $fopen(")") +
                                path + R"(", ")" + mode + R"(");
                    $fwrite(fd, "first\n");
                    c = $rewind(fd);
                    $fwrite(fd, "XX\n");
                    $fclose(fd);
                end
            endmodule
        )";
        CHECK(run_capture(src).empty());
        CHECK(read_file(path) == "first\nXX\n");
    }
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
    CHECK(raw.find("%logic.4 = type <{ i8, i4 }>") != std::string::npos);
    CHECK(raw.find("%logic.nz.4 = type <{ i8 }>") != std::string::npos);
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
    CHECK(text.find("%logic.4 = type <{ i8, i4 }>") != std::string::npos);
    CHECK(text.find(".nz.") == std::string::npos);
    // A 2-state signal has no z word to keep.
    CHECK(text.find("%bit.4 = type <{ i4 }>") != std::string::npos);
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

// -- Real (floating-point) backend tests --
//
// The frontend does not lower real expressions yet, so these build the process
// IR by hand and observe results through integer $display of converted values.

namespace {

// JIT-run a hand-built module and capture its stdout.
std::string run_module(ir::Module& m) {
    return test::capture_stdout([&] { ir::run_jit(m); });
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
        const ir::Place sig  = b.signal(r, kLoc);
        const ir::Index load = b.load(sig, kLoc);
        display_int(b, b.float_cvt(ir::Inst::Tag::FtoI, load, i32, kLoc));
        m.add_process(
          ir::Process{ .activation = ir::Activation::Always, .wait_events = { { r, ir::Edge::Any } }, .span = { kLoc, kLoc }, .ir = b.finish() });
    }

    // Driver: default is 0.0 (2-state zero pattern), then blocking-store 2.25,
    // then NBA-store 4.5 (commits after the active drain and wakes the watcher).
    {
        ir::Builder     b(m);
        const auto      real = [&](double v) { return b.constant(m.pool.put_real(m.pool.real_type, v), kLoc); };
        const ir::Place sig  = b.signal(r, kLoc);
        const ir::Index ld0  = b.load(sig, kLoc);
        display_int(b, b.float_cvt(ir::Inst::Tag::FtoI, ld0, i32, kLoc)); // 0 (default 0.0)
        b.store(sig, real(2.25), kLoc);                                   // wakes watcher: 2
        b.store_nb(sig, real(4.5), kLoc);                                 // commits later: 5 (4.5 rounds)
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
    constexpr std::string_view delayed = R"(
        module top;
            reg clk = 0;
            reg [7:0] x = 0, y = 0;
            always @(posedge clk) x <= x + 8'd1;
            always @(posedge clk) begin #1 y <= y + 8'd1; end
        endmodule
    )";
    CHECK(count_substr(emit(delayed), ".f2") == 0);
    // Two processes share @(a or b). The second blocking-writes b, which is on
    // that list: fused, the first would not be woken by it.
    const auto shared = [](std::string_view body) {
        return std::string(R"(
            module top;
                reg [7:0] a = 0, b = 0, x = 0, y = 0;
                function void f(); b = a; endfunction
                function void g(); y = a; endfunction
                always @(a or b) x = a;
                always @(a or b) )") +
               std::string(body) + R"(
                initial begin #1 a = 1; b = 2; #1 $display(x, y, b); end
            endmodule
        )";
    };
    for (const bool thunk : { true, false }) {
        CHECK(count_substr(emit(shared("y = a;"), { .thunk = thunk }), ".f2") > 0);
        CHECK(count_substr(emit(shared("g();"), { .thunk = thunk }), ".f2") > 0);
        CHECK(count_substr(emit(shared("b = a;"), { .thunk = thunk }), ".f2") == 0);
        CHECK(count_substr(emit(shared("f();"), { .thunk = thunk }), ".f2") == 0);
    }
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

// The twins below are one specialization each (the same body, ports apart), so
// their code is compiled once and each instance runs it with its own record.
// Which instance a call lands in is data the record holds, never code.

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
    package pk;
        function automatic int twice(int v); return 2 * v; endfunction
        class Counter; int n; function void bump(); n++; endfunction endclass
    endpackage
    module child(input logic clk, output logic [7:0] q);
        always_ff @(posedge clk) q <= q + 1;
    endmodule
    module top;
        logic clk = 0;
        logic [7:0] q;
        pk::Counter n = new;
        child c(.clk(clk), .q(q));
        initial begin #1 clk = 1; n.bump(); #1 $display("%0d %0d", q, pk::twice(n.n)); end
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

// The backend decides its refusals on the IR, before it emits code, so it has to tell from the
// IR which storage a place has and which instruction uses it. `body` is on line 2, and the
// refusal is expected where `refused: ` stands in it.
// TODO: each of these designs is legal. Replace a case when Clotho supports it.
TEST_CASE("a design the backend refuses is reported where it is refused") {
    constexpr std::string_view slice = "aggregate-element unpacked-array slice not supported [E0006]";
    constexpr std::string_view mem   = "$readmem target is an array of dynamic arrays, queues or associative "
                                       "arrays, which is not supported [E0010]";
    struct Refused {
        std::string_view body;
        std::string_view message;
        std::string_view before = ""; // what precedes the module
    };
    constexpr Refused designs[] = {
        // A DPI open array over a slice of a struct member, for each direction.
        { "import \"DPI-C\" function void f(input int y[]); struct { int a[4]; } s[2]; "
          "initial refused: f(s[1].a[1:2]);",
          slice },
        { "import \"DPI-C\" function void f(output int y[]); struct { int a[4]; } s; initial refused: f(s.a[1:2]);",
          slice },
        { "import \"DPI-C\" function void f(inout int y[]); struct { int a[4]; } s; initial refused: f(s.a[1:2]);",
          slice },
        // A formal of a subroutine, an element of a container, a property of an object and a
        // member of a virtual interface.
        { "int a[4], b[2]; function void g(int y[4]); b = refused: y[1:2]; endfunction initial g(a);", slice },
        { "int d[][4], b[2]; initial begin b = refused: d[0][1:2]; $display(b[0]); end", slice },
        { "class C; int a[4]; endclass C c = new; int b[2]; initial b = refused: c.a[1:2];", slice },
        { "I i(); virtual I v = i; int b[2]; initial b = refused: v.s.a[1:2];",
          slice,
          "interface I; struct { int a[4]; } s; endinterface " },
        // A slice as a source after other code, a target, an operand and an argument.
        { "struct { int a[4]; } s; int b[2]; initial begin $display(\"ran\"); b = refused: s.a[1:2]; end", slice },
        { "struct { int a[4]; } s; int b[2]; initial begin refused: s.a[1:2] = b; $display(s.a[1]); end", slice },
        { "struct { int a[4]; } s; int b[2]; initial begin refused: s.a[1:2] <= b; #1 $display(s.a[1]); end", slice },
        { "struct { int a[4]; } s; int b[2]; initial if (refused: s.a[1:2] == b) $display(1);", slice },
        { "struct { int a[4]; } s; initial $display(\"%p\", refused: s.a[1:2]);", slice },
        { "import \"DPI-C\" function void f(input logic [31:0] y[]); logic [31:0] q[$]; initial refused: f(q);",
          "DPI open-array over a queue supports only byte/shortint/int/longint elements so far [E0012]" },
        { "int a[4][]; initial refused: $readmemh(\"n\", a);", mem },
        { "int a[int][]; int n; initial n = refused: $fread(a, 0);",
          "$fread target is an array of dynamic arrays, queues or associative arrays, which is not supported [E0010]" },
        { "int a[2][2]; initial begin refused: $dumpvars(0, m); end",
          "VCD dump of multidimensional array 'a' is not supported [E0008]" },
    };
    constexpr std::string_view marker = "refused: ";
    for (const Refused& d : designs) {
        CAPTURE(d.body);
        std::string  body(d.body);
        const size_t at = body.find(marker);
        body.erase(at, marker.size());
        check_backend_rejected(std::string(d.before) + "module m;\n" + body + "\nendmodule\n",
                               "source:2:" + std::to_string(at + 1) + ": error: " + std::string(d.message) + "\n");
    }
}

// LRM 7.4.5, 21.2.1.6. A slice of an array that no struct or container holds is not refused.
TEST_CASE("%p prints a slice of an array") {
    std::string pattern;
    for (const char c : run_capture("module m; int a[4] = '{1, 2, 3, 4}; "
                                    "initial $display(\"%p\", a[1:2]); endmodule")) {
        if (c != ' ' && c != '\n') {
            pattern += c;
        }
    }
    CHECK((pattern == "'{2,3}" || pattern == "'{1:2,2:3}"));
}

// The values of a solve reach the generated code as results of calls. An address of a frame
// variable handed to the runtime keeps LLVM from splitting up the frame of randomize(), and the
// compile time of a class then grows faster than the number of its rand variables.
TEST_CASE("the assignment of solved values keeps no frame in randomize()") {
    const std::string ll = emit(R"(
        module top;
            class C; rand bit [7:0] x, y; rand bit [7:0] a[2]; constraint k { x < 100; a[0] < x; } endclass
            initial begin automatic C c = new; void'(c.randomize()); end
        endmodule
    )",
                                {});
    CHECK(ll.find("C.randomize") != std::string::npos);
    CHECK(ll.find("alloca %top.fn.C.randomize.frame") == std::string::npos);
}
