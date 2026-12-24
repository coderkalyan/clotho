// 12.7.5: the condition is tested after every execution of the body.
module t;
  int n;

  function int trace(int value);
    $display("test %0d", value);
    return value;
  endfunction

  initial begin
    n = 0;
    do begin
      $display("body %0d", n);
      n++;
    end while (trace(n) < 2);
    $display("done");
  end
endmodule
