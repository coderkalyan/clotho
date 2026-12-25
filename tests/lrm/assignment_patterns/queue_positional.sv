// 7.10, 7.10.1: a queue takes the size and the elements of the pattern assigned to it.
module top;
  int q [$] = '{1, 2, 3};
  initial begin
    $display("size=%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    q = '{7};
    $display("size=%0d: %0d", q.size(), q[0]);
  end
endmodule
