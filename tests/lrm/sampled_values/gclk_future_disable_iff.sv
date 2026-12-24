// The attempt ends at the last tick of the assertion clock: a disable condition that
// holds only after that, before the next global clock tick, does not disable it.
module top;
  bit clk, g, rst, v;

  global clocking gcb @(posedge g);
  endclocking

  assert property (@(posedge clk) disable iff (rst) $future_gclk(v))
    else $display("failed");

  initial begin
    #10 clk = 1;              // 10
    #2 rst = 1;               // 12
    #2 rst = 0;               // 14
    #6 g = 1;                 // 20
    #5;
  end
endmodule
