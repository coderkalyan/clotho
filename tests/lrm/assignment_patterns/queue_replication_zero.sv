// 10.9.1, 7.10.1: a replication is the entire dimension, and a queue can have no elements, so a
// zero multiplier gives the empty queue.
module top;
  int q [$] = '{1, 2};
  initial begin
    q = '{0{1}};
    $display("size=%0d", q.size());
  end
endmodule
