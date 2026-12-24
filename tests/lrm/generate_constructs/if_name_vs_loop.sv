// 27.5: a conditional block cannot have the name of a loop block in the same scope.
module top;
  for (genvar i = 0; i < 2; i = i + 1) begin : g end
  if (1) begin : g end
endmodule
