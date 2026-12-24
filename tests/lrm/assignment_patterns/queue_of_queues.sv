// 10.9.1, 10.10.3: each item of a pattern for a queue of queues has its own size, typed or not.
module top;
  typedef int qi_t [$];
  qi_t j [$];
  initial begin
    j = '{'{1}, qi_t'{2, 3, 4}};
    $display("size=%0d", j.size());
    $display("size=%0d: %0d", j[0].size(), j[0][0]);
    $display("size=%0d: %0d %0d %0d", j[1].size(), j[1][0], j[1][1], j[1][2]);
  end
endmodule
