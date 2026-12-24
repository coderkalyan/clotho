// 16.12.14: of two nested abort conditions true in the same time step the
// outermost wins; otherwise the first to become true decides.
module top;
  bit clk, start, a, acc, rej;
  int pass, fail, idle;

  property p;
    reject_on (rej) accept_on (acc) ##3 a;
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output.
  assert property (@(posedge clk) start |-> p) pass++; else fail++;

  // Leftmost bit first, one bit per tick; the attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] acc_trace, bit [0:7] rej_trace);
    pass = 0;
    fail = 0;
    idle = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      if (!start) idle++;
      a = a_trace[i];
      acc = acc_trace[i];
      rej = rej_trace[i];
      #5 clk = 1;
      #5 clk = 0;
      acc = 0;
      rej = 0;
      #5;
    end
    $display("%s: pass=%0d fail=%0d", what, pass - idle, fail);
  endtask

  initial begin
    run("both at once", 8'b0001_0000, 8'b0100_0000, 8'b0100_0000);
    run("the inner one first", 8'b0000_0000, 8'b0100_0000, 8'b0010_0000);
    $finish;
  end
endmodule
