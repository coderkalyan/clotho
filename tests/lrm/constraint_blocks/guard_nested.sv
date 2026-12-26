// A true guard masks an error inside a nested disjunction, and the random part remains as
// the condition of the constraint (18.5.12, example 3, case 1).
module t;
  class D;
    int x;
  endclass

  class C;
    rand bit [1:0] x, y;
    D a, b;
    constraint c1 { (x < y && (a.x > b.x || a.x == 5)) -> x + y == 3; }
  endclass

  C c;
  bit seen[4][4];
  bit failed;

  initial begin
    c = new;
    c.a = new;
    c.a.x = 5;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x][c.y] = 1;
    end
    $display("failed: %0d", failed);
    $write("xy:");
    foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
