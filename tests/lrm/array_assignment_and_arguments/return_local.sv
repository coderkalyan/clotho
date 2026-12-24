module top;
  typedef int dynamic_t [];
  typedef int queue_t [$];
  int d1 [];
  int d2 [];
  int q1 [$];
  int q2 [$];
  function automatic dynamic_t evens(int n);
    dynamic_t t;
    t = new[n];
    foreach (t[i])
      t[i] = i * 2;
    return t;
  endfunction
  function automatic queue_t threes(int n);
    queue_t t;
    for (int i = 0; i < n; i++)
      t.push_back(i * 3);
    return t;
  endfunction
  initial begin
    d1 = evens(2);
    d2 = evens(4);
    $display("first dynamic %0d: %0d %0d", d1.size(), d1[0], d1[1]);
    $display("second dynamic %0d: %0d %0d %0d %0d", d2.size(), d2[0], d2[1], d2[2], d2[3]);
    q1 = threes(2);
    q2 = threes(4);
    $display("first queue %0d: %0d %0d", q1.size(), q1[0], q1[1]);
    $display("second queue %0d: %0d %0d %0d %0d", q2.size(), q2[0], q2[1], q2[2], q2[3]);
    $finish;
  end
endmodule
