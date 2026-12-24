// A past value of an event's triggered method is the one in the Postponed region
// of the past tick: true if the event was triggered anywhere in that time step.
module top;
  bit clk;
  event e;

  cover property (@(posedge clk) $past(e.triggered))
    $display("%0d: e was triggered at the previous tick", $time);

  initial begin
    #10 clk = 1;
    #0 -> e;      // in the time step of the tick, after the edge
    #5 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
    -> e;         // between ticks
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5;
  end
endmodule
