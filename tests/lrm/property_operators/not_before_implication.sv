// 16.12.7 with Table 16-3: not binds tighter than |->, so this is (not a) |-> b, whose
// antecedent is not a sequence.
module not_before_implication;
  logic clk, a, b;
  assert property (@(posedge clk) not a |-> b);
endmodule
