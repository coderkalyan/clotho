// In a conjunction of guards one that is false eliminates the constraint, even after one
// that is an error (18.5.12, example 2, case 1).
module t;
  class D;
    int x;
  endclass

  class C;
    rand bit [1:0] x, y;
    D a, b;
    constraint c1 { (x < y && a.x > b.x && a.x == 5) -> x + y == 3; }
  endclass

  C c;
  bit seen[4][4];
  bit failed, all;

  initial begin
    c = new;
    c.a = new;
    c.a.x = 6;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x][c.y] = 1;
    end
    $display("failed: %0d", failed);
    all = 1;
    foreach (seen[i, j]) if (!seen[i][j]) all = 0;
    $display("all pairs: %0d", all);
  end
endmodule
