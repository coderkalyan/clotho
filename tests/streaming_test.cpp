// What a design of tests/lrm/set_membership_and_streaming cannot show of the streaming
// operators (LRM 11.4.14): refusals, a report on stderr and the generated code.

#include <doctest/doctest.h>

#include <cstdio>
#include <sstream>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "ir/Codegen.h"
#include "ir/Jit.h"

#include <llvm/Support/raw_ostream.h>

using namespace clotho;

namespace {

// Captures stdout and stderr separately: severity reports ($fatal and friends)
// go to stderr, like $display's own banner, so a runtime (not lowering-time)
// LRM violation -- e.g. a dynamically-sized stream too wide for its fixed
// target (LRM 11.4.14) -- shows up there rather than in `out`.
struct Captured {
    std::string out;
    std::string err;
};

Captured run_capture_err(std::string_view source) {
    const LowerResult r = lower_text(source);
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

    std::rewind(out_tmp);
    std::rewind(err_tmp);
    const auto drain = [](std::FILE* f) {
        std::string s;
        char        buf[256];
        size_t      n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
            s.append(buf, n);
        std::fclose(f);
        return s;
    };
    return { drain(out_tmp), drain(err_tmp) };
}

} // namespace

// LRM 11.4.14: "If the target represents a fixed-size variable that is
// narrower [...] than the stream, an error shall be generated" -- the width is
// a run-time value here, so the check (and the report) happen at run time
// (check_stream_width) rather than as a lowering
// rejection. Verilator instead truncates silently to the low 32 bits (no
// diagnostic at all) for this exact case; the LRM's own worked example (`int j
// = {>>{a,b,c}};` with a,b,c a 32-bit `int` each, "error: j is 32 bits < 96
// bits") is unambiguous, so Clotho reports rather than matching Verilator.
TEST_CASE("stream a dynamically-sized bit array wider than its fixed target fatals (LRM 11.4.14)") {
    const Captured c = run_capture_err(R"(
        module t;
            bit a[]; int v;
            initial begin
                a = new [40]; for (int i=0;i<40;i++) a[i] = i[0];
                v = { >> bit { a }};
                $display("unreachable: %0h", v);
            end
        endmodule
    )");
    CHECK(c.err.find("wider than its fixed-size target (LRM 11.4.14)") != std::string::npos);
    CHECK(c.out.find("unreachable") == std::string::npos);
}

// An associative array is no destination of a bit-stream cast (LRM 6.24.3), so none of a stream
// assigned to it (11.4.14). As an operand of a target it has its entries written.
TEST_CASE("an associative-array stream target is illegal (LRM 11.4.14)") {
    const LowerResult r = lower_text("module t; int a[int]; initial a = {>>{32'h1}}; endmodule");
    clotho::test::check_error(r, ErrorReason::Illegal, "is not a bit-stream type");
}

namespace {

// Unoptimized LLVM IR: the shapes below are what the backend writes, which the
// optimizer is free to rewrite.
std::string emit_raw(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    std::string              text;
    llvm::raw_string_ostream os(text);
    REQUIRE(ir::emit_llvm(*r.module, os, { .lower_coro = false }));
    return text;
}

} // namespace

// A string streams as 8-bit characters (LRM 11.4.14), so its granules are 8 bits even when
// the destination is bit-level. {<<8{s}} reverses the blocks of "AB" (16'h4142): 16'h4241
// (11.4.14.2). A string of three characters reverses the same way, and a bit-level
// destination takes the characters' 8 bits each.
TEST_CASE("a string streams as 8-bit characters into a bit-level destination (LRM 11.4.14)") {
    const Captured c = run_capture_err(R"(
        module t;
            string s = "AB";
            string s3 = "ABC";
            logic [15:0] r;
            logic [23:0] r3;
            bit bits[];
            initial begin
                r = {<<8{s}};              $display("%h", r);
                r = {>>{s}};               $display("%h", r);
                r3 = {<<8{s3}};            $display("%h", r3);
                bits = {>>{s}};            $display("%0d", bits.size());
            end
        endmodule
    )");
    CHECK(c.out == "4241\n4142\n434241\n16\n");
}

TEST_CASE("a string wider than a fixed stream target is a fatal error (LRM 11.4.14)") {
    const Captured c = run_capture_err(R"(
        module t;
            string s = "AB";
            logic [7:0] n;
            initial begin
                n = {>>{s}};
                $display("unreachable: %h", n);
            end
        endmodule
    )");
    CHECK(c.err.find("wider than its fixed-size target (LRM 11.4.14)") != std::string::npos);
    CHECK(c.out.find("unreachable") == std::string::npos);
}

TEST_CASE("an unpack of a dynamic stream that is too short is a fatal error (LRM 11.4.14.3)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte q [$] = '{8'h01, 8'h02};
            int x;
            byte y;
            initial begin
                {>>{x, y}} = q;
                $display("unreachable: %h", x);
            end
        endmodule
    )");
    CHECK(c.err.find("narrower than its target (LRM 11.4.14.3)") != std::string::npos);
    CHECK(c.out.find("unreachable") == std::string::npos);
}

TEST_CASE("bits left over that do not fill an element are a fatal error at run time (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte q [$] = '{8'h01, 8'h02, 8'h03, 8'h04};
            byte h;
            shortint p [$];
            initial begin
                {>>{h, p}} = q;
                $display("unreachable: %h", h);
            end
        endmodule
    )");
    CHECK(c.err.find("do not fill whole elements (LRM 11.4.14.4)") != std::string::npos);
    CHECK(c.out.find("unreachable") == std::string::npos);
}

TEST_CASE("a `with` range that is negative or unknown is a fatal error (LRM 11.4.14.4)") {
    for (const std::string_view statement : {
           "{>>{a with [0 +: n]}} = 16'h1234;",
           "x = {>>{a with [0 +: n]}};",
           "x = {>>{fixed with [n +: 2]}};",
           "{>>{a with [n : 1]}} = 24'h123456;",
           "{>>{a with [n]}} = 24'h123456;",
         }) {
        for (const std::string_view n : { "-1", "'x" }) {
            if (n == "-1" && statement.contains("fixed")) {
                continue; // reads an element that is not there
            }
            CAPTURE(statement);
            CAPTURE(n);
            const Captured c = run_capture_err(
              "module t; byte a[], fixed[4]; logic [15:0] x; integer n = " + std::string(n) + "; initial begin " +
              std::string(statement) + " $display(\"unreachable\"); end endmodule");
            CHECK(c.err.find("range of a streaming `with` is negative or unknown") != std::string::npos);
            CHECK(c.out.find("unreachable") == std::string::npos);
        }
    }
}

// Each operand is written once, and a range reads those before it by rule.
TEST_CASE("a `with` target gives no warning of an undefined order (LRM 11.4.14.4)") {
    const LowerResult r = lower_text("module t; byte n, a[4], b[4]; initial begin {>>{n, a with [0 +: n]}} = 40'h0; "
                                     "{>>{b with [1:2]}} = 16'h1234; $display(\"%p %p\", a, b); end endmodule");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK_MESSAGE(r.diagnostic_text().find("same expression") == std::string::npos, r.diagnostic_text());
}

// An unknown range names no elements of a fixed-size array either.
TEST_CASE("an unknown `with` range leaves a fixed-size array alone (LRM 11.4.14.4)") {
    for (const std::string_view assign : { "=", "<=" }) {
        CAPTURE(assign);
        const Captured c = run_capture_err(
          "module t; byte a[2]; int i; logic [3:0] n; initial begin {>>{a with [n +: 2]}} " + std::string(assign) +
          " 16'hAABB; #1 $display(\"unreachable\"); end "
          "final $display(\"%h %h\", a[0], a[1]); endmodule");
        CHECK(c.err.find("negative or unknown") != std::string::npos);
        CHECK(c.out == "00 00\n");
    }
}

