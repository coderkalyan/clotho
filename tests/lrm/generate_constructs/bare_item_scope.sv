// 27.4, 27.5: a single item without begin-end is still a generate block with its own scope.
module top;
  int v = 7;
  if (1) int v = 5;
  for (genvar i = 0; i < 2; i++) int v = i;
  initial $display("%0d", v);
endmodule
