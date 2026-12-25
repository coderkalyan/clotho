// 7.10, 6.21: each call of an automatic task has its own queue, also while two calls
// are active at once.
module top;
  task automatic collect(int first);
    int q[$];
    for (int i = 0; i < 3; i++) begin
      q.push_back(first + i);
      #2;
    end
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  endtask

  initial collect(10);
  initial #1 collect(20);
endmodule
