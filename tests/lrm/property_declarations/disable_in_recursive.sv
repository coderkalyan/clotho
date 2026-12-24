// 16.12.17, Restriction 2: a recursive property shall not contain disable iff.
module top;
  bit clk;
  logic a, b;
  property p; disable iff (b) a and (1'b1 |=> p); endproperty a1: assert property (@(posedge clk) p);
endmodule
