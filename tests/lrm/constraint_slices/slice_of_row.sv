// In m[r][p +: 2] the state index r selects a row and the slice selects elements in that row
// (7.4.5). and() == 15 holds only if every selected element is 15.
module t;
  class C;
    rand bit [3:0] m[3][4];
    int r, p;
    constraint c { m[r][p +: 2].and() == 4'hF; }
  endclass

  C c;

  task automatic show(int r, int p);
    bit failed;
    bit varies[3][4];
    c.r = r;
    c.p = p;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      foreach (varies[i, j]) if (c.m[i][j] != 15) varies[i][j] = 1;
    end
    $write("m[%0d][%0d +: 2] failed %0d, always 15:", r, p, failed);
    foreach (varies[i, j]) if (!varies[i][j]) $write(" [%0d][%0d]", i, j);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(1, 2);
    show(2, 0);
  end
endmodule
