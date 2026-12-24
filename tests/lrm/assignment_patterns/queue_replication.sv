// 10.9.1: a replication is the entire dimension, so it determines the size of a queue or dynamic array.
module top;
  localparam int N = 3;
  int q [$];
  int d [];
  initial begin
    q = '{N{7}};
    $display("size=%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    d = '{2{1, 2}};
    $display("size=%0d: %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3]);
  end
endmodule
