// 20.6.2, 6.24.3: a real is not a bit-stream type.
module top;
  real r;
  initial $display("%0d", $bits(r));
endmodule
