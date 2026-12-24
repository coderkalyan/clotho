// 16.12.18: a formal of type property may not be an antecedent, whatever its actual.
module top;
  bit clk;
  logic a, b;
  property p(property q); q |-> b; endproperty a1: assert property (@(posedge clk) p(a));
endmodule
