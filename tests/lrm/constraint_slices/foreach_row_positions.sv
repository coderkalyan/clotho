// In each iteration, the loop variable selects both the row and the base of the slice, which is
// read from a state array (18.5.7.1, 7.4.5). and() == 15 holds only if every selected element
// is 15.
module t;
  class C;
    rand bit [3:0] m[3][4];
    int p[3] = '{0, 2, 1};
    constraint c { foreach (m[i]) m[i][p[i] +: 2].and() == 4'hF; }
  endclass

  C c;
  bit failed;
  bit varies[3][4];

  initial begin
    c = new;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      foreach (varies[i, j]) if (c.m[i][j] != 15) varies[i][j] = 1;
    end
    $write("failed %0d, always 15:", failed);
    foreach (varies[i, j]) if (!varies[i][j]) $write(" [%0d][%0d]", i, j);
    $write("\n");
  end
endmodule
