// 13.4.1: a call of a void function is not an expression.
module top;
  int x;

  function void f(int a);
    $display("%0d", a);
  endfunction

  initial x = f(1);
endmodule
