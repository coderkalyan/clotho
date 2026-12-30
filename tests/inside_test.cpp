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

// LRM 11.4.13: a tolerance range truncates its tolerance in the type of A, and
// the range is of that type, so its bounds wrap there and are swapped, both at
// elaboration and at run time. 8'd250 +/- 10 is [4:240].
TEST_CASE("inside: tolerance range keeps the type of A") {
    const std::string out = run_capture(R"(
        module m;
          real r;
          logic [7:0] a8 = 8'd250;
          int v = 245;
          int i;
          localparam bit C_ABS = 8.5 inside {[7 +/- 1.75]};
          localparam bit C_ABS_IN = 8.0 inside {[7 +/- 1.75]};
          localparam bit C_REL = 8.5 inside {[7 +%- 25]};
          localparam bit C_REAL_A = 8.5 inside {[7.0 +%- 25]};
          localparam bit C_NOWRAP_LIT = 245 inside {[8'd250 +/- 8'd10]};
          localparam logic [7:0] PA = 8'd250;
          localparam bit C_NOWRAP_VAR = 245 inside {[PA +/- 10]};
          localparam bit C_TOL_NARROW = 16'd101 inside {[8'd100 +/- 16'd256]};
          localparam bit C_TOL_NARROW_IN = 16'd100 inside {[8'd100 +/- 16'd256]};
          localparam bit C_INT_SEL = 8 inside {[6.5 +/- 1.25]};
          bit case_hit;
          initial begin
            r = 8.5;
            $display("abs %b %b rel %b %b realA %b %b",
              r inside {[7 +/- 1.75]}, C_ABS,
              r inside {[7 +%- 25]}, C_REL,
              r inside {[7.0 +%- 25]}, C_REAL_A);
            r = 8.0;
            $display("abs_in %b %b", r inside {[7 +/- 1.75]}, C_ABS_IN);
            r = 8.5;
            case (r) inside
              [7 +/- 1.75]: case_hit = 1;
              default:      case_hit = 0;
            endcase
            $display("case %b wrap %b %b %b %b",
              case_hit,
              245 inside {[8'd250 +/- 8'd10]}, C_NOWRAP_LIT,
              v inside {[a8 +/- 10]}, C_NOWRAP_VAR);
            $display("tol_narrow %b %b %b %b",
              16'd101 inside {[8'd100 +/- 16'd256]}, C_TOL_NARROW,
              16'd100 inside {[8'd100 +/- 16'd256]}, C_TOL_NARROW_IN);
            i = 8;
            $display("int_sel %b %b", i inside {[6.5 +/- 1.25]}, C_INT_SEL);
          end
        endmodule
    )");
    CHECK(out == "abs 0 0 rel 0 0 realA 1 1\n"
                 "abs_in 1 1\n"
                 "case 0 wrap 0 0 0 0\n"
                 "tol_narrow 0 0 1 1\n"
                 "int_sel 0 0\n");
}

// LRM 11.4.13 (note 102): a reversed range [lo:hi] with lo > hi is empty and
// yields 0 even when the left operand contains x or z.
TEST_CASE("inside: a reversed range yields 0 for an unknown operand") {
    const std::string out = run_capture(R"(
        module m;
          logic [3:0] u = 4'b00x1, lo = 4'd9, hi = 4'd1;
          logic signed [3:0] s = 4'sb00x1, slo = 4'sb0010, shi = 4'sb1110;
          logic [79:0] w = 80'bx, wlo = 80'd9, whi = 80'd1;
          localparam logic C_REV = 4'b00x1 inside {[4'd9:4'd1]};
          localparam logic C_SIGNED_REV = 4'sb00x1 inside {[4'sb0010:4'sb1110]};
          localparam logic C_ORD = 4'b00x1 inside {[4'd1:4'd9]};
          localparam logic C_UNK_LO = 4'd3 inside {[4'bxxxx:4'd5]};
          localparam logic C_UNK_LO_FALSE = 4'd7 inside {[4'bxxxx:4'd5]};
          initial begin
            $display("%b %b %b %b %b %b",
              u inside {[lo:hi]}, C_REV,
              s inside {[slo:shi]}, C_SIGNED_REV,
              w inside {[wlo:whi]},
              u inside {[4'd9:4'd1], 4'b00?1});
            $display("%b %b %b %b %b %b",
              u inside {[hi:lo]}, C_ORD,
              4'd3 inside {[4'bxxxx:4'd5]}, C_UNK_LO,
              4'd7 inside {[4'bxxxx:4'd5]}, C_UNK_LO_FALSE);
          end
        endmodule
    )");
    CHECK(out == "0 0 0 0 0 1\nx x x x 0 0\n");
}

// LRM 11.4.13, 11.8.1, 11.8.2: absolute tolerance widens B by its own sign,
// and relative tolerance widens both operands of A*B by their common sign.
TEST_CASE("inside: tolerance widening matches between constants and run time") {
    const std::string out = run_capture(R"(
        module m;
          localparam int A1 = 1000;
          localparam logic [7:0] B1 = 200;
          localparam bit C1 = 900 inside {[A1 +/- B1]};
          int v1 = 900, a1 = 1000;
          logic [7:0] b1 = 200;

          localparam logic [15:0] A2 = 1000;
          localparam logic signed [7:0] B2 = -1;
          localparam bit C2 = 16'd400 inside {[A2 +%- B2]};
          logic [15:0] a2 = 1000, v2 = 400;
          logic signed [7:0] b2 = -1;

          localparam logic signed [7:0] A3 = -10;
          localparam logic [15:0] B3 = 10;
          localparam bit C3 = 8'sd20 inside {[A3 +%- B3]};
          logic signed [7:0] a3 = -10, v3 = 20;
          logic [15:0] b3 = 10;

          localparam int A4 = 1000;
          localparam logic signed [7:0] B4 = -3;
          localparam bit C4 = 997 inside {[A4 +/- B4]};
          int a4 = 1000, v4 = 997;
          logic signed [7:0] b4 = -3;

          localparam bit C5 = 16'd900 inside {[A2 +/- B2]};
          logic [15:0] v5 = 900;

          initial #1 begin
            $display("abs_u %b %b", C1, v1 inside {[a1 +/- b1]});
            $display("rel_us %b %b", C2, v2 inside {[a2 +%- b2]});
            $display("rel_su %b %b", C3, v3 inside {[a3 +%- b3]});
            $display("abs_ss %b %b", C4, v4 inside {[a4 +/- b4]});
            $display("abs_us %b %b", C5, v5 inside {[a2 +/- b2]});
          end
        endmodule
    )");
    CHECK(out ==
          "abs_u 1 1\n"
          "rel_us 0 0\n"
          "rel_su 0 0\n"
          "abs_ss 1 1\n"
          "abs_us 0 0\n");
}

// LRM Table 11-1, 11.4.13: with integral A and shortreal B, A*B multiplies in
// shortreal before dividing by 100.0 in real, matching constant evaluation.
TEST_CASE("inside: relative tolerance with shortreal B multiplies in shortreal") {
    const std::string out = run_capture(R"(
        module m;
          localparam int A_SR = 16777217;
          localparam shortreal B_SR = 100.0;
          int a_sr = 16777217;
          shortreal b_sr = 100.0;
          localparam bit C_SRI = 33554434 inside {[A_SR +%- B_SR]};
          localparam bit C_SRR = 33554434.0 inside {[A_SR +%- B_SR]};
          initial $display("%b %b %b %b",
            33554434 inside {[a_sr +%- b_sr]}, C_SRI,
            33554434.0 inside {[a_sr +%- b_sr]}, C_SRR);
        endmodule
    )");
    CHECK(out == "0 0 0 0\n");
}
