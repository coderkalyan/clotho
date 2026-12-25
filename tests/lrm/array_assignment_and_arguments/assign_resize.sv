module top;
  int one [1];
  int none [$];
  int d [];
  int q [$];
  initial begin
    one = '{5};
    d = '{1, 2, 3, 4};
    q = '{1, 2, 3, 4};
    d = one;
    q = one;
    $display("shrunk: %0d %0d", d.size(), q.size());
    $display("values: %0d %0d", d[0], q[0]);
    d = none;
    q = none;
    $display("emptied: %0d %0d", d.size(), q.size());
    $finish;
  end
endmodule
