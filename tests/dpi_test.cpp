#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include <llvm/Support/raw_ostream.h>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Codegen.h"
#include "ir/Jit.h"
#include "runtime/svdpi.h"

using namespace clotho;
using test::run_capture;

// DPI-C open-array imports (LRM 35.5.6.2) used by the open-array tests below. They
// are external-linkage `extern "C"` symbols the JIT's process-symbol generator
// resolves through dlsym(RTLD_DEFAULT) (clotho_test is built with ENABLE_EXPORTS),
// the same path the libc/libm scalar imports use. Each exercises an svOpenArray
// accessor path: element pointer (zero-copy) and per-element vecval copy (marshal).
extern "C" {

// Zero-copy int elements: sum via element pointers (svGetArrElemPtr1). Also probes
// svSize / svLow / svHigh / svLeft / svRight for a 1-D handle.
int dpi_oa_sum_int(const svOpenArrayHandle h) {
    long acc = 0;
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        acc += *static_cast<int*>(svGetArrElemPtr1(h, i));
    }
    return static_cast<int>(acc);
}

int dpi_oa_byte_sum(const svOpenArrayHandle h) {
    int acc = 0;
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        acc += *static_cast<signed char*>(svGetArrElemPtr1(h, i));
    }
    return acc;
}

int dpi_oa_short_sum(const svOpenArrayHandle h) {
    int acc = 0;
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        acc += *static_cast<short*>(svGetArrElemPtr1(h, i));
    }
    return acc;
}

long long dpi_oa_long_sum(const svOpenArrayHandle h) {
    long long acc = 0;
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        acc += *static_cast<long long*>(svGetArrElemPtr1(h, i));
    }
    return acc;
}

// Marshalled logic[7:0] elements: OR-reduce the aval and bval planes so the caller
// can assert x/z survived the aval/bval marshal. Returns (bval_or << 8) | aval_or.
int dpi_oa_logic_planes(const svOpenArrayHandle h) {
    unsigned aval_or = 0;
    unsigned bval_or = 0;
    for (int i = svLeft(h, 1); ; i += (svLeft(h, 1) <= svRight(h, 1) ? 1 : -1)) {
        svLogicVecVal v;
        svGetLogicArrElem1VecVal(&v, h, i);
        aval_or |= v.aval & 0xff;
        bval_or |= v.bval & 0xff;
        if (i == svRight(h, 1)) {
            break;
        }
    }
    return static_cast<int>((bval_or << 8) | aval_or);
}

// Marshalled bit[15:0] elements: XOR-reduce (svGetBitArrElem1VecVal).
int dpi_oa_bit_xor(const svOpenArrayHandle h) {
    unsigned acc = 0;
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        svBitVecVal v;
        svGetBitArrElem1VecVal(&v, h, i);
        acc ^= v & 0xffff;
    }
    return static_cast<int>(acc);
}

// output: fill an int array with i*i (zero-copy write through element pointers).
void dpi_oa_fill_sq(const svOpenArrayHandle h) {
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        *static_cast<int*>(svGetArrElemPtr1(h, i)) = i * i;
    }
}

// Writes 1, 2, 3, 4 to `a`, then to `b` what it reads from `a`: each element of `a` times 10 plus its
// mirror. Separate storage for the two keeps both.
void dpi_oa_write_both(const svOpenArrayHandle a, const svOpenArrayHandle b) {
    int* x = static_cast<int*>(svGetArrayPtr(a));
    int* y = static_cast<int*>(svGetArrayPtr(b));
    for (int i = 0; i < 4; ++i) {
        x[i] = i + 1;
    }
    for (int i = 0; i < 4; ++i) {
        y[i] = x[i] * 10 + x[3 - i];
    }
}

// b[i] = a[3 - i] + 100. In place, the second half would read what the first wrote.
void dpi_oa_reverse_add(const svOpenArrayHandle a, const svOpenArrayHandle b) {
    const int* x = static_cast<const int*>(svGetArrayPtr(a));
    int*       y = static_cast<int*>(svGetArrayPtr(b));
    for (int i = 0; i < 4; ++i) {
        y[i] = x[3 - i] + 100;
    }
}

// input bit[63:0]: XOR-reduce, reading each element as two svBitVecVal chunks —
// exercises the wide (33..64-bit) two-chunk marshal.
long long dpi_oa_xor64(const svOpenArrayHandle h) {
    unsigned long long acc = 0;
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        svBitVecVal v[2];
        svGetBitArrElem1VecVal(v, h, i);
        acc ^= (static_cast<unsigned long long>(v[1]) << 32) | v[0];
    }
    return static_cast<long long>(acc);
}

// input bit[127:0] (> 64-bit -> inline-IR marshal, 4 chunks): XOR every 32-bit chunk
// of every element.
int dpi_oa_fold128(const svOpenArrayHandle h) {
    unsigned acc = 0;
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        svBitVecVal v[4];
        svGetBitArrElem1VecVal(v, h, i);
        acc ^= v[0] ^ v[1] ^ v[2] ^ v[3];
    }
    return static_cast<int>(acc);
}

// inout logic[99:0] (> 64-bit, W not 32-aligned -> exercises the unaligned may
// extract/insert): overwrite each element with a definite 0x3<<96 | 0xF, clearing
// any x/z. Verifies the wide-IR write-back.
void dpi_oa_set100(const svOpenArrayHandle h) {
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        svLogicVecVal v[4] = {};
        v[0].aval = 0xF;
        v[3].aval = 0x3;
        svPutLogicArrElem1VecVal(h, v, i);
    }
}

// inout: increment each definite logic[7:0] element (marshalled read + write-back).
void dpi_oa_inc_logic(const svOpenArrayHandle h) {
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        svLogicVecVal v;
        svGetLogicArrElem1VecVal(&v, h, i);
        const unsigned val = ((v.aval & ~v.bval) + 1) & 0xff;
        v.aval = val;
        v.bval = 0;
        svPutLogicArrElem1VecVal(h, &v, i);
    }
}

// input + output: write the input's elements into the output in reverse order.
void dpi_oa_reverse(const svOpenArrayHandle in, const svOpenArrayHandle out) {
    const int n = svSize(in, 1);
    for (int k = 0; k < n; ++k) {
        *static_cast<int*>(svGetArrElemPtr1(out, svLow(out, 1) + k)) =
          *static_cast<int*>(svGetArrElemPtr1(in, svHigh(in, 1) - k));
    }
}

// inout: add one to each int element.
void dpi_oa_increment(const svOpenArrayHandle h) {
    for (int i = svLow(h, 1); i <= svHigh(h, 1); ++i) {
        *static_cast<int*>(svGetArrElemPtr1(h, i)) += 1;
    }
}

// inout: change nothing.
void dpi_oa_keep(const svOpenArrayHandle) {}

// Bit 0: the first index is in range, bit 1: one below it is NULL, bit 2: one above the
// last is NULL (H.12.4). The 1 bit stands for the NULL test returning false.
int dpi_oa_null_outside(const svOpenArrayHandle h) {
    const int lo = svLow(h, 1);
    const int hi = svHigh(h, 1);
    return (svGetArrElemPtr1(h, lo) != nullptr) | ((svGetArrElemPtr1(h, lo - 1) == nullptr) << 1) |
           ((svGetArrElemPtr1(h, hi + 1) == nullptr) << 2);
}

// An index above the range leaves the value of svGetBitArrElem1VecVal alone.
unsigned dpi_oa_get_outside(const svOpenArrayHandle h) {
    svBitVecVal v = 0x5a;
    svGetBitArrElem1VecVal(&v, h, svHigh(h, 1) + 1);
    return v;
}

// Bit 0: svLow is 0, bit 1: svHigh is -1, bit 2: $increment is -1, bit 3: no element
// pointer. These are the answers for an empty dynamic dimension (LRM 20.7).
int dpi_oa_empty_queries(const svOpenArrayHandle h) {
    return (svLow(h, 1) == 0) | ((svHigh(h, 1) == -1) << 1) | ((svIncrement(h, 1) == -1) << 2) |
           ((svGetArrElemPtr1(h, 0) == nullptr) << 3);
}

// The first two elements of the array as the raw C pointer shows them: p[0] * 100 + p[2].
int dpi_oa_raw_order(const svOpenArrayHandle h) {
    const int* p = static_cast<const int*>(svGetArrayPtr(h));
    return p[0] * 100 + p[2];
}

