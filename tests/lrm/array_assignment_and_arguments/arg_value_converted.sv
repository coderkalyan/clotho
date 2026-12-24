module top;
  int d [];
  int q [$];
  function automatic void scribble(int y [], int z [$]);
    y[0] = 9;
    z[0] = 9;
    z.push_back(9);
    $display("inside: %0d %0d %0d", y[0], z[0], z.size());
  endfunction
  initial begin
    d = '{3, 4};
    q = '{5, 6};
    scribble(q, d);
    $display("dynamic %0d: %0d %0d", d.size(), d[0], d[1]);
    $display("queue %0d: %0d %0d", q.size(), q[0], q[1]);
    $finish;
  end
endmodule
