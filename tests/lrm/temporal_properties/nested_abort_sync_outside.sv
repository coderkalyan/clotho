// 16.12.14: synchronous and asynchronous aborts may be nested, and each keeps
// its own granularity: between ticks only the inner one acts.
module top;
  bit clk, start, r;
  int pass, fail, idle;

  property p;
    sync_accept_on (r) reject_on (r) ##2 1'b1;
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output.
  assert property (@(posedge clk) start |-> p) pass++; else fail++;

  // Leftmost bit first, one bit per tick; the attempt starts at the first.
  // r_at drives r at the tick, r_after between it and the next one.
  task run(string what, bit [0:7] r_at, bit [0:7] r_after);
    pass = 0;
    fail = 0;
    idle = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      if (!start) idle++;
      r = r_at[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5 r = r_after[i];
      #5 r = 0;
      #5;
    end
    $display("%s: pass=%0d fail=%0d", what, pass - idle, fail);
  endtask

  initial begin
    run("between ticks", 8'b0000_0000, 8'b1000_0000);
    run("at the second tick", 8'b0100_0000, 8'b0000_0000);
    $finish;
  end
endmodule
