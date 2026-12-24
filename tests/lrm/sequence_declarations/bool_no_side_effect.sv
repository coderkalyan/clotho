// 16.6: the legal counterpart of an increment and an assignment in an expression.
module top;
  bit clk;
  bit a, b;
  int k;
  int n;

  cover property (@(posedge clk) k + 1 < 3) $display("sum: tick %0d", n);
  cover property (@(posedge clk) (a == b)) $display("comparison: tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      k = n;
      a = 1;
      b = (n == 3);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
