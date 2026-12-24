// 16.6: only the overall expression must be cast compatible with an integral type.
module top;
  class C;
    int x;
  endclass

  bit clk;
  C h;
  int n;

  cover property (@(posedge clk) h != null) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      if (n == 2) h = new;
      if (n == 4) h = null;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
