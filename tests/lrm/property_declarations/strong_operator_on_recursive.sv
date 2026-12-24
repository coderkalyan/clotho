// 16.12.17, Restriction 1: a strong operator shall not be applied to a recursive property.
module top;
  bit clk;
  logic a;
  property p; a and s_nexttime p; endproperty a1: assert property (@(posedge clk) p);
endmodule
