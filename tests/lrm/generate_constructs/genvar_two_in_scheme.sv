// 27.4: the initialization and the iteration shall assign to the same genvar.
module top;
  genvar i, j;
  for (i = 0; i < 0; j = j + 1) begin : g end
endmodule
