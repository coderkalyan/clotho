// 16.7, Syntax 16-3: not makes a property, which cannot be an operand of a
// sequence operator.
module not_in_sequence;
  logic clk, a, b;
  assert property (@(posedge clk) a ##1 (not b));
endmodule
