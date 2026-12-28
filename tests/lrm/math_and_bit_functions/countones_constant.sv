// 20.9, 11.2.1: $countones of a constant unpacked array is a constant expression.
module top;
  typedef byte row_t [2];
  localparam row_t P = '{8'h01, 8'h03};
  logic [$countones(P)-1:0] v;
  initial $display("%0d", $bits(v));
endmodule