TEST_CASE("a `with` range that no dynamic array can have is a fatal error (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte d [] = '{1, 2, 3};
            longint i = 64'h1_0000_0000;
            initial {>>{d with [i +: 1]}} = 8'hAA;
            final $display("%0d", d.size());
        endmodule
    )");
    CHECK(c.err.find("negative or unknown") != std::string::npos);
    CHECK(c.out == "3\n");
}

// The bound applies to the whole result, once.
TEST_CASE("a `with` range past the bound of a queue warns once (LRM 7.10.5, 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte q [$:2], z;
            initial begin
                {>>{q with [0 +: 5], z}} = 48'h010203040506;
                $display("%0d: %h %h %h %h", q.size(), q[0], q[1], q[2], z);
            end
        endmodule
    )");
    CHECK(c.out == "3: 01 02 03 06\n");
    CHECK(c.err.find("bound") != std::string::npos);
    CHECK(c.err.find("bound") == c.err.rfind("bound"));
}

// The elements inside the array are written, the bits of the others are used up, and the run
// goes on.
TEST_CASE("a `with` range partly outside a fixed-size array is an error (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte a [0:1], z;
            int i = 1;
            initial begin
                {>>{a with [i +: 2], z}} = 24'h112233;
                $display("%h %h %h", a[0], a[1], z);
            end
        endmodule
    )");
    CHECK(c.err.find("partly outside the array") != std::string::npos);
    CHECK(c.out.find("00 11 33") != std::string::npos);
}

TEST_CASE("a source too short for the range it is unpacked with is a fatal error (LRM 11.4.14.3)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte q [$] = '{8'h01, 8'h05};
            byte len = 9, data [$];
            initial begin
                {<<byte{len, data with [0 +: len]}} = q;
                $display("unreachable");
            end
        endmodule
    )");
    CHECK(c.err.find("narrower than its target") != std::string::npos);
    CHECK(c.out.find("unreachable") == std::string::npos);
}

// With `<<` the length is not where it can be read before the end of the packet is known, and the
// bytes can agree with more than one. The whole source is the packet, and more than that an error.
TEST_CASE("a `<<` unpack sized by its own stream takes the whole source (LRM 11.4.14.4)") {
    const auto receive = [](std::string_view next, std::string_view assign) {
        return run_capture_err(R"(
            module t;
                byte q [$], header = 9, len, crc, data [0:3];
                initial begin
                    q = {<<byte{8'hAA, 8'd2, 8'h11, 8'h00, 8'hCC}};
                    q = {q)" + std::string(next) +
                               R"(};
                    {<<byte{header, len, data with [0 +: len], crc}} )" +
                               std::string(assign) + R"( q;
                    #1 $display("%h %0d %h %h %h", header, len, data[0], data[1], crc);
                end
                final $display("header %h", header);
            endmodule
        )");
    };
    for (const std::string_view assign : { "=", "<=" }) {
        CAPTURE(assign);
        const Captured whole = receive("", assign);
        CHECK(whole.out == "aa 2 11 00 cc\nheader aa\n");
        CHECK(whole.err.empty());
        // `11 00 cc` alone would be a packet of length 0.
        const Captured more = receive(", 8'hDD, 8'h33, 8'h01, 8'hBB", assign);
        CHECK(more.err.find("more bits than its target takes") != std::string::npos);
        CHECK(more.out.find("cc") == std::string::npos);
    }
    CHECK(receive(", 8'h00", "<=").out == "header 09\n");
}

// A size that does not depend on the stream is known, so the leftmost bits are taken.
TEST_CASE("a `<<` unpack of a known size leaves the bits it does not need (LRM 11.4.14.3)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte q [$] = '{8'h33, 8'h22, 8'h11, 8'h01, 8'h7E}, i, a [4], b [$], z;
            int  n = 1, calls = 0;
            struct packed { byte hi, lo; } p;
            function automatic int count(); calls++; return n; endfunction
            initial begin
                {<<byte{i, a with [i +: 2]}} = 32'h22_11_01_7E;
                $display("%0d %h %h", i, a[1], a[2]);
                {<<byte{i, a with [i +: 2], b with [0 +: count()]}} = q;
                $display("%0d %h %h %p, %0d", i, a[1], a[2], b, calls);
                {<<byte{z, b with [0 +: n]}} = q;
                $display("%h %p", z, b);
                p = 16'h0001;
                {<<byte{p.hi, b with [0 +: p[7:0]]}} = q;
                $display("%h %p", p.hi, b);
            end
        endmodule
    )");
    CHECK(c.err.empty());
    CHECK(c.out == "1 11 22\n1 11 22 '{51}, 1\n22 '{51}\n22 '{51}\n");
}

TEST_CASE("a `with` count that no operand holds is not from the stream (LRM 11.4.14.3)") {
    const Captured c = run_capture_err(R"(
        interface ifc; byte h, n; endinterface
        class C;
            byte h, n = 2, b [0:2];
            function void unpack(); {<<8{h, b with [0 +: n]}} = 40'h0102030405; endfunction
        endclass
        module t;
            ifc i ();
            virtual ifc vi = i;
            byte h, l, n = 2, b [0:2];
            C    o = new;
            initial begin
                o.unpack();
                $display("%h %p", o.h, o.b);
                {<<8{o.h, b with [0 +: n]}} = 40'h0102030405;
                $display("%h %p", o.h, b);
                {<<8{{h, l}, b with [0 +: n]}} = 40'h0102030405;
                $display("%h %h %p", h, l, b);
                {<<8{vi.h, b with [0 +: n]}} = 40'h0102030405;
                $display("%h %p", i.h, b);
                i.n = 2;
                {<<8{vi.h, b with [0 +: vi.n]}} = 40'h0102030405;
                $display("%h %p", i.h, b);
            end
        endmodule
    )");
    CHECK(c.err.empty());
    CHECK(c.out == "03 '{2, 1, 0}\n03 '{2, 1, 0}\n04 03 '{2, 1, 0}\n03 '{2, 1, 0}\n03 '{2, 1, 0}\n");
}

// The same variables under other names.
TEST_CASE("a `with` range reads what an operand writes under another name (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        interface ifc; byte n; endinterface
        class C; byte n; endclass
        module t;
            ifc i ();
            virtual ifc vi = i, vj = i;
            byte n, m, a [0:3];
            C    o = new, q;
            function automatic void by_ref(ref byte x);
                {<<8{x, a with [0 +: n]}} = 24'h0b0a02;
            endfunction
            initial begin
                q = o;
                {<<8{o.n, a with [0 +: q.n]}} = 24'h0b0a02;
                $display("%0d %0d %0d", q.n, a[0], a[1]);
                {<<8{vi.n, a with [0 +: vj.n]}} = 24'h0d0c02;
                $display("%0d %0d %0d", i.n, a[0], a[1]);
                i.n = 0;
                {<<8{vi.n, a with [0 +: i.n]}} = 24'h0f0e02;
                $display("%0d %0d %0d", i.n, a[0], a[1]);
                {<<8{{m, n}, a with [0 +: n]}} = 32'h11100209;
                $display("%0d %0d %0d %0d", m, n, a[0], a[1]);
                n = 0;
                by_ref(n);
                $display("%0d %0d %0d", n, a[0], a[1]);
            end
        endmodule
    )");
    CHECK(c.err.empty());
    CHECK(c.out == "2 10 11\n2 12 13\n2 14 15\n9 2 16 17\n2 10 11\n");
}

