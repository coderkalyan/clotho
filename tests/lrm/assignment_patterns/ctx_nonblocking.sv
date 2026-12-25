// 10.8, 10.4.2: a pattern in a nonblocking assignment is evaluated now and assigned later.
module top;
  struct { int x; int y; } s = '{0, 0};
  int a = 1, b = 2;
  initial begin
    s <= '{a, b};
    a = 8;
    b = 9;
    $display("%0d %0d", s.x, s.y);
    #1 $display("%0d %0d", s.x, s.y);
  end
endmodule