// The number of elements whose svGetArrElemPtr1 is not the raw pointer plus the C index
// (H.7.3: element min(L,R) has C index 0).
int dpi_oa_elem_vs_raw(const svOpenArrayHandle h) {
    int* const p   = static_cast<int*>(svGetArrayPtr(h));
    const int  low = svLow(h, 1);
    int        bad = 0;
    for (int i = low; i <= svHigh(h, 1); ++i) {
        bad += static_cast<int*>(svGetArrElemPtr1(h, i)) != p + (i - low);
    }
    return bad;
}

// inout: add k + 1 to the element of C index k, through the raw pointer.
void dpi_oa_raw_bump(const svOpenArrayHandle h) {
    int* p = static_cast<int*>(svGetArrayPtr(h));
    for (int k = 0; k < svSize(h, 1); ++k) {
        p[k] += k + 1;
    }
}

// The first chunk of element 0 in C order, through the raw pointer.
unsigned dpi_oa_raw_first_bitvec(const svOpenArrayHandle h) {
    return static_cast<const svBitVecVal*>(svGetArrayPtr(h))[0];
}

// The size of the array the formal is bound to.
int dpi_oa_count(const svOpenArrayHandle h) {
    return svSize(h, 1);
}

int dpi_sub(int x, int y) {
    return x - y;
}

} // extern "C"

namespace {

// Lower a design expected to fail a DPI guard; return the rendered diagnostics.
std::string lower_fail(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_FALSE(r.ok);
    return r.diagnostic_text();
}

// Lower and emit textual LLVM IR. Thunk emission is driven by module_.dpi_exports,
// so the IR is where per-top export binding is observable — the C-side round trip
// itself needs a .o and stays the verilator CLI cross-check.
std::string emit_llvm_text(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::string              text;
    llvm::raw_string_ostream os(text);
    REQUIRE(ir::emit_llvm(*r.module, os));
    return text;
}

// The text of one emitted LLVM definition, from its `define` line to the closing
// brace, so a check can see what a thunk reaches whether or not the optimizer
// inlined the SV function into it.
std::string llvm_definition(const std::string& ir_text, std::string_view name) {
    const std::string needle = "@" + std::string(name) + "(";
    for (size_t at = ir_text.find(needle); at != std::string::npos; at = ir_text.find(needle, at + 1)) {
        const size_t nl   = ir_text.rfind('\n', at);
        const size_t line = nl == std::string::npos ? 0 : nl + 1;
        if (ir_text.compare(line, 7, "define ") != 0) {
            continue;
        }
        const size_t end = ir_text.find("\n}", at);
        REQUIRE(end != std::string::npos);
        return ir_text.substr(line, end - line);
    }
    FAIL("no LLVM definition of ", name);
    return {};
}

#if !defined(_WIN32)
// A simulation that links the relocatable object `object` (`--dpi-lib`): the C side
// of a design whose C calls an export. Only an object can, because the export's
// thunk lives in the JIT's own dylib, which a shared library cannot see.
ir::SimulationConfig linking(std::string_view object) {
    ir::SimulationConfig config;
    config.dpi_libs.emplace_back(object);
    return config;
}

// The same, in a child process: for a design that ends in a runtime fatal.
test::DesignRun run_captured_linking(std::string_view source, std::string_view object) {
    return test::run_design_captured(source, "CLOTHO_TEST_DPI_LIB=\"" + std::string(object) + "\" ");
}
#endif

} // namespace

// An open-array (`[]`) input formal (LRM 35.5.6.2) arrives as an svOpenArrayHandle
// whose bounds come from the actual. A named-scalar (`int`) element is zero-copy —
// Clotho's narrow `[N x i32]` element storage is already the C `int[]`, so the
// descriptor points straight at the design array (no marshal).
TEST_CASE("DPI import: open array of int is zero-copy") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_sum_int(input int a[]);
          int arr[0:4];
          initial begin
            arr[0]=1; arr[1]=2; arr[2]=3; arr[3]=4; arr[4]=5;
            $display("%0d", dpi_oa_sum_int(arr));   // 15
          end
        endmodule)";
    CHECK(run_capture(src) == "15\n");
}

// LRM 7.4.5, 35.5.6.1: a slice is an array, so it passes to an open-array formal.
TEST_CASE("DPI import: open array over a slice") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_sum_int(input int a[]);
          import "DPI-C" function int dpi_oa_logic_planes(input logic [7:0] a[]);
          int arr[4] = '{1, 2, 3, 4};
          // One bit an element, and never z: an OR of the selected elements names them.
          logic [7:0] bits[5] = '{8'h01, 8'h02, 8'h04, 8'h08, 8'h10};
          initial $display("%0d %0h", dpi_oa_sum_int(arr[1:2]), dpi_oa_logic_planes(bits[1:3]));
        endmodule)";
    CHECK(run_capture(src) == "5 e\n");
}

// A packed `logic[7:0]` element is marshalled into a contiguous svLogicVecVal buffer
// (rt_dpi_pack_arr_logic). x/z bits survive as aval/bval. Descending bounds ([3:1])
// verify the svLeft/svRight/svLow/svHigh index normalization.
TEST_CASE("DPI import: open array of logic marshals x/z (descending bounds)") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_logic_planes(input logic [7:0] b[]);
          logic [7:0] la[3:1];
          initial begin
            la[3]=8'hA5; la[2]=8'b1010_xz01; la[1]=8'hff;
            $display("%0h", dpi_oa_logic_planes(la));
          end
        endmodule)";
    // aval_or = A5 | A9 | FF = FF; bval_or (x/z bits) = 00 | 0C | 00 = 0C.
    CHECK(run_capture(src) == "cff\n");
}

// A packed `bit[15:0]` (2-state) element marshals through svBitVecVal.
TEST_CASE("DPI import: open array of bit vector marshals to svBitVecVal") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_bit_xor(input bit [15:0] b[]);
          bit [15:0] bv[0:2];
          initial begin
            bv[0]=16'h1234; bv[1]=16'hABCD; bv[2]=16'h0001;
            $display("%0h", dpi_oa_bit_xor(bv));   // 1234 ^ ABCD ^ 0001 = B9F8
          end
        endmodule)";
    CHECK(run_capture(src) == "b9f8\n");
}

// An `output` open array: the C writes elements back. A named-scalar (`int`)
// element is zero-copy, so the C writes the design storage directly (no copy-back).
TEST_CASE("DPI import: output open array (zero-copy write-back)") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function void dpi_oa_fill_sq(output int a[]);
          int arr[0:4];
          initial begin
            dpi_oa_fill_sq(arr);
            $display("%0d %0d %0d %0d %0d", arr[0], arr[1], arr[2], arr[3], arr[4]);
          end
        endmodule)";
    CHECK(run_capture(src) == "0 1 4 9 16\n");
}

// An `inout` open array of a packed `logic[7:0]` element: marshalled in, the C
// mutates it, and the scratch is unpacked back into the design storage after the
// call (rt_dpi_unpack_arr_logic).
TEST_CASE("DPI import: inout open array marshals in and back") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function void dpi_oa_inc_logic(inout logic [7:0] b[]);
          logic [7:0] la[0:2];
          initial begin
            la[0]=8'd10; la[1]=8'd20; la[2]=8'd99;
            dpi_oa_inc_logic(la);
            dpi_oa_inc_logic(la[1:2]);
            $display("%0d %0d %0d", la[0], la[1], la[2]);
          end
        endmodule)";
    CHECK(run_capture(src) == "11 22 101\n");
}

// A 33..64-bit packed element marshals into two svVecVal words per element (the
// mm plane is split through a 128-bit intermediate). bit[63:0] here.
TEST_CASE("DPI import: open array of 64-bit vector (two-chunk marshal)") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function longint dpi_oa_xor64(input bit [63:0] a[]);
          bit [63:0] a[0:2];
          initial begin
            a[0]=64'h1122334455667788; a[1]=64'hAAAABBBBCCCCDDDD; a[2]=64'h1;
            $display("%h", dpi_oa_xor64(a));
          end
        endmodule)";
    // 0x1122334455667788 ^ 0xAAAABBBBCCCCDDDD ^ 0x1 = 0xBB8888FF99AAAA54.
    CHECK(run_capture(src) == "bb8888ff99aaaa54\n");
}

