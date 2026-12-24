// 16.12.14: an abort condition ends every evaluation in progress, and no later
// one.
module top;
  bit clk, start, a, r;
  int pass, fail, idle;

  property p;
    accept_on (r) ##3 a;
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output.
  assert property (@(posedge clk) start |-> p) pass++; else fail++;

  // Leftmost bit first, one bit per tick.
  task run(string what, bit [0:7] start_trace, bit [0:7] a_trace, bit [0:7] r_trace);
    pass = 0;
    fail = 0;
    idle = 0;
    for (int i = 0; i < 8; i++) begin
      start = start_trace[i];
      if (!start) idle++;
      a = a_trace[i];
      r = r_trace[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5;
    end
    $display("%s: pass=%0d fail=%0d", what, pass - idle, fail);
  endtask

  initial begin
    run("two in progress", 8'b1100_0000, 8'b0000_0000, 8'b0010_0000);
    run("one in progress, one later", 8'b1001_0000, 8'b0000_0000, 8'b0010_0000);
    $finish;
  end
endmodule
