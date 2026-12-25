// 16.5.1, 16.5.2: when the clock rises late in a time step, d still has its Preponed value, 0 at 10.
// clk1 rises in the NBA region, clk2 in the Reactive region through the pass statement of a0.
module t;
  bit src, clk1, clk2, d;
  bit hi = 1;
  string nba = "none", reactive = "none";
  always @(posedge src) clk1 <= 1;
  a0: assert property (@(posedge src) hi) clk2 = 1;
  a1: assert property (@(posedge clk1) d) else nba = $sformatf("%0d", $time);
  a2: assert property (@(posedge clk2) d) else reactive = $sformatf("%0d", $time);
  initial begin
    #10 d = 1; src = 1;
    #5;
    $display("clock in NBA, fail at: %s", nba);
    $display("clock in Reactive, fail at: %s", reactive);
    $finish;
  end
endmodule
