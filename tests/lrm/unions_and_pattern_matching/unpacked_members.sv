module test;
  typedef union {
    int i;
    real r;
    byte b [4];
    struct { byte tag; longint val; } s;
  } u_t;
  u_t u;

  initial begin
    u.i = -7;
    $display("i %0d", u.i);
    u.r = 2.5;
    $display("r %0.2f", u.r);
    u.b = '{8'd1, 8'd2, 8'd3, 8'd4};
    u.b[2] = 8'd9;
    $display("b %0d %0d %0d %0d", u.b[0], u.b[1], u.b[2], u.b[3]);
    u.s = '{8'd5, 64'h0123_4567_89ab_cdef};
    u.s.tag = 8'd6;
    $display("s %0d %h", u.s.tag, u.s.val);
  end
endmodule
