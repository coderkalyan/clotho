// A past value of a sequence's triggered method is the one in the Postponed region
// of the past tick, where the end point reached at that tick is visible.
module top;
  bit clk, a, b;

  sequence s;
    @(posedge clk) a ##1 b;
  endsequence

  cover property (@(posedge clk) $past(s.triggered))
    $display("%0d: s ended at the previous tick", $time);

  initial begin
    a = 1;
    #10 clk = 1;
    #5 clk = 0;
    a = 0;
    b = 1;
    #5 clk = 1;   // s ends at 20
    #5 clk = 0;
    b = 0;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5;
  end
endmodule
