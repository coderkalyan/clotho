// $future_gclk is the sampled value at the next global clock tick, not at the next
// tick of the assertion clock and not the value the variable takes at that tick.
module top;
  bit clk, g;
  int v;

  global clocking gcb @(posedge g);
  endclocking

  for (genvar k = 1; k <= 5; k++) begin : value
    cover property (@(posedge clk) $future_gclk(v) == k)
      $display("future=%0d", k);
  end

  initial begin
    v = 1;
    #10 clk = 1;              // 10: v=1
    #1 v = 2;
    #1 v = 3; g = 1;          // 12: sampled v=2
    #1 g = 0; clk = 0;
    #7 clk = 1;               // 20: v=3
    #1 v = 4;
    #1 v = 5; g = 1;          // 22: sampled v=4
    #5;
  end
endmodule
