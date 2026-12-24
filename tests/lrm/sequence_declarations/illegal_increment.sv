// 16.6: the increment operator is not allowed in an expression.
module top;
  bit clk;
  int k;

  cover property (@(posedge clk) k++ < 3);
endmodule
