// 16.8: a named argument with empty parentheses takes the default.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  sequence s(x, y = b);
    x ##1 y;
  endsequence

  cover property (@(posedge clk) s(.y(), .x(a))) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