TEST_CASE("an operand after a computed `with` range counts towards the length (LRM 11.4.14.3)") {
    for (const std::string_view op : { ">>", "<<8" }) {
        CAPTURE(op);
        const Captured c = run_capture_err("module t; byte n = 7, a [0:3], z = 5; initial begin {" + std::string(op) +
                                           "{n, a with [0 +: n], z}} = 24'h020102; "
                                           "$display(\"unreachable\"); end endmodule");
        CHECK(c.err.find("narrower than its target") != std::string::npos);
        CHECK(c.out.find("unreachable") == std::string::npos);
    }
}

TEST_CASE("a `<<` unpack evaluates its range once (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte n, aa [int], hdr [2], data [], q [$];
            int  calls = 0;
            function automatic int count(byte n); calls++; hdr[1]++; return n; endfunction
            initial begin
                aa[1] = 0;
                aa[2] = 0;
                q = {<<byte{8'd3, 8'h11, 8'h22, 8'h05, 8'h07, 8'h33, 8'h44, 8'h55}};
                {<<byte{n, aa, hdr, data with [0 +: count(n)]}} = q;
                $display("%0d %h %h %p %p, %0d", n, aa[1], aa[2], hdr, data, calls);
            end
        endmodule
    )");
    CHECK(c.out == "3 11 22 '{5, 7} '{51, 68, 85}, 1\n");
}

TEST_CASE("the source of an unpack is read before the index of a target is evaluated") {
    const Captured c = run_capture_err(R"(
        module t;
            byte q [$], s [2], a [4];
            function int change(); q = '{7, 7}; s = '{7, 7}; return 0; endfunction
            initial begin
                q = '{1, 2};
                {>>{a[change()], a[1]}} = q;
                $display("%0d %0d", a[0], a[1]);
                s = '{3, 4};
                {>>{a[change()], a[1]}} = s;
                $display("%0d %0d", a[0], a[1]);
            end
        endmodule
    )");
    CHECK(c.out == "1 2\n3 4\n");
}

// An associative array gets no entry, so what is in an entry can take the rest and the array cannot.
TEST_CASE("an associative array of strings takes what is left only where it has an entry (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            string aa [int];
            byte n, q [$], a [4];
            initial begin
                {>>{aa, n, q, a with [0 +: n]}} = 40'h02_0A_0B_0C_0D;
                $display("%0d %0d %0d %h %h", aa.size(), n, q.size(), a[0], a[1]);
                aa[3] = "x";
                {>>{n, aa, q, a with [0 +: n]}} = 32'h01_41_42_0A;
                $display("%s %0d %0d %h", aa[3], n, q.size(), a[0]);
            end
        endmodule
    )");
    CHECK(c.out == "0 2 2 0c 0d\nAB 1 0 0a\n");
}

// Only what the range itself reads is what the statement unpacks.
TEST_CASE("a function in a `with` range reads the variable, whatever name the operand has (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        interface ifc; int n; endinterface
        module t;
            ifc i ();
            virtual ifc vi;
            byte a [4];
            function automatic int count(); return i.n; endfunction
            initial begin
                vi = i;
                i.n = 1;
                {>>{vi.n, a with [0 +: count()]}} = 48'h00000002_0A0B;
                $display("%0d %0d %0d", i.n, a[0], a[1]);
            end
        endmodule
    )");
    CHECK(c.out == "2 10 0\n");
}

// The variable changes once, when the update is due.
TEST_CASE("the values a `with` range reads early do not show (LRM 11.4.14.4, 10.4.2)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte n = 1, a [0:3];
            int  wakes = 0;
            always @(n) wakes++;
            initial begin
                #1 {>>{n, a with [0 +: n]}} <= 24'h021122;
                $display("before %0d", n);
                #0 $display("still %0d, %0d wakes", n, wakes);
                #1 $display("after %0d %h %h, %0d wakes", n, a[0], a[1], wakes);
            end
        endmodule
    )");
    CHECK(c.out == "before 1\nstill 1, 0 wakes\nafter 2 11 22, 1 wakes\n");
}

// What is unpacked replaces what the function wrote there, and nothing else.
TEST_CASE("a function in a `with` range can write to an operand (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte hdr [4], a [2], q [$];
            int  calls = 0;
            function automatic int count(byte n); hdr[0]++; hdr[3]++; calls++; return n; endfunction
            function automatic int push(); q.push_back(7); return 1; endfunction
            initial begin
                {>>{hdr with [0:1], a with [0 +: count(hdr[0])]}} = 32'h02_05_0a_0b;
                $display("%0d: %p %p", calls, hdr, a);
                q = '{1};
                {>>{q with [0:0], a with [0 +: push()]}} = 16'h05_0c;
                $display("%p %p", q, a);
            end
        endmodule
    )");
    CHECK(c.out == "1: '{2, 5, 0, 1} '{10, 11}\n'{5, 7} '{12, 11}\n");
}

// The operands before the one at fault keep their values too.
TEST_CASE("an unpack that ends with an error changes no operand (LRM 11.4.14.3, 11.4.14.4)") {
    const std::pair<std::string_view, std::string_view> cases[] = {
        { "{>>{n, f with [0 +: n], t}}", "32'h03_A1_A2_A3" },       // too few bits
        { "{>>{n, u, f with [0 +: u]}}", "24'h05_xx_A1" },          // unknown bound
        { "{>>{n, w}}", "src" },                                    // 24 bits for 16-bit elements
        { "{>>{q, n, f with [0 +: n]}}", "32'h31_02_A1_02" },       // sized by an operand after q
        { "{>>{q, f with [0 +: q[0]]}}", "32'h02_31_A1_A2" },       // sized by q
        { "{>>{q, h1.n, f with [0 +: h2.n]}}", "32'h31_32_05_A1" }, // may be one variable
        { "{<<8{n, f with [0 +: n]}}", "40'hA4_A3_A2_A1_03" },      // bits left over
        { "{<<8{h1.n, f with [0 +: h2.n]}}", "24'hA1_02_55" },      // may be one variable
        { "{<<8{e[i], f with [0 +: e[j]]}}", "24'hA1_02_55" },      // may be one element
        { "{>>{n, f with [0 +: stop()]}}", "24'h05_A1_A2" },        // the function ends the run
    };
    for (const auto& [target, source] : cases) {
        for (const std::string_view assign : { "=", "<=" }) {
            if (assign == "<=" && target.find("h1") != std::string_view::npos) {
                continue; // a property takes no nonblocking assignment yet (docs/TODO.md)
            }
            CAPTURE(target);
            CAPTURE(assign);
            const Captured c = run_capture_err(R"(
                module t;
                    class C; byte n; endclass
                    C           h1 = new, h2 = new;
                    byte        n = 2, t = 8'h33, q [$] = '{2}, f [0:3], e [0:1] = '{9, 1};
                    byte        src [$] = '{1, 2, 3, 4};
                    logic [7:0] u = 8'h44;
                    shortint    w [$];
                    int         i = 0, j = 1;
                    function automatic int stop(); $fatal; return 1; endfunction
                    initial begin
                        h1.n = 9;
                        h2.n = 1;
                        )" + std::string(target) +
                                               " " + std::string(assign) + " " + std::string(source) + R"(;
                        #1 $display("unreachable");
                    end
                    final $display("%h %h %h %0d %h %0d %h%h%h%h %h %h %h%h", n, t, u, q.size(), q[0], w.size(),
                                   f[0], f[1], f[2], f[3], h1.n, h2.n, e[0], e[1]);
                endmodule
            )");
            CHECK_FALSE(c.err.empty());
            CHECK(c.out == "02 33 44 1 02 0 00000000 09 01 0901\n");
        }
    }
}

