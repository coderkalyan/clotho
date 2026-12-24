// 27.4: a genvar declared in a loop header is not declared after the loop.
module top;
  for (genvar i = 0; i < 2; i++) begin : a end
  for (i = 0; i < 2; i++) begin : b end
endmodule
