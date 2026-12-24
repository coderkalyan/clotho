// 16.12.14: $sampled is the one sampled value function that an abort condition
// may contain without a clock.
module top;
  bit clk, start, a, r;
  int pass, fail, idle;

  property p;
    accept_on ($sampled(r)) a;
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output.
  assert property (@(posedge clk) start |-> p) pass++; else fail++;

  // One attempt of one tick, at which the operand fails.
  task run(string what, bit value);
    pass = 0;
    fail = 0;
    idle = 0;
    start = 1;
    r = value;
    #5 clk = 1;
    #5 clk = 0;
    start = 0;
    idle++;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: pass=%0d fail=%0d", what, pass - idle, fail);
  endtask

  initial begin
    run("condition 0", 1'b0);
    run("condition 1", 1'b1);
    $finish;
  end
endmodule
