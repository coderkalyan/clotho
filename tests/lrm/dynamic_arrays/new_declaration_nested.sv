// 7.5.1: new[] in a declaration sizes only the leftmost dimension; fixed-size subarrays
// are ready to use and dynamic subarrays stay empty.
module test;
  int a[][2][3] = new[4];
  int b[][] = new[4];
  initial begin
    $display("%0d %0d", a.size(), a[3][1][2]);
    a[3][1][2] = 5;
    $display("%0d %0d", a[2][1][2], a[3][1][2]);
    $display("%0d %0d", b.size(), b[3].size());
  end
endmodule