// slang evaluates constant functions, with its own implementation of which operands a range depends on, what
// a queue leaves for the ranges after it, and how much of the source `<<` reverses. Each target is unpacked in a
// constant function and by the same function at run time. A target that fails has no constant value.
TEST_CASE("a stream is unpacked in a constant function as at run time (LRM 11.4.14.4, 13.4.3)") {
    const std::pair<std::string_view, std::string_view> cases[] = {
        // Sizes from the stream, before and after a queue.
        { "{>>{n, q, a with [0 +: n]}}", "48'h02_11_12_13_14_15" },
        { "{>>{q, n, a with [0 +: n]}}", "32'h11_12_13_00" },
        { "{>>{q, n, a with [n +: 2]}}", "40'h11_12_01_13_14" },
        { "{>>{q, m, a with [0 +: k], b with [0 +: m]}}", "40'h11_12_00_13_14" },
        { "{>>{q, a with [0 +: q.size() - 3]}}", "24'h11_12_13" },
        { "{>>{s, n, a with [0 : 1]}}", "40'h41_42_03_11_12" },
        { "{>>{n, a with [0 +: n], m, b with [m -: 2]}}", "56'h02_11_12_03_13_14_15" },
        // `<<`: the whole source, or as many bits as are needed.
        { "{<<8{n, a with [0 +: n]}}", "24'h12_11_02" },
        { "{<<8{n, a with [n +: 2]}}", "40'h12_11_01_13_14" },
        { "{<<16{n, a with [0 +: n], m}}", "32'h12_03_02_11" },
        { "{<<8{p.hi, a with [0 +: p.lo]}}", "40'h12_11_05_13_14" },
        { "{<<8{p.hi, a with [0 +: p[7:0]]}}", "40'h12_11_05_13_14" },
        { "{<<8{b[0], a with [0 +: b[1]]}}", "40'h12_11_05_13_14" },
        { "{<<8{b with [0:1], a with [0 +: b[1]]}}", "32'h12_11_02_05" },
        { "{<<8{n, a with [0 +: ((({n, r} = 16'h0) == 0) ? k : 1)]}}", "40'h12_11_05_13_14" },
        { "{<<8{e[i].hi, a with [0 +: e[i][7:0]]}}", "40'h12_11_05_13_14" },
        { "{<<8{g[i].hi, a with [0 +: g[0][7:0]]}}", "40'h12_11_05_13_14" },
        { "{<<8{w[i][15:8], a with [0 +: w[k-2][7:0]]}}", "40'h12_11_05_13_14" },
        { "{>>{q, n, a with [0 +: k * ($bits(n) / 8)]}}", "40'h11_12_01_13_14" },
        // Elements that do not exist, which take their bits and keep nothing.
        { "{>>{b[k+2], a with [0 +: b[k+2]]}}", "24'h02_11_12" },
        { "{>>{b[k-3], a with [0 +: b[i-1]]}}", "24'h02_11_12" },
        { "{>>{b[k+1], a with [0 +: b[k+1]]}}", "24'h02_11_12" },
        { "{>>{g[k+3].lo, a with [0 +: g[k+3].lo]}}", "24'h02_11_12" },
        // Other names of the parts, and what the range writes.
        { "{>>{{n, m}, a with [0 +: n + m]}}", "32'h01_01_11_12" },
        { "{>>{v[3:0], v[7:4], a with [0 +: v]}}", "24'h20_11_12" },
        { "{>>{n, a with [0 +: ((n++ > 0 && n == 3) ? 3 : 1)]}}", "32'h02_11_12_13" },
        { "{>>{n, a with [n++ +: 1], b with [0 +: n]}}", "32'h02_11_12_13" },
        { "{>>{n, a with [0 +: (((n = 3) == 3 && n == 3) ? 3 : 1)]}}", "32'h02_11_12_13" },
        { "{<<8{n, a with [0 +: (n = 2)]}}", "40'h12_11_05_13_14" },
        { "{>>{q, n, a with [n +: (n = 2)]}}", "40'h11_12_01_13_14" },
        // The size of a queue, slices, and what is outside an operand.
        { "{>>{n, q with [0 +: n], q with [$+1 +: 2]}}", "40'h02_11_12_13_14" },
        { "{>>{q with [1:2], a with [0 +: q.size()]}}", "40'h11_12_13_14_15" },
        { "{>>{b[2:3], a with [0 +: b[3]]}}", "32'h01_02_11_12" },
        { "{>>{b with [2:3], a with [0 +: b[1]]}}", "32'h01_02_11_12" },
        { "{>>{q[0:0], n}}", "16'h11_02" },
        { "{>>{q[-1:3], n, a with [0 +: n]}}", "32'h11_02_12_13" },
        { "{>>{q[1:2], n}}", "8'h02" },
        { "{>>{a with [u-1 : 0], n}}", "8'h02" },
        { "{>>{q with [-3 +: 0], n}}", "8'h02" },
    };
    std::string functions;
    std::string constants;
    std::string prints;
    for (size_t i = 0; i < std::size(cases); ++i) {
        const auto name = std::to_string(i);
        functions += "function automatic string f" + name + "(); byte n, m, r, k = 2, q [$] = '{7}, a [0:4], " +
                     "b [0:3] = '{0, 2, 0, 0}; bit [7:0] v; string s; struct packed { byte hi, lo; } p; int unsigned "
                     "u; int i; " +
                     "struct packed { byte hi, lo; } e [2], g [$]; logic [1:0][15:0] w = 32'h0002_0002; " +
                     "p.lo = 2; e = '{2, 2}; g = '{2, 2}; " + std::string(cases[i].first) + " = " +
                     std::string(cases[i].second) +
                     "; s = {s, $sformatf(\" %0d %0d %0d %0d %0d %0d %0d q\", n, m, r, k, v, p.hi, p.lo)}; " +
                     "foreach (q[i]) s = {s, $sformatf(\" %0d\", q[i])}; s = {s, \" a\"}; " +
                     "foreach (a[i]) s = {s, $sformatf(\" %0d\", a[i])}; s = {s, \" b\"}; " +
                     "foreach (b[i]) s = {s, $sformatf(\" %0d\", b[i])}; return s; endfunction\n";
        constants += "localparam string C" + name + " = f" + name + "();\n";
        prints += "$display(\"" + name + " %s\", C" + name + "); $display(\"" + name + " %s\", f" + name + "());\n";
    }
    const Captured c =
      run_capture_err("module t;\n" + functions + constants + "initial begin\n" + prints + "end\nendmodule\n");
    CHECK(c.err.empty());
    std::istringstream lines(c.out);
    std::string        constant, run;
    size_t             compared = 0;
    while (std::getline(lines, constant) && std::getline(lines, run)) {
        CHECK(constant == run);
        ++compared;
    }
    CHECK(compared == std::size(cases));
}

