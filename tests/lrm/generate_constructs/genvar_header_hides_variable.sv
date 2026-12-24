// 27.4: a genvar declared in a loop header does not conflict with a variable of the module.
module top;
  int i = 7;
  for (genvar i = 0; i < 2; i++) begin : g
    int v = 10 + i;
  end
  initial $display("%0d %0d", i, g[1].v);
endmodule
