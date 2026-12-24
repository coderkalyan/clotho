// 16.8: a formal bound to $ may itself be an actual argument of another instance.
module top;
  bit clk;
  bit a, b;
  int n;

  sequence inner(x, y, m);
    x ##[2:m] y;
  endsequence

  sequence outer(x, y, k);
    inner(x, y, k);
  endsequence

  cover property (@(posedge clk) outer(a, b, $)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 5; n++) begin
      a = (n == 1);
      b = (n == 2 || n == 5);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
