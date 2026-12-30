// A zero divisor in a member of an inside set makes the set an error for that value of y, so y
// is not zero in any solution, and the call still succeeds (LRM 11.4.3, 11.4.13, 18.5.12).
// The solutions are (x, y) with x in {1, 4 / y}, y != 0: 12 pairs.
module t;
  class C;
    rand bit [2:0] x, y;
    constraint c { x inside {3'd1, 3'd4 / y}; }
  endclass

  C c;
  bit seen[8][8];
  bit failed;
  int zero, n;

  initial begin
    c = new;
    repeat (3000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y == 0) zero++;
      seen[c.x][c.y] = 1;
    end
    n = 0;
    foreach (seen[i, j]) if (seen[i][j]) n++;
    $display("failed: %0d", failed);
    $display("y zero: %0d", zero);
    $display("pairs: %0d", n);
  end
endmodule
