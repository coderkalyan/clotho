// 6.19: a value may be a call of a constant function.
module top;
  function int twice(int x);
    return 2 * x;
  endfunction
  enum {A = twice(4), B} v;
  initial $display("%0d %0d", A, B);
endmodule
