module top;
  typedef int queue_t [$];
  int q [$];
  function automatic queue_t join_up(int x, int y);
    return {x, y};
  endfunction
  initial begin
    q = join_up(3, 4);
    $display("%0d: %0d %0d", q.size(), q[0], q[1]);
    q = {join_up(5, 6), 7};
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    $finish;
  end
endmodule
