// The iterator of a reduction over rows is a row, and a random index can select an element of it
// (7.12.3). The sum is over one column of m.
module t;
  class C;
    rand bit y;
    rand bit [3:0] n;
    bit [3:0] m[3][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};
    constraint c { n == m.sum() with (item[y]); }
  endclass

  C c;
  bit failed;
  bit [15:0] seen[2];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.y][c.n] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 2; r++) begin
      $write("column %0d: sum", r);
      for (int k = 0; k < 16; k++) if (seen[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
