module top;
  int aa [int];
  int q [$];
  initial begin
    aa[7] = 70;
    aa[2] = 20;
    q = {1, aa};
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    $finish;
  end
endmodule
