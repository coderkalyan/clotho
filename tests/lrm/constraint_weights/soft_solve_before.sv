// An ordering does not cause a soft constraint to be discarded: x is solved first but only takes
// values for which y can satisfy the soft constraint (18.5.9, 18.5.13).
module t;
  class C;
    rand bit [1:0] x;
    rand bit y;
    constraint c { soft y == x; }
    constraint order { solve x before y; }
  endclass

  C c;
  bit seen[4][2];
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
