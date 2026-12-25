// Killing the assertions after the last tick of the assertion clock, before the next
// global clock tick, does not affect the attempt.
module top;
  bit clk, g, v;

  global clocking gcb @(posedge g);
  endclocking

  assert property (@(posedge clk) $future_gclk(v))
    else $display("failed");

  initial begin
    #10 clk = 1;              // 10
    #2 $assertcontrol(5);     // 12: Kill
    #8 g = 1;                 // 20
    #5;
  end
endmodule
