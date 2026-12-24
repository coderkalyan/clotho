// 12.7.2: the count is evaluated once; changing its operands has no effect.
module t;
  int n;

  function int count();
    $display("count %0d", n);
    return n;
  endfunction

  initial begin
    n = 3;
    repeat (count()) begin
      $display("body");
      n = 1;
    end
    $display("done");
  end
endmodule
