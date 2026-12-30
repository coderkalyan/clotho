// The constraints of an if or an else set all hold when its guard does (LRM 18.5.6): with s set, a > 1
// and b < 2, otherwise a < 2 and b > 1.
module t;
  class C;
    rand bit s;
    rand bit [1:0] a, b;
    constraint c { if (s) { a > 1; b < 2; } else { a < 2; b > 1; } }
  endclass

  C c;
  bit seen[2][4][4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.s][c.a][c.b] = 1;
    end
    $display("failed: %0d", failed);
    for (int v = 1; v >= 0; v--) begin
      $write("s=%0d:", v);
      for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
          if (seen[v][i][j]) $write(" %0d%0d", i, j);
      $write("\n");
    end
  end
endmodule