// A function in a range uses the variables, not what is unpacked into them, which is easy to miss. The
// warning is given only for what is certain to be the same variable.
TEST_CASE("a function in a `with` range that uses an operand itself gets a warning (LRM 11.4.14.4)") {
    const auto warnings = [](std::string_view target) {
        const LowerResult r = lower_text(R"(
            interface ifc; byte n; function automatic int count(); return n; endfunction endinterface
            class C;
                byte n;
                struct { byte x, y; } s;
                function int count(); return n; endfunction
                function int count_y(); return s.y; endfunction
                function void own(); byte a [8]; {>>{n, a with [0 +: count()]}} = 8'h00; endfunction
                function void of(C o); byte a [8]; {>>{o.n, a with [0 +: count()]}} = 8'h00; endfunction
                virtual function int count_virtual(); return 0; endfunction
            endclass
            class D extends C;
                virtual function int count_virtual(); return n; endfunction
            endclass
            module t;
                byte n, m, a [8], q [$];
                C    h = new, g = h;
                union { byte b; int w; } u;
                struct packed { byte hi, lo; } p;
                ifc  i ();
                virtual ifc v = i, w = i;
                function automatic int reads(); return n; endfunction
                function automatic int reads_w(); return u.w; endfunction
                function automatic int reads_bits(); return p[15:8]; endfunction
                function automatic int nested(); return reads(); endfunction
                function automatic int recursive(int depth);
                    byte own, rest [8];
                    if (depth > 0) {>>{own, rest with [0 +: recursive(depth - 1)]}} = 8'h00;
                    return own;
                endfunction
                function automatic int in_sequence();
                    randsequence (main) main : { in_sequence = n; }; endsequence
                endfunction
                function automatic int writes(); m = 1; return 0; endfunction
                function automatic int pushes(); q.push_back(1); return 0; endfunction
                function automatic int by_value(byte n); return n; endfunction
                function automatic int ones(C x); return $countones(x); endfunction
                function automatic int by_ref(ref byte x); return x; endfunction
                initial begin )" + std::string(target) +
                                         R"(; end
            endmodule
        )");
        REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
        std::string found;
        for (const Diagnostic& d : r.diagnostics) {
            if (d.code == "W0011") {
                found += d.message.find("reads the old value of") != std::string::npos  ? "reads"
                         : d.message.find("by reference") != std::string::npos          ? "refers"
                         : d.message.find("takes the bits of 'h'") != std::string::npos ? "takes"
                                                                                        : "writes";
            }
        }
        return found;
    };
    const std::string_view none, reads = "reads", refers = "refers", writes = "writes", takes = "takes";
    CHECK(warnings("{>>{n, a with [0 +: reads()]}} = 8'h00") == reads);
    CHECK(warnings("{>>{{m, n}, a with [0 +: nested()]}} = 16'h00") == reads);
    CHECK(warnings("{>>{n, a with [0 +: by_ref(n)]}} = 8'h00") == refers);
    CHECK(warnings("{>>{n, a with [0 +: by_value(n)]}} = 8'h00") == none);
    CHECK(warnings("{>>{a with [0 +: reads()], n}} = 8'h00") == none);
    CHECK(warnings("{>>{a with [0 +: writes()], m}} = 8'h00") == writes);
    CHECK(warnings("{>>{a with [0 +: writes()], n}} = 8'h00") == none);
    CHECK(warnings("{>>{a with [0 +: pushes()], q}} = 8'h00") == writes);
    CHECK(warnings("{>>{h.n, a with [0 +: h.count()]}} = 8'h00") == reads);
    CHECK(warnings("{>>{h.n, a with [0 +: g.count()]}} = 8'h00") == none);
    CHECK(warnings("{>>{h.s, a with [0 +: h.count_y()]}} = 16'h00") == reads);
    CHECK(warnings("{>>{h.s.x, a with [0 +: h.count_y()]}} = 8'h00") == none);
    CHECK(warnings("{>>{u.b, a with [0 +: reads_w()]}} = 8'h00") == reads);
    CHECK(warnings("{>>{p.hi, a with [0 +: reads_bits()]}} = 8'h00") == reads);
    CHECK(warnings("{>>{p.lo, a with [0 +: reads_bits()]}} = 8'h00") == none);
    CHECK(warnings("{>>{v.n, a with [0 +: v.count()]}} = 8'h00") == reads);
    CHECK(warnings("{>>{v.n, a with [0 +: w.count()]}} = 8'h00") == none);
    CHECK(warnings("h.own()") == reads);
    CHECK(warnings("h.of(g)") == none);
    // An object as an operand: its properties are unpacked.
    CHECK(warnings("{>>{h, a with [0 +: h.count()]}} = 24'h00") == reads);
    CHECK(warnings("{>>{h, a with [0 +: g.count()]}} = 24'h00") == none);
    CHECK(warnings("{>>{h, a with [0 +: ones(h)]}} = 24'h00") == takes);
    CHECK(warnings("{>>{h, a with [0 +: ones(g)]}} = 24'h00") == none);
    CHECK(warnings("{>>{a with [0 +: ones(h)], h}} = 24'h00") == none);
    CHECK(warnings("{>>{h, a with [0 +: $countones(h)]}} = 24'h00") == none);
    CHECK(warnings("{>>{h, a with [0 +: reads()]}} = 24'h00") == none);
    // A virtual method can run an override (LRM 8.20), and a `randsequence` is part of the body.
    CHECK(warnings("{>>{h.n, a with [0 +: h.count_virtual()]}} = 8'h00") == reads);
    CHECK(warnings("{>>{n, a with [0 +: in_sequence()]}} = 8'h00") == reads);
    // An automatic variable of the same function belongs to another activation.
    CHECK(warnings("void'(recursive(1))") == none);
}

// Elements at negative indices do not exist, and those after them do (LRM 7.4.5).
TEST_CASE("an unpack into a slice that starts before a dynamic array writes the rest of it (LRM 7.4.5)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte d [] = '{1, 2, 3};
            int  i = -1;
            initial begin
                {>>{d[i +: 2]}} = 16'h0708;
                $display("%p", d);
                {>>{d[i -: 2]}} = 16'h090A;
                $display("%p", d);
            end
        endmodule
    )");
    CHECK(c.out == "'{8, 2, 3}\n'{8, 2, 3}\n");
}

// The rule is the same for both sides and for constant bounds, and holds only where the range is used.
TEST_CASE("a `with` range that is not legal ends the run (LRM 11.4.14.4)") {
    for (const std::string_view range : { "[-1:1]", "[n:1]", "[-1]", "[-2 +: 3]", "[0 +: -1]", "[3 -: n]", "['x:1]" }) {
        for (const bool target : { false, true }) {
            CAPTURE(range);
            CAPTURE(target);
            const std::string operand = "{>>{q with " + std::string(range) + "}}";
            const Captured    c       = run_capture_err(
              "module t; byte q [$] = '{1, 2, 3}, v [$] = '{4, 5, 6}; int n = -1; initial begin " +
              (target ? operand + " = v" : "v = " + operand) + "; $display(\"unreachable\"); end endmodule");
            CHECK(c.out.empty());
            CHECK(c.err.find("range of a streaming `with` is negative or unknown") != std::string::npos);
        }
    }
}

TEST_CASE("a source range outside a fixed-size array is an error, and the run goes on (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            byte f [0:2] = '{1, 2, 3}, v [$];
            initial begin
                v = {>>{f with [-1:3]}};
                $display("%p", v);
            end
        endmodule
    )");
    CHECK(c.out == "'{0, 1, 2, 3, 0}\n");
    CHECK(c.err.find("partly outside the array") != std::string::npos);
}

