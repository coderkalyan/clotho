// 16.8: an actual argument is substituted as if in parentheses.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:4] ta = 4'b0101;
  bit [1:4] tb = 4'b0110;
  bit [1:4] tc = 4'b1010;

  // c ##1 (a and b), not (c ##1 a) and b.
  sequence s(x);
    c ##1 x;
  endsequence

  cover property (@(posedge clk) s(a and b)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
