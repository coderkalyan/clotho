// 10.6.2, 10.9: a forced variable keeps its value when an assignment pattern assigns to it, and
// the pattern's other variables take theirs.
module t;
  typedef struct { int a; int b; } pair;
  pair p = '{1, 2};
  int words [2] = '{3, 4};
  int x, y;
  initial begin
    force x = 7;
    '{x, y} = p;
    $display("%0d %0d", x, y);
    '{x, y} = words;
    $display("%0d %0d", x, y);
    '{y, x} <= p;
    #1 $display("%0d %0d", x, y);
  end
endmodule
