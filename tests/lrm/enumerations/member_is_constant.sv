// 6.19: a member is a named constant, so it may stand in a constant expression.
module top;
  enum {WIDTH = 5, DEPTH = 3} v;
  logic [WIDTH-1:0] vector;
  int elements [DEPTH];
  localparam int L = DEPTH * 2;
  initial $display("%0d %0d %0d", $bits(vector), $size(elements), L);
endmodule
