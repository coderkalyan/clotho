module top;
  int A [2][3][4], B [2][3][4], C [5][4];
  int i, j, k;
  initial begin
    for (i = 0; i < 2; i++)
      for (j = 0; j < 3; j++)
        for (k = 0; k < 4; k++)
          B[i][j][k] = 100 * i + 10 * j + k;
    for (i = 0; i < 5; i++)
      for (k = 0; k < 4; k++)
        C[i][k] = 1000 + 10 * i + k;
    A[0][2] = B[1][1];
    $display("%0d %0d %0d %0d", A[0][2][0], A[0][2][1], A[0][2][2], A[0][2][3]);
    $display("%0d %0d", A[0][1][3], A[1][0][0]);
    A[1] = B[0];
    $display("%0d %0d %0d", A[1][0][1], A[1][1][0], A[1][2][3]);
    A = B;
    $display("%0d %0d %0d", A[0][0][1], A[0][2][0], A[1][2][3]);
    A[0][1] = C[4];
    $display("%0d %0d %0d %0d", A[0][1][0], A[0][1][1], A[0][1][2], A[0][1][3]);
    $display("%0d %0d", A[0][0][3], A[0][2][0]);
  end
endmodule
