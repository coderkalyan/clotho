// 16.12.14: accept_on makes the evaluation true when its sampled condition
// becomes true in any time step of it, the last one included, and only then.
module top;
  bit clk, start, a, r;
  int pass, fail, idle;

  property p;
    accept_on (r) ##2 a;
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output.
  assert property (@(posedge clk) start |-> p) pass++; else fail++;

  // Leftmost bit first, one bit per tick. The attempt starts at the second tick
  // and ends at the fourth, where a is low. r_at drives r at the tick, r_after
  // between it and the next one, and r_glitch does so for no time at all.
  task run(string what, bit [0:7] r_at, bit [0:7] r_after, bit [0:7] r_glitch);
    pass = 0;
    fail = 0;
    idle = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 1);
      if (!start) idle++;
      r = r_at[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5 r = r_after[i];
      #5 r = 0;
      #5;
      if (r_glitch[i]) begin
        r = 1;
        #0 r = 0;
      end
      #5;
    end
    $display("%s: pass=%0d fail=%0d", what, pass - idle, fail);
  endtask

  initial begin
    run("no abort", 8'b0000_0000, 8'b0000_0000, 8'b0000_0000);
    run("at the first tick", 8'b0100_0000, 8'b0000_0000, 8'b0000_0000);
    run("at the second tick", 8'b0010_0000, 8'b0000_0000, 8'b0000_0000);
    run("at the last tick", 8'b0001_0000, 8'b0000_0000, 8'b0000_0000);
    run("between ticks", 8'b0000_0000, 8'b0100_0000, 8'b0000_0000);
    run("before the start", 8'b1000_0000, 8'b1000_0000, 8'b0000_0000);
    run("after the end", 8'b0000_1000, 8'b0001_0000, 8'b0000_0000);
    run("pulse of no width", 8'b0000_0000, 8'b0000_0000, 8'b0100_0000);
    $finish;
  end
endmodule
