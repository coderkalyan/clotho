module top;
  int a [2][2][string];
  int t [string];
  int i, j;
  initial begin
    for (i = 0; i < 2; i++)
      for (j = 0; j < 2; j++)
        a[i][j]["k"] = 1;
    t["old"] = 3;
    i = 2;
    t = a[0][i];
    $display("%0d", t.num());
    t["old"] = 3;
    j = -1;
    t = a[1][j];
    $display("%0d", t.num());
  end
endmodule
