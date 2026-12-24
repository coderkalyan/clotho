// 16.8: a default actual argument may be an instance of a named sequence.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:6] ta = 6'b100100;
  bit [1:6] tb = 6'b010010;
  bit [1:6] tc = 6'b001000;

  sequence t;
    b ##1 c;
  endsequence

  sequence s(x, y = t);
    x ##1 y;
  endsequence

  cover property (@(posedge clk) s(a)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