// A > 64-bit packed element exceeds any native/128-bit integer, so its marshal is
// emitted as inline LLVM IR (native iW/i2W ops) instead of the C runtime. bit[127:0]
// input: four svVecVal chunks per element.
TEST_CASE("DPI import: open array of 128-bit vector (inline-IR marshal)") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_fold128(input bit [127:0] a[]);
          bit [127:0] a[0:1];
          initial begin
            a[0]=128'h11112222_33334444_55556666_77778888;
            a[1]=128'hDEADBEEF_CAFEBABE_01234567_89ABCDEF;
            $display("%0d", dpi_oa_fold128(a));
          end
        endmodule)";
    // 0x9CE1_A791 folded across both elements; as a signed int (the return type).
    CHECK(run_capture(src) == "-1663368111\n");
}

// An inout > 64-bit element whose width is NOT 32-aligned (logic[99:0], W=100): the
// `may` region starts mid-word, so the inline-IR marshal's `lshr i2W, W` crosses a
// 32-bit boundary — the case a hand-written C bignum would need a funnel shift for.
// The C writes a definite value back, clearing the input's x/z.
TEST_CASE("DPI import: inout 100-bit element (unaligned wide write-back)") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function void dpi_oa_set100(inout logic [99:0] b[]);
          logic [99:0] b[0:0];
          initial begin
            b[0]={4'b10xz, 96'hDEADBEEF_00000000_0000FFFF};
            dpi_oa_set100(b);
            $display("%h", b[0]);
          end
        endmodule)";
    CHECK(run_capture(src) == "300000000000000000000000f\n");
}

// A dynamic-array actual (LRM 7.5) passed to an open-array formal: the runtime
// { data, len } handle drives the descriptor — nelem is the runtime size, and a
// named-scalar (int) element is zero-copy (the descriptor points at the heap
// buffer, read and written in place). Same C fns as the fixed-array tests; only the
// actual's storage kind differs. The writing formal is `inout`: LRM 7.7 forbids a
// dynamic array for an `output` one.
TEST_CASE("DPI import: dynamic-array actual is zero-copy (runtime size)") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int  dpi_oa_sum_int(input int a[]);
          import "DPI-C" function void dpi_oa_fill_sq(inout int a[]);
          int da[];
          initial begin
            da = new[5];
            da[0]=10; da[1]=20; da[2]=30; da[3]=40; da[4]=50;
            $display("%0d", dpi_oa_sum_int(da));    // 150
            dpi_oa_fill_sq(da);
            $display("%0d %0d %0d %0d %0d", da[0], da[1], da[2], da[3], da[4]); // 0 1 4 9 16
          end
        endmodule)";
    CHECK(run_capture(src) == "150\n0 1 4 9 16\n");
}

// Two actuals that are one variable get storage of their own, copied out in the order of the formals
// (docs/LRM_NOTES.md note 104), also where the variable is in a generate block of an interface and
// one of its two names goes through a virtual interface.
TEST_CASE("DPI import: one interface variable passed twice as a dynamic array") {
    constexpr std::string_view src = R"(
        interface ifc;
          if (1) begin : g int arr[]; end
        endinterface
        module m;
          import "DPI-C" function void dpi_oa_write_both(inout int a[], inout int b[]);
          import "DPI-C" function void dpi_oa_reverse_add(input int a[], inout int b[]);
          ifc i();
          virtual ifc v = i;
          initial begin
            i.g.arr = '{1, 2, 3, 4};
            dpi_oa_write_both(i.g.arr, v.g.arr);
            $display("%p", i.g.arr);
            i.g.arr = '{1, 2, 3, 4};
            dpi_oa_write_both(v.g.arr, i.g.arr);
            $display("%p", i.g.arr);
            i.g.arr = '{1, 2, 3, 4};
            dpi_oa_reverse_add(i.g.arr, v.g.arr);
            $display("%p", i.g.arr);
            i.g.arr = '{1, 2, 3, 4};
            dpi_oa_reverse_add(v.g.arr, i.g.arr);
            $display("%p", i.g.arr);
          end
        endmodule)";
    CHECK(run_capture(src) == "'{14, 23, 32, 41}\n'{14, 23, 32, 41}\n'{104, 103, 102, 101}\n'{104, 103, 102, 101}\n");
}

// An unallocated / empty dynamic array (size 0, LRM 7.5): the descriptor carries
// nelem 0, and svLow/svHigh return an empty span so a `svLow..svHigh` C loop reads
// nothing (no null-buffer deref).
TEST_CASE("DPI import: empty dynamic-array actual reads as size 0") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_sum_int(input int a[]);
          int da[];
          initial $display("%0d", dpi_oa_sum_int(da));   // 0, no crash
        endmodule)";
    CHECK(run_capture(src) == "0\n");
}

// svGetArrElemPtr1 is NULL for an index outside the array (H.12.4), for an ascending and a
// descending range alike: the bit for each check is set when it holds.
TEST_CASE("DPI import: an element pointer outside the array is NULL") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_null_outside(input int a[]);
          int d[3];
          int e[4:2];
          initial begin
            $display("%0d", dpi_oa_null_outside(d));
            $display("%0d", dpi_oa_null_outside(e));
          end
        endmodule)";
    CHECK(run_capture(src) == "7\n7\n");
}

// svGetBitArrElem1VecVal for an index outside the array copies nothing: the C variable keeps
// the value it had (H.12.5 is silent here; Clotho does not touch memory outside the array).
TEST_CASE("DPI import: a packed element read outside the array leaves the value alone") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_get_outside(input bit [15:0] a[]);
          bit [15:0] bv[0:2];
          initial $display("%0h", dpi_oa_get_outside(bv));
        endmodule)";
    CHECK(run_capture(src) == "5a\n");
}

// The queries of an empty dynamic array (LRM 20.7): $low 0, $high -1, $increment -1, and no
// element.
TEST_CASE("DPI import: queries of an empty dynamic array") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_empty_queries(input int a[]);
          int da[];
          initial $display("%0d", dpi_oa_empty_queries(da));
        endmodule)";
    CHECK(run_capture(src) == "15\n");
}

// A descending unpacked range is laid out from its lowest index up (H.7.3): the raw pointer's
// p[0] is f[2] and p[2] is f[4] for `int f[4:2]`, and every element pointer agrees with it.
TEST_CASE("DPI import: a descending open array is laid out from its lowest index") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_raw_order(input int a[]);
          import "DPI-C" function int dpi_oa_elem_vs_raw(input int a[]);
          int f[4:2];
          initial begin
            f[2] = 20; f[3] = 30; f[4] = 40;
            $display("%0d", dpi_oa_raw_order(f));   // 20 * 100 + 40
            $display("%0d", dpi_oa_elem_vs_raw(f)); // 0 mismatches
          end
        endmodule)";
    CHECK(run_capture(src) == "2040\n0\n");
}

// An inout descending array: C adds k + 1 to the element of C index k through the raw pointer,
// so the copy back must put each value in the element that C index names (H.7.3).
TEST_CASE("DPI import: an inout descending array is copied back to the right elements") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function void dpi_oa_raw_bump(inout int a[]);
          int f[4:2];
          initial begin
            f[2] = 20; f[3] = 30; f[4] = 40;
            dpi_oa_raw_bump(f);
            $display("%0d %0d %0d", f[2], f[3], f[4]);  // 21 32 43
          end
        endmodule)";
    CHECK(run_capture(src) == "21 32 43\n");
}

// A packed element of a descending array: the raw chunk of C index 0 is bv[2], the lowest index.
TEST_CASE("DPI import: a descending packed open array is laid out from its lowest index") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_raw_first_bitvec(input bit [15:0] a[]);
          bit [15:0] bv[4:2];
          initial begin
            bv[2] = 16'd1; bv[3] = 16'd2; bv[4] = 16'd3;
            $display("%0d", dpi_oa_raw_first_bitvec(bv));  // 1
          end
        endmodule)";
    CHECK(run_capture(src) == "1\n");
}

