#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"

using namespace clotho;
using test::run_capture;

namespace {

// Confirm lowering fails loudly, mentioning `needle`.
void expect_fail(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find(needle) != std::string::npos, r.diagnostic_text());
}

} // namespace

// min/max/unique/unique_index (LRM 7.12.1) with the `with` clause omitted, which
// compares the element itself. min/max return a one-element queue, and a tie
// keeps the earlier element ("only one element is returned"). The order of the
// unique* results is LRM-unspecified; Clotho keeps first-occurrence order, which
// this pins.
TEST_CASE("array locator min/max/unique (LRM 7.12.1)") {
    constexpr std::string_view src = R"(
        module m;
            int a[];
            int q[$];
            initial begin
                a = new[6];
                a[0]=3; a[1]=7; a[2]=1; a[3]=7; a[4]=9; a[5]=2;
                q = a.min;
                $write("min:"); foreach (q[k]) $write(" %0d", q[k]); $display;
                q = a.max;
                $write("max:"); foreach (q[k]) $write(" %0d", q[k]); $display;
                q = a.unique;
                $write("unique:"); foreach (q[k]) $write(" %0d", q[k]); $display;
                q = a.unique_index;
                $write("unique_index:"); foreach (q[k]) $write(" %0d", q[k]); $display;
                a.delete();
                $display("empty min=%0d max=%0d", a.min().size(), a.max().size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "min: 1\n"
                              "max: 9\n"
                              "unique: 3 7 1 9 2\n"
                              "unique_index: 0 1 2 4 5\n"
                              "empty min=0 max=0\n");
}

// An empty array reduces to 0 for every method, including `product` and `and`
// whose fold identities are 1 and all-ones. LRM 7.12.3 does not say; verilator
// also answers 0 (docs/LRM_NOTES.md, note 8).
TEST_CASE("array reduction of an empty array is zero") {
    constexpr std::string_view src = R"(
        module m;
            int         q[$];
            logic [7:0] lq[$];
            initial begin
                $display("%0d %0d %0d %0d %0d", q.sum, q.product, q.and, q.or, q.xor);
                $display("%h %h %h", lq.sum, lq.product, lq.and);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 0 0 0 0\n"
                              "00 00 00\n");
}

// A reduction of one element is that element: LRM 7.12.3 returns the operator applied to all the
// elements, and one element has no operator to apply. The element is 4-state, so a fold that starts
// from a seed would turn its z into x. Covers a fixed array, a dynamic array and a queue, with and
// without a with clause, and a constant reduction, which slang folds at elaboration. Two elements
// check the fold that continues from the first.
TEST_CASE("array reduction of a one-element array is the element") {
    constexpr std::string_view src = R"(
        module m;
            localparam logic [3:0] C[1] = '{4'b1z0x};
            localparam logic [3:0] CS = C.sum();
            localparam logic [3:0] CO = C.or();
            logic [3:0] a[1] = '{4'b1z0x};
            logic [3:0] d[];
            logic [3:0] q[$];
            logic [3:0] two[2] = '{4'b1010, 4'b0110};
            initial begin
                d = '{4'b1z0x};
                q = '{4'b1z0x};
                $display("%b %b %b %b %b", a.sum(), a.product(), a.and(), a.or(), a.xor());
                $display("%b %b %b %b %b", d.sum(), d.product(), d.and(), d.or(), d.xor());
                $display("%b %b %b %b %b", q.sum(), q.product(), q.and(), q.or(), q.xor());
                $display("%b %b", a.or with (item | 4'b0000), q.xor with (item));
                $display("%b %b", CS, CO);
                $display("%b %b %b %b %b", two.sum(), two.product(), two.and(), two.or(), two.xor());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1z0x 1z0x 1z0x 1z0x 1z0x\n"
                              "1z0x 1z0x 1z0x 1z0x 1z0x\n"
                              "1z0x 1z0x 1z0x 1z0x 1z0x\n"
                              "1x0x 1z0x\n"
                              "1z0x 1z0x\n"
                              "0000 1100 0010 1110 1100\n");
}

// min/max over 4-state elements: an unknown-bearing compare is not a definite 1,
// so an unknown element never wins. LRM 7.12.1 does not define the placement of
// unknowns, so this pins Clotho's rule (docs/LRM_NOTES.md, note 7).
TEST_CASE("array min/max over 4-state elements skips unknowns") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] lq[$];
            logic [7:0] r[$];
            initial begin
                lq.push_back(8'h05); lq.push_back(8'hxx);
                lq.push_back(8'h03); lq.push_back(8'hxx);
                r = lq.min;
                $write("min:"); foreach (r[k]) $write(" %h", r[k]); $display;
                r = lq.max;
                $write("max:"); foreach (r[k]) $write(" %h", r[k]); $display;
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "min: 03\n"
                              "max: 05\n");
}

