// 10.9, Syntax 10-5: a type reference can prefix a pattern.
module top;
  struct { int x; int y; } s;
  initial begin
    s = type(s)'{y:4, x:3};
    $display("%0d %0d", s.x, s.y);
  end
endmodule
