// 16.12.14: the method triggered is barred from the abort condition only; the
// operand of the abort operator may use it.
module top;
  bit clk, start, a, b, r;
  int fail;

  sequence s;
    @(posedge clk) a ##1 b;
  endsequence

  assert property (@(posedge clk) start |-> reject_on (r) s.triggered) else fail++;

  // Two ticks: a holds at the first, and the second starts an attempt.
  task run(string what, bit b_value, bit r_value);
    fail = 0;
    a = 1;
    b = 0;
    #5 clk = 1;
    #5 clk = 0;
    a = 0;
    b = b_value;
    r = r_value;
    start = 1;
    #5 clk = 1;
    #5 clk = 0;
    r = 0;
    start = 0;
    #5 $display("%s: fail=%0d", what, fail);
  endtask

  initial begin
    run("matched", 1'b1, 1'b0);
    run("not matched", 1'b0, 1'b0);
    run("matched, rejected", 1'b1, 1'b1);
    $finish;
  end
endmodule