// A 1M-element packed open array passed from a function, from a function nested in another, from a
// task and from a continuous assignment: the marshal buffer is on the heap, not the native stack
// (LRM 35.5.6.1).
TEST_CASE("DPI import: a large packed open array is passed from a function, a task and an assignment") {
    constexpr std::string_view src = R"(
        module t;
          import "DPI-C" function int dpi_oa_count(input logic [7:0] a[]);
          logic [7:0] m[0:1048575];
          int s, c, k;
          function automatic int h(); return dpi_oa_count(m); endfunction
          function automatic int g(); return h(); endfunction
          task automatic t_load(); k += dpi_oa_count(m); endtask
          function automatic void load(); s += g(); endfunction
          assign c = g();
          initial begin
            m[1] = 1;
            load();
            t_load();
            #1 $display("s=%0d c=%0d k=%0d", s, c, k);
          end
        endmodule)";
    CHECK(run_capture(src) == "s=1048576 c=1048576 k=1048576\n");
}

// Every formal is named, so arguments can be bound by name (LRM 35.6).
TEST_CASE("DPI import: named arguments bind when every formal is named") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_sub(input int x, input int y);
          initial $display("%0d", dpi_sub(.y(2), .x(9)));   // 9 - 2
        endmodule)";
    CHECK(run_capture(src) == "7\n");
}

// Out-of-scope constructs must fail loudly with a TODO, never silently miscompile.
// Each is a distinct guard in build_dpi_import.
TEST_CASE("DPI import: unsupported forms are rejected") {
    SUBCASE("output string argument (unbounded-buffer hazard, deferred)") {
        constexpr std::string_view src = R"(
            module m;
              import "DPI-C" function void f(output string s);
              string y;
              initial f(y);
            endmodule)";
        CHECK(lower_fail(src).find("output/inout string") != std::string::npos);
    }
    SUBCASE("`pure` on an imported task (LRM 35.5.1.3)") {
        // "An imported task can never be declared pure." Clotho's severity policy
        // makes slang's -Wdpi-pure-task an error; accepting it would let is_pure
        // mark the C declaration readnone + willreturn, and the optimizer CSE or
        // delete a call kept purely for its side effects.
        constexpr std::string_view src = R"(
            module m;
              import "DPI-C" pure task t(input int x);
              initial t(1);
            endmodule)";
        CHECK(lower_fail(src).find("DPI tasks cannot be marked 'pure'") != std::string::npos);
    }
    SUBCASE("an import task enabled from a function (inherited from slang)") {
        // LRM 35.8's SV-side half: a function may not perform a task enable, so a
        // DPI import task is unreachable from a function body. slang rejects this
        // before lowering ("cannot invoke a task from within a function"), which is
        // what makes the export-thunk legality check the only run-time piece.
        constexpr std::string_view src = R"(
            module m;
              import "DPI-C" task t(input int x);
              function int f(input int y); t(y); return y; endfunction
              initial $display("%0d", f(1));
            endmodule)";
        CHECK(lower_fail(src).find("cannot invoke a task from within a function") != std::string::npos);
    }
    SUBCASE("open array of unsupported element (string)") {
        constexpr std::string_view src = R"(
            module m;
              import "DPI-C" function int f(input string a[]);
              string q[0:1];
              initial void'(f(q));
            endmodule)";
        CHECK(lower_fail(src).find("open-array element type") != std::string::npos);
    }
    SUBCASE("a named argument to an unnamed formal (LRM 35.6)") {
        constexpr std::string_view src = R"(
            module m;
              import "DPI-C" function void f(input int);
              initial f(.a(1));
            endmodule)";
        CHECK(lower_fail(src).find("cannot be bound by name") != std::string::npos);
    }
    SUBCASE("a named argument with an unnamed formal beside it (LRM 35.6)") {
        constexpr std::string_view src = R"(
            module m;
              import "DPI-C" function void f(input int, input int b);
              initial f(1, .b(2));
            endmodule)";
        CHECK(lower_fail(src).find("cannot be bound by name") != std::string::npos);
    }
}

// The C declaration an import task gets: `int`-returning (LRM 35.8) even though
// the SV task has no result, and reached by a plain `call` -- no coroutine ramp,
// no task record -- because T1's import call site cannot suspend.
TEST_CASE("DPI import: a task declares an int-returning C prototype") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" context task t(input int x);
          initial t(7);
        endmodule)";
    const std::string ir = emit_llvm_text(src);
    CHECK(ir.find("declare i32 @t(i32)") != std::string::npos);
}

// Export out-of-scope forms loud-fail (collect_dpi_exports guards).
TEST_CASE("DPI export: unsupported forms are rejected") {
    // LRM 35.8: "All aspects of exported functions described above in 35.7 apply to
    // exported tasks." So an exported TASK inherits every refusal the function path
    // has, rather than slipping past them on a task-only code path.
    SUBCASE("exported task: output string argument (inherited refusal)") {
        constexpr std::string_view src = R"(
            module m;
              export "DPI-C" task t;
              task t(output string s); s = "x"; endtask
            endmodule)";
        CHECK(lower_fail(src).find("output/inout string") != std::string::npos);
    }
    SUBCASE("exported task: unpacked-aggregate argument (inherited refusal)") {
        constexpr std::string_view src = R"(
            module m;
              typedef struct { int a; int b; } p_t;
              export "DPI-C" task t;
              task t(input p_t p); endtask
            endmodule)";
        CHECK(lower_fail(src).find("export argument type is not supported") != std::string::npos);
    }
    SUBCASE("exported task: inout string argument (inherited refusal)") {
        constexpr std::string_view src = R"(
            module m;
              export "DPI-C" task t;
              task t(inout string s); s = "x"; endtask
            endmodule)";
        CHECK(lower_fail(src).find("output/inout string") != std::string::npos);
    }
    SUBCASE("exported string return (returned-char* lifetime)") {
        constexpr std::string_view src = R"(
            module m;
              export "DPI-C" function f;
              function string f(input int x); return "hi"; endfunction
            endmodule)";
        CHECK(lower_fail(src).find("string return is deferred") != std::string::npos);
    }
    SUBCASE("exported output string argument") {
        constexpr std::string_view src = R"(
            module m;
              export "DPI-C" function g;
              function void g(output string s); s = "x"; endfunction
            endmodule)";
        CHECK(lower_fail(src).find("output/inout string") != std::string::npos);
    }
}

// docs/lrm/1016.md: a function of svdpi.h is the simulator's, so an export may not take its
// C name, whether written or taken from the subroutine's; an import of one is legal.
TEST_CASE("an export may not take the C name of an svdpi.h function") {
    for (const std::string_view directive : { "export \"DPI-C\" svSize = function f;",
                                              "export \"DPI-C\" function svGetScope;",
                                              "export \"DPI-C\" svSize = task t;",
                                              // One that Clotho does not provide.
                                              "export \"DPI-C\" svIsDisabledState = function f;" }) {
        CAPTURE(directive);
        const std::string err = lower_fail(std::format(R"(
            module m;
              {}
              function int f(); return 1; endfunction
              task t(); endtask
              function int svGetScope(); return 1; endfunction
            endmodule)",
                                                       directive));
        INFO(err);
        CHECK(err.find("is a function of the simulator's C interface") != std::string::npos);
    }
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
          import "DPI-C" function string svDpiVersion();
          function int svSize(); return 7; endfunction
          export "DPI-C" my_size = function svSize;
          initial $display("%0d %0d", svDpiVersion().len() > 0, svSize());
        endmodule)");
    CHECK(run.out == "1 7\n");
}

