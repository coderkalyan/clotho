// 10.8: a pattern passed to a subroutine input takes the type of the argument.
module top;
  typedef struct { int x; int y; } pair_t;
  function automatic int join_digits(input pair_t p);
    return 10 * p.x + p.y;
  endfunction
  initial $display("%0d %0d", join_digits('{3, 4}), join_digits('{y:5, x:6}));
endmodule