// Inside a function the loop's hidden cells and the result queue are frame
// locals, so a locator works there and each activation keeps its own.
TEST_CASE("locator method inside a function") {
    constexpr std::string_view src = R"(
        module m;
            int a[];
            function automatic int biggest(int d[]);
                int mq[$];
                mq = d.max;
                return mq.size() == 0 ? -1 : mq[0];
            endfunction
            initial begin
                a = new[4];
                a[0]=6; a[1]=12; a[2]=1; a[3]=4;
                $display("%0d", biggest(a));
                a.delete();
                $display("%0d", biggest(a));
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "12\n"
                              "-1\n");
}

// What 7.12 itself does not allow, refused loudly with the clause's own words.
// slang's binder gets to most of these first, which is the right place for them
// -- they are type rules, not lowering gaps -- so these pin that the pair of
// clotho and slang cannot regress into a silent accept.
TEST_CASE("array manipulation methods on unsupported receivers fail loudly") {
    // An associative array is still clotho's own gap.
    expect_fail("module m; int a[int]; int q[$];\n"
                " initial q = a.find(x) with (x > 1); endmodule",
                "associative array method 'find'");
    // 7.12.3 applies "to any unpacked array of integral values". A
    // multidimensional array's elements are its sub-arrays, so a bare reduction
    // has no defined operation for them; so do a string and a real element.
    expect_fail("module m; int a[2][3];\n initial $display(a.sum); endmodule", "unpacked arrays of integral values");
    expect_fail("module m; string s[4];\n initial $display(s.sum); endmodule", "unpacked arrays of integral values");
    expect_fail("module m; real r[4];\n initial $display(r.sum); endmodule", "unpacked arrays of integral values");
    // 7.12.1's min/max/unique need the relational operators defined for what is
    // compared, which a sub-array does not have either.
    expect_fail("module m; int a[2][3]; int q[$];\n initial q = a.max; endmodule",
                "unpacked arrays of comparable values");
    // 7.12.4's index method only exists for dimension 1 because an iterator visits dimension 1 only.
    {
        const LowerResult r = lower_text("module m; int a[5]; int q[$];\n"
                                         " initial q = a.find_index with (item.index(2) == 1); endmodule");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("only valid for dimension 1") != std::string::npos, r.diagnostic_text());
        CHECK_MESSAGE(r.diagnostic_text().find("unsupported-construct") == std::string::npos, r.diagnostic_text());
    }
    {
        const LowerResult r = lower_text("module m; int m2[2][3];\n"
                                         " initial $display(m2.sum(r) with (r.index(2))); endmodule");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("only valid for dimension 1") != std::string::npos, r.diagnostic_text());
        CHECK_MESSAGE(r.diagnostic_text().find("unsupported-construct") == std::string::npos, r.diagnostic_text());
    }
    {
        const LowerResult r = lower_text("module m; int a[5]; int q[$];\n"
                                         " initial q = a.find_index with (item.index(0) == 0); endmodule");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("only valid for dimension 1") != std::string::npos, r.diagnostic_text());
    }
    CHECK(run_capture("module m; int m2[2:3][5:9];\n"
                      " initial $display(\"%0d %0d\", m2.sum(r) with (r.index(1)), m2.sum(r) with (r.index()));\n"
                      "endmodule") == "5 5\n");
}

// An element that is itself an unpacked array is bound to the iterator, and returned by a locator,
// as a value of its own: the whole element is copied, whatever kind of array it is (LRM 7.12.1,
// 7.12.4, 7.6). Writing the result changes nothing in the array searched.
TEST_CASE("array locator methods over elements that are arrays (LRM 7.12.1)") {
    struct Element {
        const char* name;
        const char* decl; // typedef of e_t, an array of int with elements [0] and [1]
    };
    constexpr Element elements[] = {
        { "fixed array", "typedef int e_t[2];" },
        { "dynamic array", "typedef int e_t[];" },
        { "queue", "typedef int e_t[$];" },
    };
    // A queue receiver, and a fixed-size one.
    struct Receiver {
        const char* name;
        const char* decl;
        const char* put; // statement storing `t` as element `k`
    };
    constexpr Receiver receivers[] = {
        { "queue", "e_t a[$];", "a.push_back(t)" },
        { "fixed array", "e_t a[3];", "a[k] = t" },
    };
    for (const Element& elem : elements) {
        for (const Receiver& recv : receivers) {
            CAPTURE(elem.name);
            CAPTURE(recv.name);
            const std::string src = std::string("`define ELEM ") + elem.decl + "\n`define ARRAY " + recv.decl +
                                    "\n`define PUT(k) " + recv.put + R"(
                module m;
                    `ELEM
                    `ARRAY
                    e_t t, r[$];
                    int i[$];
                    initial begin
                        t = '{1, 10}; `PUT(0);
                        t = '{2, 20}; `PUT(1);
                        t = '{2, 30}; `PUT(2);
                        r = a.find(x) with (x[0] == 2);
                        $display("%0d %0d %0d", r.size(), r[0][1], r[1][1]);
                        r = a.find_first(x) with (x[1] > 10);
                        $display("%0d %0d", r.size(), r[0][1]);
                        r = a.find_last(x) with (x[0] == 2);
                        $display("%0d %0d", r.size(), r[0][1]);
                        r = a.min(x) with (x[1]);
                        $display("%0d %0d", r.size(), r[0][1]);
                        r = a.max(x) with (x[1]);
                        $display("%0d %0d", r.size(), r[0][1]);
                        r = a.unique(x) with (x[0]);
                        $display("%0d %0d %0d", r.size(), r[0][0] + r[1][0], $size(r[0]));
                        i = a.find_index(x) with (x[0] == 2);
                        $display("%0d %0d %0d", i.size(), i[0], i[1]);
                        $display("%0d", a.sum(x) with (x[1]));
                        r = a.find(x) with (x[1] == 10);
                        r[0][1] = 99;
                        $display("%0d %0d", r[0][1], a[0][1]);
                    end
                endmodule
            )";
            CHECK(run_capture(src) == "2 20 30\n1 20\n1 30\n1 10\n1 30\n2 3 2\n2 1 2\n60\n99 10\n");
        }
    }
}

