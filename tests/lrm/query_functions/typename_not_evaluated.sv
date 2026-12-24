// 20.6.1: the operand of $typename is never evaluated.
module top;
  int calls = 0;
  function automatic byte f();
    calls++;
    return 0;
  endfunction
  initial begin
    $display("%s", $typename(f()));
    $display("calls %0d", calls);
  end
endmodule
