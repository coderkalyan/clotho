// 16.12.17, Restriction 1: a recursive instance shall not be negated in its own declaration.
module top;
  bit clk;
  logic a;
  property p; a and (1'b1 |=> not p); endproperty a1: assert property (@(posedge clk) p);
endmodule
