module top;
  typedef union {
    logic [3:0] l;
    int n;
  } num_t;
  num_t a [2][2];
  num_t t;
  int i, j;
  initial begin
    t.l = 4'h1;
    for (i = 0; i < 2; i++)
      for (j = 0; j < 2; j++)
        a[i][j] = t;
    i = 2;
    t = a[0][i];
    $display("%b", t.l);
  end
endmodule
