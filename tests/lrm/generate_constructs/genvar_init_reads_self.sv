// 27.4: the initialization shall not reference the loop index on its right-hand side.
module top;
  genvar i;
  for (i = 0 * i; i < 2; i = i + 1) begin : g end
endmodule
