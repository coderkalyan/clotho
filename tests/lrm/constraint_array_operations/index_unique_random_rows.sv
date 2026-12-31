// Random rows of different lengths: the group has as many members as the selected row (18.5.4).
// The 5 elements of row 0 have 4 values and cannot all differ, so y is never 0. The sizes are not
// constrained and stay as they are (18.4).
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] d[4][$];
    constraint u { unique {d[y]}; }
  endclass

  C c;
  bit failed, repeated;
  bit seen[4];

  initial begin
    c = new;
    c.d[0] = '{0, 0, 0, 0, 0};
    c.d[1] = '{0, 0};
    c.d[2] = '{0, 0, 0, 0};
    c.d[3] = '{0};
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < c.d[c.y].size(); i++)
        for (int j = 0; j < i; j++) if (c.d[c.y][i] == c.d[c.y][j]) repeated = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value in the selected row: %0d", repeated);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
