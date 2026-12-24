// 16.12.14, 16.6: the abort condition is a Boolean expression as elsewhere in
// assertions: x is false, and a vector is true when any bit is 1.
module top;
  bit clk, start, a;
  logic [1:0] r;
  int pass, fail, idle;

  property p;
    reject_on (r) a;
  endproperty

  // An attempt with start low passes vacuously and runs the pass statement too
  // (20.11). "idle" counts these attempts, and they are left out of the output.
  assert property (@(posedge clk) start |-> p) pass++; else fail++;

  // One attempt of one tick, at which the operand holds.
  task run(string what, logic [1:0] value);
    pass = 0;
    fail = 0;
    idle = 0;
    start = 1;
    a = 1;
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
    run("xx", 2'bxx);
    run("0x", 2'b0x);
    run("10", 2'b10);
    $finish;
  end
endmodule
