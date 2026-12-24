// 12.7, 12.7.1: a step may be an operator assignment, a decrement or a function call.
module t;
  int i, j, calls;

  function void bump();
    calls++;
  endfunction

  initial begin
    for (i = 0, j = 10, calls = 0; i < 6; i += 2, --j, bump())
      $display("%0d %0d %0d", i, j, calls);
    $display("after %0d %0d %0d", i, j, calls);
  end
endmodule
