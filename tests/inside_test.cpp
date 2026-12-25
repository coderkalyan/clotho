#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::run_capture;

// -- unpacked-array set members (LRM 11.4.13) --
// "If an expression in the list is an unpacked array, its elements are traversed
// by descending into the array until reaching a singular value." A fixed-size
// member unrolls, a queue / dynamic array walks at runtime; 11.4.13's own
// example is the queue one.
TEST_CASE("inside: an array member is traversed elementwise") {
    const std::string out = run_capture(R"(
        module m;
          int q[$];
          int d[];
          int fa [0:2];
          int n  [0:1][0:1];
          int eq[$];
          initial begin
            q = '{3, 4, 5};
            d = new[2]; d[0] = 8; d[1] = 9;
            fa = '{11, 12, 13};
            n[0][0] = 1; n[0][1] = 2; n[1][0] = 3; n[1][1] = 4;
            $display("%b %b", 4 inside {1, 2, q}, 7 inside {1, 2, q});
            $display("%b %b", 9 inside {d}, 1 inside {d});
            $display("%b %b", 12 inside {fa}, 14 inside {fa});
            $display("%b %b", 3 inside {n}, 9 inside {n});
            $display("%b", 5 inside {eq});
            $display("%b", 13 inside {[100:200], fa, q});
          end
        endmodule
    )");
    // A nested dimension descends; an empty queue contributes nothing; an array
    // member mixes with ordinary values and ranges in one set.
    CHECK(out == "1 0\n1 0\n1 0\n1 0\n0\n1\n");
}

// A set member that is a container of strings (LRM 11.4.13: "descending into the
// array until reaching a singular value"): a queue, a dynamic array, a fixed-size
// array (nested too) and an associative array, alone and beside other members, plus
// the associative array of ints that had no key walk either. The comparison is the
// content equality of 6.16.9. iverilog 13 cannot compile `inside` at all, so the
// expectations come from the clause.
TEST_CASE("inside: a container of strings as a set member") {
    const std::string out = run_capture(R"(
        module m;
          string q[$]; string d[]; string fa [0:2]; string fn [0:1][0:1]; string aa[int]; string ee[$];
          string s;
          int amap [string];
          int a;
          initial begin
            q = '{"ab", "cd"};
            d = new[2]; d[0] = "x"; d[1] = "y";
            fa = '{"p", "q", "r"};
            fn[0][0] = "a"; fn[0][1] = "b"; fn[1][0] = "c"; fn[1][1] = "d";
            aa[5] = "m"; aa[9] = "n";
            s = "cd"; $display("%b %b", s inside {q}, s inside {"zz", q});
            s = "ef"; $display("%b", s inside {q});
            s = "y";   $display("%b %b", s inside {d}, s inside {fa});
            s = "q";   $display("%b %b", s inside {d}, s inside {fa});
            s = "c";   $display("%b", s inside {fn});
            s = "e";   $display("%b", s inside {fn});
            s = "n";   $display("%b %b", s inside {aa}, s inside {ee});
            s = "o";   $display("%b", s inside {aa});
            s = "pq";  $display("%b", s inside {["a":"z"], q});
            s = "m";   $display("%b", s inside {aa, "zz"});
            amap["k"] = 2; a = 2;
            $display("%b %b", a inside {amap}, 3 inside {amap});
          end
        endmodule
    )");
    CHECK(out == "1 1\n0\n1 0\n0 1\n1\n0\n1 0\n0\n1\n1\n1 0\n");
}