// What is compared is the `with` clause's value, or the element where there is no clause, and the
// relational operators have to be defined for it (LRM 7.12.1), which they are not for an unpacked
// struct or array of any kind.
TEST_CASE("unique and unique_index need a key with relational operators (LRM 7.12.1)") {
    for (const char* elem :
         { "typedef struct { int a; } e_t;", "typedef int e_t[2];", "typedef int e_t[];", "typedef int e_t[$];" }) {
        for (const char* call :
             { "a.unique()", "a.unique_index()", "a.unique(x) with (x)", "a.unique_index(x) with (x)" }) {
            CAPTURE(elem);
            CAPTURE(call);
            const std::string result =
              std::string_view(call).find("index") == std::string_view::npos ? "e_t r[$];" : "int r[$];";
            // slang rejects some of these itself, so only the rejection is checked here.
            const LowerResult r = lower_text(std::string("module m; ") + elem + " e_t a[$]; " + result +
                                             " initial r = " + call + "; endmodule");
            CHECK_FALSE(r.ok);
            CHECK_MESSAGE(r.diagnostic_text().find("internal") == std::string::npos, r.diagnostic_text());
        }
    }
    expect_fail("module m; typedef int e_t[$]; e_t a[$], r[$];\n initial r = a.unique(); endmodule",
                "needs a `with` clause");
    expect_fail("module m; typedef int e_t[$]; e_t a[$], r[$];\n initial r = a.unique(x) with (x); endmodule",
                "needs a `with` clause");
}

// LRM 7.12.1 and 8.4: min, max, unique and unique_index require relational operators (<, >, ==),
// which are not defined for class handles, chandles or events.
TEST_CASE("unique and unique_index reject types without relational operators (LRM 7.12.1)") {
    for (const char* decl : { "class c; int id; endclass c h[2];",
                              "class c; int id; endclass c h[];",
                              "class c; int id; endclass c h[$];",
                              "chandle h[2];",
                              "event h[2];" }) {
        for (const char* call : { "h.unique()", "h.unique_index()", "h.unique(x) with (x)" }) {
            CAPTURE(decl);
            CAPTURE(call);
            const LowerResult r =
              lower_text(std::string("module m; ") + decl + " initial void'(" + call + "); endmodule");
            CHECK_FALSE(r.ok);
            CHECK_MESSAGE(r.diagnostic_text().find("unsupported-construct") == std::string::npos, r.diagnostic_text());
        }
    }
    CHECK_FALSE(lower_text("module m; class c; endclass c h[2]; initial void'(h.min()); endmodule").ok);
    CHECK_FALSE(lower_text("module m; class c; endclass c h[2]; initial void'(h.max()); endmodule").ok);
    CHECK(run_capture(R"(
        module m;
            class c; int id; function new(int x); id = x; endfunction endclass
            c h[3];
            c r[$];
            c f[$];
            initial begin
                h[0] = new(1); h[1] = new(2); h[2] = new(1);
                r = h.unique(x) with (x.id);
                f = h.find(x) with (x);
                $display("%0d %0d", r.size(), f.size());
            end
        endmodule
    )") == "2 3\n");
}

// LRM 7.12.1 and 7.12.4: an index locator reports the array's indices. A fixed-size array with a
// descending or non-zero-based range numbers its elements from its declared bounds, and a queue
// numbers them from 0. A constant function and the run time agree.
TEST_CASE("index locators report the declared indices in constant functions and at run time") {
    constexpr std::string_view src = R"(
module m;
  function automatic int first_above(int k);
    int a[7:4] = '{10, 21, 32, 43};
    return a.find_first_index(x) with (x > k)[0];
  endfunction
  function automatic int last_eq(int k);
    int b[1:3] = '{5, 7, 7};
    return b.find_last_index(x) with (x == k)[0];
  endfunction
  function automatic int queue_last();
    int q[$] = {10, 21, 32, 21};
    return q.find_last_index(x) with (x == 21)[0];
  endfunction
  localparam int P1 = first_above(20);
  localparam int P2 = last_eq(7);
  localparam int P4 = queue_last();
  initial begin
    $display("%0d %0d %0d", P1, P2, P4);
    $display("%0d %0d %0d", first_above(20), last_eq(7), queue_last());
  end
endmodule
)";
    CHECK(run_capture(src) == "6 3 3\n6 3 3\n");
}
