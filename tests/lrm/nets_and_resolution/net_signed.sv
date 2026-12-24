// 6.7.1: a net with only signing and a range is logic of that signing and range.
module top;
  wire signed [3:0] s = 4'b1101;
  wire [3:0] u = 4'b1101;
  initial #1 $display("%0d %0d", s, u);
endmodule
