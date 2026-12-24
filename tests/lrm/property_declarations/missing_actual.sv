// 16.8 by 16.12: a formal without a default actual needs an actual.
module top;
  bit clk;
  logic [3:0] v;
  property between(val, lo, hi = 8); lo < val && val < hi; endproperty a1: assert property (@(posedge clk) between(v));
endmodule
