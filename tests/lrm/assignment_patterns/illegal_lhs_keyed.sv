// 10.9: a pattern on the left shall use the positional notation.
module top;
  struct { int x; int y; } s = '{1, 2};
  int a, b;
  initial begin
    '{x:a, y:b} = s;
    $display("%0d %0d", a, b);
  end
endmodule
