// 16.8: a named sequence without a clock takes the clock of each instance.
module top;
  bit clk;
  bit a;
  int n;

  sequence s;
    a;
  endsequence

  cover property (@(posedge clk) s) $display("posedge: match at time %0d", $time);
  cover property (@(negedge clk) s) $display("negedge: match at time %0d", $time);

  initial
    for (n = 1; n <= 2; n++) begin
      a = (n == 1);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