// A cast in a stream or as its source gives the bits of the type it names, and a cast of a stream
// is sized like the variable it would be assigned to.
TEST_CASE("casts in a stream and as the source of one (LRM 11.4.14, 6.24.3)") {
    const Captured c = run_capture_err(R"(
        module t;
            typedef byte bytes_t [$];
            byte b = 8'h12, a [];
            shortint s = 16'hABCD;
            bytes_t q;
            initial begin
                a = '{8'h01, 8'h02};
                q = {>>{int'(b), a}};
                foreach (q[i]) $write("%h ", q[i]);
                {>>{b, a}} = int'(s);
                $write("| %h %h %h %h | ", b, a[0], a[1], a[2]);
                q = {>>{bytes_t'({<<8{s}}), 8'h01}};
                foreach (q[i]) $write("%h ", q[i]);
                $display("| %h", shortint'({>>{s}}));
            end
        endmodule
    )");
    CHECK(c.out == "00 00 00 12 01 02 | ff ff ab cd | cd ab 01 | abcd\n");
}

// The sizes of a bit-stream cast have to match, unlike those of a stream (LRM 6.24.3).
TEST_CASE("a bit-stream cast between types of any shape") {
    const Captured c = run_capture_err(R"(
        module t;
            typedef byte bytes_t [];
            typedef shortint words_t [$];
            typedef logic [23:0] vector_t;
            typedef struct { byte a; byte rest [$]; } packet_t;
            function automatic bytes_t make();
                make = '{8'h01, 8'h02, 8'h03};
            endfunction
            bytes_t  b;
            words_t  w;
            packet_t p;
            string   s;
            byte     lit [$];
            initial begin
                b = make();
                $display("%h %h", vector_t'(b), vector_t'(make()));
                p = packet_t'(make());
                $display("%h %0d %h %h", p.a, p.rest.size(), p.rest[0], p.rest[1]);
                b = '{8'h41, 8'h42, 8'h43, 8'h44};
                w = words_t'(b);
                s = string'(b);
                $display("%0d %h %h %s %0d", w.size(), w[0], w[1], s, words_t'(b) == w);
                lit = "Hi";
                $display("%0d %s%s", lit.size(), lit[0], lit[1]);
                b = make();
                w = words_t'(b);
                $display("unreachable");
            end
        endmodule
    )");
    CHECK(c.out == "010203 010203\n01 2 02 03\n2 4142 4344 ABCD 1\n2 Hi\n");
    CHECK(c.err.find("has a number of bits that its type cannot hold (LRM 6.24.3)") != std::string::npos);
}

// The same through another handle to the object, whose member is not named in the range.
TEST_CASE("a `with` range reads a member that the statement writes through another handle (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            class P;
                byte len, data [];
                function void unpack(P header, byte src []);
                    {>>{header.len, data with [0 +: len]}} = src;
                endfunction
            endclass
            P    p = new, other = new;
            byte src [];
            initial begin
                src = '{8'h02, 8'h11, 8'h22};
                p.unpack(p, src);
                $display("same %0d: %0d", p.len, p.data.size());
                p.len = 1;
                p.unpack(other, src);
                $display("other %0d %0d: %h", other.len, p.len, p.data[0]);
            end
        endmodule
    )");
    CHECK(c.out == "same 2: 2\nother 2 1: 11\n");
}

// What an object holds is known when it is streamed, so an error in it is one of the run.
TEST_CASE("a member that cannot be streamed is left out with an error (LRM 11.4.14.1)") {
    const Captured c = run_capture_err(R"(
        module t;
            class B; byte a = 1; endclass
            class D extends B;
                real r = 1.5;
                event e;
                union tagged { int i; byte b; } u;
                byte z = 9;
            endclass
            D d = new;
            B b = d;
            byte q [$];
            initial begin
                q = {>>{b}};
                $display("%0d: %h %h", q.size(), q[0], q[1]);
                {>>{b}} = 16'h3344;
                $display("%h %h %0.1f", d.a, d.z, d.r);
            end
        endmodule
    )");
    CHECK(c.out == "2: 01 09\n33 44 1.5\n");
    for (const std::string_view type : { "'real'", "'event'", "'union tagged" }) {
        CAPTURE(type);
        const size_t first = c.err.find("a member of type " + std::string(type));
        REQUIRE(first != std::string::npos);
        // Once for each stream, whatever it takes to find the sizes.
        const size_t second = c.err.find("a member of type " + std::string(type), first + 1);
        REQUIRE(second != std::string::npos);
        CHECK(c.err.find("a member of type " + std::string(type), second + 1) == std::string::npos);
    }
}

// The object is found when it runs, so its constant is an error of the run, and nothing is written
// (LRM_NOTES 270).
TEST_CASE("an unpack does not write a constant property (LRM 8.19, 11.4.14.3)") {
    for (const std::string_view target : { "c", "b", "holder" }) {
        CAPTURE(target);
        const Captured c = run_capture_err(R"(
            module t;
                class B; byte a = 1; endclass
                class C extends B; const byte id = 7; endclass
                class I; const byte id; function new(); id = 9; endfunction endclass
                class H; byte x = 3; I i = new; endclass
                C c = new;
                B b = c;
                H holder = new;
                byte first = 5;
                initial begin
                    {>>{first, )" + std::string(target) +
                                           R"(}} = 24'hAABBCC;
                    $display("unreachable");
                end
                final $display("%0d %0d %0d %0d %0d", first, c.a, c.id, holder.x, holder.i.id);
            endmodule
        )");
        CHECK(c.err.find("reaches an object with a constant property") != std::string::npos);
        CHECK(c.out == "5 1 7 3 9\n");
    }
}

TEST_CASE("a constructor gives constants only to the object that it makes (LRM 8.19)") {
    const Captured c = run_capture_err(R"(
        module t;
            class C;
                const byte id;
                byte a;
                function new(C other, shortint v);
                    if (other == null) {>>{this}} = v;
                    else {>>{other}} = v;
                endfunction
            endclass
            C first = new(null, 16'h0102), second;
            initial begin
                second = new(first, 16'h0304);
                $display("unreachable");
            end
            final $display("%0d %0d", first.id, first.a);
        endmodule
    )");
    CHECK(c.out == "1 2\n");
    CHECK(c.err.find("reaches an object with a constant property") != std::string::npos);
}

// The handle is only read, and the values of a trial are gone before the error is reported.
TEST_CASE("an unpack follows a constant handle, and a refused one leaves no trial value (LRM 11.4.14.3)") {
    const Captured c = run_capture_err(R"(
        module t;
            class In; byte b; endclass
            class C; byte a; const In h; function new(In i); h = i; endfunction endclass
            class K; const byte k = 7; endclass
            In i = new;
            C c = new(i);
            K k = new;
            byte n, d [];
            initial begin
                {>>{c}} = 16'h0102;
                $display("%0d %0d", c.a, i.b);
                {>>{n, d with [0 +: n], k}} = 32'h01020304;
                $display("unreachable");
            end
            final $display("%0d %0d", n, d.size());
        endmodule
    )");
    CHECK(c.out == "1 2\n0 0\n");
}

TEST_CASE("a `with` range reads through a cast an object that the statement writes (LRM 11.4.14.4, 6.24.3)") {
    const Captured c = run_capture_err(R"(
        module t;
            class C; byte x = 1; endclass
            C o = new, p = o;
            byte arr [] = new [4], tail [];
            initial begin
                {>>{o, arr with [0 +: byte'(p)], tail}} = 40'h02_0A_0B_0C_0D;
                $display("%p %p", arr, tail);
            end
        endmodule
    )");
    CHECK(c.out == "'{10, 11, 0, 0} '{12, 13}\n");
}

TEST_CASE("an unpack in a `fork` block of a constructor assigns a constant as an assignment there does (LRM 8.19)") {
    CHECK(run_capture_err(R"(
        module t;
            class C;
                const byte id;
                byte b;
                function new(shortint v); fork {>>{this}} = v; join_none endfunction
            endclass
            C c;
            initial begin c = new(16'h0102); #1 $display("%0d %0d", c.id, c.b); end
        endmodule
    )")
            .out == "1 2\n");
}

// A new element would have a null handle and no entries, so none is added. What is left is for a later operand, and
// surplus bits are dropped (11.4.14.3).
TEST_CASE("a queue whose new elements take no bits keeps its size (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            class C; byte a; endclass
            typedef struct { C h; byte aa [int]; } e_t;
            typedef struct { C h; shortint p [$]; } p_t;
            e_t e, q [$];
            p_t r [$];
            C handles [$];
            byte p [$];
            initial begin
                q = '{e, e};
                q[1].h = new;
                {>>{q}} = 8'h11;
                $display("%0d %0d", q.size(), q[1].h.a);
                {>>{r}} = 16'h0203;
                $display("%0d %p", r.size(), r[0].p);
                {>>{q}} = 16'h3344;
                $display("%0d %0d", q.size(), q[1].h.a);
                {>>{q, p}} = 24'h556677;
                $display("%0d %0d %p", q.size(), q[1].h.a, p);
                handles = '{q[1].h, null};
                {>>{handles, p}} = 24'h010203;
                $display("%0d %0d %p", handles.size(), handles[0].a, p);
            end
        endmodule
    )");
    CHECK(c.out == "2 17\n1 '{515}\n2 51\n2 85 '{102, 119}\n2 1 '{2, 3}\n");
}

TEST_CASE("a `with` range reads an element beside a handle in it (LRM 11.4.14.4)") {
    const Captured c = run_capture_err(R"(
        module t;
            class C; byte a; endclass
            typedef struct { C h; byte b; } e_t;
            e_t  q [$];
            byte p [$];
            initial begin
                q = '{'{null, 8'h00}};
                q[0].h = new;
                {>>{q with [0:0], p with [0 +: q[0].b]}} = 32'h50020708;
                $display("%0d %h %0d %p", q.size(), q[0].h.a, q[0].b, p);
            end
        endmodule
    )");
    CHECK(c.out == "1 50 2 '{7, 8}\n");
}

TEST_CASE("an unpack leaves a queue of `real` alone and reports it once (LRM 11.4.14.1)") {
    const Captured c = run_capture_err(R"(
        module t;
            class C; byte a; real r [$]; byte n [$]; endclass
            C c = new;
            initial begin
                c.r = '{1.5, 2.5};
                {>>{c}} = 24'h010203;
                $display("%0d %p %p", c.a, c.r, c.n);
            end
        endmodule
    )");
    CHECK(c.out == "1 '{1.5, 2.5} '{2, 3}\n");
    const size_t first = c.err.find("cannot be streamed");
    CHECK(first != std::string::npos);
    CHECK(c.err.find("cannot be streamed", first + 1) == std::string::npos);
}

// The function `show` is built when a cast first calls it, and streams by its own rule.
TEST_CASE("a stream in a function that a cast calls takes the whole object (LRM 6.24.3, 11.4.14.1)") {
    const Captured c = run_capture_err(R"(
        module t;
            class B; byte a = 1; endclass
            class D extends B; byte b = 2; endclass
            D d = new;
            int size;
            function automatic B pass(B h);
                byte q [$];
                q = {>>{h}};
                size = q.size();
                return h;
            endfunction
            initial begin
                byte v;
                v = byte'(pass(d));
                $display("%0d %0d", v, size);
            end
        endmodule
    )");
    CHECK(c.out == "1 2\n");
}

TEST_CASE("the size of a cast object is checked when it runs (LRM 6.24.3)") {
    const auto run = [](std::string_view setup) {
        return run_capture_err("module t; class C; byte a = 1; byte q [$]; endclass C c; int i; initial begin " +
                               std::string(setup) + " i = int'(c); $display(\"%h\", i); end endmodule");
    };
    CHECK(run("c = new; c.q = '{2, 3, 4};").out == "01020304\n");
    for (const std::string_view wrong : { "", "c = new;", "c = new; c.q = '{2, 3, 4, 5};" }) {
        CAPTURE(wrong);
        const Captured c = run(wrong);
        CHECK(c.out.empty());
        CHECK(c.err.find("(LRM 6.24.3)") != std::string::npos);
    }
}

// The class of the handle decides about hidden members, so a base class can pack all of an object.
TEST_CASE("a base class streams the hidden members of a derived object (LRM 11.4.14.1)") {
    const Captured c = run_capture_err(R"(
        module t;
            class B;
                byte a = 1;
                function int size(); byte q [$]; q = {>>{this}}; return q.size(); endfunction
            endclass
            class D extends B; local byte s = 2; byte p = 3; endclass
            D d = new;
            initial $display("%0d", d.size());
        endmodule
    )");
    CHECK(c.out == "3\n");
}

// The class of a handle in an object says whether it is accessible, and the place of the stream
// from where.
TEST_CASE("a handle in an object is streamed only where its hidden members are accessible (LRM 11.4.14.1)") {
    const Captured c = run_capture_err(R"(
        module t;
            typedef class Outer;
            class Inner;
                local byte x = 7;
                static function void show(Outer o);
                    byte q [$];
                    q = {>>{o}};
                    $display("inside %0d", q.size());
                endfunction
            endclass
            class Outer; byte a = 1; Inner h; byte b = 2; endclass
            class P; protected byte p = 5; endclass
            class Q extends P;
                P other;
                function void show();
                    byte q [$];
                    other = new;
                    q = {>>{this}};
                    $display("protected %0d", q.size());
                endfunction
            endclass
            Outer o = new;
            Q     p = new;
            byte  q [$];
            initial begin
                q = {>>{o}};
                $display("null %0d", q.size());
                o.h = new;
                Inner::show(o);
                p.show();
                $display("errors follow");
                q = {>>{o}};
                $display("outside %0d", q.size());
            end
        endmodule
    )");
    CHECK(c.out == "null 2\ninside 3\nprotected 2\nerrors follow\noutside 2\n");
    const std::string_view report = "a handle of class 'Inner' is not streamed";
    CHECK(c.err.find(report) != std::string::npos);
    CHECK(c.err.find(report) == c.err.rfind(report));
}

TEST_CASE("a cycle of handles whose bits are taken ends the run (LRM 11.4.14.1)") {
    for (const std::string_view use : { "q = {>>{a}}",
                                        "q = bytes_t'(a)",
                                        "n = $bits(a)",
                                        "n = $countones(a)",
                                        "{>>{a}} = 96'h1",
                                        "{>>{a, q with [0 +: a.v]}} = 96'h1" }) {
        CAPTURE(use);
        const Captured c = run_capture_err(R"(
            module t;
                typedef byte bytes_t [$];
                class N; int v; N next; endclass
                N a = new, b = new;
                byte q [$];
                int n;
                initial begin
                    a.next = b;
                    )" + std::string(use) + R"(;
                    $display("two objects");
                    b.next = a;
                    )" + std::string(use) + R"(;
                    $display("unreachable");
                end
            endmodule
        )");
        CHECK(c.out == "two objects\n");
        CHECK(c.err.find("a cycle of handles") != std::string::npos);
    }
}

// The count is in an object that the statement writes. Nothing is written if the source is too short, and once if not.
// What a function in the range reads is the object, which still has its old value.
TEST_CASE("a `with` range reads an object that is an operand before it (LRM 11.4.14.4)") {
    const auto run = [](std::string_view source, std::string_view count) {
        return run_capture_err(R"(
            module t;
                class Tail; byte t = 7; byte aa [int]; endclass
                class Header; byte len = 1; Tail tail = new; endclass
                Header h = new, alias_of_h = h;
                byte data [], src [];
                int  wakes = 0;
                function automatic int count(); return h.len; endfunction
                always @(h.len) wakes++;
                initial begin
                    h.tail.aa[5] = 9;
                    #1 src = )" +
                               std::string(source) +
                               R"(;
                    {>>{h, data with [0 +: )" +
                               std::string(count) + R"(]}} = src;
                end
                final $display("%0d %h %h %0d %0d", h.len, h.tail.t, h.tail.aa[5], data.size(), wakes);
            endmodule
        )");
    };
    CHECK(run("'{8'h02, 8'h61, 8'h11, 8'h22, 8'h33}", "alias_of_h.len").out == "2 61 11 2 1\n");
    CHECK(run("'{8'h02, 8'h61, 8'h11, 8'h22, 8'h33}", "count()").out == "2 61 11 1 1\n");
    const Captured bad = run("'{8'h7F, 8'h61, 8'h62}", "alias_of_h.len");
    CHECK(bad.out == "1 07 09 0 0\n");
    CHECK(bad.err.find("FATAL") != std::string::npos);
}

// Each instance has its own class, and so does each top.
TEST_CASE("objects of classes declared in instances are streamed (LRM 11.4.14.1)") {
    const Captured c = run_capture_err(R"(
        module m #(int W = 8);
            class C; logic [W-1:0] a; endclass
            class X extends C; shortint s; endclass
            X x = new;
            C c = x;
            byte q [$];
            initial begin
                x.a = 'h5A;
                x.s = 16'h1234;
                q = {>>{c}};
                $display("%m %0d %h", q.size(), q[0]);
                {<<8{c}} = {x.s, x.a};
                $display("%m %h %h", x.a, x.s);
            end
        endmodule
        module one; m #(8) a (); m #(16) b (); endmodule
        module two; m #(8) c (); endmodule
    )");
    for (const std::string_view line :
         { "one.a 3 5a", "one.b 4 00", "two.c 3 5a", "one.a 5a 3412", "one.b 5a00 3412" }) {
        CAPTURE(line);
        CAPTURE(c.out);
        CHECK(c.out.find(line) != std::string::npos);
    }
}

TEST_CASE("a nonblocking unpack into an object is refused, as an assignment to its members is") {
    clotho::test::check_error(
      lower_text("module t; class C; byte a; endclass C c = new; initial {>>{c}} <= 8'h1; endmodule"),
      ErrorReason::Unsupported,
      "nonblocking assignment to a class property is not supported");
}

// Each member of a cast is assigned as a variable of its type is, so a 2-state one drops x and z even
// where nothing stores the cast (LRM 6.24.3).
TEST_CASE("a bit-stream cast to a structure with 2-state and 4-state members (LRM 6.24.3)") {
    const Captured c = run_capture_err(R"(
        module t;
            typedef struct { bit [7:0] len; logic [7:0] data; } S;
            typedef logic [15:0] W;
            typedef logic [7:0] L2 [2];
            logic [15:0] bus = 16'hxx05, w;
            L2 l;
            initial begin
                w = W'(S'(bus));
                $write("%h ", w);
                w = {>>{S'(bus)}};
                $write("%h ", w);
                l = L2'(S'(bus));
                $write("%h%h ", l[0], l[1]);
                $display("%b %0d", $isunknown(S'(bus)), $countbits(S'(16'hxxxx), 'x));
            end
        endmodule
    )");
    CHECK(c.out == "0005 0005 0005 0 8\n");
}

// The elements are the same, so only the number of them can be wrong.
TEST_CASE("a cast of a queue to a fixed-size array checks its size (LRM 6.24.3)") {
    const auto run = [](std::string_view values, std::string_view statement) {
        return run_capture_err("module t; typedef byte B3 [3]; typedef struct { byte a, b, c; } S; "
                               "byte q [$] = " +
                               std::string(values) +
                               ", r [$]; bit [23:0] w; S s; "
                               "initial begin " +
                               std::string(statement) +
                               " #1 $write(\"%h\", w); foreach (r[i]) $write(\" %h\", r[i]); $display; end endmodule");
    };
    const std::pair<std::string_view, std::string_view> cases[] = {
        { "w = {>>{B3'(q)}};", "010203\n" },       { "w = {<<8{B3'(q)}};", "030201\n" },
        { "r = {B3'(q)};", "000000 01 02 03\n" },  { "r <= B3'(q);", "000000 01 02 03\n" },
        { "w = $countones(B3'(q));", "000004\n" }, { "s = S'(q); w = {>>{s}};", "010203\n" },
    };
    for (const auto& [statement, out] : cases) {
        CAPTURE(statement);
        CHECK(run("'{1, 2, 3}", statement).out == out);
        for (const std::string_view wrong : { "'{1, 2}", "'{1, 2, 3, 4, 5}" }) {
            CAPTURE(wrong);
            const Captured c = run(wrong, statement);
            CHECK(c.out.empty());
            CHECK(c.err.find("(LRM 6.24.3)") != std::string::npos);
        }
    }
}

// Elements that hold a string are copied, so it is their number that is compared.
TEST_CASE("a cast of a queue of strings to a fixed-size array checks its element count (LRM 7.6)") {
    const auto run = [](std::string_view values) {
        return run_capture_err("module t; typedef string S2 [2]; string q [$] = " + std::string(values) +
                               "; S2 s; initial begin s = S2'(q); $display(\"%p\", s); end endmodule");
    };
    CHECK(run("'{\"ab\", \"cde\"}").out == "'{\"ab\", \"cde\"}\n");
    for (const std::string_view wrong : { "'{\"abcde\"}", "'{\"a\", \"b\", \"c\"}" }) {
        CAPTURE(wrong);
        const Captured c = run(wrong);
        CHECK(c.out.empty());
        CHECK(c.err.find("does not have as many elements as its type (LRM 7.6)") != std::string::npos);
    }
}

// The stream is held during the wait: words of it, and the bits past them.
TEST_CASE("an unpack that waits keeps a stream of any length (LRM 9.4.5, 11.4.14.3)") {
    const Captured c = run_capture_err(R"(
        module t;
            bit         src [$], dst [$];
            logic [6:0] head;
            int         wrong = 0;
            initial begin
                foreach_length: for (int n = 7; n < 200; n += 19) begin
                    src = {};
                    for (int i = 0; i < n; i++) src.push_back(i % 3 == 0);
                    {>>{head, dst}} = #1 {>>{src}};
                    if (dst.size() != n - 7) wrong++;
                    foreach (dst[i]) if (dst[i] != ((i + 7) % 3 == 0)) wrong++;
                    if (head != 7'b1001001) wrong++;
                end
                $display("%0d wrong", wrong);
            end
        endmodule
    )");
    CHECK(c.out == "0 wrong\n");
}

TEST_CASE("stream reversal code shapes: bitreverse, bswap, and terms for other slice sizes") {
    const auto src = [](std::string_view type, std::string_view slice) {
        return "module m(input " + std::string(type) + " [63:0] a, output " + std::string(type) +
               " [63:0] y);\n  assign y = {<<" + std::string(slice) + " {a}};\nendmodule\n";
    };
    const std::string rev = emit_raw(src("bit", ""));
    CHECK(rev.find("@llvm.bitreverse.i64") != std::string::npos);
    const std::string swap = emit_raw(src("bit", "8"));
    CHECK(swap.find("@llvm.bswap.i64") != std::string::npos);
    CHECK(swap.find("@llvm.bitreverse") == std::string::npos);
    // 4-state: each plane is reversed by itself.
    CHECK(emit_raw(src("logic", "8")).find("@llvm.bswap.i64") != std::string::npos);
    // Three whole bytes are padded to a word llvm.bswap accepts and shifted back.
    const std::string odd =
      emit_raw("module m(input bit [23:0] a, output bit [23:0] y); assign y = {<<8 {a}}; endmodule");
    CHECK(odd.find("@llvm.bswap.i32") != std::string::npos);
    CHECK(odd.find("lshr i32") != std::string::npos);
    // Many blocks of 2 to 4 bits: one reversal and a fixup, however many blocks there are. Blocks
    // of 4 bits in whole bytes start from a byte reversal.
    const auto wide = [](std::string_view slice) {
        return emit_raw("module m(input bit [1023:0] a, output bit [1023:0] y); assign y = {<<" + std::string(slice) +
                        " {a}}; endmodule");
    };
    CHECK(wide("2").find("@llvm.bitreverse.i1024") != std::string::npos);
    CHECK(wide("4").find("@llvm.bswap.i1024") != std::string::npos);
    // Wider blocks: no intrinsic, one shift and mask per block.
    const std::string gen = emit_raw(src("bit", "16"));
    CHECK(gen.find("@llvm.bswap") == std::string::npos);
    CHECK(gen.find("@llvm.bitreverse") == std::string::npos);
    CHECK(gen.find("and i64") != std::string::npos);
}
