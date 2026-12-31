// The group of unique can have a state element selected by a random index (18.5.4). x differs from
// that element. s[0] and s[1] are equal, which does not matter: they are never in the group
// together.
module t;
  class C;
    rand bit [1:0] y, x;
    bit [1:0] s[3] = '{1, 1, 2};
    constraint u { unique {s[y], x}; }
  endclass

  C c;
  bit failed;
  bit [3:0] seen[4];

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.y][c.x] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 4; r++) begin
      $write("y %0d:", r);
      for (int k = 0; k < 4; k++) if (seen[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