// LRM 35.5.4, 35.7: an export takes no property and an import takes at most one.
// Extra properties are diagnosed and skipped on the declaration line instead of
// cascading into a function-body parse error on following lines.
TEST_CASE("DPI property errors stay on the declaration line (LRM 35.5.4, 35.7)") {
    auto check_no_cascade = [](std::string_view src, std::string_view expected_prop) {
        const std::string err = lower_fail(src);
        INFO(err);
        CHECK(err.find("unexpected '" + std::string(expected_prop) + "' property in DPI declaration") !=
              std::string::npos);
        CHECK(err.find("expected statement") == std::string::npos);
        CHECK(err.find("expected 'endfunction'") == std::string::npos);
        CHECK(err.find("expected 'endtask'") == std::string::npos);
        CHECK(err.find("redefinition") == std::string::npos);
    };

    SUBCASE("export with context on function") {
        check_no_cascade(R"(
            module t;
              function int f(int a); return a; endfunction
              export "DPI-C" context function f;
              initial $display("illegal");
            endmodule)",
                         "context");
    }
    SUBCASE("export with pure on function") {
        check_no_cascade(R"(
            module t;
              function int f(int a); return a; endfunction
              export "DPI-C" pure function f;
              initial $display("illegal");
            endmodule)",
                         "pure");
    }
    SUBCASE("export with context on task") {
        check_no_cascade(R"(
            module t;
              task tk(); endtask
              export "DPI-C" context task tk;
              initial $display("illegal");
            endmodule)",
                         "context");
    }
    SUBCASE("export with context before c_identifier") {
        check_no_cascade(R"(
            module t;
              function int f(int a); return a; endfunction
              export "DPI-C" context c_f = function f;
              initial $display("illegal");
            endmodule)",
                         "context");
    }
    SUBCASE("export with context after c_identifier") {
        check_no_cascade(R"(
            module t;
              function int f(int a); return a; endfunction
              export "DPI-C" c_f = context function f;
              initial $display("illegal");
            endmodule)",
                         "context");
    }
    SUBCASE("import with two properties") {
        check_no_cascade(R"(
            module t;
              import "DPI-C" context pure function int g(input int a);
              initial $display("illegal");
            endmodule)",
                         "pure");
    }
    SUBCASE("import with three properties") {
        check_no_cascade(R"(
            module t;
              import "DPI-C" context pure context function int g(input int a);
              initial $display("illegal");
            endmodule)",
                         "pure");
    }
    SUBCASE("import with two properties before c_identifier") {
        check_no_cascade(R"(
            module t;
              import "DPI-C" context pure c_g = function int g(input int a);
              initial $display("illegal");
            endmodule)",
                         "pure");
    }
    SUBCASE("import with property after c_identifier") {
        check_no_cascade(R"(
            module t;
              import "DPI-C" c_g = context function int g(input int a);
              initial $display("illegal");
            endmodule)",
                         "context");
    }
    SUBCASE("valid single-property import and property-less export still lower") {
        const LowerResult r = lower_text(R"(
            module t;
              function int f(int a); return a; endfunction
              export "DPI-C" function f;
              import "DPI-C" context function int g(input int a);
              initial $display("ok");
            endmodule)");
        CHECK_MESSAGE(r.ok, r.diagnostic_text());
    }
}

// The export-TASK thunk's shape, which is where T1 actually lives. Four things
// have to be true of it and none is observable from SV: the C prototype returns
// i32 (LRM 35.8, not the SV task's void), the callee is the task COROUTINE driven
// through its resume/destroy pointers rather than a plain function call, a task
// that fails to complete reaches the T2 fatal, and an entry with no imported-task
// frame live reaches the 35.8 legality fatal.
//
// emit_llvm_text runs the coroutine passes, so the llvm.coro.* intrinsics are
// already gone here -- CoroSplit has rewritten them into the ramp's resume /
// destroy function pointers. Match what survives that: the task coroutine symbol
// (`m.task.<name>`, not the `m.fn.<name>` a plain function would give) and the
// three arms the thunk branches into.
TEST_CASE("DPI export: the exported-task thunk drives a coroutine and guards both fatals") {
    constexpr std::string_view src = R"(
        module m;
          export "DPI-C" task sv_note;
          task sv_note(input int v, output int doubled); doubled = v * 2; endtask
          int r;
          initial sv_note(1, r);
        endmodule)";
    const std::string thunk = llvm_definition(emit_llvm_text(src), "sv_note");
    CHECK(thunk.find("define i32 @sv_note(") != std::string::npos);
    CHECK(thunk.find(".task.sv_note") != std::string::npos);
    CHECK(thunk.find("dpi.task.done") != std::string::npos);
    CHECK(thunk.find("dpi.task.suspended") != std::string::npos);
    CHECK(thunk.find("dpi.task.no_frame") != std::string::npos);
    CHECK(thunk.find("@clotho.dpi.in_import_task") != std::string::npos);
    CHECK(thunk.find("rt_dpi_export_task_suspended") != std::string::npos);
    CHECK(thunk.find("rt_dpi_export_task_no_task_frame") != std::string::npos);
    // 0 = "no disable is active on the current execution thread" (LRM 35.8).
    CHECK(thunk.find("ret i32 0") != std::string::npos);
}

// One c_identifier exported from several scopes (LRM 35.4) is one C symbol. slang
// keeps only the first of them, so the frontend collects every scope's directive
// itself, and the one thunk picks the instance by the scope current when C calls it
// (svSetScope, LRM 35.5.3). A task shares the symbol exactly as a function does.
TEST_CASE("DPI export: one c_identifier from two scopes is one thunk that dispatches on the scope") {
    constexpr std::string_view src = R"(
        module ma;
          export "DPI-C" dup = task t;
          task t(input int x); endtask
        endmodule
        module mb;
          export "DPI-C" dup = task u;
          task u(input int x); endtask
        endmodule)";
    const std::string ir = emit_llvm_text(src);
    size_t             n = 0;
    for (size_t at = ir.find("define i32 @dup("); at != std::string::npos;
         at      = ir.find("define i32 @dup(", at + 1)) {
        ++n;
    }
    CHECK(n == 1);
    const std::string thunk = llvm_definition(ir, "dup");
    CHECK(thunk.find("rt_svdpi_scope_index") != std::string::npos);
    CHECK(thunk.find("rt_dpi_export_no_scope") != std::string::npos);
    CHECK(thunk.find(".task.t") != std::string::npos);
    CHECK(thunk.find(".task.u") != std::string::npos);
}

// The same module instantiated twice exports its function from two scopes, which is
// the shape slang's own dedup hid most often.
TEST_CASE("DPI export: two instances of one module dispatch, one instance does not") {
    constexpr std::string_view two = R"(
        module m;
          export "DPI-C" function who;
          function int who(); return 1; endfunction
        endmodule
        module top; m u0(); m u1(); endmodule)";
    const std::string thunk = llvm_definition(emit_llvm_text(two), "who");
    CHECK(thunk.find("rt_svdpi_scope_index") != std::string::npos);
    CHECK(thunk.find("rt_dpi_export_no_scope") != std::string::npos);

    // A c_identifier with one exporting scope has nothing to choose between, so its
    // thunk is the plain call it has always been (C that reaches a package's export
    // from whatever scope it happens to run in keeps working).
    constexpr std::string_view one = R"(
        module m;
          export "DPI-C" function who;
          function int who(); return 1; endfunction
        endmodule
        module top; m u(); endmodule)";
    const std::string plain = llvm_definition(emit_llvm_text(one), "who");
    CHECK(plain.find("rt_svdpi_scope_index") == std::string::npos);
    CHECK(plain.find("rt_dpi_export_no_scope") == std::string::npos);
}

// Only a `context` import is instrumented (LRM 35.5.3): its call sets the current
// scope to the import's declaration scope for the duration of the call.
TEST_CASE("DPI import: only a context import call sets the scope") {
    SUBCASE("context") {
        constexpr std::string_view src = R"(
            module m;
              import "DPI-C" context function int cf(input int x);
              initial $display("%0d", cf(1));
            endmodule)";
        const std::string ir = emit_llvm_text(src);
        CHECK(ir.find("rt_svdpi_scope_enter") != std::string::npos);
        CHECK(ir.find("rt_svdpi_scope_leave") != std::string::npos);
    }
    SUBCASE("plain import") {
        constexpr std::string_view src = R"(
            module m;
              import "DPI-C" function int abs(input int x);
              initial $display("%0d", abs(-1));
            endmodule)";
        const std::string ir = emit_llvm_text(src);
        CHECK(ir.find("rt_svdpi_scope_enter") == std::string::npos);
        CHECK(ir.find("rt_svdpi_scope_leave") == std::string::npos);
    }
}

// Nothing of the scope machinery is emitted for a design that does not use it.
TEST_CASE("DPI scope: a design without DPI carries no scope machinery") {
    constexpr std::string_view src = R"(
        module m;
          initial $display("hi");
        endmodule)";
    CHECK(emit_llvm_text(src).find("rt_svdpi") == std::string::npos);
}

// An exported FUNCTION keeps the plain-call thunk it always had: no coroutine
// drive, no caller-identity load, no task fatals. The task arm is additive.
TEST_CASE("DPI export: an exported function's thunk is unchanged by the task path") {
    constexpr std::string_view src = R"(
        module m;
          export "DPI-C" function dbl;
          function int dbl(input int x); return x * 2; endfunction
          initial $display("%0d", dbl(21));
        endmodule)";
    const std::string thunk = llvm_definition(emit_llvm_text(src), "dbl");
    CHECK(thunk.find("define i32 @dbl(") != std::string::npos);
    CHECK(thunk.find("llvm.coro.resume") == std::string::npos);
    CHECK(thunk.find("rt_dpi_export_task_suspended") == std::string::npos);
    CHECK(thunk.find("rt_dpi_export_task_no_task_frame") == std::string::npos);
    CHECK(thunk.find("clotho.dpi.caller_proc") == std::string::npos);
}

