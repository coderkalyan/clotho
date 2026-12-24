// $past_gclk gives the value at the last tick of the global clock, not of the clock of
// the assertion.
module top;
  bit clk, g;
  int v;
  int value;
  int n = 1;

  global clocking gcb @(posedge g);
  endclocking

  cover property (@(posedge clk) $past_gclk(v) == value)
    $display("tick %0d: holds", n);

  initial begin
    v = 1; value = 1;
    #10 g = 1;                           // 10: v=1
    #2 g = 0; v = 2;
    #3 clk = 1;                          // 15: tick 1, v=2
    #2 clk = 0; n = 2; v = 4; value = 4;
    #3 g = 1;                            // 20: v=4
    #2 g = 0; v = 5;
    #3 clk = 1;                          // 25: tick 2, v=5
    #2 clk = 0; n = 3; value = 5;
    #3 g = 1;                            // 30: v=5
    #2 g = 0; v = 6;
    #3 clk = 1;                          // 35: tick 3, v=6
    #5;
  end
endmodule
