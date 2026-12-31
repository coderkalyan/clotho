// `$` is the lowest or highest value of the type that the left operand has by itself (11.4.13),
// also where the other members widen it, so that it is compared with more bits. This holds for
// `inside`, `case ... inside` and a constant expression alike.
module t;
  bit [1:0] a = 3, b = 3, x = 0;
  bit signed [1:0] s = -2;
  bit [7:0] v = 200;
  // The same sum as a constant.
  localparam bit constant_sum = (2'd3 + 2'd3) inside {[4:$]};
  localparam bit constant_low = (2'sb10 + 2'sb10) inside {[$:0]};

  initial begin
    // The sum is 6: the members are 32 bits wide, and `$` is 3.
    $display("%0d", (a + b) inside {[4:$]});
    $display("%0d", (a + b) inside {[2:$]});
    $display("%0d", (a + b) inside {6, [4:$]});
    // Nothing widens the sum: it is 2 in 2 bits.
    $display("%0d", (a + b) inside {[2'd2:$]});
    // An inverted value can be past `$` as well, and a plain variable cannot.
    $display("%0d %0d %0d", (~x) inside {[1:$]}, x inside {[$:5]}, v inside {[100:$]});
    // -4 is below -2, the lowest value of the signed sum.
    $display("%0d %0d", (s + s) inside {[$:0]}, (s + s) inside {[$:-3]});
    $display("%0d %0d", constant_sum, constant_low);
    case (a + b) inside
      [4:$]: $display("high");
      default: $display("none");
    endcase
    case (s + s) inside
      [$:0]: $display("low");
      -4: $display("four");
      default: $display("none");
    endcase
  end
endmodule
