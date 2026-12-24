// 6.8: an initializer need not be a constant expression; $urandom_range is none,
// and with equal bounds it returns 5.
module top;
  function automatic int triple(int x);
    return 3 * x;
  endfunction
  int a = triple(4) + 1;
  int b = $urandom_range(5, 5);
  initial $display("%0d %0d", a, b);
endmodule
