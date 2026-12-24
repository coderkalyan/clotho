// 27.4: a genvar declared in a loop header is local to the loop, so sibling loops can each declare i.
module top;
  for (genvar i = 0; i < 2; i++) begin : a
    int v = 10 + i;
  end
  for (genvar i = 0; i < 2; i++) begin : b
    int v = 20 + i;
  end
  initial $display("%0d %0d", a[1].v, b[1].v);
endmodule
