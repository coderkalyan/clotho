// 12.7.3: a queue is iterated from its first element to its last.
module t;
  int q [$];

  initial begin
    q.push_back(20);
    q.push_back(30);
    q.push_front(10);
    foreach (q[i]) $display("%0d %0d", i, q[i]);
  end
endmodule
