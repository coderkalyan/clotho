// Two dist can each use the variable of the other as a weight. Only x=0 y=0 is excluded, because
// both of its weights are 0, so each call succeeds (18.5.3, 18.3).
module t;
  class C;
    rand bit x, y;
    constraint a { x dist {0 := y, 1 := 1}; }
    constraint b { y dist {0 := x, 1 := 2}; }
  endclass

  C c;
  bit seen[2][2];
  bit failed;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1) seen[c.x][c.y] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    foreach (seen[i, j]) if (seen[i][j]) $display("x=%0d y=%0d", i, j);
  end
endmodule