// A design with NO top module at all (a bare package, or -- the real-world
// trigger -- an interface-only source paired with a package,
// uvm-examples/apb_protocol_monitor and uvm_alu_config_analysis) still
// collects its package-scope export. lower_compilation's per-top loop is what
// normally admits the one-time $unit/package collection ("collect_globals=true
// on the first top"); with zero tops that loop never runs at all, so nothing
// collected it -- a JIT-time "Symbols not found" for any native code that calls
// back into the export (uvm_dpi.o calling m__uvm_report_dpi is the real-world
// trigger). No process reaches the export from the SV side either (there is
// nothing to run), so this checks the thunk emits, not a runtime result.
TEST_CASE("DPI export: a package-scope export is collected in a design with no top module") {
    constexpr std::string_view src = R"(
        package p;
          export "DPI-C" function f;
          function int f(input int x);
            return x * 2;
          endfunction
        endpackage)";
    const std::string ir_text = emit_llvm_text(src);
    CHECK(llvm_definition(ir_text, "f").find("clotho.inst.") == std::string::npos);
}

#if !defined(_WIN32)

// -- svScope (LRM 35.5.3, H.9.3) --
//
// What C sees as the current scope, and so which instance a c_identifier exported
// from several scopes reaches. The C side is tests/dpi_scope/dpi_scope.c, a
// relocatable object linked into the JIT (only an object can call an export); each
// step is a small import and the design prints every result.
//
// No oracle: iverilog's DPI is VPI-based and Verilator keeps one svScope per top, so
// the expected output is derived from the LRM text, read from the public 1800-2017
// edition (the 2023 PDF was not available; the DPI clause numbers are unchanged).
// 35.5.3: "When an import invokes the svSetScope utility prior to calling the export,
// it sets the context explicitly. Otherwise, the context will be the context of the
// instantiated scope where the import declaration is located." H.9.3: svGetScope is
// "the scope of the function's declaration site, not call site", svSetScope "returns
// the previous active scope", svGetScopeFromName "shall be NULL for unrecognized scope
// names" and "it is never possible to share user data storage across different
// contexts".

// The reported bug: two instances of one module export `who`, and C picks one with
// svSetScope. Clotho bound C's `who` to the first instance whatever the scope.
TEST_CASE("DPI scope: svSetScope selects the instance a shared export runs in") {
    constexpr std::string_view src = R"(
        module m #(parameter int ID = 0);
          export "DPI-C" function who;
          function int who(); return ID; endfunction
        endmodule
        module top;
          m #(10) u0();
          m #(11) u1();
          import "DPI-C" function chandle c_scope(input string name);
          import "DPI-C" context function int c_who_in(input chandle s);
          initial begin
            $display("u1 %0d", c_who_in(c_scope("top.u1")));
            $display("u0 %0d", c_who_in(c_scope("top.u0")));
            $display("u1 %0d", c_who_in(c_scope("top.u1")));
          end
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "u1 11\nu0 10\nu1 11\n");
}

// LRM 35.7, 9.4.2. A write an export makes wakes the other processes waiting on the list of the
// process whose import called it.
TEST_CASE("DPI export: its write wakes processes sharing the caller's list") {
    constexpr std::string_view src = R"(
        module top;
          import "DPI-C" context function int c_who_here();
          export "DPI-C" function who;
          int a, b, x, r;
          function int who(); b = a; return 0; endfunction
          always @(a or b) x = a + b;
          always @(a or b) r = c_who_here();
          initial begin
            #1 b = 7;
            #1 a = 3;
            #1 $display("%0d", x);
          end
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "6\n");
}

// Without svSetScope the export runs where the import is declared, so each instance's
// own import reaches its own export. A call chain that leaves for another scope (the
// export calls a package's context import) returns to the scope it left: the C sees
// its own scope again afterwards.
TEST_CASE("DPI scope: a context import runs in its declaration scope and the scope is restored") {
    constexpr std::string_view src = R"(
        package pk;
          import "DPI-C" context function string c_here();
        endpackage
        module m #(parameter int ID = 0);
          export "DPI-C" function who;
          import "DPI-C" context function string c_here();
          import "DPI-C" context function int c_who_here();
          string trail;
          function int who();
            trail = pk::c_here();
            return ID;
          endfunction
          string here;
          int    r;
          initial begin
            #(ID);
            here = c_here();
            r    = c_who_here();
            $display("%s %0d %s", here, r, trail);
          end
        endmodule
        module top;
          m #(1) u0();
          m #(2) u1();
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "top.u0 1 pk\ntop.u1 2 pk\n");
}

// The exported function is the only place that calls a method of either class, and only
// C calls the export. The call through the base handle runs the override (LRM 8.20).
TEST_CASE("DPI export: an exported function calls a virtual method nothing else calls") {
    constexpr std::string_view src = R"(
        module top;
          class Base;
            virtual function int id(); return 1; endfunction
          endclass
          class Derived extends Base;
            virtual function int id(); return 2; endfunction
          endclass
          export "DPI-C" function who;
          import "DPI-C" context function int c_who_here();
          function int who();
            automatic Derived d = new;
            automatic Base    b = d;
            return b.id();
          endfunction
          initial $display("%0d", c_who_here());
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "2\n");
}

// svGetScopeFromName finds every scope that has an export or a context import, however
// deep, and answers NULL for a name that is none; svSetScope returns the scope that was
// current and svGetScope then sees the new one.
TEST_CASE("DPI scope: names resolve for nested scopes, and svSetScope swaps") {
    constexpr std::string_view src = R"(
        module inner;
          import "DPI-C" context function string c_here();
          // Never called: its scope is registered all the same (LRM H.9.3).
        endmodule
        module outer;
          inner i();
        endmodule
        module top;
          outer o();
          import "DPI-C" function chandle c_scope(input string name);
          import "DPI-C" function string c_name(input chandle s);
          import "DPI-C" context function int c_swap(input chandle s);
          initial begin
            $display("%s", c_name(c_scope("top.o.i")));
            $display("%s", c_name(c_scope("top")));
            $display("%s", c_name(c_scope("top.nope")));
            $display("%0d", c_swap(c_scope("top.o.i")));
          end
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "top.o.i\ntop\n(null)\n3\n");
}

// User data belongs to a scope: the same context import declared in two instances
// counts separately, because the two run under different values of svScope.
TEST_CASE("DPI scope: user data is per instance") {
    constexpr std::string_view src = R"(
        module leaf #(parameter int ID = 0);
          import "DPI-C" context function int c_count();
          import "DPI-C" context function string c_here();
          int n1, n2;
          initial begin
            #(ID);
            n1 = c_count();
            n2 = c_count();
            $display("%s %0d %0d", c_here(), n1, n2);
          end
        endmodule
        module top;
          leaf #(1) a();
          leaf #(2) b();
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "top.a 1 2\ntop.b 1 2\n");
}

// A generate block is a scope of its own (LRM H.9.2): the export of each iteration is
// reached by the block's name, though all of them sit in one instance.
TEST_CASE("DPI scope: generate blocks are scopes") {
    constexpr std::string_view src = R"(
        module top;
          for (genvar i = 0; i < 2; i++) begin : blk
            export "DPI-C" function who;
            function int who(); return 100 + i; endfunction
          end
          import "DPI-C" function chandle c_scope(input string name);
          import "DPI-C" function string c_name(input chandle s);
          import "DPI-C" context function int c_who_in(input chandle s);
          initial begin
            $display("%s %0d", c_name(c_scope("top.blk[1]")), c_who_in(c_scope("top.blk[1]")));
            $display("%s %0d", c_name(c_scope("top.blk[0]")), c_who_in(c_scope("top.blk[0]")));
          end
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "top.blk[1] 101\ntop.blk[0] 100\n");
}

