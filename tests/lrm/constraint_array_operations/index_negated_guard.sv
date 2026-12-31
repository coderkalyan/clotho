// In !(b && a[y] == 5) the element is not needed while b is 0, and y takes all its values. While b
// is 1 an index outside the array is an error, and the negation of an error is an error (Figure
// 18-3), so it is excluded (ruling) and not taken as a false comparison that ! makes true.
module t;
  class C;
    rand bit b;
    rand bit [2:0] y;
    int a[4] = '{5, 0, 0, 0};
    constraint c { !(b && a[y] == 5); }
  endclass

  C c;
  bit failed;
  bit [7:0] seen[2];

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.b][c.y] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 2; r++) begin
      $write("b %0d:", r);
      for (int k = 0; k < 8; k++) if (seen[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
