// 16.8.1: a Boolean expression is a sequence expression, so a sequence formal takes it.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  sequence s(sequence x);
    x ##1 b;
  endsequence

  cover property (@(posedge clk) s(a)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
