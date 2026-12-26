// The members and bounds of an inside set can be random variables, which the constraint
// then restricts too (11.4.13, 18.3).
module t;
  class Members;
    rand bit [7:0] x, m[2];
    constraint c { x inside {m}; x == 200; m[0] == 0; }
  endclass

  class Bounds;
    rand bit [1:0] lo, hi;
    constraint c { 2'd2 inside {[lo:hi]}; }
  endclass

  Members a;
  Bounds b;
  int ret;
  bit seen[4][4];

  initial begin
    a = new;
    b = new;
    ret = a.randomize();
    $display("members returned %0d: %0d", ret, a.m[1]);
    repeat (1000) if (b.randomize() == 1) seen[b.lo][b.hi] = 1;
    $write("bounds:");
    foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
