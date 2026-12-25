// 16.12.14: reject_on makes the evaluation false in the time step where its
// condition becomes true, at a clock tick, the last one included, or between two.
module top;
  bit clk, start, a, r;
  int now, at, pass, fail, idle;

  property p;
    reject_on (r) ##2 a;
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output:
  // the first pass beyond them is that of the attempt with start high.
  assert property (@(posedge clk) start |-> p)
    begin pass++; if (pass > idle && at < 0) at = now; end
    else begin fail++; at = now; end

  // Leftmost bit first, one bit per tick. The attempt starts at tick 1 and ends
  // at tick 3, where a is high. r_at drives r at the tick, r_after between it and
  // the next one. "at" is the tick at or after which the result came.
  task run(string what, bit [0:7] r_at, bit [0:7] r_after);
    pass = 0;
    fail = 0;
    idle = 0;
    at = -1;
    for (int i = 0; i < 8; i++) begin
      now = i;
      start = (i == 1);
      if (!start) idle++;
      a = (i == 3);
      r = r_at[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5 r = r_after[i];
      #5 r = 0;
      #5;
    end
    $display("%s: pass=%0d fail=%0d at=%0d", what, pass - idle, fail, at);
  endtask

  initial begin
    run("no abort", 8'b0000_0000, 8'b0000_0000);
    run("at the first tick", 8'b0100_0000, 8'b0000_0000);
    run("at the second tick", 8'b0010_0000, 8'b0000_0000);
    run("at the last tick", 8'b0001_0000, 8'b0000_0000);
    run("between ticks", 8'b0000_0000, 8'b0100_0000);
    $finish;
  end
endmodule
