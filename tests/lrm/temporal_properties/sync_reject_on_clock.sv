// 16.12.14, 16.16.1, F.5.1.2: a synchronous abort looks at its condition at the
// ticks of the clock that flows into it, c1, not of its operand's clock, c2.
module top;
  bit c1, c2, start, a, r;
  int fail;

  assert property (@(posedge c1) start |-> sync_reject_on (r) @(posedge c2) a) else fail++;

  // A tick of c1 that starts an attempt, another tick of c1, a tick of c2.
  task run(string what, bit r_at_c1, bit r_at_c2);
    fail = 0;
    start = 1;
    a = 1;
    #5 c1 = 1;
    #5 c1 = 0;
    start = 0;
    r = r_at_c1;
    #5 c1 = 1;
    #5 c1 = 0;
    r = r_at_c2;
    #5 c2 = 1;
    #5 c2 = 0;
    r = 0;
    #5 $display("%s: fail=%0d", what, fail);
  endtask

  initial begin
    run("at a tick of c1", 1'b1, 1'b0);
    run("at a tick of c2", 1'b0, 1'b1);
    $finish;
  end
endmodule
