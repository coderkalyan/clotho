// Bit/part-select on a concatenation rvalue (LRM 11.4.12) and an output port
// connected to a concatenation target `.o({a,b})` (LRM 23.3.3). iverilog 13
// cannot parse a select applied directly to a concatenation, so the select
// values were cross-checked against verilator 5.048 (direct form) and against
// iverilog on the temp-wire equivalent (`c = {a,b}; c[7:0]`); both agree. The
// port destructure was verified against iverilog directly.

#include <doctest/doctest.h>

#include <cstdint>
#include <cstdio>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"
#include "ir/LlvmBackend.h"

#include <llvm/Support/raw_ostream.h>

using namespace clotho;

namespace {

LowerResult lower_ok(std::string_view src) {
    LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    return r;
}

std::string run_capture(std::string_view source) {
    const LowerResult r = lower_ok(source);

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

TEST_CASE("bit and part select on a concatenation rvalue") {
    // {a,b} = 1010_0101. Part-selects, a constant bit-select, a runtime
    // bit-select, and the replication form {2{a}} = 1010_1010.
    const std::string out = run_capture(R"(
        module m;
            logic [3:0] a = 4'hA;
            logic [3:0] b = 4'h5;
            logic [1:0] i = 2'd2;
            initial begin
                $display("%b", {a,b}[7:0]);
                $display("%b", {a,b}[3:0]);
                $display("%b", {a,b}[7:4]);
                $display("%b", {a,b}[3]);
                $display("%b", {a,b}[4]);
                $display("%b", {a,b}[7]);
                $display("%b", {a,b}[i]);
                $display("%b", {2{a}}[5]);
                $display("%b", {2{a}}[3:0]);
            end
        endmodule
    )");
    CHECK(out == "10100101\n0101\n1010\n0\n0\n1\n1\n1\n1010\n");
}

TEST_CASE("output port connected to a concatenation target") {
    // sub drives 8'hC3; the parent scatters it MSB-first: x = C, y = 3.
    const std::string out = run_capture(R"(
        module sub(output [7:0] o);
            assign o = 8'hC3;
        endmodule
        module m;
            logic [3:0] x, y;
            sub s(.o({x, y}));
            initial begin
                #1;
                $display("%b %b", x, y);
            end
        endmodule
    )");
    CHECK(out == "1100 0011\n");
}

TEST_CASE("output port to a concatenation of differing widths") {
    // A 12-bit output scattered into a 4-bit and an 8-bit target.
    const std::string out = run_capture(R"(
        module sub(output [11:0] o);
            assign o = 12'hABC;
        endmodule
        module m;
            logic [3:0]  hi;
            logic [7:0]  lo;
            sub s(.o({hi, lo}));
            initial begin
                #1;
                $display("%h %h", hi, lo);
            end
        endmodule
    )");
    CHECK(out == "a bc\n");
}

// An output port assigns to the connected expression "using the same rules as an
// assignment" (LRM 23.3.3.8), and the sign attribute does not cross the
// hierarchy, so what extends a port value narrower than its connection is the
// port's own signedness (LRM 10.7): a signed port is sign-extended, an unsigned
// one zero-extended, an x sign bit stays x. The connection may be a net, a
// variable or a concatenation target. Expected values from the LRM; iverilog 13
// prints the same.
TEST_CASE("a signed output port sign-extends into a wider connection") {
    const std::string out = run_capture(R"(
        module s_neg(output signed [3:0] o);
            assign o = -4'sd1;
        endmodule
        module s_pos(output signed [3:0] o);
            assign o = 4'sd5;
        endmodule
        module s_x(output signed [3:0] o);
            assign o = 4'bx01;
        endmodule
        module u_neg(output [3:0] o);
            assign o = 4'b1111;
        endmodule
        module s_var(output logic signed [3:0] o);
            initial o = -4'sd2;
        endmodule
        module s_cat(output signed [3:0] o);
            assign o = -4'sd3;
        endmodule
        module top;
            wire  [7:0] w1, w2, w3, w4, w5;
            wire  [1:0] hi;
            wire  [5:0] lo;
            logic [7:0] v6;
            s_neg u1(w1);
            s_pos u2(w2);
            s_x   u3(w3);
            u_neg u4(w4);
            s_var u5(w5);
            s_cat u6({hi, lo});
            s_var u7(v6);
            initial #1 $display("%b %b %b %b %b %b %b %b", w1, w2, w3, w4, w5, hi, lo, v6);
        endmodule
    )");
    CHECK(out == "11111111 00000101 xxxxxx01 00001111 11111110 11 111101 11111110\n");
}

// The sign of an INPUT port's value is the connected expression's (the same
// 23.3.3.8 rule, with the port as the assignment's left-hand side), so the
// signedness of the port does not matter. This direction was already right.
TEST_CASE("an input port extends its value by the connected expression's sign") {
    const std::string out = run_capture(R"(
        module in_s(input signed [7:0] i);
        endmodule
        module in_u(input [7:0] i);
        endmodule
        module top;
            reg signed [3:0] rs = -4'sd2;
            reg        [3:0] ru = 4'b1110;
            in_s a(rs);
            in_s b(ru);
            in_u c(rs);
            in_u d(ru);
            initial #1 $display("%b %b %b %b", a.i, b.i, c.i, d.i);
        endmodule
    )");
    CHECK(out == "11111110 00001110 11111110 00001110\n");
}

// slang wraps the port in the implicit conversion to the connection's type, which
// is also what carries a real <-> integral change (LRM 6.12.1): a real rounds
// half away from zero into an integral connection, an integral port converts into
// a real variable by its own sign. The real port used to reach the backend as a
// resize of a real value, an internal error.
TEST_CASE("an output port converts between real and integral connections") {
    const std::string out = run_capture(R"(
        module r_out(output real r);
            initial r = 2.5;
        endmodule
        module r_neg(output real r);
            initial r = -2.5;
        endmodule
        module s_to_real(output signed [7:0] o);
            assign o = -8'sd2;
        endmodule
        module u_to_real(output [7:0] o);
            assign o = 8'd254;
        endmodule
        module top;
            wire [7:0] wr, wn;
            real rr, ru;
            r_out u1(wr);
            r_neg u2(wn);
            s_to_real u3(rr);
            u_to_real u4(ru);
            initial #1 $display("%0d %0d %0.1f %0.1f", wr, $signed(wn), rr, ru);
        endmodule
    )");
    CHECK(out == "3 -3 -2.0 254.0\n");
}

// A non-ANSI port reference with a constant select (`module m(arg[3:2])`, LRM
// 23.2.2.1: "a bit-select of a vector declared within the module", "a
// part-select") is those bits of the declared port and nothing else: the
// connection drives (input) or reads (output) them alone, the rest of the net is
// not part of the port. Two ports may split one vector, and an explicitly named
// port takes the same select. Expected values from the LRM; iverilog 13 prints
// the same.
TEST_CASE("a non-ANSI port reference with a select connects only those bits") {
    const std::string out = run_capture(R"(
        module p_part(arg[3:2]);
            input [3:0] arg;
        endmodule
        module p_bit(arg[1]);
            input [2:0] arg;
        endmodule
        module p_expl(.x(o[3:2]));
            input [3:0] o;
        endmodule
        module p_two(arg[3:2], arg[1:0]);
            input [3:0] arg;
        endmodule
        module p_out(o[3:2]);
            output [3:0] o;
            assign o = 4'b1001;
        endmodule
        module p_outv(r[2:1]);
            output reg [3:0] r;
            initial r = 4'b0100;
        endmodule
        module p_mix(arg[3:2]);
            input [3:0] arg;
            assign arg[1:0] = 2'b01;
        endmodule
        module top;
            reg  [1:0] a = 2'b10;
            reg        b = 1'b1;
            reg  [1:0] c = 2'b01;
            wire [1:0] wo;
            wire [3:0] wo4;
            wire [1:0] wv;
            p_part u1(a);
            p_bit  u2(b);
            p_expl u3(.x(a));
            p_two  u4(a, c);
            p_out  u5(wo);
            p_out  u6(wo4);
            p_outv u7(wv);
            p_mix  u8(a);
            initial #1 $display("%b %b %b %b %b %b %b %b", u1.arg, u2.arg, u3.o, u4.arg, wo, wo4, wv, u8.arg);
        endmodule
    )");
    CHECK(out == "10zz z1z 10zz 1001 10 0010 10 1001\n");
}

// The select port's bits drive the net like any other partial driver, so they
// resolve against another driver of the same bits (here a hierarchical `assign`
// from the parent; one made by the module itself is a port coercion, LRM 23.3.3.1):
// the connection (1z) and the assign (z1) fold to 11, and the bits no driver reaches
// stay z.
TEST_CASE("a select port resolves against another driver of the same bits") {
    const std::string out = run_capture(R"(
        module p_res(arg[1:0]);
            input [3:0] arg;
        endmodule
        module top;
            reg [1:0] a = 2'b1z;
            p_res u(a);
            assign u.arg[1:0] = 2'bz1;
            initial #1 $display("%b", u.arg);
        endmodule
    )");
    CHECK(out == "zz11\n");
}

// The initializer of a variable output port belongs to the declared variable (LRM
// 23.2.2.2, A.2.3 list_of_variable_port_identifiers; applied before any procedure
// starts, 6.8), whatever select of it the port names. slang binds it to the port's
// own type, the select's, so it has to be bound to the variable again. Expected
// values from iverilog 13.
TEST_CASE("a variable's initializer holds when its port is a select of it") {
    const std::string out = run_capture(R"(
        module m(x[3:2]); output reg [3:0] x = 4'b1001; endmodule
        module m_bit(b[0]); output reg [7:0] b = 8'hA5; endmodule
        module m_int(i[7:0]); output int i = 32'h12345678; endmodule
        module m_two(x[3:2], x); output reg [3:0] x = 4'b1001; endmodule
        module top;
            wire [1:0] w; wire wb; wire [7:0] wi; wire [1:0] hi; wire [3:0] all;
            m u(w); m_bit v(wb); m_int t(wi); m_two s(hi, all);
            initial #1 $display("w=%b u.x=%b wb=%b v.b=%h wi=%h t.i=%h hi=%b all=%b s.x=%b",
                                w, u.x, wb, v.b, wi, t.i, hi, all, s.x);
        endmodule
    )");
    CHECK(out == "w=10 u.x=1001 wb=1 v.b=a5 wi=78 t.i=12345678 hi=10 all=1001 s.x=1001\n");
}

// Select ports naming an element of an unpacked array: the port is that element, in
// both directions, and two ports may split one array. iverilog rejects this port
// form, so the values are derived from LRM 23.2.2.1 (a select of a vector declared
// in the module).
TEST_CASE("a non-ANSI port that is an element of an unpacked array") {
    const std::string out = run_capture(R"(
        module m_in(a[1]);
            input [3:0] a [0:3];
        endmodule
        module m_out(a[2]);
            output [3:0] a [0:3];
            assign a[2] = 4'b1010;
        endmodule
        module m_outv(r[3]);
            output reg [3:0] r [0:3];
            initial r[3] = 4'b0110;
        endmodule
        module m_two(a[0], a[3]);
            input [3:0] a [0:3];
        endmodule
        module top;
            reg  [3:0] s = 4'b1100;
            reg  [3:0] t = 4'b0011;
            wire [3:0] o1, o2;
            m_in   u1(s);
            m_out  u2(o1);
            m_outv u3(o2);
            m_two  u4(s, t);
            initial #1 $display("%b %b %b %b %b", u1.a[1], o1, o2, u4.a[0], u4.a[3]);
        endmodule
    )");
    CHECK(out == "1100 1010 0110 1100 0011\n");
}

// The resolved-parent-net output copy extends by the port's sign too (LRM 10.7,
// 23.3.3.8): two signed outputs and a `z` driver on one net, whole and by select.
TEST_CASE("a signed output port sign-extends onto a multiply driven net") {
    const std::string out = run_capture(R"(
        module s_neg(output signed [3:0] o);
            assign o = -4'sd1;
        endmodule
        module top;
            wire [7:0] w;
            s_neg u1(w);
            s_neg u2(w);
            wire [7:0] w2;
            s_neg u3(w2[7:0]);
            assign w2 = 8'bzzzzzzzz;
            initial #1 $display("w=%b w2=%b", w, w2);
        endmodule
    )");
    CHECK(out == "w=11111111 w2=11111111\n");
}

// The initializer of a select port whose variable is declared apart from the port
// (`output x = 4'b1001;` then `reg [3:0] x;`) is on the port declaration, not on the
// variable's own declarator, and initializes the variable, sized by it: `~4'b0` is
// 8 bits wide in a byte. iverilog 13 rejects this form ("Incomplete port
// declarations cannot be initialized"), so the expectation is the inline form's,
// which it accepts (the test above), with LRM 6.8 and 23.2.2.1.
TEST_CASE("an initializer on a select port of a separately declared variable") {
    const std::string out = run_capture(R"(
        module m(x[3:2]);
            output x = 4'b1001;
            reg [3:0] x;
        endmodule
        module m_bit(b[0]);
            output b = 8'hA5;
            reg [7:0] b;
        endmodule
        module m_wide(x[1:0]);
            output x = ~4'b0;
            reg [7:0] x;
        endmodule
        module top;
            wire [1:0] w; wire wb; wire [1:0] ww;
            m u(w); m_bit v(wb); m_wide t(ww);
            initial #1 $display("w=%b u.x=%b wb=%b v.b=%h ww=%b t.x=%h", w, u.x, wb, v.b, ww, t.x);
        endmodule
    )");
    CHECK(out == "w=10 u.x=1001 wb=1 v.b=a5 ww=11 t.x=ff\n");
}


// Replication is a sign
// extension (one bit), one multiply by a repeating constant (a part of up to a word) or
// a doubling (a wider part). Expected text is what the shift-and-OR chains these shapes
// replaced printed (identical over 107 random designs, see the commit message).
TEST_CASE("replication: values at every shape, in a concatenation") {
    const std::string out = run_capture(R"(
        module m;
            logic [7:0] a; bit [7:0] b; logic [199:0] big; logic [1023:0] huge;
            logic [31:0] r4; logic [47:0] r8; logic [11:0] cc; logic [39:0] r5; bit [99:0] w100;
            bit [299:0] wide; bit [199:0] part;
            initial begin
                a = 8'b1x0z_1010; b = 8'hA5;
                r4 = {4{a}};                          $display("%b", r4);
                r8 = {2{b, 4'b1x0z, 4'd3}};           $display("%b", r8);
                $display("%b", {5{a[3:0]}});
                $display("%b", {8{a[7]}});
                big = {25{b}};                        $display("%h", big);
                huge = {{64{b}}, {64{b}}};            $display("%b", huge == {128{b}});
                cc = {a[7:4], {0{b}}, b[3:0], 4'b0};  $display("%b", cc);
                r5 = {b, 3'bx01, a[3:0], b[6:0], 1'b1, 9'd0}; $display("%b", r5);
                w100 = {10{b[4:0], b[7:3]}};          $display("%h", w100);
                $display("%h", {100{b[0]}} + {3{b[6:0]}});
                // A part wider than a word, a count that is not a power of two.
                part = {3{66'h2_dead_beef_cafe_f00d}};  $display("%h", part);
                wide = {5{60'h123456789abcdef}};        $display("%h", wide);
            end
        endmodule
    )");
    CHECK(out ==
          "1x0z10101x0z10101x0z10101x0z1010\n"
          "0000000000000000101001011x0z0011101001011x0z0011\n"
          "10101010101010101010\n"
          "11111111\n"
          "a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5\n"
          "1\n"
          "1x0z01010000\n"
          "0000000010100101x01101001001011000000000\n"
          "2d0b42d0b42d0b42d0b42d0b4\n"
          "00000000000000000000952a4\n"
          "2deadbeefcafef00db7ab6fbbf2bfbc036deadbeefcafef00d\n"
          "123456789abcdef123456789abcdef123456789abcdef123456789abcdef123456789abcdef\n");
}

TEST_CASE("replication code shapes") {
    const auto ir = [](std::string_view decl, std::string_view expr) {
        const LowerResult r = lower_text("module m(input " + std::string(decl) + " output " + std::string(expr) + "endmodule\n");
        REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
        std::string              text;
        llvm::raw_string_ostream os(text);
        REQUIRE(ir::emit_llvm(*r.module, os, { .lower_coro = false }));
        return text;
    };
    // One bit replicated: a sign extension.
    CHECK(ir("bit a,", "bit [31:0] y); assign y = {32{a}};\n").find("sext i1") != std::string::npos);
    // A part of up to a word: one multiply by the repeating constant 0x01010101.
    const std::string mul = ir("bit [7:0] a,", "bit [255:0] y); assign y = {32{a}};\n");
    CHECK(mul.find("mul i256") != std::string::npos);
    // A wider part: doubling shifts, no multiply.
    const std::string dbl = ir("bit [99:0] a,", "bit [799:0] y); assign y = {8{a}};\n");
    CHECK(dbl.find("mul i800") == std::string::npos);
    for (const char* shift : { "shl i800 ", ", 100", ", 200", ", 400" }) {
        CHECK(dbl.find(shift) != std::string::npos);
    }
}

namespace {

// A generated concatenation: the operands' bits, most significant first, and whether each is 4-state.
struct CatPart {
    std::string bits;
    bool        four = false;
};

// Unoptimized LLVM IR: the shapes below are what the backend writes, which the optimizer is free to
// rewrite.
std::string emit_raw(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    std::string              text;
    llvm::raw_string_ostream os(text);
    REQUIRE(ir::emit_llvm(*r.module, os, { .lower_coro = false }));
    return text;
}

// How many shifts in `ir` are of more than `bits` bits.
size_t shifts_wider_than(const std::string& ir, unsigned bits) {
    static const std::regex shl(R"(\bshl (?:nuw )?(?:nsw )?i(\d+) )");
    size_t                  n = 0;
    for (auto it = std::sregex_iterator(ir.begin(), ir.end(), shl); it != std::sregex_iterator(); ++it) {
        n += std::stoul((*it)[1]) > bits ? 1 : 0;
    }
    return n;
}

// `name[0], name[1], ..., name[n-1]`: the n bits of a vector, as the operands of a concatenation that
// reverses it.
std::string selects(std::string_view name, size_t n) {
    std::string ops;
    for (size_t k = 0; k < n; ++k) {
        ops += (k != 0 ? ", " : "") + std::string(name) + "[" + std::to_string(k) + "]";
    }
    return ops;
}

std::string reversed_by_concat(std::string_view decl, size_t n) {
    const std::string range = " [" + std::to_string(n - 1) + ":0] ";
    return "module m(input " + std::string(decl) + range + "v, output " + std::string(decl) + range +
           "y);\n  assign y = {" + selects("v", n) + "};\nendmodule\n";
}

} // namespace

// LRM 11.4.12 against a bit-string model: the operands' bits in order. The shapes put operand widths
// and counts at and around every edge of the backend's runs (up to 64 bits chained in one word, then
// joined as a tree): one operand, a pair, a word exactly, a word and one bit, a single operand wider
// than a word, many one-bit operands, odd counts, and 2- and 4-state operands mixed, x and z included.
TEST_CASE("concatenation matches the bit-string model at every shape") {
    uint64_t   state = 20260531;
    const auto next  = [&] {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return state >> 33;
    };
    const auto ones = [](size_t n, size_t w) { return std::vector<size_t>(n, w); };
    const auto cat  = [](std::vector<size_t> a, const std::vector<size_t>& b) {
        a.insert(a.end(), b.begin(), b.end());
        return a;
    };
    // clang-format off
    const std::vector<std::vector<size_t>> shapes = {
        { 1, 1 }, { 1, 1, 1 }, { 3, 5, 8 }, { 4, 1, 7, 2 }, { 32, 32 }, { 31, 33 },
        { 63, 1 }, { 1, 63 }, { 64, 1 }, { 1, 64 }, { 64, 64 }, { 65, 1 }, { 1, 65 }, { 2, 63, 1 },
        { 40, 40 }, { 40, 24, 1 }, { 100, 100 }, { 129, 3, 1, 200 }, { 5, 70, 5, 70, 5 }, { 7, 9, 11, 13, 17, 19, 23 },
        ones(5, 64), ones(7, 1), ones(63, 1), ones(64, 1), ones(65, 1), ones(127, 1), ones(130, 1), ones(9, 8),
        ones(200, 1), ones(33, 3), cat(ones(70, 1), { 130 }), cat({ 130 }, ones(70, 1)), cat(ones(31, 2), { 66, 1 }),
    };
    // clang-format on
    for (const bool four_result : { false, true }) {
        std::string src  = "module t;\n";
        std::string body = "  initial begin\n";
        std::string want;
        size_t      id = 0;
        for (const auto& widths : shapes) {
            std::vector<CatPart> parts;
            bool                 any_four = false;
            for (const size_t w : widths) {
                CatPart p;
                p.four   = four_result && next() % 3 != 0;
                any_four = any_four || p.four;
                for (size_t k = 0; k < w; ++k) {
                    p.bits += p.four ? "01xz0101"[next() % 8] : "01"[next() % 2];
                }
                parts.push_back(std::move(p));
            }
            if (four_result && !any_four) {
                // The result is 4-state only if an operand is: make the first one so.
                parts[0].four    = true;
                parts[0].bits[0] = 'x';
            }
            std::string ops;
            std::string bits;
            size_t      total = 0;
            for (size_t k = 0; k < parts.size(); ++k) {
                const std::string name = "p" + std::to_string(id) + "_" + std::to_string(k);
                src += "  " + std::string(parts[k].four ? "logic" : "bit") + " [" + std::to_string(widths[k] - 1) +
                       ":0] " + name + ";\n";
                body += "    " + name + " = " + std::to_string(widths[k]) + "'b" + parts[k].bits + ";\n";
                ops += (k != 0 ? ", " : "") + name;
                bits += parts[k].bits;
                total += widths[k];
            }
            const std::string res = "r" + std::to_string(id);
            src += "  " + std::string(four_result ? "logic" : "bit") + " [" + std::to_string(total - 1) + ":0] " + res +
                   ";\n";
            body += "    " + res + " = {" + ops + "}; $display(\"%b\", " + res + ");\n";
            want += bits + "\n";
            ++id;
        }
        CAPTURE(four_result);
        CHECK(run_capture(src + body + "  end\nendmodule\n") == want);
    }
}

// Sixteen concatenations of 512 one-bit 4-state operands took 224 G instructions to compile as a
// shift-and-OR chain of the full width, whose time grew with the square of the width. As runs of a
// word joined as a tree, 4096 of them is a moment.
TEST_CASE("a 4096-operand concatenation compiles and is right") {
    std::string bits;
    std::string bits4;
    for (size_t k = 0; k < 4096; ++k) {
        bits += (k * 7 + k / 3) % 5 < 2 ? '1' : '0';
        bits4 += "01xz0110"[(k * 5 + k / 7) % 8];
    }
    const std::string out =
      run_capture("module t;\n  bit [4095:0] v, r;\n  logic [4095:0] u, s;\n  initial begin\n    v = 4096'b" + bits +
                  "; u = 4096'b" + bits4 + ";\n    r = {" + selects("v", 4096) + "};\n    s = {" + selects("u", 4096) +
                  "};\n    $display(\"%b\", r); $display(\"%b\", s);\n  end\nendmodule\n");
    CHECK(out == std::string(bits.rbegin(), bits.rend()) + "\n" + std::string(bits4.rbegin(), bits4.rend()) + "\n");
}

// The chain of a run is one word wide; only the joins are wider, and there is one fewer of them than
// there are words of result, however many operands. A chain of the whole result's width has a shift
// of that width for every operand.
TEST_CASE("concatenation code shapes: shifts wider than a word are the joins of its runs") {
    for (const size_t n : { 128, 256, 512 }) {
        CAPTURE(n);
        const std::string ir = emit_raw(reversed_by_concat("bit", n));
        // +1 for the generic whole-slot store's shift-by-0 (folded by LLVM).
        CHECK(shifts_wider_than(ir, 64) == n / 64);
        // 4-state: each of the must, may and z planes is joined the same, and the planes are then packed.
        // +4 for the generic whole-slot store/load shifts (folded by LLVM).
        const std::string ir4 = emit_raw(reversed_by_concat("logic", n));
        CHECK(shifts_wider_than(ir4, 64) <= 3 * (n / 64 - 1) + 5);
    }
    // At a word or less there is nothing to join: no shift is wider than its result.
    CHECK(shifts_wider_than(emit_raw(reversed_by_concat("bit", 64)), 64) == 0);
    CHECK(shifts_wider_than(emit_raw(reversed_by_concat("bit", 64)), 63) > 0);
}
