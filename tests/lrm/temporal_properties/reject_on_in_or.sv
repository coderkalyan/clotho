// 16.12.14: reject_on decides its own operand, not the whole attempt: the other
// operand of the disjunction may still hold.
module top;
  bit clk, start, a, b, r;
  int pass, fail, idle;

  property p;
    (reject_on (r) ##2 a) or (##3 b);
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output.
  assert property (@(posedge clk) start |-> p) pass++; else fail++;

  // Leftmost bit first, one bit per tick; the attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace, bit [0:7] r_trace);
    pass = 0;
    fail = 0;
    idle = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      if (!start) idle++;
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
    run("the other holds", 8'b0010_0000, 8'b0001_0000, 8'b0100_0000);
    run("the other fails", 8'b0010_0000, 8'b0000_0000, 8'b0100_0000);
    $finish;
  end
endmodule
