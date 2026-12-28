// The three loop variables take the indices of the three dimensions, and each of
// the 24 elements gets a value of its own.
module top;
  class C;
    rand bit [4:0] a[2][3][4];
    constraint c { foreach (a[i, j, k]) a[i][j][k] == 12 * i + 4 * j + k; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d", ok);
    for (int i = 0; i < 2; i++)
      for (int j = 0; j < 3; j++)
        $display("a[%0d][%0d]=%0d %0d %0d %0d", i, j,
                 c.a[i][j][0], c.a[i][j][1], c.a[i][j][2], c.a[i][j][3]);
  end
endmodule
