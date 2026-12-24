module top;
  int q [$];
  initial begin
    q = '{1, 2, 3, 4, 5};
    q[1:4] = q[0:3];
    $display("up %0d: %0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3], q[4]);
    q = '{1, 2, 3, 4, 5};
    q[0:3] = q[1:4];
    $display("down %0d: %0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3], q[4]);
    $finish;
  end
endmodule
