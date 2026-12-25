// 16.12.7: an implication is a property and cannot be an operand of a sequence
// operator.
module implication_in_sequence;
  logic clk, a, b, c;
  assert property (@(posedge clk) a ##1 (b |-> c));
endmodule
