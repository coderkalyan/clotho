// 16.12.17, Restriction 4: it applies to an instance of q in p when they are mutually recursive.
module top;
  bit clk;
  logic a, b;
  property p(int n); a and (1'b1 |=> q(n - 1)); endproperty property q(int m); b and (1'b1 |=> p(m)); endproperty a1: assert property (@(posedge clk) p(3));
endmodule
