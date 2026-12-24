// 12.7.1: initialize once, then test, body, step, test, ...
module t;
  int i;

  function int trace(string what, int value);
    $display("%s %0d", what, value);
    return value;
  endfunction

  initial begin
    for (i = trace("init", 0); trace("test", i) < 2; i = trace("step", i + 1))
      $display("body %0d", i);
    $display("after %0d", i);
  end
endmodule
