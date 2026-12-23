// 12.7.3: the loops nest, the last variable changes most rapidly, and the body
// can write the elements of the array itself.
module t;
  int a [2][3];

  initial begin
    foreach (a[i, j]) begin
      $display("%0d %0d", i, j);
      a[i][j] = 10 * i + j;
    end
    $display("%0d", a[1][2]);
  end
endmodule
