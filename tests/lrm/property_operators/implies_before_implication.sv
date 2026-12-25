// 16.12.7 with Table 16-3: implies binds tighter than |->, so this is
// (a implies b) |-> c, whose antecedent is not a sequence.
module implies_before_implication;
  logic clk, a, b, c;
  assert property (@(posedge clk) a implies b |-> c);
endmodule
