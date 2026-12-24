// 28.8: a bit-select of a vector net is a bidirectional terminal; the other bits are untouched.
module top;
  wire [2:0] v;
  wire w;
  assign w = 1'b1;
  rtran t1 (v[1], w);
  initial #1 $display("%b", v);
endmodule
