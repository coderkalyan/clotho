// 27.4: the genvar shall be declared before the loop scheme that uses it.
module top;
  for (i = 0; i < 2; i = i + 1) begin : g end
  genvar i;
endmodule
