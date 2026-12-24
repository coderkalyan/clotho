// In an action block delayed by a future function, $sampled and the past functions give
// the values of the tick at which the attempt ended. Other expressions are read when
// the block runs.
module top;
  bit clk, g;
  bit ok = 1;
  int v;

  global clocking gcb @(posedge g);
  endclocking

  assert property (@(posedge clk) $future_gclk(ok))
    else begin
      $display("plain: %0d", v);
      $display("$sampled: %0d", $sampled(v));
      $display("$past: %0d", $past(v));
      $display("$rose: %b", $rose(v));
      $display("$past_gclk: %0d", $past_gclk(v));
    end

  initial begin
    v = 2;
    #10 clk = 1;              // 10: v=2, this attempt passes
    #2 clk = 0; v = 4;
    #3 g = 1;                 // 15: v=4
    #2 g = 0; v = 5; ok = 0;
    #3 clk = 1; g = 1;        // 20: v=5, this attempt fails
    #2 clk = 0; g = 0; v = 7;
    #3 g = 1;                 // 25: v=7, the block runs
    #5;
  end
endmodule
