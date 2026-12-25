// 16.12.7: the antecedent of an implication is a sequence, not a property.
module implication_property_antecedent;
  logic clk, a, b;
  assert property (@(posedge clk) (not a) |-> b);
endmodule
