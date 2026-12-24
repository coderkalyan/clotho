// 16.8: actuals are resolved before substitution, so exchanging two formals works.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  sequence inner(x, y);
    x ##1 y;
  endsequence

  sequence outer(x, y);
    inner(y, x);
  endsequence

  // a ##1 b
  cover property (@(posedge clk) outer(b, a)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
