// 16.8.1 by 16.12.18: the actual of a formal of type sequence shall be a sequence,
// even where the body would allow a property.
module top;
  bit clk;
  logic a, b, c;
  property p(sequence s); c |-> s; endproperty a1: assert property (@(posedge clk) p(a |=> b));
endmodule
