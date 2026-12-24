// 16.14.1: each attempt that fails runs the fail statement, also when several
// fail in the same time step. Three attempts are in progress in each case.
module top;
  bit clk, start, a, b, r;
  int f_always, f_until, f_reject;

  assert property (@(posedge clk) start |-> always a) else f_always++;
  assert property (@(posedge clk) start |-> a until b) else f_until++;
  assert property (@(posedge clk) start |-> reject_on (r) ##3 1'b1) else f_reject++;

  initial begin
    for (int i = 0; i < 8; i++) begin
      start = (i < 3);
      a = (i < 3);
      r = (i == 2);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("always: fail=%0d", f_always);
    $display("until: fail=%0d", f_until);
    $display("reject_on: fail=%0d", f_reject);
    $finish;
  end
endmodule
