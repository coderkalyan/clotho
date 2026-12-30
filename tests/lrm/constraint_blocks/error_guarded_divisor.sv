// A zero divisor in the body of a constraint is not an error where the guard is false, so
// those values are solutions (18.5.12). Where the guard is true, or there is no guard, the
// division is an evaluation error and its values are not solutions.
module t;
  class Implies;
    rand bit [1:0] x;
    rand bit [3:0] y;
    constraint c { (x != 0) -> y == 8 / x; }
  endclass

  class IfElse;
    rand bit [1:0] x;
    rand bit [3:0] y;
    constraint c { if (x != 0) y == 8 / x; }
  endclass

  class Plain;
    rand bit [1:0] x;
    rand bit [3:0] y;
    constraint c { y == 8 / x; }
  endclass

  Implies a;
  IfElse b;
  Plain p;
  bit seen_a[4][16], seen_b[4][16], seen_p[4][16];
  bit failed;
  int n;

  initial begin
    a = new;
    b = new;
    p = new;
    repeat (3000) begin
      if (a.randomize() != 1 || b.randomize() != 1 || p.randomize() != 1) failed = 1;
      seen_a[a.x][a.y] = 1;
      seen_b[b.x][b.y] = 1;
      seen_p[p.x][p.y] = 1;
    end
    $display("failed: %0d", failed);
    n = 0;
    foreach (seen_a[i, j]) if (seen_a[i][j]) n++;
    $display("implication: %0d", n);
    n = 0;
    foreach (seen_b[i, j]) if (seen_b[i][j]) n++;
    $display("if: %0d", n);
    n = 0;
    foreach (seen_p[i, j]) if (seen_p[i][j]) n++;
    $display("plain: %0d", n);
  end
endmodule
