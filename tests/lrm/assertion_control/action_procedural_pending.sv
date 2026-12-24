// 20.11, 16.14.6: PassOff and FailOff do not affect a procedural instance that is already pending,
// even though its attempt starts only at a later clock tick.
module top;
  bit arm, clk, passed, failed;
  bit v = 1;

  always @(posedge arm) begin
    a1: assert property (@(posedge clk) v) passed = 1;
    a2: assert property (@(posedge clk) !v) else failed = 1;
    $assertpassoff;
    $assertfailoff;
  end

  task run(string what);
    passed = 0;
    failed = 0;
    #5 arm = 1;
    #5 arm = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: pass action %0d, fail action %0d", what, passed, failed);
  endtask

  initial begin
    run("queued before");
    run("queued after");
  end
endmodule
