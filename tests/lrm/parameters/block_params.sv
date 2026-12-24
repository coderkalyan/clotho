// 23.10.2: a parameter of a named block or task is set by defparam, or through one it depends on.
module m;
  parameter int W = 1;
  initial begin : blk
    parameter int Q = W * 2;
  end
  task t();
    parameter int K = W + 10;
    $display("%0d", K);
  endtask
endmodule
module top;
  m #(5) u1();
  m u2();
  defparam u2.blk.Q = 9;
  defparam u2.t.K = 7;
  initial begin
    $display("%0d %0d", u1.blk.Q, u2.blk.Q);
    u1.t();
    u2.t();
  end
endmodule
