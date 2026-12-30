// A random index can select the row that a reduction or an inside set covers (7.12.3, 11.4.13).
// It is limited to the rows of the array (ruling).
module t;
  class C;
    rand bit [1:0] i;
    rand bit [3:0] n, x;
    bit [3:0] m[3][2] = '{'{1, 2}, '{3, 4}, '{5, 6}};
    constraint reduction { n == m[i].sum(); }
    constraint membership { x inside {m[i]}; }
  endclass

  C c;
  bit failed;
  bit [15:0] seen_n[4], seen_x[4];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen_n[c.i][c.n] = 1;
      seen_x[c.i][c.x] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 4; r++) begin
      $write("row %0d: sum", r);
      for (int k = 0; k < 16; k++) if (seen_n[r][k]) $write(" %0d", k);
      $write(", values");
      for (int k = 0; k < 16; k++) if (seen_x[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
