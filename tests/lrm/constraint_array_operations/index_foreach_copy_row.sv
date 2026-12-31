// In a foreach, a random index and the loop variable can select together (18.5.7.1). All iterations
// use the same y, so a is a copy of one row of m.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [3:0] a[3];
    bit [3:0] m[3][3] = '{'{1, 2, 3}, '{4, 5, 6}, '{7, 8, 9}};
    constraint c { foreach (a[i]) a[i] == m[y][i]; }
  endclass

  C c;
  bit failed, wrong;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 3; i++) if (c.a[i] != 3 * c.y + i + 1) wrong = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong element: %0d", wrong);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
