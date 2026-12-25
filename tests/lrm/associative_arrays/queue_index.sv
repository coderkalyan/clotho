// 7.8.5: a queue is a legal index type; an entry keeps the value it was written with.
module top;
  typedef int q_t[$];
  int a[q_t];
  q_t q;
  initial begin
    q = {1, 2};
    a[q] = 10;
    q.push_back(3);
    $display("longer exists %0d", a.exists(q));
    a[q] = 20;
    void'(q.pop_back());
    $display("original %0d", a[q]);
    $display("num %0d", a.num());
  end
endmodule
