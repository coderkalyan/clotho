// 16.12.17, Restriction 3: every instance of p in p needs an advance in time; the first has none.
module top;
  bit clk;
  logic a;
  property p; (a |-> p) and (1'b1 |=> p); endproperty a1: assert property (@(posedge clk) p);
endmodule
