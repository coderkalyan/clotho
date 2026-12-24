// 16.8: an instance may be an actual argument of an instance of another sequence.
module top;
  bit clk;
  bit a, b, c;
  int n;
  bit [1:6] ta = 6'b010010;
  bit [1:6] tb = 6'b001000;
  bit [1:6] tc = 6'b100100;

  sequence s1(x);
    x ##1 b;
  endsequence

  sequence s2(x);
    c ##1 x;
  endsequence

  // c ##1 a ##1 b
  cover property (@(posedge clk) s1(s2(a))) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
