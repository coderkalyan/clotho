// 10.9, 7.10.1: the items of a pattern are read before the queue it is assigned to is resized.
module top;
  int q [$];
  initial begin
    q = '{1, 2};
    q = '{q[1], q[0], q[1]};
    $display("positional: size=%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    q = '{4, 7};
    q = '{3{q[1]}};
    $display("replicated: size=%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  end
endmodule
