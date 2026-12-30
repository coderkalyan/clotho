// The bounds of an inside range can be random variables, which the constraint then restricts
// too (11.4.13, 18.3).
module t;
  class Bounds;
    rand bit [1:0] lo, hi;
    constraint c { 2'd2 inside {[lo:hi]}; }
  endclass

  Bounds b;
  bit seen[4][4];
  int failed;

  initial begin
    b = new;
    repeat (1000) if (b.randomize() == 1) seen[b.lo][b.hi] = 1; else failed++;
    $display("failed: %0d", failed);
    $write("bounds:");
    foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
