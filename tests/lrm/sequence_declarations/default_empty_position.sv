// 16.8: an empty position in the argument list takes the default and keeps its place.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:6] ta = 6'b100100;
  bit [1:6] tb = 6'b010010;
  bit [1:6] tc = 6'b001000;

  sequence s(x, y = b, z);
    x ##1 y ##1 z;
  endsequence

  cover property (@(posedge clk) s(a, , c)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
