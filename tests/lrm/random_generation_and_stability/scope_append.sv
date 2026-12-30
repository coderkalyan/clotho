// 7.10.1, 7.8.7, 18.12: a write to the index one past a queue's last element appends, also to
// the queue that a write makes under a new key. Such an argument is one the call sets.
module top;
  int q[$:2];
  int queues[string][$];
  int v, ok;

  initial begin
    v = 5;
    ok = std::randomize(q[q.size()], v) with { v == 3; };
    $display("append %0d %0d %0d", ok, v, q.size());
    v = 5;
    ok = std::randomize(queues["n"][0], v) with { v == 3; };
    $display("below a new key %0d %0d %0d", ok, v, queues.num());
  end
endmodule
