// 10.9, Syntax 10-5: a pattern is positional or keyed throughout, not a mixture.
module top;
  struct { int x; int y; } s;
  initial begin
    s = '{1, y:2};
    $display("%0d %0d", s.x, s.y);
  end
endmodule
