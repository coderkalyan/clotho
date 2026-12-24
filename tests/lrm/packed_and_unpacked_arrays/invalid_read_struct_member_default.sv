module top;
  typedef struct {
    int n = 7;
    int m;
  } rec_t;
  rec_t a [2][2];
  rec_t t;
  int i, j;
  initial begin
    t.n = 1;
    t.m = 1;
    for (i = 0; i < 2; i++)
      for (j = 0; j < 2; j++)
        a[i][j] = t;
    i = 2;
    t = a[0][i];
    $display("%0d %0d", t.n, t.m);
    j = -1;
    $display("%0d %0d", a[1][j].n, a[1][j].m);
  end
endmodule
