// disable soft x discards each soft constraint in which x appears, also together with another
// variable. One in which x does not appear stays (18.5.13.2).
module t;
  class C;
    rand bit x, y;
    constraint c { soft y == 1; soft x == y; disable soft x; }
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
