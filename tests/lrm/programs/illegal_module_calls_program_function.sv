// 24.5: a module shall not call a program's function in an expression.
module top;
  int y;
  initial #1 y = u.twice(4);
  p u();
endmodule

program p;
  function int twice(int n);
    return 2 * n;
  endfunction
  initial #2;
endprogram
