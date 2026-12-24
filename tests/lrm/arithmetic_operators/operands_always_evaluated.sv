// 11.3.5: arithmetic operators evaluate both operands, with their side
// effects, even when one operand already decides the result.
module test;
  int calls = 0, r;
  function automatic int five();
    calls = calls + 1;
    return 5;
  endfunction
  initial begin
    r = 0 * five();
    $display("0 * f() = %0d, calls %0d", r, calls);
    r = 0 / five();
    $display("0 / f() = %0d, calls %0d", r, calls);
    r = five() % 1;
    $display("f() %% 1 = %0d, calls %0d", r, calls);
    r = five() ** 0;
    $display("f() ** 0 = %0d, calls %0d", r, calls);
  end
endmodule
