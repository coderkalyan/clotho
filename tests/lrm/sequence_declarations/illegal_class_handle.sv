// 16.6: the type of the expression must be cast compatible with an integral type.
module top;
  class C;
    int x;
  endclass

  bit clk;
  C h;

  cover property (@(posedge clk) h);
endmodule
