module top;
  int f [2];
  int d [];
  int q [$];
  function automatic void scribble(int x [2], int y [], int z [$]);
    x[0] = 9;
    y[0] = 9;
    z.push_back(9);
    $display("inside: %0d %0d %0d", x[0], y[0], z.size());
  endfunction
  initial begin
    f = '{1, 2};
    d = '{3, 4};
    q = '{5, 6};
    scribble(f, d, q);
    $display("outside: %0d %0d %0d", f[0], d[0], q.size());
    $finish;
  end
endmodule
