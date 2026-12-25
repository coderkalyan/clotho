// 10.9.2: a member key gives the explicit value of the member, so a member has only one.
module top;
  struct { int x; int y; } s;
  initial begin
    s = '{x:1, x:2, y:3};
    $display("%0d %0d", s.x, s.y);
  end
endmodule
