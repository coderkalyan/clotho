// 16.12.17, Restriction 3: no instance in this cycle of two comes after an advance in time.
module top;
  bit clk;
  logic a, b;
  property p; a and q; endproperty property q; b and p; endproperty a1: assert property (@(posedge clk) p);
endmodule
