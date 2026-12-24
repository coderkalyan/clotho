// 16.12.9: the antecedent of a followed-by is a sequence, not a property.
module followed_by_property_antecedent;
  logic clk, a, b;
  assert property (@(posedge clk) (not a) #-# b);
endmodule
