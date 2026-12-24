// 16.8: a named sequence may be declared in a clocking block, whose clock it takes.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  clocking cb @(negedge clk);
    sequence s;
      a ##1 b;
    endsequence
  endclocking

  cover property (cb.s) $display("match at time %0d", $time);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
