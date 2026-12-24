// 16.12: the formal bound to $ shall be untyped.
module top;
  bit clk;
  logic a, b;
  property p(int hi); a |-> ##[1:hi] b; endproperty a1: assert property (@(posedge clk) p($));
endmodule
