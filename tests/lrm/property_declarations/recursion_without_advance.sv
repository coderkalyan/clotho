// 16.12.17, Restriction 3: a recursive instance shall come after an advance in time.
module top;
  bit clk;
  logic a;
  property p; a and (1'b1 |-> p); endproperty a1: assert property (@(posedge clk) p);
endmodule
