module top;
  byte b [2];
  real r [];
  int q [$];
  initial begin
    b = '{-8'sd2, 8'sd5};
    r = '{2.5, -1.25};
    q = {b, r, 7.75};
    $display("%0d: %0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3], q[4]);
    $finish;
  end
endmodule
