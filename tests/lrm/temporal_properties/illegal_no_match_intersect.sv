// 16.12.22 a: operands of intersect that never have the same length give a
// sequence without a match, which is degenerate.
module top;
  bit clk, a;
  assert property (@(posedge clk) a intersect (a ##1 a));
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
