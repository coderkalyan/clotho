// 16.12.6: the condition of an if is an expression, not a sequence.
module if_sequence_condition;
  logic clk, a, b, c;
  assert property (@(posedge clk) if (a ##1 b) c);
endmodule
