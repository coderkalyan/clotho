module top;
  int a [3:0];
  int d [];
  int q [$];
  initial begin
    a = '{1, 2, 3, 4};
    d = '{5, 6};
    q = {a[3:2], 9, d, a};
    $write("%0d:", q.size());
    foreach (q[i])
      $write(" %0d", q[i]);
    $write("\n");
    $finish;
  end
endmodule
