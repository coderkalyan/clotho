// 16.8, F.4.1: the body of an instance is substituted as if in parentheses.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:4] ta = 4'b1000;
  bit [1:4] tb = 4'b0010;
  bit [1:4] tc = 4'b0101;

  sequence s;
    a or b;
  endsequence

  // (a or b) ##1 c, not a or (b ##1 c).
  cover property (@(posedge clk) s ##1 c) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
