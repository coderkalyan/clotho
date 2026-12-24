module top;
  typedef int queue_t [$];
  typedef int dynamic_t [];
  int g [0:2];
  int q [$];
  int d [];
  function automatic queue_t to_queue(int v [2:0]);
    return v;
  endfunction
  function automatic dynamic_t to_dynamic(int v [$]);
    return v;
  endfunction
  initial begin
    g = '{7, 8, 9};
    q = to_queue(g);
    $display("queue %0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    q = '{4, 5};
    d = to_dynamic(q);
    $display("dynamic %0d: %0d %0d", d.size(), d[0], d[1]);
    $finish;
  end
endmodule
