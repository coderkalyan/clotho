// 16.12: an instance is illegal if its flattened property is: here an untyped
// formal puts a property in an antecedent.
module top;
  bit clk;
  logic a, b, c;
  property p(q); q |-> c; endproperty a1: assert property (@(posedge clk) p(a |=> b));
endmodule
