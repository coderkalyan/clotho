// 10.8: a pattern in a return statement takes the return type of the function, here a queue.
module top;
  typedef int qi_t [$];
  qi_t q;
  function automatic qi_t make(input int n);
    return '{n, n + 1};
  endfunction
  initial begin
    q = make(5);
    $display("size=%0d: %0d %0d", q.size(), q[0], q[1]);
  end
endmodule
