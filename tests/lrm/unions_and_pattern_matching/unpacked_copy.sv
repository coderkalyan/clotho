module test;
  typedef union {
    byte b;
    struct packed { byte tag; longint val; } s;
  } u_t;
  u_t x, y;

  function longint value_of(u_t arg);
    return arg.s.val;
  endfunction

  initial begin
    x.s = '{8'd1, 64'h0123_4567_89ab_cdef};
    y = x;
    x.s.val = 64'd0;
    $display("copy %0d %h", y.s.tag, y.s.val);
    $display("argument %h", value_of(y));
  end
endmodule
