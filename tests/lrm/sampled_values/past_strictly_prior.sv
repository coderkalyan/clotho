// A tick in the time step of the call is not a past tick, wherever in the step
// the call is made; a tick in an earlier step is, also when the call is between ticks.
module top;
  bit clk;
  int v = 1;

  initial begin
    v = 2;
    #10 $display("10, before the edge: past=%0d", $past(v,,, @(posedge clk)));
    clk = 1;
    #0 $display("10, after the edge: past=%0d", $past(v,,, @(posedge clk)));
    v = 3;
    #5 $display("15: past=%0d", $past(v,,, @(posedge clk)));
    clk = 0;
    #5 $display("20, before the edge: past=%0d", $past(v,,, @(posedge clk)));
    clk = 1;
    #0 $display("20, after the edge: past=%0d", $past(v,,, @(posedge clk)));
    #5 $display("25: past=%0d", $past(v,,, @(posedge clk)));
  end
endmodule
