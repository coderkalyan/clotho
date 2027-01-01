// 16.12: the disable condition is tested throughout the attempt, also between
// clock ticks. 16.5.1: $sampled there gives the value from the Preponed region
// of the current time step, which need not contain a clock tick.
module sampled_disable_iff_between_ticks;
  bit clk = 0;
  bit go = 0, r = 0, q = 0;

  bit failed;

  assert property (@(posedge clk) disable iff ($sampled(r || q)) go |=> 1'b0)
    else failed = 1;

  task tick(input int n);
    #5 clk = 1;
    #5 $display("tick %0d: failed=%b", n, failed);
    failed = 0;
    clk = 0;
  endtask

  initial begin
    go = 1; tick(1);
    go = 0; tick(2);  // the attempt from tick 1 fails
    go = 1; tick(3);
    go = 0;
    #1 q = 1;         // $sampled(r || q) is still 0 in this step
    #2 q = 0;         // it is 1 in this step, which disables the attempt
                      // from tick 3
    tick(4);
  end
endmodule
