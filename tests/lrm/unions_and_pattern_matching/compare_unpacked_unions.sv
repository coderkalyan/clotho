module test;
  typedef union { int i; byte b; } u_t;
  u_t x, y;
  initial begin
    x.i = 5;
    y = x;
    $display("%b", x == y);
  end
endmodule
