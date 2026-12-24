// 16.12.14: a local variable is barred from the abort condition only; the
// operand of the abort operator may refer to it.
module top;
  bit clk, start, a, d, r;
  int fail;

  property p;
    bit v;
    (start, v = d) ##1 1'b1 |-> reject_on (r) a == v;
  endproperty

  assert property (@(posedge clk) p) else fail++;

  // Two ticks: d is stored at the first, a compared with it at the second.
  task run(string what, bit a_value, bit r_value);
    fail = 0;
    start = 1;
    d = 1;
    #5 clk = 1;
    #5 clk = 0;
    start = 0;
    d = 0;
    a = a_value;
    r = r_value;
    #5 clk = 1;
    #5 clk = 0;
    r = 0;
    #5 $display("%s: fail=%0d", what, fail);
  endtask

  initial begin
    run("equal", 1'b1, 1'b0);
    run("different", 1'b0, 1'b0);
    run("equal, rejected", 1'b1, 1'b1);
    $finish;
  end
endmodule
