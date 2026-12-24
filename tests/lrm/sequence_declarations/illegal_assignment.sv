// 16.6: an assignment within an expression is a side effect.
module top;
  bit clk;
  bit a, b;

  cover property (@(posedge clk) (a = b));
endmodule
