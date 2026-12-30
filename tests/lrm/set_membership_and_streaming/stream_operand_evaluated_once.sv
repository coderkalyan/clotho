// 11.4.14.1: each operand is converted once, so a function call that gives a queue is made once.
module top;
  typedef byte bytes_t [$];
  int calls = 0;
  byte q [$];
  function automatic bytes_t next();
    bytes_t v;
    calls++;
    v = '{8'h11, 8'h22};
    return v;
  endfunction
  initial begin
    q = {<<8{next()}};
    $write("%0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
    $display("calls %0d", calls);
  end
endmodule
