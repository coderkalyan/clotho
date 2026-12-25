module top;
  int d [];
  int q [$:2];
  initial begin
    d = '{2, 3, 4, 5};
    q = {1, d};
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    $finish;
  end
endmodule
