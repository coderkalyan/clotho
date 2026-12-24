// The action block waits for the global clock tick after the attempt's last tick even
// when the future function was evaluated at an earlier one.
module top;
  bit clk, g, v, ok;

  global clocking gcb @(posedge g);
  endclocking

  assert property (@(posedge clk) $rising_gclk(v) |=> ok)
    else $display("failed at %0d", $time);

  initial begin
    #10 clk = 1;              // 10: v=0
    #1 v = 1;
    #1 g = 1;                 // 12: v=1
    #1 g = 0; clk = 0;
    #7 clk = 1;               // 20: ok=0, the last tick of the first attempt
    #2 g = 1;                 // 22
    #5;
  end
endmodule
