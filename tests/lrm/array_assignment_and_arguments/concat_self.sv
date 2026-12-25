module top;
  int q [$];
  initial begin
    q = '{4, 5};
    q = {6, q, q};
    $display("%0d: %0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3], q[4]);
    $finish;
  end
endmodule
