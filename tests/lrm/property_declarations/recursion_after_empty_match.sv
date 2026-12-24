// 16.12.17, Restriction 3: |=> after an empty match starts its consequent at the
// current tick (16.12.7), so it is not always an advance in time.
module top;
  bit clk;
  logic a, b;
  property p; a and (b[*0:1] |=> p); endproperty a1: assert property (@(posedge clk) p);
endmodule
