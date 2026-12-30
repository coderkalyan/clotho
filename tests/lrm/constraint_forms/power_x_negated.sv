// The x of 0 to a negative power is not different from y either: the inequality is x, which is
// not true, so the combination is no solution (Table 11-4, 11.4.5, 18.3).
module t;
  class C;
    rand bit signed [2:0] b, e, y;
    constraint operands { b inside {0, 1}; e inside {-1, 1}; }
    constraint p { y != b ** e; }
  endclass

  C c;
  bit seen[2][2];
  bit failed;

  initial begin
    c = new;
    repeat (300) begin
      // For the legal operands the result of the power equals b.
      if (c.randomize() != 1 || c.y == c.b) failed = 1;
      seen[c.b][c.e == 1] = 1;
    end
    $write("failed: %0d, operands:", failed);
    foreach (seen[i, j]) if (seen[i][j]) $write(" %0d ** %0d", i, j == 1 ? 1 : -1);
    $write("\n");
  end
endmodule
