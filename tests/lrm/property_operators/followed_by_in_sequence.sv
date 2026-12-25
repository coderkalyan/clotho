// 16.12.9: a followed-by is a property and cannot be an operand of a sequence
// operator, although it resembles a concatenation.
module followed_by_in_sequence;
  logic clk, a, b, c;
  assert property (@(posedge clk) a ##1 (b #-# c));
endmodule
