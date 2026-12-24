module top;
  int m [2][3];
  int i, j;
  initial begin
    for (i = 0; i < 2; i++)
      for (j = 0; j < 3; j++)
        m[i][j] = i * 10 + j;
    $display("%0d %0d %0d", m[0][0], m[0][1], m[0][2]);
    $display("%0d %0d %0d", m[1][0], m[1][1], m[1][2]);
  end
endmodule
