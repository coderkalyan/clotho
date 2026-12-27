// Shifts by the width or more (11.4.10). With a 4-bit left operand, 4'd1 << n is 1, 2, 4 and 8 for
// n = 0 to 3, and 0 for n = 4 to 7, since the bit shifted out of 4 bits is lost.
// With a 2-bit a == 2, (a >> n) == 0 holds for n = 2 to 7, since a shifted right by 2 or more is 0.
// With a 2-bit a == 1, (a << n) == 0 holds for n = 2 to 7 by the same rule for left shifts.
// With a 2-bit signed s == -2 (10), (s >>> n) == -1 holds for n = 1 to 7: the sign bit fills in.
module t;
  class Left;
    rand bit [2:0] n;
    rand bit [3:0] d;
    constraint c { d == 4'd1 << n; }
  endclass

  class Right;
    rand bit [2:0] n;
    rand bit [1:0] a;
    constraint c { (a >> n) == 2'd0; a == 2'd2; }
  endclass

  class LeftZero;
    rand bit [2:0] n;
    rand bit [1:0] a;
    constraint c { (a << n) == 2'd0; a == 2'd1; }
  endclass

  class Arith;
    rand bit [2:0] n;
    rand bit signed [1:0] s;
    constraint c { (s >>> n) == -2'sd1; s == -2'sd2; }
  endclass

  initial begin
    Left l = new;
    Right r = new;
    LeftZero z = new;
    Arith g = new;
    bit sl[8][16], sr[8], sz[8], sg[8];
    repeat (1000) begin
      if (l.randomize()) sl[l.n][l.d] = 1;
      if (r.randomize()) sr[r.n] = 1;
      if (z.randomize()) sz[z.n] = 1;
      if (g.randomize()) sg[g.n] = 1;
    end
    $write("shl:");
    foreach (sl[i, j]) if (sl[i][j]) $write(" %0d:%0d", i, j);
    $write("\nshr:");
    foreach (sr[i]) if (sr[i]) $write(" %0d", i);
    $write("\nshl2:");
    foreach (sz[i]) if (sz[i]) $write(" %0d", i);
    $write("\nsar:");
    foreach (sg[i]) if (sg[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
