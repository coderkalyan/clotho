// 16.12.17, Restriction 3: an instance of p in an actual shall also come after an advance in time.
module top;
  bit clk;
  logic ok;
  property ok_and(property q); ok and q; endproperty property p; ok_and(p); endproperty a1: assert property (@(posedge clk) p);
endmodule
