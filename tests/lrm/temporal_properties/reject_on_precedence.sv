// Table 16-3: reject_on binds looser than or, so reject_on (r) a or b is
// reject_on (r) (a or b).
module top;
  bit clk, start, a, b, r;
  int pass, fail, idle;

  property p;
    reject_on (r) a or b;
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output.
  assert property (@(posedge clk) start |-> p) pass++; else fail++;

  initial begin
    start = 1;
    b = 1;
    r = 1;
    #5 clk = 1;
    #5 clk = 0;
    start = 0;
    idle++;
    r = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("reject while b holds: pass=%0d fail=%0d", pass - idle, fail);
    $finish;
  end
endmodule
