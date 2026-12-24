// 16.8: an untyped formal argument with a Boolean actual may be repeated by goto.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:5] ta = 5'b10100;
  bit [1:5] tb = 5'b01010;

  sequence s(x);
    x[->2] ##1 b;
  endsequence

  cover property (@(posedge clk) s(a)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 5; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
