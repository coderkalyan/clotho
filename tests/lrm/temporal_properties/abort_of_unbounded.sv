// 16.12.14: an abort ends the evaluation of an operand that has no last tick,
// and has no effect on one that has already failed.
module top;
  bit clk, a, b, r;
  bit start_always, start_until;
  int pass, fail, idle;

  // An attempt whose start is low passes vacuously and runs the pass statement
  // too (20.11). "idle" counts these, and they are left out of the output.
  assert property (@(posedge clk) start_always |-> accept_on (r) always a)
    pass++; else fail++;
  assert property (@(posedge clk) start_until |-> reject_on (r) (a until b))
    pass++; else fail++;

  // Leftmost bit first, one bit per tick; one property is tried, from tick 0.
  task run(string what, bit use_until, bit [0:7] a_trace, bit [0:7] b_trace,
           bit [0:7] r_trace);
    pass = 0;
    fail = 0;
    idle = 0;
    for (int i = 0; i < 8; i++) begin
      start_always = (i == 0) && !use_until;
      start_until = (i == 0) && use_until;
      if (!start_always) idle++;
      if (!start_until) idle++;
      a = a_trace[i];
      b = b_trace[i];
      r = r_trace[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5;
    end
    $display("%s: pass=%0d fail=%0d", what, pass - idle, fail);
  endtask

  initial begin
    run("accept_on always, abort before a ends",
        1'b0, 8'b1111_0000, 8'b0000_0000, 8'b0010_0000);
    run("accept_on always, abort after a ends",
        1'b0, 8'b1011_1111, 8'b0000_0000, 8'b0010_0000);
    run("reject_on until, abort before b",
        1'b1, 8'b1110_0000, 8'b0001_0000, 8'b0100_0000);
    $finish;
  end
endmodule
