// $past in an abort condition uses its explicit clock, not the clock of the property.
module top;
  bit clk, f, c, ok;

  assert property (@(posedge clk) accept_on ($past(c, 1, , @(posedge f))) ok)
    else $display("failed at %0d", $time);

  initial begin
    #5 f = 1;                 // 5: c=0
    #5 f = 0; clk = 1;        // 10: c=0
    #5 clk = 0; c = 1;        // 15
    #5 clk = 1;               // 20: c=1, but 0 at 5
    #5 clk = 0; f = 1;        // 25: c=1
    #2 c = 0;                 // 27
    #3 f = 0; clk = 1;        // 30: c was 1 at 25
    #5 clk = 0;               // 35
    #5 clk = 1;               // 40: c was 1 at 25, though 0 at 30
    #5 clk = 0; f = 1;        // 45: c=0
    #5 clk = 1;               // 50: c was 0 at 45
    #5;
  end
endmodule
