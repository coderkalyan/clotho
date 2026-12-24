// 12.7.4: the condition is tested before every execution of the body.
module t;
  int n;

  function int trace(int value);
    $display("test %0d", value);
    return value;
  endfunction

  initial begin
    n = 0;
    while (trace(n) < 2) begin
      $display("body %0d", n);
      n++;
    end
    $display("done");
  end
endmodule
