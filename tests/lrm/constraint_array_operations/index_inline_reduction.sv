// In obj.randomize() with, a random member selects the row of an argument array that a reduction
// covers (18.7, 7.12.3). Row 3 does not exist and is excluded (ruling); as zeros it would have the
// sum 0.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [3:0] n;
  endclass

  function automatic int pick(C obj, bit [3:0] m[3][2]);
    int ok;
    ok = obj.randomize() with { n == m[y].sum(); };
    return ok;
  endfunction

  C c;
  bit [3:0] rows[3][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};
  bit failed;
  bit [15:0] seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (pick(c, rows) != 1) failed = 1;
      seen[c.y][c.n] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 4; r++) begin
      $write("row %0d:", r);
      for (int k = 0; k < 16; k++) if (seen[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
