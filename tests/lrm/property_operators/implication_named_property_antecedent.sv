// 16.12.7: an instance of a named property is not a sequence and cannot be an
// antecedent, even if the property's body is a sequence.
module implication_named_property_antecedent;
  logic clk, a, b;
  property p; a; endproperty
  assert property (@(posedge clk) p |-> b);
endmodule
