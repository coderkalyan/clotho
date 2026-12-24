// 16.8: $ may be declared as a default actual argument.
module top;
  bit clk;
  bit a, b;
  int n;

  sequence s(x, y, max = $);
    x ##[2:max] y;
  endsequence

  cover property (@(posedge clk) s(a, b)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 5; n++) begin
      a = (n == 1);
      b = (n == 2 || n == 5);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
