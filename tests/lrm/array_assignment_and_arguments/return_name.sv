module top;
  typedef int queue_t [$];
  int q [$];
  function automatic queue_t upto(int n);
    for (int i = 1; i <= n; i++)
      upto = {upto, i};
  endfunction
  initial begin
    q = upto(3);
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    q = upto(2);
    $display("%0d: %0d %0d", q.size(), q[0], q[1]);
    $finish;
  end
endmodule