// A package and a module may export one c_identifier too (LRM 35.4: different scopes),
// and a package's scope is its name.
TEST_CASE("DPI scope: a package and a module export one c_identifier") {
    constexpr std::string_view src = R"(
        package p;
          export "DPI-C" function who;
          function int who(); return 7; endfunction
        endpackage
        module top;
          export "DPI-C" who = function mine;
          function int mine(); return 8; endfunction
          import "DPI-C" function chandle c_scope(input string name);
          import "DPI-C" context function int c_who_in(input chandle s);
          initial begin
            $display("p %0d", c_who_in(c_scope("p")));
            $display("top %0d", c_who_in(c_scope("top")));
          end
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "p 7\ntop 8\n");
}

// Each of several top-level modules is a scope, and exports from different tops share a
// c_identifier like any others.
TEST_CASE("DPI scope: every top is a scope") {
    constexpr std::string_view src = R"(
        module ta;
          export "DPI-C" function who;
          function int who(); return 1; endfunction
        endmodule
        module tb;
          export "DPI-C" function who;
          function int who(); return 2; endfunction
          import "DPI-C" function chandle c_scope(input string name);
          import "DPI-C" context function int c_who_in(input chandle s);
          initial begin
            $display("ta %0d", c_who_in(c_scope("ta")));
            $display("tb %0d", c_who_in(c_scope("tb")));
          end
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "ta 1\ntb 2\n");
}

// An exported task is reached the same way (LRM 35.8: all of 35.7 applies to it).
TEST_CASE("DPI scope: svSetScope selects the instance a shared exported task runs in") {
    constexpr std::string_view src = R"(
        module m #(parameter int ID = 0);
          export "DPI-C" task who;
          task who(output int o); o = ID; endtask
        endmodule
        module top;
          m #(5) u0();
          m #(6) u1();
          import "DPI-C" function chandle c_scope(input string name);
          import "DPI-C" context task c_who_task(input chandle s, output int r);
          int r;
          initial begin
            c_who_task(c_scope("top.u1"), r);
            $display("u1 %0d", r);
            c_who_task(c_scope("top.u0"), r);
            $display("u0 %0d", r);
          end
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_TASK_OBJECT)) == "u1 6\nu0 5\n");
}

// An export that exists in several scopes but not in the one that is current has no
// instance to run: the call is a located fatal rather than a guess at the first one.
TEST_CASE("DPI scope: a shared export called from a scope that lacks it is a located fatal") {
    constexpr std::string_view src = R"(
        module m #(parameter int ID = 0);
          export "DPI-C" function who;
          function int who(); return ID; endfunction
        endmodule
        module top;
          m #(1) u0();
          m #(2) u1();
          import "DPI-C" context function int c_who_here();
          initial $display("%0d", c_who_here());
        endmodule)";
    const test::DesignRun run = run_captured_linking(src, CLOTHO_DPI_SCOPE_OBJECT);
    CHECK(test::design_exit_code(run) == 1);
    CHECK(run.out.empty());
    CHECK(run.err.find("FATAL: DPI export 'who'") != std::string::npos);
    // It names the scope C was in, and every scope that does export it.
    CHECK(run.err.find("'top'") != std::string::npos);
    CHECK(run.err.find("top.u0") != std::string::npos);
    CHECK(run.err.find("top.u1") != std::string::npos);
    CHECK(run.err.find("svSetScope") != std::string::npos);
}

// A c_identifier exported from ONE scope has nothing to choose between, so C reaches it
// whatever scope is current: native code that calls a package's export from the scope of
// an unrelated import (UVM's m__uvm_report_dpi) is not an error.
TEST_CASE("DPI scope: an export from a single scope is reached from any scope") {
    constexpr std::string_view src = R"(
        module m;
          export "DPI-C" function who;
          function int who(); return 42; endfunction
        endmodule
        module top;
          m u();
          import "DPI-C" context function int c_who_here();
          initial $display("%0d", c_who_here());
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "42\n");
}

// `--dpi-lib x.a`: an archive is searched for the members the design needs, as the
// system linker does for `clotho build`. The members here are the same C as the
// object above, so an import resolves from one and an export is reached from one.
TEST_CASE("DPI archive: an import resolves from an archive member") {
    constexpr std::string_view src = R"(
        module top;
          import "DPI-C" context function string c_here();
          initial $display("%s", c_here());
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_ARCHIVE)) == "top\n");
}

// LRM 25.9, 35.5.3. The context of an import is the instance of the interface that declares it,
// which through a virtual interface is the one the handle refers to, whether a subroutine of
// the interface calls the import or the handle names the import itself.
TEST_CASE("DPI scope: a context import called through a virtual interface runs in the handle's instance") {
    constexpr std::string_view src = R"(
        interface ifc;
          export "DPI-C" function who;
          import "DPI-C" context function string c_here();
          import "DPI-C" context function int c_who_here();
          int id = 0;
          function int who(); return id; endfunction
          function void show(); $display("%s %0d", c_here(), c_who_here()); endfunction
        endinterface
        module top;
          ifc a(); ifc b();
          virtual ifc v;
          initial begin
            a.id = 1; b.id = 2;
            v = b; v.show(); $display("%s %0d", v.c_here(), v.c_who_here());
            v = a; v.show(); $display("%s %0d", v.c_here(), v.c_who_here());
          end
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_OBJECT)) == "top.b 2\ntop.b 2\ntop.a 1\ntop.a 1\n");
}

TEST_CASE("DPI archive: an export is called from an archive member") {
    constexpr std::string_view src = R"(
        module m;
          export "DPI-C" function who;
          function int who(); return 42; endfunction
        endmodule
        module top;
          m u();
          import "DPI-C" context function int c_who_here();
          initial $display("%0d", c_who_here());
        endmodule)";
    CHECK(run_capture(src, linking(CLOTHO_DPI_SCOPE_ARCHIVE)) == "42\n");
}

// LRM 35.8, 9.7: an exported function runs in the thread that called the import, so
// process::self() in it is that thread, and a kill there ends it.
TEST_CASE("DPI export: a function runs in the thread that called the import") {
    CHECK(run_capture(R"(
        module t;
          process p, h;
          import "DPI-C" context function void c_stop();
          export "DPI-C" function sv_stop;
          function void sv_stop(); h = process::self(); endfunction
          initial begin p = process::self(); c_stop(); $display("%0d", h == p); end
        endmodule)",
                      linking(CLOTHO_DPI_STOP_OBJECT)) == "1\n");
    CHECK(run_capture(R"(
        module t;
          process p;
          int n;
          import "DPI-C" context function void c_stop();
          export "DPI-C" function sv_stop;
          function void sv_stop(); p.kill(); n++; endfunction
          initial begin p = process::self(); c_stop(); $display("never"); end
          initial #1 $display("%0d %s", n, p.status().name());
        endmodule)",
                      linking(CLOTHO_DPI_STOP_OBJECT)) == "0 KILLED\n");
}

#endif // !defined(_WIN32)

// LRM 35.6.1: the input is copied in and the output copied out, so one array passed as both
// reads its old values, under whichever name it is passed the second time.
TEST_CASE("DPI import: one array as input and output of an open-array call") {
    constexpr std::string_view src = R"(
        module sub(ref int r[4]);
          import "DPI-C" function void dpi_oa_reverse(input int a[], output int b[]);
          initial begin #2 dpi_oa_reverse(r, m.p); $display("%p", r); end
        endmodule
        interface ifc; int v[4] = '{1,2,3,4}; modport mp(ref v); endinterface
        module viamp(ifc i, ifc.mp p);
          import "DPI-C" function void dpi_oa_reverse(input int a[], output int b[]);
          initial begin #3 dpi_oa_reverse(i.v, p.v); $display("%p", i.v); end
        endmodule
        module m;
          import "DPI-C" function void dpi_oa_reverse(input int a[], output int b[]);
          int q[4] = '{1,2,3,4}, p[4] = '{1,2,3,4};
          sub u(p);
          ifc i();
          viamp c(i, i.mp);
          initial begin #1 dpi_oa_reverse(q, q); $display("%p", q); end
        endmodule)";
    CHECK(run_capture(src) == "'{4, 3, 2, 1}\n'{4, 3, 2, 1}\n'{4, 3, 2, 1}\n");
}

