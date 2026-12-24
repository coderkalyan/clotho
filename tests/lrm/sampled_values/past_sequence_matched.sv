// The sequence method matched is not allowed in a sampled value function.
module top;
  bit clk, a, b;

  sequence s;
    @(posedge clk) a ##1 b;
  endsequence

  cover property (@(posedge clk) $past(s.matched))
    $display("%0d: s ended at the previous tick", $time);

  initial begin
    a = 1;
    #10 clk = 1;
    #5 clk = 0;
    a = 0;
    b = 1;
    #5 clk = 1;
    #5;
  end
endmodule
