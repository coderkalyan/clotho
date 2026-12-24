// 10.9.2: every member shall be covered; here z is not.
module top;
  struct { int x; int y; int z; } s;
  initial begin
    s = '{1, 2};
    $display("%0d %0d", s.x, s.y);
  end
endmodule
