// 16.8, F.4.1: two instances of a sequence in one property each have their own actuals.
module top;
  bit clk;
  bit a, b, c, d;
  int n;
  bit [1:8] ta = 8'b10001010;
  bit [1:8] tb = 8'b01000101;
  bit [1:8] tc = 8'b00100000;
  bit [1:8] td = 8'b00010000;

  sequence s(x, y);
    x ##1 y;
  endsequence

  cover property (@(posedge clk) s(a, b) ##1 s(c, d)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 8; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      d = td[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
