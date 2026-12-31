// Beside a true operand of || the object that the index selects is not needed, so i can select the
// null handle h[1], with any n (18.5.12, ruling).
module t;
  class Item;
    int v;
  endclass

  class C;
    rand bit [1:0] i;
    rand bit [3:0] n;
    Item h[4];
    constraint c { i == 1 || n == h[i].v; }
  endclass

  C c;
  bit failed;
  bit [15:0] seen[4];

  initial begin
    c = new;
    // c.h[1] stays null.
    c.h[0] = new;
    c.h[0].v = 4;
    c.h[2] = new;
    c.h[2].v = 9;
    c.h[3] = new;
    c.h[3].v = 2;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.i][c.n] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 4; r++) begin
      $write("i %0d:", r);
      for (int k = 0; k < 16; k++) if (seen[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
