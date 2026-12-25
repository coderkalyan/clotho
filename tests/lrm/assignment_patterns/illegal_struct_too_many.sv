// 10.9.2: the expressions correspond to the members in declaration order; the third has none.
module top;
  struct { int x; int y; } s;
  initial begin
    s = '{1, 2, 3};
    $display("%0d %0d", s.x, s.y);
  end
endmodule
