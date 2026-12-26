// An implication requires every constraint of its set when its left side is true, and none
// when it is false (18.5.5).
module t;
  class C;
    rand bit s;
    rand bit [1:0] a, b;
    constraint c { s -> { a > 1; b < 2; } }
  endclass

  C c;
  bit seen[2][4][4];
  bit failed, all;

  initial begin
    c = new;
    repeat (2000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.s][c.a][c.b] = 1;
    end
    $display("failed: %0d", failed);
    $write("s=1:");
    foreach (seen[, i, j]) if (seen[1][i][j]) $write(" %0d%0d", i, j);
    $write("\n");
    all = 1;
    foreach (seen[, i, j]) if (!seen[0][i][j]) all = 0;
    $display("s=0 has all pairs: %0d", all);
  end
endmodule
