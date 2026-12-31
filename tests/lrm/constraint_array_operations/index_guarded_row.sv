// A row that a random index selects is not needed while the random condition of -> is false, and y
// can then be outside the array, with any x (ruling). While b is 1, y is limited to the rows, and a
// missing row does not count as zeros.
module t;
  class C;
    rand bit b;
    rand bit [1:0] y, x;
    bit [1:0] m[2][2] = '{'{1, 2}, '{3, 3}};
    constraint c { b -> x inside {m[y]}; }
  endclass

  C c;
  bit failed;
  bit seen[2][16];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.b][{c.y, c.x}] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 2; r++) begin
      $write("b %0d, yx:", r);
      for (int k = 0; k < 16; k++) if (seen[r][k]) $write(" %0d%0d", k / 4, k % 4);
      $write("\n");
    end
  end
endmodule