// LRM 13.5, 4.9.7: an `inout` actual is read where it names at the call and written where it
// names at the return (docs/LRM_NOTES.md).
TEST_CASE("DPI import: an inout open array is copied out to the element named at the return") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function void dpi_oa_increment(inout int a[]);
          int n;
          function int nx(); nx = n; n++; endfunction
          int d[][2];
          initial begin
            d = new[3];
            d[1] = '{10, 10};
            dpi_oa_increment(d[nx()]);
            $display("%p n=%0d", d, n);
          end
        endmodule)";
    CHECK(run_capture(src) == "'{'{0, 0}, '{1, 1}, '{0, 0}} n=2\n");
}

// LRM 7.8.7: the copy-out is an assignment, which creates a missing entry even when the
// value it assigns is the one a read of the missing entry gave.
TEST_CASE("DPI import: an inout open array creates a missing associative entry") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function void dpi_oa_keep(inout int a[]);
          int aa[string][];
          initial begin
            dpi_oa_keep(aa["k"]);
            $display("%0d", aa.exists("k"));
          end
        endmodule)";
    CHECK(run_capture(src) == "1\n");
}

// LRM 35.6.2: waiters see value changes, so calls that change nothing settle.
TEST_CASE("DPI import: an inout open array C leaves alone wakes nothing") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function void dpi_oa_keep(inout int a[]);
          int d[] = new[1], e[] = new[1], x, y;
          always_comb begin x = d[0]; dpi_oa_keep(e); end
          always_comb begin y = e[0]; dpi_oa_keep(d); end
          initial #1 $display("settled");
        endmodule)";
    CHECK(run_capture(src) == "settled\n");
}

// LRM 35.6.2, 6.8: an initializer's function can call an import that writes a variable with
// waiters, before the processes that wait exist.
TEST_CASE("DPI import: an open array written from a variable initializer") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function void dpi_oa_fill_sq(output int a[]);
          int mem[4];
          bit ok = init();
          wire [31:0] w = mem[3];
          function bit init(); dpi_oa_fill_sq(mem); return 1; endfunction
          initial #1 $display("%0d %0d", ok, w);
        endmodule)";
    CHECK(run_capture(src) == "1 9\n");
}

// LRM 6.24, 35.6.1.1: a cast to a matching type changes nothing. Any other cast gives the
// formal its own type and range, which is refused (#976) rather than ignored.
TEST_CASE("DPI import: a cast around an open-array actual") {
    constexpr std::string_view matching = R"(
        module m;
          import "DPI-C" function int dpi_oa_sum_int(input int a[]);
          typedef int T[4];
          int a[4] = '{1,2,3,4};
          initial $display("%0d", dpi_oa_sum_int(T'(a)));
        endmodule)";
    CHECK(run_capture(matching) == "10\n");
    constexpr std::string_view ranged = R"(
        module m;
          import "DPI-C" function int dpi_oa_sum_int(input int a[]);
          typedef int T[10:13];
          int a[4];
          initial $display("%0d", dpi_oa_sum_int(T'(a)));
        endmodule)";
    CHECK(lower_fail(ranged).find("#976") != std::string::npos);
}

// LRM 35.5.4 gives malloc and free as examples of imports, so a design can declare them beside
// the calls that need a copy of an array.
TEST_CASE("DPI import: malloc and free can be imported beside open arrays that are copied") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function chandle malloc(int size);
          import "DPI-C" function void free(chandle ptr);
          import "DPI-C" function int dpi_oa_sum_int(input int a[]);
          int d[2:0] = '{1, 2, 3};
          chandle p;
          initial begin
            $display("%0d", dpi_oa_sum_int(d));
            p = malloc(8);
            $display("%0d", p != null);
            free(p);
          end
        endmodule)";
    CHECK(run_capture(src) == "6\n1\n");
}

// LRM 13.5.4: positional arguments can be followed by named ones. Only an imported function has to
// name all its formals for that (35.6).
TEST_CASE("a method whose prototype leaves a formal unnamed takes named arguments") {
    constexpr std::string_view src = R"(
        module m;
          virtual class V; pure virtual function int sub(int, int b = 2); endclass
          class D extends V; virtual function int sub(int a, int b = 2); return a - b; endfunction endclass
          D d = new; V v;
          initial begin v = d; $display("%0d %0d", v.sub(9), v.sub(9, .b(4))); end
        endmodule)";
    CHECK(run_capture(src) == "7 5\n");
}

// #1121 part 2: a large unpacked array passed to a context import or as a slice must
// copy on the heap rather than allocating a stack temporary in the caller.
TEST_CASE("DPI import: large context and slice open arrays do not overflow the stack") {
    constexpr std::string_view ctx_src = R"(
        module m;
          import "DPI-C" context function int dpi_oa_count(input logic [7:0] a[]);
          import "DPI-C" context function int dpi_oa_sum_int(input int a[]);
          logic [7:0] big[0:4194303];
          int nums[0:4] = '{10, 20, 30, 40, 50};
          function automatic int load_ctx(); return dpi_oa_count(big); endfunction
          initial $display("%0d %0d", load_ctx(), dpi_oa_sum_int(nums[1:3]));
        endmodule)";
    CHECK(run_capture(ctx_src) == "4194304 90\n");

    constexpr std::string_view slice_src = R"(
        module m;
          import "DPI-C" function int dpi_oa_count(input logic [7:0] a[]);
          import "DPI-C" function void dpi_oa_raw_bump(inout int a[]);
          logic [7:0] big[0:4194303];
          int nums[0:4] = '{10, 20, 30, 40, 50};
          function automatic int load_slice(); return dpi_oa_count(big[0:4194302]); endfunction
          function automatic int load_int_slice();
            dpi_oa_raw_bump(nums[1:3]);
            return nums[0] + nums[1] + nums[2] + nums[3] + nums[4];
          endfunction
          initial $display("%0d %0d", load_slice(), load_int_slice());
        endmodule)";
    CHECK(run_capture(slice_src) == "4194303 156\n");
}

// LRM 7.7: a queue may be passed to an `input` or `inout` DPI open-array formal for
// every element type dynamic arrays support, in element order, including empty and
// wrapped queues. `output` remains illegal.
TEST_CASE("DPI import: queue as input and inout open array") {
    constexpr std::string_view src = R"(
        module m;
          import "DPI-C" function int dpi_oa_sum_int(input int a[]);
          import "DPI-C" function int dpi_oa_empty_queries(input int a[]);
          import "DPI-C" function int dpi_oa_raw_order(input int a[]);
          import "DPI-C" function int dpi_oa_elem_vs_raw(input int a[]);
          import "DPI-C" function void dpi_oa_raw_bump(inout int a[]);
          import "DPI-C" function int dpi_oa_byte_sum(input byte a[]);
          import "DPI-C" function int dpi_oa_short_sum(input shortint a[]);
          import "DPI-C" function longint dpi_oa_long_sum(input longint a[]);
          int q[$] = '{};
          int qw[$] = '{1, 2, 3, 4};
          byte qb[$] = '{8'sd1, 8'sd2, 8'sd3};
          shortint qs[$] = '{16'sd10, 16'sd20, 16'sd30};
          longint ql[$] = '{64'sd100, 64'sd200};
          initial begin
            $display("empty=%0d/%0d", dpi_oa_sum_int(q), dpi_oa_empty_queries(q));
            // Force wraparound so head != 0 and elements span both ends of the ring.
            void'(qw.pop_front());
            void'(qw.pop_front());
            qw.push_back(5);
            qw.push_back(6);
            $display("sum=%0d order=%0d/%0d slice=%0d", dpi_oa_sum_int(qw),
                     dpi_oa_raw_order(qw), dpi_oa_elem_vs_raw(qw), dpi_oa_sum_int(qw[1:2]));
            dpi_oa_raw_bump(qw);
            $display("bumped=%0d,%0d,%0d,%0d", qw[0], qw[1], qw[2], qw[3]);
            $display("types=%0d,%0d,%0d", dpi_oa_byte_sum(qb), dpi_oa_short_sum(qs), dpi_oa_long_sum(ql));
          end
        endmodule)";
    CHECK(run_capture(src) == "empty=0/15\nsum=18 order=305/0 slice=9\nbumped=4,6,8,10\ntypes=6,60,300\n");

    const LowerResult out_err = lower_text(R"(
        module m;
          import "DPI-C" function void dpi_oa_fill_sq(output int a[]);
          int q[$] = '{1, 2};
          initial dpi_oa_fill_sq(q);
        endmodule)");
    CHECK_FALSE(out_err.ok);
    CHECK(out_err.diagnostic_text().find("output") != std::string::npos);
}
