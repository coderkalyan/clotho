// 16.8: a named sequence may be instantiated before its declaration.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  cover property (@(posedge clk) s(a, b)) $display("match at tick %0d", n);

  sequence s(x, y);
    x ##1 y;
  endsequence

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
