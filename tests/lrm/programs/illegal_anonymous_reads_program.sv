// 24.3: an anonymous program shall not refer hierarchically to another program's
// scope.
program;
  function int peek();
    return top.u.x;
  endfunction
endprogram

module top;
  p u();
endmodule

program p;
  int x = 9;
  initial #1;
endprogram
