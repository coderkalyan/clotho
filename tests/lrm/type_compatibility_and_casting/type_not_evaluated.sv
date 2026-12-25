// The operand of the type operator is never evaluated.
module top;
  int calls = 0;
  int y;
  function byte bump();
    calls++;
    return 0;
  endfunction
  var type(bump()) x;
  initial begin
    y = type(bump())'(9);
    $display("calls %0d y %0d bits %0d", calls, y, $bits(x));
  end
endmodule
